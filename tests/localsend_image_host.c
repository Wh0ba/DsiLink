// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L
#include "../dsi_localsend/source/ls_gallery.h"
#include "../dsi_localsend/source/ls_gallery_ui.h"
#include "../dsi_localsend/source/ls_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <stdint.h>
static int load(const char *path,struct ls_source *f){
    struct stat st;if(stat(path,&st)||st.st_size<0||st.st_size>LS_MAX_FILE||strlen(path)>=sizeof f->path)return -1;
    const char *leaf=strrchr(path,'/');leaf=leaf?leaf+1:path;
    if(strlen(leaf)>=sizeof f->name)return -1;
    memset(f,0,sizeof *f);strcpy(f->path,path);strcpy(f->name,leaf);f->size=st.st_size;return 0;
}
static uint16_t guarded[256*192+32];
static int write_frame(const char *path,const uint16_t *pixels){
    FILE *out=fopen(path,"wb");if(!out)return 4;
    int ok=fwrite(pixels,sizeof(uint16_t),256*192,out)==256*192;
    if(fclose(out))ok=0;
    return ok?0:5;
}
static int touch_checks(void){
    unsigned slot;
    // All six visible tiles, inactive slots, gutters, page arrows, and
    // distinct camera/inbox footer actions. No touch means no send action.
    for(unsigned i=0;i<6;i++){
        int x=4+(int)(i%3u)*84,y=29+(int)(i/3u)*63;
        if(ls_gallery_ui_hit(1,6,x,y,&slot)!=LS_GALLERY_FOCUS||slot!=i)return 12;
        if(ls_gallery_ui_hit(1,i,x,y,&slot)!=LS_GALLERY_NONE)return 13;
    }
    if(ls_gallery_ui_hit(1,6,85,29,&slot)!=LS_GALLERY_NONE||
       ls_gallery_ui_hit(1,6,95,90,&slot)!=LS_GALLERY_NONE||
       ls_gallery_ui_hit(1,6,-1,5,&slot)!=LS_GALLERY_NONE||
       ls_gallery_ui_hit(1,6,255,191,&slot)!=LS_GALLERY_NONE)return 14;
    if(ls_gallery_ui_hit(1,6,168,12,&slot)!=LS_GALLERY_PAGE_PREV||
       ls_gallery_ui_hit(0,6,240,12,&slot)!=LS_GALLERY_PAGE_NEXT||
       ls_gallery_ui_hit(1,6,21,170,&slot)!=LS_GALLERY_BACK||
       ls_gallery_ui_hit(1,6,83,170,&slot)!=LS_GALLERY_MARK||
       ls_gallery_ui_hit(1,6,146,170,&slot)!=LS_GALLERY_MARK_PAGE||
       ls_gallery_ui_hit(1,6,214,170,&slot)!=LS_GALLERY_SEND||
       ls_gallery_ui_hit(0,6,45,170,&slot)!=LS_GALLERY_BACK||
       ls_gallery_ui_hit(0,6,122,170,&slot)!=LS_GALLERY_PREV||
       ls_gallery_ui_hit(0,6,211,170,&slot)!=LS_GALLERY_NEXT)return 15;
    return 0;
}
int main(int argc,char **argv){
    if(argc<4)return 2;
    if(!strcmp(argv[1],"modern-grid")){
        if(argc!=5)return 2;
        int check=touch_checks();if(check)return check;
        static struct ls_catalog catalog;
        if(ls_catalog_scan(&catalog,argv[2],LS_CATALOG_INBOX_IMAGES)||catalog.count<2)return 3;
        ls_gallery_reset();
        for(unsigned j=0;j<catalog.count&&j<LS_GALLERY_MODERN_PAGE;j++)
            ls_gallery_slot_load(&catalog,0,j,NULL,NULL);
        catalog.items[1].selected=1;
        struct ls_image_info info;
        ls_ui_init();
        if(ls_image_render(&catalog.items[0],ls_ui_pixels(LS_UI_TOP),256,192,256,&info,NULL,NULL))return 6;
        ls_gallery_ui_bottom(&catalog,0,0,1,1,catalog.items[1].size,0,LS_IMAGE_OK,&info);
        int rc=write_frame(argv[3],ls_ui_pixels(LS_UI_BOTTOM));
        if(!rc)rc=write_frame(argv[4],ls_ui_pixels(LS_UI_TOP));
        printf("count=%u touch=OK\n",catalog.count);
        return rc;
    }
    if(!strcmp(argv[1],"grid")){
        static struct ls_catalog catalog;
        if(ls_catalog_scan(&catalog,argv[2],LS_CATALOG_INBOX_IMAGES))return 3;
        ls_gallery_reset();
        for(unsigned j=0;j<catalog.count&&j<LS_GALLERY_PAGE;j++){
            ls_gallery_slot_load(&catalog,0,j,NULL,NULL);
        }
        if(catalog.count>1)catalog.items[1].selected=1;
        const uint16_t *p=ls_gallery_grid(&catalog,0,0);
        FILE *out=fopen(argv[3],"wb");if(!out)return 4;
        if(fwrite(p,sizeof(uint16_t),256*192,out)!=256*192)return 5;
        fclose(out);
        printf("count=%u\n",catalog.count);return 0;
    }
    if(argc!=6)return 2;
    struct ls_source f;
    if(load(argv[1],&f))return 3;
    unsigned w=atoi(argv[2]),h=atoi(argv[3]);
    if(!w||!h||w>256||h>192)return 4;
    for(unsigned j=0;j<256*192+32;j++)guarded[j]=0x4321;
    struct ls_image_info info;
    int status=ls_image_render(&f,guarded+16,w,h,w,&info,NULL,NULL);
    for(unsigned j=0;j<16;j++)if(guarded[j]!=0x4321)return 8;
    for(unsigned j=16+w*h;j<256*192+32;j++)if(guarded[j]!=0x4321)return 8;
    printf("status=%d size=%ux%u png=%d\n",status,info.width,info.height,info.png);
    if(!strcmp(argv[5],"strict")&&status)return 6;
    FILE *out=fopen(argv[4],"wb");if(!out)return 4;
    if(fwrite(guarded+16,sizeof(uint16_t),w*h,out)!=w*h)return 5;
    fclose(out);return 0;
}
