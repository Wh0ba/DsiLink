// SPDX-License-Identifier: MIT
// Original five-by-seven bitmap glyphs and dual-screen raster utilities.
#include "ls_ui.h"
#include <stddef.h>
#include <string.h>
#ifndef HOST_TEST
#include <nds.h>
#endif

/* Exact visible areas; avoid writing unused VRAM scanlines or other banks. */
static _Alignas(4) uint16_t frame[2][LS_UI_W * LS_UI_H];
#ifndef HOST_TEST
static int bitmap[2] = { -1, -1 };
#endif

static int valid_screen(int s){return s==LS_UI_TOP || s==LS_UI_BOTTOM;}
uint16_t *ls_ui_pixels(int s){return valid_screen(s)?frame[s]:NULL;}

void ls_ui_begin(int s,uint16_t color){
    uint16_t *p=ls_ui_pixels(s);
    if(!p)return;
    for(unsigned i=0;i<LS_UI_W*LS_UI_H;i++)p[i]=color;
}

void ls_ui_init(void){
#ifndef HOST_TEST
    lcdMainOnTop();
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    bitmap[LS_UI_TOP]=bgInitHidden(3,BgType_Bmp16,BgSize_B16_256x256,0,0);
    bitmap[LS_UI_BOTTOM]=bgInitHiddenSub(3,BgType_Bmp16,BgSize_B16_256x256,0,0);
    for(int i=0;i<2;i++){
        bgSetScale(bitmap[i],256,256);
        bgSetScroll(bitmap[i],0,0);
    }
    bgUpdate();
#endif
    ls_ui_begin(LS_UI_TOP,LS_UI_TOP_BG);
    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_present(LS_UI_TOP);
    ls_ui_present(LS_UI_BOTTOM);
#ifndef HOST_TEST
    bgShow(bitmap[LS_UI_TOP]);
    bgShow(bitmap[LS_UI_BOTTOM]);
#endif
}

void ls_ui_present(int s){
    if(!valid_screen(s))return;
#ifndef HOST_TEST
    if(bitmap[s]<0)return;
    DC_FlushRange(frame[s],sizeof frame[s]);
    cothread_yield_irq(IRQ_VBLANK);
    dmaCopy(frame[s],bgGetGfxPtr(bitmap[s]),sizeof frame[s]);
#endif
}

/* Intersect before iterating; widened edges avoid overflow for large inputs. */
static int cliprect(int x,int y,int w,int h,int *l,int *t,int *r,int *b){
    if(w<=0||h<=0||x>=LS_UI_W||y>=LS_UI_H)return 0;
    int64_t right=(int64_t)x+w,bottom=(int64_t)y+h;
    if(right<=0||bottom<=0)return 0;
    *l=x<0?0:x;*t=y<0?0:y;
    *r=right>LS_UI_W?LS_UI_W:(int)right;
    *b=bottom>LS_UI_H?LS_UI_H:(int)bottom;
    return *r>*l&&*b>*t;
}

void ls_ui_rect(int s,int x,int y,int w,int h,uint16_t color){
    uint16_t *p=ls_ui_pixels(s);int l,t,r,b;
    if(!p||!cliprect(x,y,w,h,&l,&t,&r,&b))return;
    for(int yy=t;yy<b;yy++){
        uint16_t *d=p+yy*LS_UI_W+l;
        for(int xx=l;xx<r;xx++)*d++=color;
    }
}

void ls_ui_round(int s,int x,int y,int w,int h,int radius,uint16_t color){
    uint16_t *p=ls_ui_pixels(s);int l,t,r,b;
    if(!p||!cliprect(x,y,w,h,&l,&t,&r,&b))return;
    if(radius>w/2)radius=w/2;
    if(radius>h/2)radius=h/2;
    if(radius<=1){ls_ui_rect(s,x,y,w,h,color);return;}
    /* Limit the corner search to the screen's useful radius. */
    if(radius>192)radius=192;
    int rs=radius*radius;
    for(int yy=t;yy<b;yy++){
        int64_t sy=(int64_t)yy-y;
        int dy=sy<radius?(int)(radius-1-sy):sy>=h-radius?(int)(sy-(h-radius)):0;
        int inset=0;
        if(dy){
            int dx=radius-1;
            while(dx>0&&dx*dx+dy*dy>=rs)dx--;
            inset=radius-1-dx;
        }
        int64_t left=(int64_t)x+inset,right=(int64_t)x+w-inset;
        int from=left<l?l:left>=r?r:(int)left;
        int to=right>r?r:right<=l?l:(int)right;
        uint16_t *d=p+yy*LS_UI_W+from;
        for(int xx=from;xx<to;xx++)*d++=color;
    }
}

