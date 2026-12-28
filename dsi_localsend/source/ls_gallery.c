// SPDX-License-Identifier: MIT
#include "ls_gallery.h"
#include <string.h>
#define RGB15(r,g,b) (uint16_t)(0x8000u|((r)&31u)|(((g)&31u)<<5)|(((b)&31u)<<10))
#define SCREEN_W 256u
#define SCREEN_H 192u
static _Alignas(4) uint16_t frame[SCREEN_W*SCREEN_H];
struct thumbnail {
    uint16_t pixels[LS_THUMB_W*LS_THUMB_H];
    struct ls_image_info info;
    int status,loaded;
};
static struct thumbnail thumbs[LS_GALLERY_PAGE];
static void fill(unsigned x,unsigned y,unsigned w,unsigned h,uint16_t color){
    if(x>=SCREEN_W||y>=SCREEN_H)return;
    if(w>SCREEN_W-x)w=SCREEN_W-x;
    if(h>SCREEN_H-y)h=SCREEN_H-y;
    for(unsigned row=y;row<y+h;row++)for(unsigned col=x;col<x+w;col++)frame[row*SCREEN_W+col]=color;
}
void ls_gallery_reset(void){
    memset(thumbs,0,sizeof thumbs);
}
int ls_gallery_slot_load(const struct ls_catalog *c,unsigned first,unsigned slot,int (*poll)(void *),void *ctx){
    if(!c||slot>=LS_GALLERY_PAGE||first>=c->count||slot>=c->count-first)return LS_IMAGE_BAD;
    struct thumbnail *t=&thumbs[slot];
    t->status=ls_image_render(&c->items[first+slot],t->pixels,LS_THUMB_W,LS_THUMB_H,LS_THUMB_W,&t->info,poll,ctx);
    t->loaded=t->status!=LS_IMAGE_CANCEL;return t->status;
}
int ls_gallery_slot_status(unsigned slot){return slot<LS_GALLERY_PAGE&&thumbs[slot].loaded?thumbs[slot].status:LS_IMAGE_BAD;}
int ls_gallery_slot_loaded(unsigned slot){return slot<LS_GALLERY_PAGE&&thumbs[slot].loaded;}
const struct ls_image_info *ls_gallery_slot_info(unsigned slot){return slot<LS_GALLERY_PAGE?&thumbs[slot].info:NULL;}
const uint16_t *ls_gallery_slot_pixels(unsigned slot){
    return slot<LS_GALLERY_PAGE&&thumbs[slot].loaded&&thumbs[slot].status==LS_IMAGE_OK?thumbs[slot].pixels:NULL;
}
static void placeholder(unsigned x,unsigned y,unsigned w,unsigned h,int error){
    fill(x,y,w,h,RGB15(4,5,7));
    unsigned mx=x+w/2-10,my=y+h/2-7;
    fill(mx,my,20,14,RGB15(9,11,14));
    if(error){
        for(unsigned k=0;k<12;k++){fill(mx+4+k,my+1+k,2,2,RGB15(25,10,9));fill(mx+15-k,my+1+k,2,2,RGB15(25,10,9));}
    }else{fill(mx+4,my+4,4,4,RGB15(17,19,22));fill(mx+10,my+7,7,4,RGB15(17,19,22));}
}
const uint16_t *ls_gallery_grid(const struct ls_catalog *c,unsigned first,unsigned cursor){
    fill(0,0,SCREEN_W,SCREEN_H,RGB15(1,2,3));
    for(unsigned slot=0;slot<LS_GALLERY_PAGE;slot++){
        unsigned index=first+slot,x=(slot%3)*85+2,y=(slot/3)*64+2;
        if(index>=c->count)continue;
        const struct ls_source *item=&c->items[index];const struct thumbnail *t=&thumbs[slot];
        uint16_t border=index==cursor?RGB15(31,25,5):item->selected?RGB15(5,28,13):RGB15(9,11,13);
        fill(x-1,y-1,LS_THUMB_W+2,LS_THUMB_H+2,border);
        if(t->loaded&&t->status==LS_IMAGE_OK){
            for(unsigned row=0;row<LS_THUMB_H;row++)
                memcpy(frame+(y+row)*SCREEN_W+x,t->pixels+row*LS_THUMB_W,LS_THUMB_W*sizeof(uint16_t));
        }else placeholder(x,y,LS_THUMB_W,LS_THUMB_H,t->loaded);
        if(item->selected){
            fill(x+LS_THUMB_W-13,y+1,12,12,RGB15(2,22,8));
            for(unsigned k=0;k<4;k++)fill(x+LS_THUMB_W-11+k,y+6+k,2,2,RGB15(31,31,31));
            for(unsigned k=0;k<6;k++)fill(x+LS_THUMB_W-8+k,y+9-k,2,2,RGB15(31,31,31));
        }
    }
    return frame;
}
uint16_t *ls_gallery_preview_buffer(void){return frame;}
void ls_gallery_error_preview(void){fill(0,0,SCREEN_W,SCREEN_H,RGB15(1,2,3));placeholder(0,0,SCREEN_W,SCREEN_H,1);}
