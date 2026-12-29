// Watcher 412 x 412, RGB565 in panel byte order. No display allocations per frame.
#pragma once
#include "labels.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <math.h>

typedef enum { USB, WIFI, CLOCK, AUTH, CONFIGURE, HARDWARE, IDLE, TALK, WAIT,
    DONE, CANCEL, ERROR_STATE, QUOTA, EMPTY, BUSY, MOVED, RELEASE, EDIT, AI_ERROR,
    PREPARE, INSERTING, REJECTED, UNCERTAIN, FOCUS, LOST, NETWORK, OFFER, DENIED,
    STARTUP, STATE_COUNT } State;
static const char *const states[]={"usb","wifi","clock","auth","config","hardware","idle","talk","wait",
    "done","cancel","error","quota","empty","busy","moved","release","edit","ai_error",
    "prepare","inserting","rejected","uncertain","focus","lost","network","offer","denied","startup"};
_Static_assert(sizeof states/sizeof *states==STATE_COUNT,"status map");
typedef enum { HOME, MENU, TRY_USB, TRY_AIR, NO_USB, NO_AIR } Panel;
typedef enum { NONE, OPEN_MENU, BACK, CABLE, RADIO, LANGUAGE, RECORD, DISCARD, FINISH,
               USE_ORIGINAL, DISMISS, RETRY, PICK_DICTATE, PICK_POLISH, PICK_TRANSLATE } Gesture;