/* Each row starts at its least-significant bit on the right. */
static const uint8_t glyphs[95][7]={
    [' '-' '] ={0,0,0,0,0,0,0},
    ['!'-' '] ={4,4,4,4,4,0,4},
    ['"'-' '] ={10,10,10,0,0,0,0},
    ['#'-' '] ={10,31,10,10,31,10,0},
    ['$'-' '] ={4,15,20,14,5,30,4},
    ['%'-' '] ={24,25,2,4,8,19,3},
    ['&'-' '] ={12,18,20,8,21,18,13},
    ['\''-' '] ={4,4,8,0,0,0,0},
    ['('-' '] ={2,4,8,8,8,4,2},
    [')'-' '] ={8,4,2,2,2,4,8},
    ['*'-' '] ={0,4,21,14,21,4,0},
    ['+'-' '] ={0,4,4,31,4,4,0},
    [','-' '] ={0,0,0,0,0,4,8},
    ['-'-' '] ={0,0,0,31,0,0,0},
    ['.'-' '] ={0,0,0,0,0,0,4},
    ['/'-' '] ={1,2,2,4,8,8,16},
    ['0'-' '] ={14,17,19,21,25,17,14},
    ['1'-' '] ={4,12,4,4,4,4,14},
    ['2'-' '] ={14,17,1,2,4,8,31},
    ['3'-' '] ={30,1,1,14,1,1,30},
    ['4'-' '] ={2,6,10,18,31,2,2},
    ['5'-' '] ={31,16,16,30,1,1,30},
    ['6'-' '] ={14,16,16,30,17,17,14},
    ['7'-' '] ={31,1,2,4,4,8,8},
    ['8'-' '] ={14,17,17,14,17,17,14},
    ['9'-' '] ={14,17,17,15,1,1,14},
    [':'-' '] ={0,4,4,0,4,4,0},
    [';'-' '] ={0,4,4,0,4,4,8},
    ['<'-' '] ={1,2,4,8,4,2,1},
    ['='-' '] ={0,0,31,0,31,0,0},
    ['>'-' '] ={16,8,4,2,4,8,16},
    ['?'-' '] ={14,17,1,2,4,0,4},
    ['@'-' '] ={14,17,23,21,23,16,14},
    ['A'-' '] ={14,17,17,31,17,17,17},
    ['B'-' '] ={30,17,17,30,17,17,30},
    ['C'-' '] ={15,16,16,16,16,16,15},
    ['D'-' '] ={30,17,17,17,17,17,30},
    ['E'-' '] ={31,16,16,30,16,16,31},
    ['F'-' '] ={31,16,16,30,16,16,16},
    ['G'-' '] ={15,16,16,23,17,17,15},
    ['H'-' '] ={17,17,17,31,17,17,17},
    ['I'-' '] ={14,4,4,4,4,4,14},
    ['J'-' '] ={7,2,2,2,2,18,12},
    ['K'-' '] ={17,18,20,24,20,18,17},
    ['L'-' '] ={16,16,16,16,16,16,31},
    ['M'-' '] ={17,27,21,21,17,17,17},
    ['N'-' '] ={17,25,21,19,17,17,17},
    ['O'-' '] ={14,17,17,17,17,17,14},
    ['P'-' '] ={30,17,17,30,16,16,16},
    ['Q'-' '] ={14,17,17,17,21,18,13},
    ['R'-' '] ={30,17,17,30,20,18,17},
    ['S'-' '] ={15,16,16,14,1,1,30},
    ['T'-' '] ={31,4,4,4,4,4,4},
    ['U'-' '] ={17,17,17,17,17,17,14},
    ['V'-' '] ={17,17,17,17,17,10,4},
    ['W'-' '] ={17,17,17,21,21,27,17},
    ['X'-' '] ={17,17,10,4,10,17,17},
    ['Y'-' '] ={17,17,10,4,4,4,4},
    ['Z'-' '] ={31,1,2,4,8,16,31},
    ['['-' '] ={14,8,8,8,8,8,14},
    ['\\'-' '] ={16,8,8,4,2,2,1},
    [']'-' '] ={14,2,2,2,2,2,14},
    ['^'-' '] ={4,10,17,0,0,0,0},
    ['_'-' '] ={0,0,0,0,0,0,31},
    ['`'-' '] ={8,4,0,0,0,0,0},
    ['a'-' '] ={0,0,14,1,15,17,15},
    ['b'-' '] ={16,16,30,17,17,17,30},
    ['c'-' '] ={0,0,15,16,16,16,15},
    ['d'-' '] ={1,1,15,17,17,17,15},
    ['e'-' '] ={0,0,14,17,31,16,15},
    ['f'-' '] ={6,9,8,28,8,8,8},
    ['g'-' '] ={0,15,17,17,15,1,14},
    ['h'-' '] ={16,16,30,17,17,17,17},
    ['i'-' '] ={4,0,12,4,4,4,14},
    ['j'-' '] ={2,0,6,2,2,18,12},
    ['k'-' '] ={16,16,18,20,24,20,18},
    ['l'-' '] ={12,4,4,4,4,4,14},
    ['m'-' '] ={0,0,26,21,21,21,21},
    ['n'-' '] ={0,0,30,17,17,17,17},
    ['o'-' '] ={0,0,14,17,17,17,14},
    ['p'-' '] ={0,30,17,17,30,16,16},
    ['q'-' '] ={0,15,17,17,15,1,1},
    ['r'-' '] ={0,0,22,25,16,16,16},
    ['s'-' '] ={0,0,15,16,14,1,30},
    ['t'-' '] ={8,8,28,8,8,9,6},
    ['u'-' '] ={0,0,17,17,17,19,13},
    ['v'-' '] ={0,0,17,17,17,10,4},
    ['w'-' '] ={0,0,17,17,21,21,10},
    ['x'-' '] ={0,0,17,10,4,10,17},
    ['y'-' '] ={0,17,17,17,15,1,14},
    ['z'-' '] ={0,0,31,2,4,8,31},
    ['{'-' '] ={3,4,4,24,4,4,3},
    ['|'-' '] ={4,4,4,4,4,4,4},
    ['}'-' '] ={24,4,4,3,4,4,24},
    ['~'-' '] ={0,0,9,22,0,0,0},
};

