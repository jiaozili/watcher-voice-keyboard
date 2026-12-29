"""Exercise the firmware's actual touch path, route selection and end conditions without a device."""
from pathlib import Path
import subprocess,sys,tempfile
src=Path(__file__).resolve().parents[1]/'esp32/devices/sensecap-watcher/targets/examples/mic_level/main'
k=(src/'keyboard.h').read_text(encoding='utf8')
a=(src/'air.h').read_text(encoding='utf8')
def cut(body,start,stop):
    x=body.index(start)
    return body[x:body.index(stop,x)]
harness=r'''
#include <assert.h>
#include <stdio.h>
#include <stdatomic.h>
#include "face.h"
static bool handsfree,wireless,english,route_air,active,touch_start,air_session,pressed;
static bool canceled,released,dismissed,retry_auth,use_source;
static int panel,phase,confirm,mode,saves,frames,up,ends,abort_reason=CANCEL;
static uint32_t air_ping,last_ping,switching,clock_ms;
#define MAX_FRAMES 600
#define WIFI_CONNECTED_BIT 1
#define xEventGroupGetBits(group) 1
static bool bsp_knob_button_pressed(void){return pressed;}
static uint32_t ms(void){return clock_ms;}
static void save_ui(void){saves++;}
static void send_event(char ev,const char *payload){assert(ev=='R');ends++;}
'''+cut(a,'static bool want_air','static atomic_uint air_ping')+cut(a,'static bool fresh','static bool unhex')+cut(k,'static Screen screen','static void read_ui')+cut(k,'static uint32_t mode_changed','static void write_line')+'''
static void poll_wheel(int delta,uint32_t now,uint32_t touched){
    static ModeWheel wheel;
    {
'''+cut(k,'            bool blocked=active','        if(active && confirm<2){')+'''
}
static void tick(void){
'''+cut(k,'        if(active && confirm<2){','    }\n}\nstatic void display_task')+r'''
}
int main(void){
    phase=IDLE;last_ping=clock_ms=500;
    for(int lang=0;lang<2;lang++){
        english=lang;
        for(int m=2;m>=0;m--){
            handle_tap(mode_x[lang][m],172,500);
            assert(mode==m && !touch_start && !active);
        }
    }
    english=false;
    poll_wheel(-12,600,0);assert(mode==0);
    poll_wheel(12,900,0);assert(mode==1);
    for(int i=920;i<=1200;i+=20){poll_wheel(8,i,0);assert(mode==1);}
    poll_wheel(4,1419,0);assert(mode==1);
    poll_wheel(4,1639,0);assert(mode==2);
    poll_wheel(20,1900,0);assert(mode==2);
    poll_wheel(-2,2200,0);poll_wheel(-1,2220,0);assert(mode==2);
    poll_wheel(-1,2240,0);assert(mode==1);
    poll_wheel(-3,2500,0);poll_wheel(-1,2800,0);assert(mode==1);
    handle_tap(316,206,2820);assert(mode==2);
    poll_wheel(-12,2820,2820);poll_wheel(-8,2990,2820);assert(mode==2);
    pressed=true;handle_tap(96,172,3020);poll_wheel(-8,3040,0);assert(mode==2);
    pressed=false;touch_start=true;handle_tap(96,172,3100);assert(mode==2);
    touch_start=false;active=true;phase=TALK;
    handle_tap(96,172,3200);poll_wheel(-4,3220,0);assert(mode==2);
    active=false;phase=IDLE;
    handle_tap(96,172,3500);assert(mode==0 && !touch_start);
    poll_wheel(0,3800,0);assert(!saves);
    poll_wheel(0,4350,0);poll_wheel(0,4450,0);assert(saves==1);
    puts("PASS direct mode taps, hold and record guards, one step per flick, no wrap, partial steps, touch priority, saved preference");
    saves=0;
    phase=IDLE;last_ping=clock_ms=5000;
    handle_tap(279,81,clock_ms);assert(english && saves==1 && !touch_start);
    handle_tap(173,81,clock_ms);assert(panel==MENU);
    handle_tap(206,260,clock_ms);assert(panel==TRY_AIR && !route_air && want_air());
    clock_ms=13600;last_ping=clock_ms;check_switch(clock_ms);
    assert(panel==NO_AIR && has_host() && !want_air() && saves==1);
    handle_tap(206,260,clock_ms);wireless=true;air_ping=13500;
    check_switch(clock_ms);assert(panel==TRY_AIR && !route_air);
    air_ping=++clock_ms;check_switch(clock_ms);
    assert(panel==HOME && route_air && saves==2);
    handle_tap(173,81,clock_ms);handle_tap(206,170,clock_ms);
    check_switch(clock_ms);assert(panel==TRY_USB && route_air);
    last_ping=++clock_ms;check_switch(clock_ms);assert(!route_air && saves==3);
    handle_tap(206,314,clock_ms);assert(touch_start);
    touch_start=false;handsfree=true;active=true;phase=TALK;
    for(int i=0;i<20;i++)tick();
    assert(!released && !canceled && !ends);
    handle_tap(268,303,clock_ms);tick();tick();
    assert(released && phase==WAIT && ends==1);
    active=false;tick();
    handsfree=false;active=true;phase=TALK;pressed=true;released=false;
    handle_tap(268,303,clock_ms);tick();assert(!released);
    handle_tap(118,303,clock_ms);tick();pressed=false;tick();tick();
    assert(canceled && phase==CANCEL && ends==1);
    active=false;tick();
    active=true;phase=TALK;canceled=false;released=false;pressed=true;tick();
    pressed=false;tick();tick();assert(phase==WAIT && ends==2);
    handsfree=true;phase=TALK;released=false;frames=600;tick();
    assert(phase==RELEASE && !released && ends==3);
    handle_tap(268,303,clock_ms);tick();assert(phase==WAIT && ends==3);
    phase=EDIT;handle_tap(206,303,clock_ms);assert(canceled);
    canceled=false;phase=INSERTING;confirm=2;handle_tap(206,303,clock_ms);assert(!canceled);
    puts("PASS language, switch success/timeout, fresh heartbeats, hold, hands-free, cancel before release, 60 s, insertion boundary");
}
'''
with tempfile.TemporaryDirectory(dir=sys.argv[1]) as temp:
    file=Path(temp)/'test.c'
    file.write_text(harness,encoding='ascii')
    subprocess.run(['gcc','-O1','-std=c11','-I',str(src),str(file),'-o',str(file.with_suffix('.exe'))],check=True)
    subprocess.run([str(file.with_suffix('.exe'))],check=True)

