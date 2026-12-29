/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Adapted from CodeCraft ASR v4.2.1 for Watcher Voice Keyboard.
 * Wheel hold or touch toggle. Stream 16 kHz PCM16 mono to a single session.
 * Deliver the transcript over the selected PC link. Never replay audio.
 */

#include "device_auth.h"
#include "bsp_audio.h"
#include "bsp_knob.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_check.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_websocket_client.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "ptt_asr";

#define WIFI_CONNECTED_BIT BIT0
#define FRAME_BYTES        3200 /* 100 ms of PCM S16LE / 16 kHz / mono */
#define FRAME_SAMPLES      (FRAME_BYTES / 2)
#define MAX_FRAMES         600  /* 60 s, the session audio limit */
#define RX_CAP             8192
#define HTTP_CAP           16384
#define SESSION_PATH       "/deviceapi/ai-services/v1/audio/transcriptions/realtime/sessions"

static EventGroupHandle_t s_wifi;
#include "keyboard.h"

typedef struct {
    int id;
    int revision;
    bool final;
    bool used;
} seg_t;

typedef struct {
    char ticket[768];
    atomic_bool connected;
    atomic_bool ready;
    atomic_bool finished;
    atomic_bool failed;
    bool attempted;
    bool accepted;
    char rx[RX_CAP];
    int rx_len;
    seg_t segs[64];
} ws_ctx_t;

typedef struct {
    char data[HTTP_CAP];
    int len;
    bool overflow;
} http_body_t;

static ws_ctx_t s_ws;
static http_body_t s_http;
/* Static to keep the authenticate message off the main task stack. */
static char s_escaped[sizeof(s_ws.ticket) * 2];
static char s_auth_msg[sizeof(s_escaped) + 48];

static int json_escape(const char *in, char *out, size_t out_len)
{
    size_t o = 0;
    for (size_t i = 0; in[i] != '\0'; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c < 0x20) {
            return -1;
        }
        if (c == '\\' || c == '"') {
            if (o + 2 >= out_len) {
                return -1;
            }
            out[o++] = '\\';
            out[o++] = (char)c;
            continue;
        }
        if (o + 1 >= out_len) {
            return -1;
        }
        out[o++] = (char)c;
    }
    out[o] = '\0';
    return (int)o;
}

static void wipe(char *buf, size_t len)
{
    volatile char *p = buf;
    for (size_t i = 0; i < len; i++) {
        p[i] = 0;
    }
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_wifi, WIFI_CONNECTED_BIT);
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(s_wifi, WIFI_CONNECTED_BIT);
    }
}

static esp_err_t wifi_start(void)
{
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable=false;
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "wifi init");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL),
                        TAG, "wifi handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL),
                        TAG, "ip handler");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage");
    wifi_config_t wifi = {0};
    memcpy(wifi.sta.ssid, net.ssid, sizeof(wifi.sta.ssid));
    memcpy(wifi.sta.password, net.pass, sizeof(wifi.sta.password));
    wifi.sta.threshold.authmode = CONFIG_WATCHER_WIFI_PASSWORD[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &wifi), TAG, "config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    ESP_RETURN_ON_ERROR(esp_wifi_connect(), TAG, "connect");
    return ESP_OK;
}

static bool wait_flag(atomic_bool *flag, int timeout_ms) {
    uint32_t since=ms();
    while(ms()-since<(unsigned)timeout_ms && !canceled && !s_ws.failed && !rec_error){
        if(*flag)return true;
        PAUSE(20);
    }
    return false;
}

