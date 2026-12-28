// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L
#include "ls_image.h"
#include "vendor/tjpgd.h"
#include "vendor/lodepng.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <errno.h>
#include <stdint.h>

static _Alignas(8) unsigned char jpeg_pool[65536];
struct render_state {
    int fd;
    uint32_t size,pos;
    uint16_t *out;
    unsigned width,height,stride,dx,dy,dw,dh,sw,sh;
    int (*poll)(void *);
    void *ctx;
    unsigned mcu_count;
    int cancelled,invalid_rect;
};
static int stopped(struct render_state *s){if(s->poll&&s->poll(s->ctx)){s->cancelled=1;return 1;}return 0;}
static size_t src_read(struct render_state *s,void *out,size_t n){
    if(n>s->size-s->pos)n=s->size-s->pos;
    if(!out){
        if(lseek(s->fd,(off_t)n,SEEK_CUR)<0)return 0;
        s->pos+=(uint32_t)n;return n;
    }
    size_t done=0;
    while(done<n){
        ssize_t r=read(s->fd,(unsigned char*)out+done,n-done);
        if(r<0&&errno==EINTR)continue;
        if(r<=0)break;
        done+=(size_t)r;
    }
    s->pos+=(uint32_t)done;return done;
}
static size_t jpeg_input(JDEC *j,uint8_t *out,size_t n){
    struct render_state *s=j->device;
    if(stopped(s))return 0;
    return src_read(s,out,n);
}
static void fit(struct render_state *s,unsigned w,unsigned h){
    s->sw=w;s->sh=h;
    if((uint32_t)w*s->height>(uint32_t)h*s->width){
        s->dw=s->width;s->dh=(uint32_t)h*s->dw/w;
    }else{
        s->dh=s->height;s->dw=(uint32_t)w*s->dh/h;
    }
    if(!s->dw)s->dw=1;
    if(!s->dh)s->dh=1;
    s->dx=(s->width-s->dw)/2;s->dy=(s->height-s->dh)/2;
}
static unsigned divceil(unsigned n,unsigned d){return (n+d-1)/d;}
/* Map the already decoded (potentially IDCT-scaled) MCU onto the destination
 * using integer nearest-neighbor selection; no full-size JPEG framebuffer. */
static int jpeg_output(JDEC *j,void *pixels,JRECT *r){
    struct render_state *s=j->device;
    if((++s->mcu_count&255u)==0 && stopped(s))return 0;
    if(r->left>r->right||r->top>r->bottom||r->right>=s->sw||r->bottom>=s->sh){
        s->invalid_rect=1;return 0;
    }
    unsigned x0=divceil((unsigned)r->left*s->dw,s->sw);
    unsigned x1=divceil(((unsigned)r->right+1)*s->dw,s->sw);
    unsigned y0=divceil((unsigned)r->top*s->dh,s->sh);
    unsigned y1=divceil(((unsigned)r->bottom+1)*s->dh,s->sh);
    const uint16_t *p=pixels;
    unsigned stride=r->right-r->left+1;
    for(unsigned y=y0;y<y1;y++){
        unsigned sy=y*s->sh/s->dh-r->top;
        uint16_t *dst=s->out+(s->dy+y)*s->stride+s->dx;
        for(unsigned x=x0;x<x1;x++){
            unsigned sx=x*s->sw/s->dw-r->left;
            dst[x]=p[sy*stride+sx]|0x8000u;
        }
    }
    return 1;
}
static int jpeg_render(struct render_state *s,struct ls_image_info *info){
    JDEC j;JRESULT r=jd_prepare(&j,jpeg_input,jpeg_pool,sizeof jpeg_pool,s);
    if(r!=JDR_OK)return s->cancelled?LS_IMAGE_CANCEL:r==JDR_FMT3?LS_IMAGE_UNSUPPORTED:LS_IMAGE_BAD;
    if(!j.width||!j.height||j.width>8192||j.height>8192||(uint32_t)j.width*j.height>LS_JPEG_MAX_PIXELS)return LS_IMAGE_LIMIT;
    info->width=j.width;info->height=j.height;info->png=0;
    fit(s,j.width,j.height);
    unsigned scale=0;
    while(scale<3&&((unsigned)j.width>>(scale+1))>=s->dw&&((unsigned)j.height>>(scale+1))>=s->dh)scale++;
    /* Preserve aspect ratio from original dimensions; use scaled pixel extent
     * reported by TJpgDec (floor division) for the sampling coordinates. */
    s->sw=j.width>>scale;s->sh=j.height>>scale;
    if(!s->sw||!s->sh)return LS_IMAGE_BAD;
    r=jd_decomp(&j,jpeg_output,(uint8_t)scale);
    if(s->cancelled)return LS_IMAGE_CANCEL;
    if(r!=JDR_OK||s->invalid_rect)return LS_IMAGE_BAD;
    return LS_IMAGE_OK;
}
/* LodePNG uses these custom allocators. Account for active heap including
 * headers, cap every request and cumulative allocation. Single decoder only. */
