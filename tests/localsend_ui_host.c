// SPDX-License-Identifier: MIT
/* Direct renderer contract tests and optional actual framebuffer sample. */
#include "../dsi_localsend/source/ls_ui.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do{if(!(x)){fprintf(stderr,"UI check failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static uint16_t get(int s,int x,int y){return ls_ui_pixels(s)[y*LS_UI_W+x];}
static unsigned count(int s,uint16_t c){
    unsigned n=0;for(unsigned i=0;i<LS_UI_W*LS_UI_H;i++)if(ls_ui_pixels(s)[i]==c)n++;return n;
}
static int ppm(const char *name,int s){
    FILE *f=fopen(name,"wb");if(!f)return 1;
    unsigned char rgb[3];
    fprintf(f,"P6\n%d %d\n255\n",LS_UI_W,LS_UI_H);
    for(int y=0;y<LS_UI_H;y++)for(int x=0;x<LS_UI_W;x++){
        uint16_t v=get(s,x,y);
        for(unsigned c=0;c<3;c++){
            unsigned sub=(v>>(5*c))&31;
            rgb[c]=(unsigned char)((sub<<3)|(sub>>2));
        }
        if(fwrite(rgb,1,3,f)!=3){fclose(f);return 1;}
    }
    return fclose(f)!=0;
}
static void sample(void){
    ls_ui_begin(LS_UI_TOP,LS_UI_TOP_BG);
    ls_ui_text(LS_UI_TOP,13,14,"DSi Link",LS_UI_TOP_TEXT,2);
    ls_ui_text(LS_UI_TOP,13,36,"Receiving 3 files",LS_UI_TOP_MUTED,1);
    ls_ui_round(LS_UI_TOP,12,54,232,105,9,LS_UI_RGB(32,49,58));
    ls_ui_text(LS_UI_TOP,25,67,"64%",LS_UI_TOP_TEXT,3);
    ls_ui_text_fit(LS_UI_TOP,25,99,207,"HNI_0027.JPG",LS_UI_TOP_TEXT,1);
    ls_ui_round(LS_UI_TOP,25,117,206,8,4,LS_UI_RGB(64,81,91));
    ls_ui_round(LS_UI_TOP,25,117,132,8,4,LS_UI_ACCENT);
    ls_ui_text(LS_UI_TOP,25,137,"680 KiB / 1.1 MiB",LS_UI_TOP_MUTED,1);
    ls_ui_text(LS_UI_TOP,12,175,"Transfer 2 of 3",LS_UI_TOP_MUTED,1);
    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,12,11,"Receiving",LS_UI_TEXT,2);
    ls_ui_round(LS_UI_BOTTOM,12,35,232,77,7,LS_UI_PANEL);
    ls_ui_text(LS_UI_BOTTOM,23,47,"Sender",LS_UI_MUTED,1);
    ls_ui_text(LS_UI_BOTTOM,23,61,"Phone",LS_UI_TEXT,2);
    ls_ui_text(LS_UI_BOTTOM,23,87,"Unencrypted connection",LS_UI_DANGER,1);
    ls_ui_button(LS_UI_BOTTOM,12,126,109,46,"Inbox",0);
    ls_ui_button(LS_UI_BOTTOM,135,126,109,46,"Cancel",1);
}
int main(int argc,char **argv){
    ls_ui_init();
    CHECK(ls_ui_pixels(-1)==NULL&&ls_ui_pixels(2)==NULL);
    CHECK(ls_ui_pixels(LS_UI_TOP)!=ls_ui_pixels(LS_UI_BOTTOM));
    CHECK(count(LS_UI_TOP,LS_UI_TOP_BG)==LS_UI_W*LS_UI_H);
    CHECK(count(LS_UI_BOTTOM,LS_UI_BG)==LS_UI_W*LS_UI_H);
    CHECK((LS_UI_ACCENT&0x8000u)&&(LS_UI_PANEL&0x8000u));
    ls_ui_rect(LS_UI_BOTTOM,-2,-2,4,4,LS_UI_ACCENT);
    CHECK(count(LS_UI_BOTTOM,LS_UI_ACCENT)==4);
    CHECK(count(LS_UI_TOP,LS_UI_TOP_BG)==LS_UI_W*LS_UI_H);
    ls_ui_rect(LS_UI_BOTTOM,255,191,4,4,LS_UI_DANGER);
    CHECK(count(LS_UI_BOTTOM,LS_UI_DANGER)==1);
    ls_ui_rect(LS_UI_BOTTOM,INT_MAX,INT_MIN,INT_MAX,INT_MAX,LS_UI_TEXT);
    ls_ui_rect(LS_UI_TOP,-2000000000,-2000000000,2000000001,2000000001,LS_UI_DANGER);
    CHECK(get(LS_UI_TOP,0,0)==LS_UI_DANGER);
    CHECK(count(LS_UI_TOP,LS_UI_DANGER)==1);

    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_round(LS_UI_BOTTOM,10,10,20,20,5,LS_UI_PANEL);
    CHECK(get(LS_UI_BOTTOM,10,10)==LS_UI_BG);
    CHECK(get(LS_UI_BOTTOM,15,10)==LS_UI_PANEL);
    CHECK(get(LS_UI_BOTTOM,29,29)==LS_UI_BG);
    CHECK(get(LS_UI_BOTTOM,20,20)==LS_UI_PANEL);
    ls_ui_round(LS_UI_TOP,-20,-25,30,30,15,LS_UI_ACCENT);
    ls_ui_round(LS_UI_TOP,INT_MAX,INT_MIN,INT_MAX,INT_MAX,INT_MAX,LS_UI_ACCENT);
    ls_ui_button(LS_UI_TOP,INT_MAX,INT_MIN,INT_MAX,INT_MAX,"Offscreen",1);

    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,3,3,"A",LS_UI_TEXT,1);
    CHECK(get(LS_UI_BOTTOM,3,3)==LS_UI_BG);
    CHECK(get(LS_UI_BOTTOM,4,3)==LS_UI_TEXT);
    CHECK(get(LS_UI_BOTTOM,3,6)==LS_UI_TEXT);
    CHECK(get(LS_UI_BOTTOM,8,6)==LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,10,3,"A",LS_UI_ACCENT,2);
    CHECK(get(LS_UI_BOTTOM,12,3)==LS_UI_ACCENT);
    CHECK(get(LS_UI_BOTTOM,12,4)==LS_UI_ACCENT);
    CHECK(get(LS_UI_BOTTOM,21,4)==LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,255,191,"?\nA",LS_UI_TEXT,2);
    ls_ui_text(LS_UI_BOTTOM,-5,-5,"A",LS_UI_TEXT,2);
    ls_ui_text(LS_UI_BOTTOM,INT_MIN,INT_MAX,"A",LS_UI_TEXT,4);

    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text_fit(LS_UI_BOTTOM,7,5,24,"Long button label",LS_UI_TEXT,1);
    /* Four cells: L + ... ; no pixels past width. */
    CHECK(get(LS_UI_BOTTOM,7,5)==LS_UI_TEXT);
    CHECK(get(LS_UI_BOTTOM,15,11)==LS_UI_TEXT);
    CHECK(get(LS_UI_BOTTOM,21,11)==LS_UI_TEXT);
    CHECK(get(LS_UI_BOTTOM,27,11)==LS_UI_TEXT);
    for(int y=0;y<LS_UI_H;y++)for(int x=31;x<LS_UI_W;x++)
        CHECK(get(LS_UI_BOTTOM,x,y)==LS_UI_BG);

    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_button(LS_UI_BOTTOM,4,4,110,34,"Cancel",1);
    ls_ui_button(LS_UI_BOTTOM,118,4,110,34,"Gallery",0);
    CHECK(get(LS_UI_BOTTOM,5,13)==LS_UI_ACCENT);
    CHECK(get(LS_UI_BOTTOM,119,13)==LS_UI_PANEL);
    CHECK(count(LS_UI_BOTTOM,LS_UI_ACCENT_TEXT)>10);
    ls_ui_button(LS_UI_BOTTOM,-3,188,35,5,"x",1);
    ls_ui_present(LS_UI_BOTTOM);
    ls_ui_present(-1);
    if(argc==3){sample();if(ppm(argv[1],LS_UI_TOP)||ppm(argv[2],LS_UI_BOTTOM))return 1;}
    puts("PASS dual-screen raster, clipping, rounded panels, glyphs, ellipsis, buttons");
    return 0;
}