static bool session_id_ok(const char *id)
{
    size_t n = strlen(id);
    if (n < 8 || n > 64) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = id[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

static bool origin_host(const char *origin, const char **host)
{
    if (strncmp(origin, "https://", 8) != 0) {
        return false;
    }
    *host = origin + 8;
    if (**host == '\0' || strchr(*host, '/') || strchr(*host, '?') || strchr(*host, '#') ||
        strchr(*host, '@') || strchr(*host, ' ')) {
        return false;
    }
    return true;
}

static esp_err_t http_event(esp_http_client_event_t *evt)
{
    if (evt->event_id != HTTP_EVENT_ON_DATA || evt->user_data == NULL || evt->data == NULL) {
        return ESP_OK;
    }
    http_body_t *body = evt->user_data;
    if (body->len < 0 || evt->data_len < 0 || body->len + evt->data_len >= HTTP_CAP) {
        body->overflow = true;
        return ESP_OK;
    }
    memcpy(body->data + body->len, evt->data, evt->data_len);
    body->len += evt->data_len;
    body->data[body->len] = '\0';
    return ESP_OK;
}

/* Creates a realtime session and returns session_id, stream_path and ticket.
 * The caller must wipe the ticket. */
static bool create_session(const char *idempotency, char *session_id, size_t session_len,
                           char *stream_path, size_t path_len, char *ticket, size_t ticket_len)
{
    const char *host = NULL;
    char url[256];
    char authorization[CODECRAFT_AUTH_HEADER_SIZE];
    bool ok = false;
    cJSON *root = NULL;

    if (!origin_host(CONFIG_WATCHER_API_ORIGIN, &host)) {
        printf("API origin must be https://host without a path\n");
        return false;
    }
    if (snprintf(url, sizeof(url), "https://%s%s", host, SESSION_PATH) >= (int)sizeof(url)) {
        return false;
    }
    if (!codecraft_device_authorization(CONFIG_WATCHER_DEVICE_EUI, CONFIG_WATCHER_DEVICE_KEY,
                                        authorization, sizeof(authorization))) {
        printf("Invalid device credential format\n");
        return false;
    }

    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .disable_auto_redirect = true,
        .event_handler = http_event,
        .user_data = &s_http,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        wipe(authorization, sizeof(authorization));
        return false;
    }
    const char *payload =
        "{\"audio\":{\"format\":\"pcm_s16le\",\"sample_rate\":16000,\"channels\":1},"
        "\"max_audio_seconds\":60}";
    esp_http_client_set_header(client, "Authorization", authorization);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Idempotency-Key", idempotency);
    memset(&s_http, 0, sizeof(s_http));
    esp_http_client_set_post_field(client, payload, strlen(payload));
    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    wipe(authorization, sizeof(authorization));

    if (err != ESP_OK || status != 200 || s_http.overflow) {
        if (status==402 || status==403)error_kind=QUOTA;
        if (status==409 || status==429)error_kind=BUSY;
        if (status==401)error_kind=AUTH;
        printf("Session creation failed http=%d\n", status);
        return false;
    }
    root = cJSON_Parse(s_http.data);
    if (root == NULL) {
        printf("Session creation response is not valid JSON\n");
        return false;
    }
    cJSON *code = cJSON_GetObjectItem(root, "code");
    cJSON *data = cJSON_GetObjectItem(root, "data");
    cJSON *sid = data ? cJSON_GetObjectItem(data, "session_id") : NULL;
    cJSON *path = data ? cJSON_GetObjectItem(data, "stream_path") : NULL;
    cJSON *tk = data ? cJSON_GetObjectItem(data, "ticket") : NULL;
    if (!cJSON_IsNumber(code) || code->valueint != 200 || !cJSON_IsString(sid) ||
        !cJSON_IsString(path) || !cJSON_IsString(tk) || sid->valuestring == NULL ||
        path->valuestring == NULL || tk->valuestring == NULL || !session_id_ok(sid->valuestring)) {
        printf("Session creation rejected\n");
        goto done;
    }
    char expect[192];
    snprintf(expect, sizeof(expect), "%s/%s/stream", SESSION_PATH, sid->valuestring);
    if (strcmp(path->valuestring, expect) != 0 || strchr(path->valuestring, '?') != NULL ||
        strchr(path->valuestring, '#') != NULL) {
        printf("stream_path does not match the session\n");
        goto done;
    }
    if (strlen(tk->valuestring) >= ticket_len) {
        printf("Ticket too long\n");
        goto done;
    }
    snprintf(session_id, session_len, "%s", sid->valuestring);
    snprintf(stream_path, path_len, "%s", path->valuestring);
    snprintf(ticket, ticket_len, "%s", tk->valuestring);
    ok = true;
    printf("session_id=%s\n", session_id);

done:
    cJSON_Delete(root);
    return ok;
}

/* Partial text replaces a segment; ignore stale revisions and freeze finals. */
static bool note_segment(ws_ctx_t *ctx, int id, int revision, bool final)
{
    seg_t *slot = NULL;
    for (size_t i = 0; i < sizeof(ctx->segs) / sizeof(ctx->segs[0]); i++) {
        if (ctx->segs[i].used && ctx->segs[i].id == id) {
            slot = &ctx->segs[i];
            break;
        }
        if (!ctx->segs[i].used && slot == NULL) {
            slot = &ctx->segs[i];
        }
    }
    if (slot == NULL) {
        ctx->failed = true;
        return false;
    }
    if (slot->used && (slot->final || revision <= slot->revision)) {
        return false;
    }
    slot->used = true;
    slot->id = id;
    slot->revision = revision;
    slot->final = final;
    return true;
}

#include "edit.h"

static void handle_event_json(ws_ctx_t *ctx, const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (root == NULL) {
        return;
    }
    cJSON *type = cJSON_GetObjectItem(root, "type");
    if (!cJSON_IsString(type) || type->valuestring == NULL) {
        cJSON_Delete(root);
        return;
    }
    if (strcmp(type->valuestring, "session.ready") == 0) {
        ctx->ready = true;
    } else if (strcmp(type->valuestring, "transcript.partial") == 0 ||
               strcmp(type->valuestring, "transcript.final") == 0) {
        bool final = strcmp(type->valuestring, "transcript.final") == 0;
        cJSON *sid = cJSON_GetObjectItem(root, "segment_id");
        cJSON *rev = cJSON_GetObjectItem(root, "revision");
        cJSON *text = cJSON_GetObjectItem(root, "text");
        if (cJSON_IsNumber(sid) && cJSON_IsNumber(rev) && cJSON_IsString(text) &&
            text->valuestring != NULL &&
            note_segment(ctx, sid->valueint, rev->valueint, final)) {
            if(final)save_final(ctx,sid->valueint,text->valuestring);
            segment(sid->valueint,rev->valueint,final?'F':'P',text->valuestring);
        }
    } else if (strcmp(type->valuestring, "session.finished") == 0) {
        cJSON *billing = cJSON_GetObjectItem(root, "billing_status");
        cJSON *code = cJSON_GetObjectItem(root, "code");
        ctx->accepted=cJSON_IsString(billing) && !strcmp(billing->valuestring,"committed") &&
                      cJSON_IsNumber(code) && code->valueint==200;

        ctx->finished = true;
    } else if (strcmp(type->valuestring, "session.error") == 0) {
        cJSON *code = cJSON_GetObjectItem(root, "code");
        printf("Session error %d\n",cJSON_IsNumber(code)?code->valueint:-1);

        ctx->failed = true;
    }
    cJSON_Delete(root);
}

static void ws_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)base;
    ws_ctx_t *ctx = arg;
    esp_websocket_event_data_t *evt = data;
    if (id == WEBSOCKET_EVENT_BEFORE_CONNECT) {
        // A second connection attempt would be a redirect. Never send it a ticket.
        if(ctx->attempted)ctx->failed=true;
        ctx->attempted=true;
        return;
    }
    if (id == WEBSOCKET_EVENT_CONNECTED) {
        ctx->connected = true;
        return;
    }
    if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_ERROR) {
        ctx->failed = true;
        return;
    }
    if (id != WEBSOCKET_EVENT_DATA || evt == NULL || (evt->op_code != 0x01 && evt->op_code != 0) || evt->data_len <= 0) {
        return;
    }
    /* Reassemble fragmented text frames before parsing. */
    if (evt->payload_offset == 0 && evt->op_code == 1) {
        ctx->rx_len = 0;
    }
    if (evt->data_len > RX_CAP - ctx->rx_len - 1) {
        ctx->failed = true;
        return;
    }
    memcpy(ctx->rx + ctx->rx_len, evt->data_ptr, evt->data_len);
    ctx->rx_len += evt->data_len;
    ctx->rx[ctx->rx_len] = '\0';
    if (evt->fin && evt->payload_offset + evt->data_len >= evt->payload_len) {
        handle_event_json(ctx, ctx->rx);
        ctx->rx_len = 0;
    }
}

