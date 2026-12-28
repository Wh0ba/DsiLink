// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L
#include "ls_catalog.h"
#include "inbox.h"
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef HOST_TEST
#define PATH_STAT lstat
#define ONLY_READ (O_RDONLY|O_NOFOLLOW)
#else
#define PATH_STAT stat
#define ONLY_READ O_RDONLY
#endif
static int allowed_root(const char *root,int camera) {
    if(!root||!root[0]||strlen(root)>=LS_SOURCE_PATH)return 0;
#ifndef HOST_TEST
    if(camera==LS_CATALOG_CAMERA)return !strcmp(root,LS_CAMERA_ROOT);
    if(camera==LS_CATALOG_INBOX_IMAGES)return !strcmp(root,INBOX_ROOT);
    if(strncmp(root,"sd:/",4))return 0;
    /* Every entered component is a locally selected safe FAT leaf. */
    const char *p=root+4;
    while(*p){
        const char *end=strchr(p,'/');size_t n=end?(size_t)(end-p):strlen(p);
        char part[121];if(!n||n>=sizeof part)return 0;
        memcpy(part,p,n);part[n]=0;if(!inbox_safe_name(part))return 0;
        if(!end)break;
        p=end+1;
    }
#else
    (void)camera;
#endif
    return 1;
}
static int makepath(char *out,const char *root,const char *name){
    size_t len=strlen(root);int n=snprintf(out,LS_SOURCE_PATH,"%s%s%s",root,root[len-1]=='/'?"":"/",name);
    return n>0&&(size_t)n<LS_SOURCE_PATH;
}
static int jpeg(const char *path,const char *name){
    const char *ext=strrchr(name,'.');
    if(!ext||(strcasecmp(ext,".jpg")&&strcasecmp(ext,".jpeg")))return 0;
    unsigned char h[2];int fd=open(path,ONLY_READ);
    if(fd<0)return 0;
    ssize_t n=read(fd,h,2);close(fd);return n==2&&h[0]==0xff&&h[1]==0xd8;
}
static int image_suffix(const char *name){
    const char *e=strrchr(name,'.');
    return e&&(!strcasecmp(e,".jpg")||!strcasecmp(e,".jpeg")||!strcasecmp(e,".png"));
}
static int collect_dir(struct ls_catalog *c,const char *root,const char *folder,int camera){
    DIR *d=opendir(root);if(!d)return -1;
    struct dirent *ent;int failed=0;unsigned visited=0;
    for(;;){
        errno=0;ent=readdir(d);if(!ent){if(errno)failed=1;break;}
        if(++visited>4096){c->truncated=1;break;}
        if(!inbox_safe_name(ent->d_name))continue;
        char path[LS_SOURCE_PATH];struct stat st;
        if(!makepath(path,root,ent->d_name)||PATH_STAT(path,&st)){c->skipped++;continue;}
        int dir=S_ISDIR(st.st_mode);
        if(camera&&dir)continue;
        if(!dir&&(!S_ISREG(st.st_mode)||st.st_size<0||(uint64_t)st.st_size>LS_MAX_FILE||
                  (camera==LS_CATALOG_CAMERA&&!jpeg(path,ent->d_name))||
                  (camera==LS_CATALOG_INBOX_IMAGES&&!image_suffix(ent->d_name)))){c->skipped++;continue;}
        if(c->count==LS_CATALOG_MAX){c->truncated=1;break;}
        struct ls_source *s=&c->items[c->count++];
        memset(s,0,sizeof *s);strcpy(s->path,path);strcpy(s->name,ent->d_name);
        if(folder)strcpy(s->folder,folder);
        s->directory=(unsigned char)dir;s->size=dir?0:(uint32_t)st.st_size;
    }
    if(closedir(d))failed=1;
    return failed?-1:0;
}
static int cmp(const void *left,const void *right){
    const struct ls_source *a=left,*b=right;
    if(a->directory!=b->directory)return b->directory-a->directory;
    if(a->folder[0]||b->folder[0]){int n=strcasecmp(b->folder,a->folder);if(n)return n;return strcasecmp(b->name,a->name);}
    return strcasecmp(a->name,b->name);
}
int ls_catalog_scan(struct ls_catalog *c,const char *root,int camera){
    if(!c)return -1;
    c->count=c->skipped=c->truncated=0;
    if(!allowed_root(root,camera))return -1;
    struct stat st;
    if(PATH_STAT(root,&st)||!S_ISDIR(st.st_mode))return -1;
    if(camera!=LS_CATALOG_CAMERA){if(collect_dir(c,root,NULL,camera))return -1;}
    else{
        DIR *d=opendir(root);if(!d)return -1;
        unsigned visited=0;int failed=0;
        for(;;){
            errno=0;struct dirent *e=readdir(d);
            if(!e){if(errno)failed=1;break;}
            if(++visited>256){c->truncated=1;break;}
            if(!inbox_safe_name(e->d_name))continue;
            char sub[LS_SOURCE_PATH];
            if(!makepath(sub,root,e->d_name)||PATH_STAT(sub,&st)||!S_ISDIR(st.st_mode))continue;
            if(collect_dir(c,sub,e->d_name,1))c->skipped++;
            if(c->count>=LS_CATALOG_MAX){c->truncated=1;break;}
        }
        if(closedir(d)||failed)return -1;
    }
    qsort(c->items,c->count,sizeof c->items[0],cmp);return 0;
}
int ls_catalog_collect(const struct ls_catalog *c,struct ls_send_item out[LS_BATCH_MAX],unsigned *count,uint32_t *total){
    if(!c||!out||!count||!total)return -1;
    *count=0;*total=0;
    for(unsigned k=0;k<c->count;k++){
        const struct ls_source *s=&c->items[k];if(!s->selected||s->directory)continue;
        if(*count==LS_BATCH_MAX||s->size>LS_BATCH_BYTES-*total)return -1;
        struct ls_send_item *item=&out[*count];strcpy(item->path,s->path);
        unsigned duplicates=0;
        for(unsigned j=0;j<c->count;j++)if(c->items[j].selected&&!strcasecmp(s->name,c->items[j].name))duplicates++;
        if(duplicates>1){
            int n=snprintf(item->name,sizeof item->name,"%s_%s",s->folder,s->name);
            if(n<0||(size_t)n>=sizeof item->name)return -1;
        }else strcpy(item->name,s->name);
        if(!inbox_safe_name(item->name))return -1;
        for(unsigned j=0;j<*count;j++)if(!strcasecmp(item->name,out[j].name))return -1;
        item->size=s->size;*total+=s->size;(*count)++;
    }
    return *count?0:-1;
}
int ls_source_open(const struct ls_send_item *s){
    if(!s||!s->path[0]||s->size>LS_MAX_FILE||!inbox_safe_name(s->name))return -1;
#ifndef HOST_TEST
    if(strncmp(s->path,"sd:/",4)&&strncmp(s->path,LS_CAMERA_ROOT "/",sizeof(LS_CAMERA_ROOT)))return -1;
#endif
    int fd=open(s->path,ONLY_READ);if(fd<0)return -1;
    struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(uint64_t)st.st_size!=s->size){close(fd);return -1;}
    return fd;
}