static void glyph(int s,int x,int y,unsigned c,uint16_t color,int scale){
    if(c<32||c>126)c='?';
    const uint8_t *g=glyphs[c-32];
    for(int r=0;r<7;r++)for(int k=0;k<5;k++)
        if(g[r]&(16u>>k))ls_ui_rect(s,x+k*scale,y+r*scale,scale,scale,color);
}

void ls_ui_text(int s,int x,int y,const char *text,uint16_t color,int scale){
    if(!valid_screen(s)||!text||scale<1||scale>4)return;
    int64_t xx=x,yy=y;
    for(;*text;text++){
        unsigned char c=(unsigned char)*text;
        if(c=='\n'){xx=x;yy+=scale*8;}
        else{
            if(xx>-5*scale&&xx<LS_UI_W&&yy>-7*scale&&yy<LS_UI_H)
                glyph(s,(int)xx,(int)yy,c,color,scale);
            xx+=scale*6;
        }
        if(yy>=LS_UI_H)return;
    }
}

void ls_ui_text_fit(int s,int x,int y,int width,const char *text,uint16_t color,int scale){
    if(!valid_screen(s)||!text||width<=0||scale<1||scale>4)return;
    /* Count glyphs that fit, including last character's right-side gap. */
    int64_t cap64=((int64_t)width+scale)/(scale*6);
    size_t cap=cap64>LS_UI_W?(size_t)LS_UI_W:(size_t)cap64;
    if(!cap||y<=-7*scale||y>=LS_UI_H)return;
    size_t n=0;
    while(text[n]&&text[n]!='\n'&&n<=cap)n++;
    size_t shown=n>cap?(cap>3?cap-3:0):n;
    int64_t xx=x;
    for(size_t i=0;i<shown;i++,xx+=6*scale)
        if(xx>-5*scale&&xx<LS_UI_W)glyph(s,(int)xx,y,(unsigned char)text[i],color,scale);
    if(n>cap)for(size_t i=shown;i<cap;i++,xx+=6*scale)
        if(xx>-5*scale&&xx<LS_UI_W)glyph(s,(int)xx,y,'.',color,scale);
}

void ls_ui_button(int s,int x,int y,int w,int h,const char *label,int primary){
    int l,t,r,b;
    if(!valid_screen(s)||!label||!cliprect(x,y,w,h,&l,&t,&r,&b))return;
    ls_ui_round(s,x,y,w,h,6,primary?LS_UI_ACCENT:LS_UI_LINE);
    if(!primary&&w>2&&h>2)ls_ui_round(s,x+1,y+1,w-2,h-2,5,LS_UI_PANEL);
    if(w<12||h<9)return;
    size_t n=strlen(label);
    int scale=h>=34&&n<=(size_t)(w-12)/12?2:1;
    int width=w-12;
    size_t cap=(size_t)(width+scale)/(6*scale);
    if(n>cap)n=cap;
    int tw=n?(int)(n*6*scale)-scale:0;
    ls_ui_text_fit(s,x+(w-tw)/2,y+(h-7*scale)/2,tw,label,
                   primary?LS_UI_ACCENT_TEXT:LS_UI_TEXT,scale);
}