static bool run_session(void)
{
    char idempotency[33];
    char session_id[65] = {0};
    char stream_path[192] = {0};
    char uri[320];
    uint8_t raw[16];
    const char *host = NULL;

    memset(&s_ws, 0, sizeof(s_ws));
    esp_fill_random(raw, sizeof(raw));
    for (int i = 0; i < 16; i++) {
        snprintf(idempotency + i * 2, 3, "%02x", raw[i]);
    }
    printf("idempotency_key=%s\n", idempotency);
    if (!create_session(idempotency, session_id, sizeof(session_id), stream_path, sizeof(stream_path),
                        s_ws.ticket, sizeof(s_ws.ticket))) {
        return false;
    }
    wipe(s_http.data,sizeof s_http.data);
    if(canceled || rec_error){
        wipe(s_ws.ticket,sizeof s_ws.ticket);
        return false;
    }

    if (!origin_host(CONFIG_WATCHER_API_ORIGIN, &host) ||
        snprintf(uri, sizeof(uri), "wss://%s%s", host, stream_path) >= (int)sizeof(uri)) {
        wipe(s_ws.ticket, sizeof(s_ws.ticket));
        return false;
    }

    esp_websocket_client_config_t ws_cfg = {
        .uri = uri,
        .disable_auto_reconnect = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = RX_CAP,
        .task_stack = 10240,
        .network_timeout_ms = 10000,
    };
    esp_websocket_client_handle_t ws = esp_websocket_client_init(&ws_cfg);
    if (ws == NULL) {
        wipe(s_ws.ticket, sizeof(s_ws.ticket));
        return false;
    }
    esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, ws_event, &s_ws);
    if (esp_websocket_client_start(ws) != ESP_OK || !wait_flag(&s_ws.connected, 10000)) {
        printf("WebSocket not connected\n");
        goto close;
    }
    /* The ticket must be the first text message, sent within 3 s of connecting. */
    if (json_escape(s_ws.ticket, s_escaped, sizeof(s_escaped)) < 0) {
        wipe(s_ws.ticket, sizeof(s_ws.ticket));
        printf("Ticket cannot be encoded\n");
        goto close;
    }
    int auth_len = snprintf(s_auth_msg, sizeof(s_auth_msg),
                            "{\"type\":\"session.authenticate\",\"ticket\":\"%s\"}", s_escaped);
    wipe(s_ws.ticket, sizeof(s_ws.ticket));
    wipe(s_escaped, sizeof(s_escaped));
    int sent = (auth_len > 0 && auth_len < (int)sizeof(s_auth_msg))
                   ? esp_websocket_client_send_text(ws, s_auth_msg, auth_len, pdMS_TO_TICKS(1000))
                   : -1;
    wipe(s_auth_msg, sizeof(s_auth_msg));
    if (sent != auth_len) {
        printf("Authenticate message not sent\n");
        goto close;
    }
    if (!wait_flag(&s_ws.ready, 5000) || s_ws.failed) {
        printf("session.ready not received\n");
        goto close;
    }


    // The recorder runs throughout connection setup. Send this bounded queue
    // at the original rate, including words spoken before session.ready.
    unsigned sent_frames=0;
    uint32_t due=ms();
    while(!s_ws.failed && !s_ws.finished && !rec_error && !canceled){
        if(sent_frames>=(unsigned)frames){
            if(rec_done && sent_frames>=(unsigned)frames)break;
            PAUSE(10);continue;
        }
        if((int32_t)(ms()-due)<0){PAUSE(10);continue;}
        due=ms()+100;
        if(esp_websocket_client_send_bin(ws,(char *)(audio+sent_frames*FRAME_SAMPLES),
                    FRAME_BYTES,pdMS_TO_TICKS(1500))!=FRAME_BYTES){
            s_ws.failed=true;break;
        }
        sent_frames++;
    }
    if(!s_ws.finished && !s_ws.failed){
        const char *finish="{\"type\":\"input.finish\"}";
        esp_websocket_client_send_text(ws,finish,strlen(finish),pdMS_TO_TICKS(1000));
        wait_flag(&s_ws.finished,22000);
    }
    if(!s_ws.finished){
        printf("Unconfirmed session %s, no replay\n",session_id);
    }
    if(!rec_done || sent_frames!=(unsigned)frames)s_ws.accepted=false;
