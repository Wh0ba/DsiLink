// SPDX-License-Identifier: MIT
#include "ls_gallery_ui.h"
#include "ls_ui.h"
#include <stdio.h>
#include <string.h>

#define S LS_UI_BOTTOM
#define HEADER_H 27
#define TILE_W 82
#define TILE_H 62
#define TILE_X 3
#define TILE_Y 28
#define TILE_DX 84
#define TILE_DY 63
#define FOOT_Y 157
#define FOOT_H 31

struct rect { int x,y,w,h; };
static const struct rect left_page={156,2,25,23},right_page={228,2,25,23};
static const struct rect back_cam={3,FOOT_Y,46,FOOT_H},mark_cam={52,FOOT_Y,63,FOOT_H},
    page_cam={118,FOOT_Y,59,FOOT_H},send_cam={180,FOOT_Y,73,FOOT_H};
static const struct rect back_inbox={3,FOOT_Y,80,FOOT_H},prev_inbox={86,FOOT_Y,81,FOOT_H},
    next_inbox={170,FOOT_Y,83,FOOT_H};

static int inside(struct rect r,int x,int y){
    return x>=r.x&&y>=r.y&&x<r.x+r.w&&y<r.y+r.h;
}
static struct rect tile_rect(unsigned i){
    struct rect r={TILE_X+(int)(i%3u)*TILE_DX,TILE_Y+(int)(i/3u)*TILE_DY,TILE_W,TILE_H};
    return r;
}
enum ls_gallery_action ls_gallery_ui_hit(int camera,unsigned visible,int x,int y,unsigned *slot){
    if(slot)*slot=0;
    if(inside(left_page,x,y))return LS_GALLERY_PAGE_PREV;
    if(inside(right_page,x,y))return LS_GALLERY_PAGE_NEXT;
    if(visible>LS_GALLERY_MODERN_PAGE)visible=LS_GALLERY_MODERN_PAGE;
    for(unsigned i=0;i<visible;i++)
        if(inside(tile_rect(i),x,y)){if(slot)*slot=i;return LS_GALLERY_FOCUS;}
    if(camera){
        if(inside(back_cam,x,y))return LS_GALLERY_BACK;
        if(inside(mark_cam,x,y))return LS_GALLERY_MARK;
        if(inside(page_cam,x,y))return LS_GALLERY_MARK_PAGE;
        if(inside(send_cam,x,y))return LS_GALLERY_SEND;
    }else{
        if(inside(back_inbox,x,y))return LS_GALLERY_BACK;
        if(inside(prev_inbox,x,y))return LS_GALLERY_PREV;
        if(inside(next_inbox,x,y))return LS_GALLERY_NEXT;
    }
    return LS_GALLERY_NONE;
}
static void button(struct rect r,const char *label,int primary,int enabled){
    // Disabled buttons use exactly the same visual bounds as enabled ones.
    // The controller still checks eligibility before performing the action.
    if(enabled){
        ls_ui_button(S,r.x,r.y,r.w,r.h,label,primary);
    }else{
        ls_ui_round(S,r.x,r.y,r.w,r.h,5,LS_UI_LINE);
        int tw=(int)strlen(label)*6;
        if(tw>r.w-8)tw=r.w-8;
        ls_ui_text_fit(S,r.x+(r.w-tw)/2,r.y+(r.h-7)/2,tw,label,LS_UI_MUTED,1);
    }
}
static void thumbnail(const struct ls_source *f,unsigned slot,int focus){
    const struct rect r=tile_rect(slot);
    uint16_t border=focus?LS_UI_ACCENT:(f->selected?LS_UI_ACCENT:LS_UI_LINE);
    ls_ui_rect(S,r.x,r.y,r.w,r.h,border);
    uint16_t *dest=ls_ui_pixels(S);
    const uint16_t *pixels=ls_gallery_slot_pixels(slot);
    if(pixels){
        for(unsigned row=0;row<LS_THUMB_H;row++){
            memcpy(dest+(r.y+1+(int)row)*256+r.x+1,pixels+row*LS_THUMB_W,LS_THUMB_W*sizeof(*pixels));
        }
    }else{
        ls_ui_rect(S,r.x+1,r.y+1,r.w-2,r.h-2,LS_UI_TOP_BG);
        int loaded=ls_gallery_slot_loaded(slot);
        ls_ui_round(S,r.x+26,r.y+18,30,22,4,LS_UI_TOP_MUTED);
        if(loaded){
            ls_ui_text(S,r.x+38,r.y+25,"!",LS_UI_TOP_BG,1);
            ls_ui_text(S,r.x+15,r.y+43,"No preview",LS_UI_TOP_MUTED,1);
        }else{
            ls_ui_text(S,r.x+32,r.y+25,"...",LS_UI_TOP_BG,1);
            ls_ui_text(S,r.x+20,r.y+43,"Loading",LS_UI_TOP_MUTED,1);
        }
    }
    if(focus){
        // Two-pixel corners signal focus independently of selection.
        ls_ui_rect(S,r.x,r.y,12,2,LS_UI_ACCENT);
        ls_ui_rect(S,r.x,r.y,2,12,LS_UI_ACCENT);
        ls_ui_rect(S,r.x+r.w-12,r.y+r.h-2,12,2,LS_UI_ACCENT);
        ls_ui_rect(S,r.x+r.w-2,r.y+r.h-12,2,12,LS_UI_ACCENT);
    }
    if(f->selected){
        // Check stroke is geometric, independent of any font glyph mapping.
        int x=r.x+r.w-18,y=r.y+3;
        ls_ui_round(S,x,y,15,15,3,LS_UI_ACCENT);
        for(int k=0;k<4;k++)ls_ui_rect(S,x+3+k,y+7+k,2,2,LS_UI_ACCENT_TEXT);
        for(int k=0;k<7;k++)ls_ui_rect(S,x+6+k,y+10-k,2,2,LS_UI_ACCENT_TEXT);
    }
}
void ls_gallery_ui_bottom(const struct ls_catalog *c,unsigned first,unsigned cursor,
                          int camera,unsigned chosen,uint32_t bytes,int loading,int status,
                          const struct ls_image_info *info){
    const struct ls_source *f=cursor<c->count?&c->items[cursor]:NULL;
    ls_ui_begin(S,LS_UI_BG);
    ls_ui_rect(S,0,0,256,HEADER_H,LS_UI_PANEL);
    ls_ui_text(S,4,3,camera?"Camera / read-only":"Received photos",LS_UI_TEXT,1);
    if(f){
        char name[168];
        snprintf(name,sizeof(name),"%u/%u %.80s",cursor+1u,c->count,f->name);
        if(loading)ls_ui_text_fit(S,4,15,150,"Decoding preview...",LS_UI_MUTED,1);
        else if(status!=LS_IMAGE_OK)ls_ui_text_fit(S,4,15,150,ls_image_error(status),LS_UI_DANGER,1);
        else ls_ui_text_fit(S,4,15,150,name,LS_UI_MUTED,1);
    }else ls_ui_text(S,4,15,"No photos",LS_UI_MUTED,1);
    // Page controls mirror L and R keys. Keep numeric page text compact.
    unsigned pages=(c->count+LS_GALLERY_MODERN_PAGE-1u)/LS_GALLERY_MODERN_PAGE;
    char page[24];
    snprintf(page,sizeof(page),"%u/%u",pages?first/LS_GALLERY_MODERN_PAGE+1u:0u,pages);
    button(left_page,"<",0,first>0);
    button(right_page,">",0,first+LS_GALLERY_MODERN_PAGE<c->count);
    ls_ui_text_fit(S,184,9,42,page,LS_UI_TEXT,1);
    ls_ui_rect(S,0,HEADER_H-1,256,1,LS_UI_LINE);
    for(unsigned i=0;i<LS_GALLERY_MODERN_PAGE&&first+i<c->count;i++)
        thumbnail(&c->items[first+i],i,first+i==cursor);
    if(camera){
        const int room=chosen<LS_BATCH_MAX&&f&&f->size<=LS_BATCH_BYTES-bytes;
        char send[24];
        snprintf(send,sizeof(send),"Send %u",chosen);
        button(back_cam,chosen?"Clear":"Back",0,1);
        button(mark_cam,f&&f->selected?"Unmark":"Mark",0,f&&(f->selected||room));
        button(page_cam,"Page+",0,chosen<LS_BATCH_MAX&&bytes<LS_BATCH_BYTES);
        button(send_cam,send,1,chosen>0);
    }else{
        button(back_inbox,"Back",0,1);
        button(prev_inbox,"< Prev",0,c->count>1);
        button(next_inbox,"Next >",0,c->count>1);
    }
    (void)info; // The original dimensions remain available in the decoder.
}
void ls_gallery_ui_stage(const char *heading,const char *detail){
    const int sc=LS_UI_TOP;
    ls_ui_begin(sc,LS_UI_TOP_BG);
    // A minimal photo-stage icon, distinct from any system application.
    ls_ui_round(sc,106,57,44,34,5,LS_UI_TOP_MUTED);
    ls_ui_round(sc,109,60,38,28,3,LS_UI_TOP_BG);
    ls_ui_rect(sc,114,65,6,6,LS_UI_TOP_MUTED);
    for(int i=0;i<11;i++)
        ls_ui_rect(sc,118+i,82-i,2,2,LS_UI_TOP_MUTED);
    for(int i=0;i<9;i++)
        ls_ui_rect(sc,128+i,72+i,2,2,LS_UI_TOP_MUTED);
    ls_ui_text_fit(sc,18,105,220,heading,LS_UI_TOP_TEXT,2);
    if(detail&&detail[0])ls_ui_text_fit(sc,18,129,220,detail,LS_UI_TOP_MUTED,1);
}
