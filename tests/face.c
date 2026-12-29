#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "face.h"

static void screenshot(const char *path,const char *label,Screen v){
    char name[512];
    snprintf(name,sizeof name,"%s/%s_%s%d%s.ppm",path,v.english?"en":"zh",label,v.mode,v.handsfree?"touch":"");
    FILE *f=fopen(name,"wb"); assert(f);
    fprintf(f,"P6\n412 412\n255\n");
    for(int k=0;k<SIDE*SIDE;k++){
        int x=__builtin_bswap16(fb[k]);
        fputc((x>>8)&248,f);fputc((x>>3)&252,f);fputc((x<<3)&248,f);
    }
    fclose(f);
}
int main(int argc,char **argv){
    if(argc!=2)return 1;
    uint8_t wave[BARS];
    for(int i=0;i<BARS;i++)wave[i]=(i*51+i*i*29)%101;
    fb=calloc(SIDE*SIDE,2);
    int count=0;
    for(int en=0;en<2;en++)for(int mode=0;mode<3;mode++)for(int i=0;i<STATE_COUNT;i++){
        Screen v={.english=en,.mode=mode,.state=i,.wifi=mode==2,.connected=i!=USB && i!=CONFIGURE};
        for(int tap=0;tap<2;tap++){
            v.handsfree=tap;
            draw_face(v,wave,i==RELEASE?600:80); count++;
            for(int k=0;k<SIDE*SIDE;k++){
                int dx=k%SIDE-206,dy=k/SIDE-206;
                assert(fb[k]==rgb(BASE) || dx*dx+dy*dy<=202*202);
            }
            if(i==IDLE){
                assert(gesture(v,173,81)==OPEN_MENU && gesture(v,279,81)==LANGUAGE);
                assert(gesture(v,206,314)==RECORD && gesture(v,206,190)==PICK_POLISH);
                int mid=en?143:151,right=en?257:261;
                for(int y=115;y<=276;y++)for(int x=0;x<SIDE;x++){
                    Gesture expected=NONE;
                    if(x>=30 && x<=382 && y>=129 && y<=215)
                        expected=x<mid?PICK_DICTATE:x<right?PICK_POLISH:PICK_TRANSLATE;
                    assert(gesture(v,x,y)==expected);
                }
            }else{
                for(int m=0;m<3;m++)assert(gesture(v,mode_x[en][m],172)<PICK_DICTATE);
            }
            if(i==TALK || i==RELEASE){
                assert(gesture(v,118,303)==DISCARD);
                assert(gesture(v,268,303)==(tap?FINISH:NONE));
                assert(gesture(v,206,200)==NONE);
                assert(gesture(v,279,81)==NONE);
            }
            if(i==WAIT || i==EDIT)assert(gesture(v,206,303)==DISCARD);
            if(i==INSERTING || i==DONE)assert(gesture(v,206,303)==NONE);
            if(i==OFFER)assert(gesture(v,268,295)==USE_ORIGINAL && gesture(v,118,295)==DISCARD);
            if((!tap && (i==IDLE || mode==1)) || (tap && mode==1 && (i==TALK || i==RELEASE)))screenshot(argv[1],states[i],v);
        }
        if(i==IDLE)for(int j=MENU;j<=NO_AIR;j++){
            v.panel=j;v.handsfree=false;
            draw_face(v,wave,0);count++;
            assert(gesture(v,100,90)==BACK);
            assert(gesture(v,206,170)==(j==TRY_AIR||j==TRY_USB?NONE:CABLE));
            assert(gesture(v,206,262)==(j==TRY_AIR||j==TRY_USB?NONE:RADIO));
            if(j==MENU || j==NO_AIR)screenshot(argv[1],j==MENU?"menu":"failed",v);
        }
    }
    free(fb);
    printf("PASS %d firmware screens and gesture checks\n",count);
    return 0;
}
