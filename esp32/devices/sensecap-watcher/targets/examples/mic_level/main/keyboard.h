// Watcher Voice Keyboard. Called by the ASR reference in main.c.
#pragma once
#include <stdatomic.h>
#include <stdarg.h>
#include <time.h>
#include <stdlib.h>
#include "bsp_display.h"
#include "bsp_touch.h"
#include "codecraft_config.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_sntp.h"
#include "freertos/semphr.h"
#include "face.h"
#define EXT (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define UART CONFIG_ESP_CONSOLE_UART_NUM
#define PAUSE(x) vTaskDelay(pdMS_TO_TICKS(x))
static uint32_t ms(void){return esp_timer_get_time()/1000;}
static atomic_int phase, level, frames, confirm;
static atomic_uint last_ping;
static atomic_bool active,canceled,released,rec_done,recording,rec_error;
static char nonce[17];
static SemaphoreHandle_t tx;
static unsigned sequence;
static esp_lcd_panel_handle_t lcd;
static esp_lcd_panel_io_handle_t lcd_io;
static esp_lcd_touch_handle_t touch;
static uint16_t *strip;
static int16_t *audio;
static TaskHandle_t recorder;
static atomic_int mode;
static atomic_int abort_reason;
#include "air.h"
static State error_kind;
static atomic_bool touch_start, use_source, dismissed, retry_auth;
static uint32_t switching;
static Screen screen(void){
    return (Screen){phase,panel,mode,english,route_air,has_host(),handsfree};
}
static void read_ui(void){
    nvs_handle_t h;
    if(nvs_open("wv2ui",NVS_READONLY,&h)!=ESP_OK)return;
    uint8_t v=0;
    if(nvs_get_u8(h,"prefs",&v)==ESP_OK){
        english=v&1;route_air=(v&2)!=0;mode=(v>>2)%3;
    }
    nvs_close(h);
}
static void save_ui(void){
    nvs_handle_t h;
    if(nvs_open("wv2ui",NVS_READWRITE,&h)!=ESP_OK)return;
    uint8_t v=(english?1:0)|(route_air?2:0)|(mode<<2);
    if(nvs_set_u8(h,"prefs",v)==ESP_OK)nvs_commit(h);
    nvs_close(h);
}
// Owned by the controls task. Both input paths share a single delayed NVS save.
static uint32_t mode_changed;
static void select_mode(int next,uint32_t now){
    if(next<0 || next>2 || mode==next || active || phase!=IDLE ||
       panel!=HOME || touch_start || bsp_knob_button_pressed())return;
    mode=next;
    mode_changed=now;
}
typedef struct {int ticks; uint32_t last; bool consumed;} ModeWheel;
static void turn_mode(ModeWheel *wheel,int delta,uint32_t now,bool blocked){
    // A long flick can produce many quadrature edges across several polls.
    // Wait for a pause in motion before accepting a second step.
    if(blocked || now-wheel->last>=220)*wheel=(ModeWheel){0};
    if(!delta || blocked)return;
    wheel->last=now;
    if(wheel->consumed)return;
    wheel->ticks+=delta;
    if(wheel->ticks>=4 || wheel->ticks<=-4){
        wheel->consumed=true;
        select_mode(mode+(wheel->ticks>0?1:-1),now);
    }
}
static void handle_tap(int x,int y,uint32_t now){
    Screen v=screen();
    Gesture g=gesture(v,x,y);
    switch(g){
        case PICK_DICTATE: case PICK_POLISH: case PICK_TRANSLATE:
            select_mode(g-PICK_DICTATE,now);
            break;
        case OPEN_MENU: if(!active && !touch_start)panel=MENU;break;
        case BACK: panel=HOME;break;
        case LANGUAGE: if(!active){english=!english;save_ui();}break;
        case CABLE: case RADIO:
            if(v.connected && v.wifi==(g==RADIO)){panel=HOME;break;}
            switching=now;panel=g==RADIO?TRY_AIR:TRY_USB;break;
        case RECORD:
            if(!active && v.connected && !bsp_knob_button_pressed())touch_start=true;
            break;
        case DISCARD: if(active && confirm<2)canceled=true;break;
        case FINISH: if(active && handsfree)released=true;break;
        case USE_ORIGINAL: if(active && !canceled)use_source=true;break;
        case DISMISS:dismissed=true;break;
        case RETRY:retry_auth=true;break;
        default:break;
    }
}
static void check_switch(uint32_t now){
    int p=panel;
    if(p!=TRY_AIR && p!=TRY_USB)return;
    bool next=p==TRY_AIR;
    unsigned stamp=next?air_ping:last_ping;
    if((!next || wireless) && fresh(stamp) && (int32_t)(stamp-switching)>0){
        route_air=next;
        panel=HOME;
        save_ui();
    }else if(now-switching>8500)panel=next?NO_AIR:NO_USB;
}
static void write_line(const char *s){wire(s);}
static void send_event(char event,const char *payload){
    xSemaphoreTake(tx,portMAX_DELAY);
    size_t cap=strlen(payload)+80;
    char *line=malloc(cap);
    if(!line){canceled=true;xSemaphoreGive(tx);return;}
    int n=snprintf(line,cap,"@VK1\t%s\t%u\t%c\t%s",nonce,sequence++,event,payload);
    uint32_t hash=2166136261u;
    for(int i=0;i<n;i++)hash=(hash^(uint8_t)line[i])*16777619u;
    snprintf(line+n,cap-n,"\t%08lx\n",(unsigned long)hash);
    write_line(line);
    memset(line,0,cap);
    free(line);
    xSemaphoreGive(tx);
}
static void segment(int id,int rev,char kind,const char *text) {
    if(canceled)return;
    size_t n=strlen(text);
    if(n>6144 || id<0 || rev<0){canceled=true;return;}
    char *buf=malloc(n*2+48);
    if(!buf){canceled=true;return;}
    int offset=sprintf(buf,"%d,%d,",id,rev);
    const char *hex="0123456789abcdef";
    for(size_t i=0;i<n;i++){
        unsigned c=(uint8_t)text[i];
        buf[offset++]=hex[c>>4];buf[offset++]=hex[c&15];
    }
    buf[offset]=0;
    send_event(kind,buf);
    memset(buf,0,offset);free(buf);
}
static void command(char *s,bool wifi){
    if(!wifi && !active && !strcmp(s,"VK3 RESTART")){esp_restart();return;}
    if(!wifi && !strncmp(s,"VK2 SET ",8)){provision_usb(s+8);return;}
    if(!wifi && !strcmp(s,"VK2 UNPAIR") && !wireless && !active && paired){
        nvs_handle_t h;
        if(nvs_open("wv2net",NVS_READWRITE,&h)==ESP_OK){
            if(nvs_erase_key(h,"tls")==ESP_OK && nvs_commit(h)==ESP_OK){nvs_close(h);esp_restart();}
            nvs_close(h);
        }
        return;
    }
    if(!strcmp(s,"VK1 PING")){if(wifi)air_ping=ms();else last_ping=ms();return;}
    if(!wifi && s[0]=='{' && !active){codecraft_config_handle_line(s);return;}
    if(!active || wifi!=air_session || strlen(s)!=22 || strncmp(s,"VK1 ",4) || s[5]!=' ' || strcmp(s+6,nonce))return;
    if(s[4]=='X')canceled=true;
    if(s[4]=='M'){abort_reason=MOVED;canceled=true;}
    if(s[4]=='F'){abort_reason=FOCUS;canceled=true;}
    if(s[4]=='G' && confirm==0)confirm=1;
    if(s[4]=='Y' && confirm==2)confirm=3;
    if(s[4]=='N' && confirm==2)confirm=4;
    if(s[4]=='Z' && confirm==2)confirm=5;
    if(s[4]=='U' && confirm==2)confirm=6;
}
static void controls(void *arg){
    // Serial and touch stay responsive while TLS or the microphone blocks.
    static char line[8193];
    size_t pos=0; bool overflow=false;
    uint32_t hello=0,meter=0,pickup=0,touched=0;
    ModeWheel wheel={0};
    int up=0;
    for(;;){
        uint8_t bytes[128];
        int n=uart_read_bytes(UART,bytes,sizeof bytes,pdMS_TO_TICKS(10));
        for(int i=0;i<n;i++){
            if(bytes[i]=='\n'){
                if(!overflow && pos){line[pos]=0;command(line,false);mbedtls_platform_zeroize(line,pos);}
                pos=0;overflow=false;
            }else if(bytes[i]!='\r'){
                if(pos<sizeof(line)-1 && bytes[i])line[pos++]=bytes[i];else overflow=true;
            }
        }
        uint32_t now=ms();
        if(now-hello>=700 || (active && now-meter>=105)){
            char out[90];
            int s=phase;
            bool heart=now-hello>=700;
            if(heart){
                snprintf(out,sizeof out,"@VK1\tHELLO\t%s\n",states[s]); hello=now;
            }else{
                snprintf(out,sizeof out,"@VK1\tLEVEL\t%s\t%d\t%d\n",nonce,(int)level,(int)frames);
                meter=now;
            }
            xSemaphoreTake(tx,portMAX_DELAY);
            if(heart){
                char ui[54];
                snprintf(ui,sizeof ui,"@VK3\tUI\t%d\t%d\t%d\n",(int)english,(int)want_air(),(int)handsfree);
                uart_write_bytes(UART,ui,strlen(ui));
                uart_write_bytes(UART,out,strlen(out));
                send_info();
                if(wireless){
                    push_line(ui);
                    push_line(out);
                    char meta[40];snprintf(meta,sizeof meta,"@VK2\tMODE\t%d\n",(int)mode);
                    push_line(meta);
                }
            }else wire(out);
            xSemaphoreGive(tx);
        }
        if(now-pickup<20)continue;
        pickup=now;
        check_switch(now);
        esp_lcd_touch_point_data_t dot;uint8_t count=0;
        if(touch && esp_lcd_touch_read_data(touch)==ESP_OK &&
            esp_lcd_touch_get_data(touch,&dot,&count,1)==ESP_OK && count){
            // SPD2010 can report gaps between samples from a single finger.
            if(!touched || now-touched>180)handle_tap(dot.x,dot.y,now);
            touched=now;
        }
        int delta=0;
        if(bsp_knob_get_delta(&delta)==ESP_OK){
            bool blocked=active || phase!=IDLE || panel!=HOME || touch_start ||
                         (touched && now-touched<=180) || bsp_knob_button_pressed();
            turn_mode(&wheel,delta,now,blocked);
        }
        if(mode_changed && now-mode_changed>800 && !active){mode_changed=0;save_ui();}
        if(active && confirm<2){
            if(!handsfree){
                up=bsp_knob_button_pressed()?0:up+1;
                if(up>=2)released=true;
            }
            if(!canceled && !(xEventGroupGetBits(s_wifi)&WIFI_CONNECTED_BIT)){abort_reason=NETWORK;canceled=true;}
            if(!canceled && !has_host()){abort_reason=LOST;canceled=true;}
            if(canceled)phase=abort_reason;
            else if(phase==TALK && (released || frames>=MAX_FRAMES)){
                send_event('R',"");
                phase=released?WAIT:RELEASE;
            }else if(phase==RELEASE && released){
                phase=WAIT;
            }
        }else up=0;
    }
}
static void display_task(void *unused) {
    uint8_t bars[BARS]={0};
    int last=-1;
    Screen old={.state=STATE_COUNT};
    for(;;){
        int f=frames;
        Screen v=screen();
        if(v.state!=old.state || v.panel!=old.panel || v.english!=old.english || v.wifi!=old.wifi ||
           v.connected!=old.connected || v.mode!=old.mode || (v.state==TALK && last!=f)){
            if(v.state==TALK){
                if(old.state!=TALK)memset(bars,0,sizeof bars);
                memmove(bars,bars+1,BARS-1);bars[BARS-1]=(uint8_t)level;
            }
            draw_face(v,bars,f);old=v;last=f;
            for(int y=0;y<SIDE;y+=16){
                int n=y+16>SIDE?SIDE-y:16;
                memcpy(strip,fb+y*SIDE,n*SIDE*2);
                if(esp_lcd_panel_draw_bitmap(lcd,0,y,SIDE,y+n,strip)!=ESP_OK ||
                    esp_lcd_panel_io_tx_param(lcd_io,-1,NULL,0)!=ESP_OK)break;
            }
        }
        PAUSE(35);
    }
}
static void capture_task(void *unused){
    for(;;){
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        // Drop the codec DMA backlog so previous utterances cannot leak into this one.
        for(int i=0;i<2;i++){
            if(esp_codec_dev_read(bsp_audio_get_mic(),audio,FRAME_BYTES)!=ESP_CODEC_DEV_OK){
                rec_error=true;break;
            }
        }
        while(frames<MAX_FRAMES && recording && !rec_error && !released && !canceled){
            int16_t *p=audio+frames*FRAME_SAMPLES;
            if(esp_codec_dev_read(bsp_audio_get_mic(),p,FRAME_BYTES)!=ESP_CODEC_DEV_OK){
                rec_error=true;break;
            }
            float sum=0;
            for(int i=0;i<FRAME_SAMPLES;i++)sum+=(float)p[i]*p[i];
            float rms=sqrtf(sum/FRAME_SAMPLES);
            level=(int)fminf(100,log1pf(rms/38.0f)*23.0f);
            frames++;
        }
        rec_done=true;
    }
}
// Config precedence: this app's committed settings, then the existing Watcher
// apps' specific credential and network blobs. No schedule or factory reads.
typedef struct {char eui[17],key[33];} Identity;
typedef struct {char ssid[33],pass[64];} Network;
static Identity identity;
static Network net;
static char origin[97];
static bool load(const char *ns,const char *name,void *dst,size_t len){
    nvs_handle_t h;
    if(nvs_open(ns,NVS_READONLY,&h)!=ESP_OK)return false;
    size_t n=len;
    bool ok=nvs_get_blob(h,name,dst,&n)==ESP_OK && n==len;
    nvs_close(h);
    return ok;
}
static bool settings(void){
    codecraft_config_get_string("api_origin",origin,sizeof origin);
    codecraft_config_get_string("device_eui",identity.eui,sizeof identity.eui);
    codecraft_config_get_string("device_key",identity.key,sizeof identity.key);
    codecraft_config_get_string("wifi_ssid",net.ssid,sizeof net.ssid);
    codecraft_config_get_string("wifi_password",net.pass,sizeof net.pass);
    if(!origin[0])strcpy(origin,"https://api-gateway.seeed.cc");
    if(strcmp(origin,"https://api-gateway.seeed.cc")!=0)return false;
    if(!identity.eui[0] && !identity.key[0]){
        if(!load("pill_v1","asr_id",&identity,sizeof identity) &&
           !load("chat10","device",&identity,sizeof identity))return false;
    }
    if(!net.ssid[0] && !load("pill_v1","home",&net,sizeof net)){
        struct {char ssid[32],pass[64];int64_t ts;} old;
        if(!load("wx09","station",&old,sizeof old))return false;
        memcpy(net.ssid,old.ssid,32);net.ssid[32]=0;
        memcpy(net.pass,old.pass,64);memset(&old,0,sizeof old);
    }
    return codecraft_hex_string(identity.eui,16) && codecraft_hex_string(identity.key,32) &&
           net.ssid[0] && !net.ssid[32] && !net.pass[63];
}
#define CONFIG_WATCHER_WIFI_SSID net.ssid
#define CONFIG_WATCHER_WIFI_PASSWORD net.pass
#define CONFIG_WATCHER_API_ORIGIN origin
#define CONFIG_WATCHER_DEVICE_EUI identity.eui
#define CONFIG_WATCHER_DEVICE_KEY identity.key