union png_header { size_t bytes;max_align_t align; };
static size_t png_used;
static int png_limited;
void *lodepng_malloc(size_t n){
    if(!n)n=1;
    if(n>LS_PNG_HEAP-sizeof(union png_header)||png_used>LS_PNG_HEAP-n-sizeof(union png_header)){png_limited=1;return NULL;}
    union png_header *p=malloc(sizeof *p+n);
    if(!p){png_limited=1;return NULL;}
    p->bytes=n;png_used+=n+sizeof *p;return p+1;
}
void lodepng_free(void *ptr){
    if(!ptr)return;
    union png_header *p=(union png_header*)ptr-1;png_used-=p->bytes+sizeof *p;free(p);
}
void *lodepng_realloc(void *ptr,size_t n){
    if(!ptr)return lodepng_malloc(n);
    if(!n)n=1;
    union png_header *p=(union png_header*)ptr-1;
    size_t old=p->bytes;
    if(n>LS_PNG_HEAP-sizeof *p||png_used-old>LS_PNG_HEAP-n){png_limited=1;return NULL;}
    p=realloc(p,sizeof *p+n);
    if(!p){png_limited=1;return NULL;}
    p->bytes=n;png_used=png_used-old+n;return p+1;
}
static int png_render(struct render_state *s,struct ls_image_info *info){
    if(s->size>LS_PNG_MAX_FILE)return LS_IMAGE_LIMIT;
    unsigned char *compressed=malloc(s->size);
    if(!compressed)return LS_IMAGE_LIMIT;
    if(src_read(s,compressed,s->size)!=s->size){free(compressed);return LS_IMAGE_BAD;}
    if(stopped(s)){free(compressed);return LS_IMAGE_CANCEL;}
    LodePNGState state;lodepng_state_init(&state);
    unsigned w=0,h=0,error=lodepng_inspect(&w,&h,&state,compressed,s->size);
    unsigned char *pixels=NULL;
    int rc=LS_IMAGE_BAD;
    if(error)goto end;
    if(!w||!h||w>4096||h>4096||w>LS_PNG_MAX_PIXELS/h){rc=LS_IMAGE_LIMIT;goto end;}
    info->width=w;info->height=h;info->png=1;
    /* Reduces decompressor expansion, including malformed IDAT input. The
     * independent allocator imposes the stricter total memory budget. */
    state.decoder.zlibsettings.max_output_size=LS_PNG_HEAP;
    state.info_raw.colortype=LCT_RGBA;state.info_raw.bitdepth=8;
    error=lodepng_decode(&pixels,&w,&h,&state,compressed,s->size);
    if(error||!pixels){rc=png_limited?LS_IMAGE_LIMIT:LS_IMAGE_BAD;goto end;}
    if(!w||!h||w!=info->width||h!=info->height)goto end;
    fit(s,w,h);
    for(unsigned y=0;y<s->dh;y++){
        if((y&15u)==0&&stopped(s)){rc=LS_IMAGE_CANCEL;goto end;}
        const unsigned char *row=pixels+((size_t)(y*h/s->dh)*w)*4;
        uint16_t *dst=s->out+(s->dy+y)*s->stride+s->dx;
        for(unsigned x=0;x<s->dw;x++){
            const unsigned char *p=row+(x*w/s->dw)*4;
            unsigned a=p[3];
            unsigned r=(p[0]*a+127)/255,g=(p[1]*a+127)/255,b=(p[2]*a+127)/255;
            dst[x]=0x8000u|(r>>3)|((g>>3)<<5)|((b>>3)<<10);
        }
    }
    rc=LS_IMAGE_OK;
end:
    lodepng_free(pixels);lodepng_state_cleanup(&state);free(compressed);
    return rc;
}
int ls_image_name(const char *name){
    const char *e=name?strrchr(name,'.'):NULL;
    return e&&(!strcasecmp(e,".jpg")||!strcasecmp(e,".jpeg")||!strcasecmp(e,".png"));
}
int ls_image_render(const struct ls_source *f,uint16_t *out,unsigned w,unsigned h,unsigned stride,
                    struct ls_image_info *info,int (*poll)(void *),void *ctx){
    if(!f||!out||!info||!w||!h||w>256||h>192||stride<w||stride>256)return LS_IMAGE_BAD;
    memset(info,0,sizeof *info);
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++)out[y*stride+x]=0x8000;
    if(f->directory||!ls_image_name(f->name))return LS_IMAGE_UNSUPPORTED;
    struct ls_send_item item;memcpy(item.path,f->path,sizeof item.path);memcpy(item.name,f->name,sizeof item.name);item.size=f->size;
    int fd=ls_source_open(&item);
    if(fd<0)return LS_IMAGE_OPEN;
    struct render_state s={.fd=fd,.size=f->size,.out=out,.width=w,.height=h,.stride=stride,.poll=poll,.ctx=ctx};
    unsigned char sig[8];static const unsigned char png_sig[]={137,80,78,71,13,10,26,10};
    int rc=LS_IMAGE_BAD;
    if(src_read(&s,sig,sizeof sig)==sizeof sig&&lseek(fd,0,SEEK_SET)==0){
        s.pos=0;png_limited=0;
        if(sig[0]==255&&sig[1]==216)rc=jpeg_render(&s,info);
        else if(!memcmp(sig,png_sig,sizeof sig))rc=png_render(&s,info);
        else rc=LS_IMAGE_UNSUPPORTED;
    }
    close(fd);
    if(rc!=LS_IMAGE_OK)for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++)out[y*stride+x]=0x8000;
    return rc;
}
const char *ls_image_error(int code){
    switch(code){case LS_IMAGE_OK:return "Ready";case LS_IMAGE_OPEN:return "File unavailable";
        case LS_IMAGE_UNSUPPORTED:return "Unsupported image format";case LS_IMAGE_LIMIT:return "Image exceeds preview limits";
        case LS_IMAGE_CANCEL:return "Preview cancelled";default:return "Invalid or damaged image";}
}
