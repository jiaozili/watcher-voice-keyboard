// Wi-Fi transport. Only the physical console accepts credentials.
// A pinned TLS connection carries the same lines as USB, with one active route.
#pragma once
#include "freertos/queue.h"
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/constant_time.h"
#include "mbedtls/platform_util.h"
#include "psa/crypto.h"

#define LINK_PORT 38271
typedef struct {
    char token[65], pin[65];
    uint16_t cert_len, key_len;
    unsigned char cert[1024], key[512];
} Pair;
static Pair pair;
static atomic_bool paired, wireless, air_session;
// A TLS socket is not a selection. Switch only after a helper heartbeat.
static atomic_bool route_air,english,handsfree;
static atomic_int panel;
static bool want_air(void){return route_air || panel==TRY_AIR;}
static atomic_uint air_ping;
static QueueHandle_t outbound;
static void command(char *s, bool wifi);
static bool fresh(unsigned t){return t && ms()-t<3500;}
static bool has_host(void){
    return (active?air_session:route_air)?(wireless && fresh(air_ping)):fresh(last_ping);
}
static bool unhex(const char *s,uint8_t *dest,size_t cap,uint16_t *len){
    size_t n=strlen(s);
    if(!n || (n&1) || n>cap*2 || !codecraft_hex_string(s,n))return false;
    for(size_t i=0;i<n;i+=2){
        char p[]={s[i],s[i+1],0};
        dest[i/2]=(uint8_t)strtoul(p,NULL,16);
    }
    *len=n/2;
    return true;
}
static bool tls_keys(Pair *p,mbedtls_x509_crt *crt,mbedtls_pk_context *pk){
    return p->cert_len>0 && p->cert_len<=sizeof(p->cert) &&
           p->key_len>0 && p->key_len<=sizeof(p->key) &&
           mbedtls_x509_crt_parse_der(crt,p->cert,p->cert_len)==0 &&
           mbedtls_pk_parse_key(pk,p->key,p->key_len,NULL,0)==0 &&
           mbedtls_pk_check_pair(&crt->pk,pk)==0;
}
static void pairing_load(void){
    nvs_handle_t h;
    if(nvs_open("wv2net",NVS_READONLY,&h)!=ESP_OK)return;
    size_t size=sizeof(pair);
    paired=nvs_get_blob(h,"tls",&pair,&size)==ESP_OK && size==sizeof(pair) &&
        codecraft_hex_string(pair.pin,64) && codecraft_hex_string(pair.token,64);
    nvs_close(h);
}
static void provision_usb(char *body){
    if(active || wireless || paired)return;
    char *rest=NULL,*token=strtok_r(body," ",&rest);
    char *cert=strtok_r(NULL," ",&rest), *key=strtok_r(NULL," ",&rest);
    if(!token||!cert||!key||strlen(token)!=64 || !codecraft_hex_string(token,64))return;
    memset(&pair,0,sizeof(pair));
    if(!unhex(cert,pair.cert,sizeof pair.cert,&pair.cert_len) ||
       !unhex(key,pair.key,sizeof pair.key,&pair.key_len))return;
    memcpy(pair.token,token,65);
    mbedtls_x509_crt crt;mbedtls_pk_context pk;
    mbedtls_x509_crt_init(&crt);mbedtls_pk_init(&pk);
    bool valid=tls_keys(&pair,&crt,&pk);
    mbedtls_pk_free(&pk);mbedtls_x509_crt_free(&crt);
    uint8_t hash[32];size_t n=0;
    if(!valid || psa_hash_compute(PSA_ALG_SHA_256,pair.cert,pair.cert_len,hash,sizeof hash,&n)!=PSA_SUCCESS || n!=32)return;
    for(int i=0;i<32;i++)snprintf(pair.pin+2*i,3,"%02x",hash[i]);
    nvs_handle_t h;
    if(nvs_open("wv2net",NVS_READWRITE,&h)!=ESP_OK)return;
    bool saved=nvs_set_blob(h,"tls",&pair,sizeof pair)==ESP_OK && nvs_commit(h)==ESP_OK;
    nvs_close(h);
    paired=saved;
}
static void send_info(void){
    esp_netif_t *nic=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip={0};
    if(nic)esp_netif_get_ip_info(nic,&ip);
    char line[172];
    snprintf(line,sizeof line,"@VK2\tINFO\t%d\t%s\t" IPSTR "\t%s\n",
             (int)mode,route_air?"WIFI":"USB",IP2STR(&ip.ip),paired?pair.pin:"-");
    uart_write_bytes(UART,line,strlen(line));
}
static bool push_line(const char *line){
    char *s=strdup(line);
    if(s && outbound && xQueueSend(outbound,&s,0)==pdTRUE)return true;
    free(s);return false;
}
static void wire(const char *line){
    if(active && air_session){
        if(!wireless || !push_line(line))canceled=true;
    }else uart_write_bytes(UART,line,strlen(line));
}
static bool transmit(mbedtls_ssl_context *ssl, const char *data){
    size_t count=strlen(data);
    uint32_t start=ms();
    while(count && ms()-start<1200){
        int n=mbedtls_ssl_write(ssl,(const unsigned char *)data,count);
        if(n==MBEDTLS_ERR_SSL_WANT_READ || n==MBEDTLS_ERR_SSL_WANT_WRITE){PAUSE(10);continue;}
        if(n<=0)return false;
        data+=n;count-=n;
    }
    return count==0;
}
static bool serve_air(mbedtls_ssl_context *ssl,int fd){
    // Physical pairing pins this device's certificate on the PC. The helper
    // authenticates itself inside TLS before it receives any status or speech.
    char line[128]={0};size_t pos=0;uint32_t start=ms();
    int flags=fcntl(fd,F_GETFL,0);
    if(flags<0 || fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0)return false;
    while(ms()-start<4500){
        int n=mbedtls_ssl_handshake(ssl);
        if(n==0)break;
        if(n!=MBEDTLS_ERR_SSL_WANT_WRITE && n!=MBEDTLS_ERR_SSL_WANT_READ)return false;
        PAUSE(10);
    }
    if(ms()-start>=4500)return false;
    while(want_air() && (!wireless ? ms()-start<7500 : (air_ping?fresh(air_ping):ms()-start<9500))){
        unsigned char data[128];
        int n=mbedtls_ssl_read(ssl,data,sizeof data);
        if(n<=0 && n!=MBEDTLS_ERR_SSL_WANT_READ && n!=MBEDTLS_ERR_SSL_WANT_WRITE)return false;
        for(int i=0;i<n;i++){
            if(data[i]=='\n'){
                line[pos]=0;
                if(!wireless){
                    if(pos!=73 || strncmp(line,"VK2 AUTH ",9) ||
                       mbedtls_ct_memcmp(line+9,pair.token,64)!=0)return false;
                    mbedtls_platform_zeroize(line,sizeof line);
                    if(active || !transmit(ssl,"@VK2\tOK\n"))return false;
                    xSemaphoreTake(tx,portMAX_DELAY);
                    if(active || !want_air()){xSemaphoreGive(tx);return false;}
                    air_ping=0;wireless=true;
                    xSemaphoreGive(tx);
                }else command(line,true);
                pos=0;
            }else if(data[i]!='\r'){
                if(!data[i] || pos==sizeof(line)-1)return false;
                line[pos++]=data[i];
            }
        }
        char *msg;
        while(wireless && xQueueReceive(outbound,&msg,0)==pdTRUE){
            bool ok=transmit(ssl,msg);
            mbedtls_platform_zeroize(msg,strlen(msg));free(msg);
            if(!ok)return false;
        }
        PAUSE(10);
    }
    return false;
}
static void air_task(void *arg){
    for(;;){
        if(!paired || !want_air() || !(xEventGroupGetBits(s_wifi)&WIFI_CONNECTED_BIT)){PAUSE(300);continue;}
        int listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        if(listener<0){PAUSE(1000);continue;}
        int yes=1;
        setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);
        struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(LINK_PORT),.sin_addr.s_addr=htonl(INADDR_ANY)};
        if(bind(listener,(struct sockaddr *)&addr,sizeof(addr)) || listen(listener,1)){
            close(listener);PAUSE(1000);continue;
        }
        while(want_air() && (xEventGroupGetBits(s_wifi)&WIFI_CONNECTED_BIT)){
            fd_set ready;
            FD_ZERO(&ready);FD_SET(listener,&ready);
            struct timeval timeout={.tv_sec=0,.tv_usec=300000};
            int count=select(listener+1,&ready,NULL,NULL,&timeout);
            if(count==0)continue;
            if(count<0)break;
            int fd=accept(listener,NULL,NULL);
            if(fd<0)break;
            if(active){close(fd);continue;}
            setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof yes);
            mbedtls_ssl_context ssl;mbedtls_ssl_config conf;
            mbedtls_x509_crt crt;mbedtls_pk_context pk;
            mbedtls_ssl_init(&ssl);mbedtls_ssl_config_init(&conf);
            mbedtls_x509_crt_init(&crt);mbedtls_pk_init(&pk);
            mbedtls_net_context netctx={.fd=fd};
            if(tls_keys(&pair,&crt,&pk) &&
               !mbedtls_ssl_config_defaults(&conf,MBEDTLS_SSL_IS_SERVER,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT) &&
               !mbedtls_ssl_conf_own_cert(&conf,&crt,&pk) && !mbedtls_ssl_setup(&ssl,&conf)){
                mbedtls_ssl_set_bio(&ssl,&netctx,mbedtls_net_send,mbedtls_net_recv,NULL);
                serve_air(&ssl,fd);
            }
            xSemaphoreTake(tx,portMAX_DELAY);
            if(active && air_session && !canceled){abort_reason=LOST;canceled=true;}
            wireless=false;air_ping=0;
            char *msg;
            while(xQueueReceive(outbound,&msg,0)==pdTRUE){mbedtls_platform_zeroize(msg,strlen(msg));free(msg);}
            xSemaphoreGive(tx);
            mbedtls_ssl_free(&ssl);mbedtls_ssl_config_free(&conf);
            mbedtls_pk_free(&pk);mbedtls_x509_crt_free(&crt);
            close(fd);PAUSE(150);
        }
        close(listener);PAUSE(250);
    }
}