close:
    wipe(s_ws.ticket,sizeof(s_ws.ticket));
    esp_websocket_client_stop(ws);
    esp_websocket_client_destroy(ws);
    bool ok=s_ws.finished && s_ws.accepted && !canceled && !rec_error;
    wipe(s_ws.rx,sizeof(s_ws.rx));
    return ok;
}

static bool profile(void) {
    char auth[CODECRAFT_AUTH_HEADER_SIZE];
    if(!codecraft_device_authorization(identity.eui,identity.key,auth,sizeof auth))return false;
    esp_http_client_config_t cfg={
        .url="https://api-gateway.seeed.cc/deviceapi/device-management/v1/device",
        .timeout_ms=8500,.crt_bundle_attach=esp_crt_bundle_attach,.disable_auto_redirect=true,
        .event_handler=http_event,.user_data=&s_http
    };
    memset(&s_http,0,sizeof s_http);
    esp_http_client_handle_t h=esp_http_client_init(&cfg);
    if(!h){wipe(auth,sizeof auth);return false;}
    esp_http_client_set_header(h,"Authorization",auth);
    esp_err_t err=esp_http_client_perform(h);
    int code=esp_http_client_get_status_code(h);
    esp_http_client_cleanup(h);wipe(auth,sizeof auth);
    cJSON *obj=cJSON_Parse(s_http.data);
    cJSON *name=cJSON_GetObjectItem(cJSON_GetObjectItem(obj,"data"),"eui");
    bool ok=err==ESP_OK && code==200 && !s_http.overflow &&
            cJSON_GetNumberValue(cJSON_GetObjectItem(obj,"code"))==200 &&
            cJSON_IsString(name) && !strcasecmp(name->valuestring,identity.eui);
    cJSON_Delete(obj);wipe(s_http.data,sizeof s_http.data);
    printf("WK profile http=%d match=%d\n",code,ok);
    return ok;
}
static void dictate(bool touch_mode){
    phase=PREPARE;
    handsfree=touch_mode;abort_reason=CANCEL;use_source=false;dismissed=false;
    frames=0;level=0;confirm=0;released=false;canceled=false;rec_error=false;rec_done=false;
    sequence=0;error_kind=ERROR_STATE;
    snprintf(nonce,sizeof nonce,"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
    xSemaphoreTake(tx,portMAX_DELAY);
    air_session=route_air;active=true;
    xSemaphoreGive(tx);
    send_event('B',mode==0?"0":mode==1?"1":"2");
    uint32_t begin=ms();
    while(!confirm && !canceled && ms()-begin<1500)PAUSE(10);
    bool ok=false;
    if(confirm==1 && !canceled && !released){
        recording=true;
        xTaskNotifyGive(recorder);
        phase=TALK;
        // Avoid a cloud request for a brief bump on the wheel.
        while(!rec_done && !canceled && frames<2)PAUSE(10);
        if(!canceled && frames>=2)ok=run_session();
        else error_kind=EMPTY;
        recording=false;
        while(!rec_done)PAUSE(10);
        wipe((char *)audio,(size_t)(frames?frames:1)*FRAME_BYTES);
        wipe(s_http.data,sizeof s_http.data);
    }else{
        if(!canceled)abort_reason=released?EMPTY:FOCUS;
        canceled=true;
    }
    if(ok && !released && !canceled){
        phase=RELEASE;
        uint32_t start=ms();
        while(!released && !canceled && ms()-start<15000)PAUSE(20);
        if(!released)canceled=true;
    }
    // Make sure the end-of-capture event precedes editing or insertion.
    while(ok && phase==TALK && !canceled)PAUSE(10);
    if(ok && !canceled && mode!=0){
        ok=edit_finals();
        if(!ok && !canceled && phase==EDIT){
            // EDIT starts only after a complete, nonempty transcript was collected.
            phase=OFFER;
            uint32_t start=ms();
            while(!use_source && !canceled && ms()-start<18000)PAUSE(20);
            if(use_source && !canceled){send_event('O',"");ok=!canceled;}
            else canceled=true;
        }
    }
    forget_finals();
    if(canceled){phase=abort_reason;send_event('X',"");}
    else if(!ok){phase=error_kind;send_event('E',states[error_kind]);}
    else {
        confirm=2;
        phase=INSERTING;
        if(canceled){phase=abort_reason;send_event('X',"");}
        else{
            send_event('D',"");
            uint32_t start=ms();
            while(confirm==2 && !canceled && ms()-start<2200)PAUSE(10);
            phase=confirm==3?DONE:confirm==4?REJECTED:confirm==5?EMPTY:
                  (abort_reason==MOVED?MOVED:UNCERTAIN);
        }
    }
    active=false;
    if(phase==UNCERTAIN){while(!dismissed)PAUSE(30);}
    else PAUSE(phase==DONE?1000:phase==CANCEL?950:1850);
    // The input loop disarms until release. Canceling a hold must return
    // to the home screen even if the finger is still on the wheel.
}
void app_main(void){
    setvbuf(stdout,NULL,_IONBF,0);
    esp_log_level_set("*",ESP_LOG_ERROR);
    phase=STARTUP;
    tx=xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(uart_driver_install(UART,4096,4096,0,NULL,0));
    ESP_ERROR_CHECK(bsp_display_init(&lcd,&lcd_io));
    fb=heap_caps_malloc(SIDE*SIDE*2,EXT);
    strip=heap_caps_malloc(SIDE*16*2,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
    audio=heap_caps_calloc(MAX_FRAMES,FRAME_BYTES,EXT);
    if(!tx || !fb || !strip || !audio)return;
    if(xTaskCreate(display_task,"screen",6144,NULL,3,NULL)!=pdPASS)return;
    bool hw=bsp_touch_init(&touch)==ESP_OK && bsp_knob_init()==ESP_OK && bsp_audio_init()==ESP_OK;
    bool config=nvs_flash_init()==ESP_OK && codecraft_config_start_shared()==ESP_OK && settings();
    pairing_load();
    read_ui();
    if(xTaskCreate(controls,"controls",14336,NULL,6,NULL)!=pdPASS)return;
    if(!hw || xTaskCreate(capture_task,"capture",5120,NULL,7,&recorder)!=pdPASS){phase=HARDWARE;return;}
    printf("WK audio=ok display=ok config=%d version=2.1.2\n",config);
    if(!config){phase=CONFIGURE;return;}
    phase=WIFI;
    s_wifi=xEventGroupCreate();
    if(!s_wifi || wifi_start()!=ESP_OK)return;
    esp_wifi_set_ps(WIFI_PS_NONE);
    outbound=xQueueCreate(28,sizeof(char *));
    if(outbound)xTaskCreate(air_task,"paired_wifi",14336,NULL,5,NULL);
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0,"ntp.aliyun.com");
#if CONFIG_LWIP_SNTP_MAX_SERVERS > 1
    esp_sntp_setservername(1,"pool.ntp.org");
#endif
    esp_sntp_init();
    bool checked=false, armed=false;
    for(;;){
        bool tap=atomic_exchange(&touch_start,false);
        if(panel!=HOME){armed=false;PAUSE(20);continue;}
        if(!(xEventGroupGetBits(s_wifi)&WIFI_CONNECTED_BIT)){phase=checked?NETWORK:WIFI;armed=false;}
        else if(time(NULL)<1767225600){phase=CLOCK;armed=false;}
        else if(!has_host()){phase=USB;armed=false;}
        else if(!checked){
            phase=AUTH;checked=profile();
            if(!checked){
                retry_auth=false;phase=DENIED;
                while(has_host() && !retry_auth && panel==HOME && !bsp_knob_button_pressed())PAUSE(80);
                while(bsp_knob_button_pressed())PAUSE(30);
            }
            armed=false;
        }else{
            phase=IDLE;
            if(tap && panel==HOME){dictate(true);armed=false;}
            else if(!bsp_knob_button_pressed())armed=true;
            else if(armed){
                PAUSE(55);
                if(bsp_knob_button_pressed() && has_host() && panel==HOME && !touch_start)dictate(false);
                armed=false;
            }
        }
        PAUSE(20);
    }
}