typedef struct {
    State state;
    Panel panel;
    int mode;
    bool english, wifi, connected, handsfree;
} Screen;
enum { SIDE=412, BARS=35 };
static const int mode_x[2][3]={{96,206,316},{89,197,318}};
static uint16_t *fb;
#define BASE 0x0C1119
#define FG 0xF5F7FC
#define MUTED 0xBEC5D2
#define SOFT 0x2D323D
#define ACCENT 0xCFB6FF
#define OK_COLOR 0x70F1B4
#define AMBER 0xFFB95D
static bool settings_visible(State s){
    return s==IDLE || s==USB || s==WIFI || s==CONFIGURE || s==DENIED || s==CLOCK || s==NETWORK || s==LOST;
}
static bool hit(int x,int y,int cx,int cy,int w,int h){
    return abs(x-cx)<=w/2 && abs(y-cy)<=h/2;
}
static Gesture gesture(Screen v,int x,int y){
    if(x<0 || x>=SIDE || y<0 || y>=SIDE)return NONE;
    if(v.panel!=HOME){
        if(hit(x,y,104,85,76,72))return BACK;
        if(v.panel==TRY_AIR || v.panel==TRY_USB)return NONE;
        if(hit(x,y,206,170,296,80))return CABLE;
        if(hit(x,y,206,262,296,80))return RADIO;
        return NONE;
    }
    if(settings_visible(v.state)){
        if(hit(x,y,172,81,142,66))return OPEN_MENU;
        if(hit(x,y,281,81,67,66))return LANGUAGE;
        if(v.state==IDLE){
            if(hit(x,y,206,314,252,74))return RECORD;
            // Entire label row, including the selected underline. Keep the
            // description and the space above Record inactive.
            if(y>=129 && y<=215 && x>=30 && x<=382){
                const int *centers=mode_x[v.english];
                if(x<(centers[0]+centers[1])/2)return PICK_DICTATE;
                if(x<(centers[1]+centers[2])/2)return PICK_POLISH;
                return PICK_TRANSLATE;
            }
        }
        if(v.state==DENIED && hit(x,y,206,300,178,72))return RETRY;
    }
    if(v.state==TALK || v.state==RELEASE){
        if(hit(x,y,118,303,120,76))return DISCARD;
        if(v.handsfree && hit(x,y,268,303,164,76))return FINISH;
    }
    if((v.state==WAIT || v.state==PREPARE || v.state==EDIT) && hit(x,y,206,303,182,74))return DISCARD;
    if(v.state==OFFER){
        if(hit(x,y,118,295,120,76))return DISCARD;
        if(hit(x,y,268,295,164,76))return USE_ORIGINAL;
    }
    if(v.state==UNCERTAIN && hit(x,y,206,300,180,76))return DISMISS;
    return NONE;
}
static inline uint16_t rgb(unsigned c){
    return __builtin_bswap16(((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31));
}
static inline unsigned mix(unsigned a,unsigned b,int t){
    unsigned r=15-t;
    return (((a>>16)*r+(b>>16)*t)/15<<16) |
           ((((a>>8)&255)*r+((b>>8)&255)*t)/15<<8) |
           (((a&255)*r+(b&255)*t)/15);
}
static void mask(const Mask *m,int cx,int cy,unsigned color,unsigned bg){
    uint16_t pal[16];
    for(int i=0;i<16;i++)pal[i]=rgb(mix(bg,color,i));
    int x0=cx-m->w/2,y0=cy-m->h/2;
    if(x0<0 || y0<0 || x0+m->w>SIDE || y0+m->h>SIDE)abort();
    for(int y=0;y<m->h;y++){
        uint16_t *dst=fb+(y+y0)*SIDE+x0;
        for(int x=0;x<m->w;x+=2){
            int a=m->a[(y*m->w+x)/2];
            if(a>>4)dst[x]=pal[a>>4];
            if(a&15)dst[x+1]=pal[a&15];
        }
    }
}
static void roundbox(int cx,int cy,int w,int h,int r,unsigned c){
    uint16_t color=rgb(c);
    for(int y=-h/2;y<=h/2;y++){
        int d=abs(y)-(h/2-r);
        int span=w/2-(d>0?r-(int)sqrtf(r*r-d*d):0);
        uint16_t *row=fb+(cy+y)*SIDE+cx;
        for(int x=-span;x<=span;x++)row[x]=color;
    }
}
static void pill(int x,int y,int w,int h,unsigned c){roundbox(x,y,w,h,(w<h?w:h)/2,c);}
static void dot(int x,int y,int r,unsigned c){pill(x,y,r*2,r*2,c);}
static void line(int x,int y,int a,int b,int r,unsigned c){
    int n=abs(a-x)+abs(b-y);
    for(int i=0;i<=n;i++)dot(x+i*(a-x)/(n?n:1),y+i*(b-y)/(n?n:1),r,c);
}
static void check(int x,int y,int k,int r,unsigned c){
    line(x-k,y,x-k/3,y+k*2/3,r,c);
    line(x-k/3,y+k*2/3,x+k,y-k*2/3,r,c);
}
static void button(int x,int y,int w,const Mask *text,unsigned bg){
    pill(x,y,w,60,bg);mask(text,x,y,bg==ACCENT?BASE:FG,bg);
}
static void top(Screen v){
    pill(173,81,134,50,SOFT);
    dot(127,81,6,v.connected?OK_COLOR:AMBER);
    mask((!v.connected?l_off:v.wifi?l_radio:l_wired)[v.english],173,81,FG,SOFT);
    line(214,73,222,81,2,FG);line(222,81,214,89,2,FG);
    pill(279,81,56,50,SOFT);mask(l_lang[v.english],279,81,FG,SOFT);
}
static void links(Screen v){
    int en=v.english;
    line(110,72,97,85,2,FG);line(97,85,110,98,2,FG);
    mask(l_links[en],212,85,FG,BASE);
    for(int n=0;n<2;n++){
        bool selected=v.connected && v.wifi==n;
        unsigned bg=selected?ACCENT:SOFT,c=selected?BASE:FG;
        int y=170+n*92;
        pill(206,y,290,76,bg);
        mask((n?l_air:l_cable)[en],210,y,c,bg);
        if(selected)check(306,y,13,2,c);
        if(!n){
            roundbox(108,y-7,20,18,2,c);roundbox(108,y-7,12,12,1,bg);
            roundbox(108,y+4,28,19,5,c);roundbox(108,y+4,20,11,2,bg);
            pill(108,y+16,4,11,c);
        }else{
            for(int a=9;a<=25;a+=8)for(int j=-75;j<=75;j++){
                float angle=j*0.011f;dot(102+(int)(a*sinf(angle)),y+13-(int)(a*cosf(angle)),2,c);
            }
            dot(102,y+13,3,c);
        }
    }
    if(v.panel!=MENU)mask((v.panel==NO_AIR?l_noair:v.panel==NO_USB?l_nocable:l_trying)[en],
                           206,333,v.panel>=NO_USB?AMBER:MUTED,BASE);
}
static void idle(Screen v){
    int en=v.english;
    top(v);
    const Mask *const *small[]={l_small0,l_small1,l_small2}, *const *large[]={l_big0,l_big1,l_big2};
    const Mask *const *subs[]={l_sub0,l_sub1,l_sub2};
    const int *x=mode_x[en];
    for(int i=0;i<3;i++){
        bool sel=v.mode==i;
        mask((sel?large[i]:small[i])[en],x[i],172,sel?FG:MUTED,BASE);
        if(sel)pill(x[i],206,62,5,ACCENT);
    }
    mask(subs[v.mode][en],206,239,MUTED,BASE);
    pill(206,314,246,64,ACCENT);
    pill(132,309,14,25,BASE);pill(132,309,7,18,ACCENT);
    for(int i=0;i<=90;i++)dot(132+(int)(14*cosf(i*0.034907f)),312+(int)(14*sinf(i*0.034907f)),2,BASE);
    pill(132,329,4,9,BASE);pill(132,334,15,4,BASE);
    mask(l_record[en],228,314,BASE,ACCENT);
}
static void talk(Screen v,const uint8_t *bars,int frames){
    int en=v.english,sec=frames/10;
    const Mask *const *names[]={l_name0,l_name1,l_name2};
    const Mask *name=names[v.mode][en];
    if(v.state==RELEASE)mask(l_cap[en],206,68,AMBER,BASE);
    else if(sec>=50 && sec<51)mask(l_limit[en],206,68,AMBER,BASE);
    else {dot(192-name->w/2,68,8,0xFF7066);mask(name,218,68,FG,BASE);}
    mask(digits[0],132,148,FG,BASE);mask(digits[sec/60],174,148,FG,BASE);
    mask(l_colon[en],206,148,FG,BASE);
    mask(digits[(sec/10)%6],238,148,FG,BASE);mask(digits[sec%10],280,148,FG,BASE);
    for(int i=0;i<BARS;i++)pill(53+i*9,224,5,5+bars[i]*66/100,ACCENT);
    button(118,303,114,l_cancel[en],SOFT);
    if(v.handsfree){
        pill(268,303,162,60,ACCENT);
        roundbox(223,303,19,19,4,BASE);
        mask(l_finish[en],284,303,BASE,ACCENT);
    }else mask(l_release[en],268,303,ACCENT,BASE);
}
static void draw_face(Screen v,const uint8_t *bars,int frames){
    const int en=v.english;
    State s=v.state;
    uint16_t bg=rgb(BASE);
    for(int i=0;i<SIDE*SIDE;i++)fb[i]=bg;
    if(v.panel!=HOME){links(v);return;}
    if(s==IDLE){idle(v);return;}
    if(s==TALK || s==RELEASE){talk(v,bars,frames);return;}
    if(s==DONE || s==CANCEL){
        unsigned c=s==DONE?OK_COLOR:MUTED;
        dot(206,157,66,c);dot(206,157,58,BASE);
        if(s==DONE)check(206,157,30,6,c);
        else{line(185,136,227,178,4,c);line(185,178,227,136,4,c);}
        mask((s==DONE?l_done:l_stop)[en],206,279,FG,BASE);return;
    }
    const Mask *const *title=l_err,*const *hint=NULL;
    switch(s){
        case STARTUP:title=l_start;break;
        case USB:title=l_usb;hint=l_pc;break;
        case WIFI:title=l_wifi;hint=l_net;break;
        case CLOCK:title=l_sync;break;
        case AUTH:title=l_auth;break;
        case DENIED:title=l_denied;break;
        case CONFIGURE:title=l_conf;hint=l_setup;break;
        case HARDWARE:title=l_device;break;
        case PREPARE:title=l_prepare;break;
        case WAIT:title=l_wait;break;
        case EDIT:title=v.mode==1?l_ed1:l_ed2;break;
        case INSERTING:title=l_inserting;break;
        case QUOTA:title=l_quota;break;
        case BUSY:title=l_busy;hint=l_again;break;
        case EMPTY:title=l_empty;hint=l_again;break;
        case MOVED:title=l_moved;hint=l_silent;break;
        case FOCUS:title=l_focus;break;
        case AI_ERROR:title=l_aierr;hint=l_silent;break;
        case LOST:title=l_lost;hint=l_silent;break;
        case NETWORK:title=l_network;hint=l_net;break;
        case REJECTED:title=l_reject;hint=l_check;break;
        case UNCERTAIN:title=l_missing;hint=l_check;break;
        case OFFER:title=v.mode==1?l_fail1:l_fail2;hint=l_use;break;
        default:hint=l_silent;break;
    }
    bool processing=s==WAIT || s==EDIT || s==PREPARE;
    if(settings_visible(s))top(v);
    else if(processing || s==INSERTING || s==AUTH || s==STARTUP){
        for(int i=0;i<3;i++)dot(156+50*i,122,10+i*2,mix(BASE,ACCENT,7+i*4));
    }else{
        dot(206,95,40,AMBER);dot(206,95,33,BASE);
        pill(206,87,8,28,AMBER);dot(206,111,5,AMBER);
    }
    mask(title[en],206,hint?185:206,FG,BASE);
    if(hint)mask(hint[en],206,234,MUTED,BASE);
    if(processing)button(206,303,178,l_cancel[en],SOFT);
    if(s==UNCERTAIN || s==DENIED)button(206,300,174,(s==DENIED?l_retry:l_ok)[en],SOFT);
    if(s==OFFER){
        button(118,295,118,l_drop[en],SOFT);
        button(268,295,164,l_original[en],ACCENT);
    }
}

