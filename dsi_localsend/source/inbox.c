#define _POSIX_C_SOURCE 200809L
#include "inbox.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#ifdef HOST_TEST
#define NOFOLLOW O_NOFOLLOW
#define PATH_STAT lstat
#else
#define NOFOLLOW 0
#define PATH_STAT stat
#endif

/* Only one inbox session can be active; this static buffer avoids placing
 * 8 KiB on the DSi stack. Stage name also provides an exclusive root lock. */
static uint8_t block[8192];

static unsigned caps(unsigned c) {
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

int inbox_safe_name(const char *name) {
    if (!name) return 0;
    size_t n = strnlen(name, INBOX_MAX_NAME+1);
    if (!n || n > INBOX_MAX_NAME || name[0] == '.' || name[0] == ' ' ||
        name[n-1] == '.' || name[n-1] == ' ') return 0;
    size_t stem = n;
    for (size_t i=0;i<n;++i) {
        unsigned c = caps((unsigned char)name[i]);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == ' ' || c == '.' || c == '_' || c == '-')) return 0;
        if (c == '.' && stem == n) stem=i;
    }
    while (stem && name[stem-1]==' ') --stem;
    char prefix[5] = {0};
    if (stem <= 4) for (size_t i=0;i<stem;++i) prefix[i]=(char)caps((unsigned char)name[i]);
    return strcmp(prefix,"CON") && strcmp(prefix,"PRN") && strcmp(prefix,"AUX") &&
           strcmp(prefix,"NUL") &&
           !(stem==4 && (!memcmp(prefix,"COM",3)||!memcmp(prefix,"LPT",3)) &&
             prefix[3]>='0' && prefix[3]<='9');
}

static int ascii_equal(const char *a, const char *b) {
    while (*a && *b) if (caps((unsigned char)*a++) != caps((unsigned char)*b++)) return 0;
    return *a==*b;
}

static int no_collision(const struct inbox *s) {
    struct stat st;
    if (!PATH_STAT(s->final,&st)) return INBOX_COLLISION;
    if (errno != ENOENT) return INBOX_IO;
    /* FAT's own lookup checks short/long aliases on DSi. ASCII scan also
     * makes the host prototype case-insensitive and protects case variants. */
    DIR *d=opendir(s->root);
    if (!d) return INBOX_IO;
    int e=INBOX_OK;
    for (;;) {
        errno=0;
        struct dirent *item=readdir(d);
        if (!item) { if(errno) e=INBOX_IO; break; }
        if (ascii_equal(s->name,item->d_name)) { e=INBOX_COLLISION; break; }
    }
    if (closedir(d) && e==INBOX_OK) e=INBOX_IO;
    return e;
}

static int hash_start(inbox_hash *h) {
#ifdef HOST_TEST
    return SHA256_Init(h)==1;
#else
    mbedtls_sha256_init(h);
    return mbedtls_sha256_starts(h,0)==0;
#endif
}
static int hash_more(inbox_hash *h,const uint8_t *data,size_t n) {
#ifdef HOST_TEST
    return SHA256_Update(h,data,n)==1;
#else
    return mbedtls_sha256_update(h,data,n)==0;
#endif
}
static int hash_end(inbox_hash *h,uint8_t out[32]) {
#ifdef HOST_TEST
    return SHA256_Final(out,h)==1;
#else
    return mbedtls_sha256_finish(h,out)==0;
#endif
}
static void hash_free(inbox_hash *h) {
#ifndef HOST_TEST
    mbedtls_sha256_free(h);
#else
    (void)h;
#endif
}
static int io_error(void) { return errno==ENOSPC ? INBOX_NO_SPACE : INBOX_IO; }

void inbox_abort(struct inbox *s) {
    if (!s || !s->active) return;
    if (s->fd>=0 && close(s->fd)) s->cleanup_failed=1;
    s->fd=-1;
    if (s->hashing) hash_free(&s->hash);
    s->hashing=0;
    if (unlink(s->part)) s->cleanup_failed=1;
    s->active=0;
}
static int fail(struct inbox *s,int code) {
    inbox_abort(s);
    return s->cleanup_failed ? INBOX_CLEANUP_FAILED : code;
}

static int prepare(struct inbox *s,const char *root,const char *name,uint32_t size,uint32_t total) {
    if (!s) return INBOX_IO;
    if (s->active) return INBOX_BUSY;
    if (!inbox_safe_name(name)) return INBOX_BAD_NAME;
    if (size>INBOX_MAX_SIZE) return INBOX_BAD_SIZE;
    if (!root) return INBOX_IO;
#ifndef HOST_TEST
    if (strcmp(root,INBOX_ROOT) && strcmp(root,INBOX_ROOT "/")) return INBOX_IO;
#endif
    size_t n=strnlen(root,INBOX_PATH_CAP);
    if (!n || n>=INBOX_PATH_CAP) return INBOX_IO;
    memset(s,0,sizeof(*s));
    s->fd=-1;
    memcpy(s->root,root,n+1);
    memcpy(s->name,name,strlen(name)+1);
    const char *sep=(root[n-1]=='/') ? "" : "/";
    int written=snprintf(s->part,sizeof(s->part),"%s%s%s",root,sep,INBOX_STAGE);
    if (written<0 || (size_t)written>=sizeof(s->part)) return INBOX_IO;
    written=snprintf(s->final,sizeof(s->final),"%s%s%s",root,sep,name);
    if (written<0 || (size_t)written>=sizeof(s->final)) return INBOX_IO;

    struct stat st;
    if (PATH_STAT(root,&st) || !S_ISDIR(st.st_mode)) return INBOX_IO;
    int e=no_collision(s);
    if (e) return e;

    struct statvfs fs;
    if(statvfs(root,&fs) || !fs.f_frsize) return INBOX_IO;
    uint64_t need=(uint64_t)total+65536u;
    if ((uint64_t)fs.f_bavail < need/fs.f_frsize + !!(need%fs.f_frsize))
        return INBOX_NO_SPACE;

    if(!PATH_STAT(s->part,&st))return INBOX_BUSY;
    if(errno!=ENOENT)return INBOX_IO;
    return INBOX_OK;
}
int inbox_preflight(const char *root,const char *name,uint32_t size,uint32_t total) {
    struct inbox scratch={0};
    if(total<size)return INBOX_BAD_SIZE;
    return prepare(&scratch,root,name,size,total);
}
int inbox_start(struct inbox *s,const char *root,const char *name,
                uint32_t size,const uint8_t *expected) {
    int e=prepare(s,root,name,size,size);
    if(e)return e;
    s->fd=open(s->part,O_WRONLY|O_CREAT|O_EXCL|NOFOLLOW,0600);
    if(s->fd<0) return errno==EEXIST ? INBOX_BUSY : io_error();
    s->active=1; s->size=size;
    s->has_expected=expected!=NULL;
    if(expected) memcpy(s->expected,expected,32);
    s->hashing=1;
    if(!hash_start(&s->hash)) return fail(s,INBOX_IO);
    return INBOX_OK;
}

int inbox_append(struct inbox *s,const uint8_t *data,size_t n) {
    if(!s || !s->active || s->fd<0) return INBOX_BUSY;
    if(!data || !n || n>INBOX_MAX_CHUNK || n>s->size-s->received)
        return fail(s,INBOX_BAD_SIZE);
    size_t done=0;
    while(done<n) {
        ssize_t got=write(s->fd,data+done,n-done);
        if(got<0 && errno==EINTR) continue;
        if(got<=0) return fail(s,got==0 ? INBOX_IO : io_error());
        done+=(size_t)got;
    }
    if(!hash_more(&s->hash,data,n)) return fail(s,INBOX_IO);
    s->received+=(uint32_t)n;
    return INBOX_OK;
}

static int readback(struct inbox *s,uint8_t digest[32],int (*poll)(void *),void *ctx) {
    int fd=open(s->part,O_RDONLY|NOFOLLOW);
    if(fd<0) return INBOX_IO;
    inbox_hash h;
    int e=INBOX_OK;
    if(!hash_start(&h)) e=INBOX_IO;
    uint32_t left=s->size;
    while(!e && left) {
        if(poll && poll(ctx)) { e=INBOX_CANCELLED; break; }
        size_t n=left<sizeof(block)?left:sizeof(block);
        ssize_t got=read(fd,block,n);
        if(got<0 && errno==EINTR) continue;
        if(got<=0) { e=got==0?INBOX_BAD_SIZE:INBOX_IO; break; }
        if(!hash_more(&h,block,(size_t)got)) { e=INBOX_IO; break; }
        left-=(uint32_t)got;
    }
    if(!e) {
        ssize_t got;
        do got=read(fd,block,1); while(got<0 && errno==EINTR);
        if(got!=0) e=got<0 ? INBOX_IO : INBOX_BAD_SIZE;
        else if(!hash_end(&h,digest)) e=INBOX_IO;
    }
    hash_free(&h);
    if(close(fd)&&!e) e=INBOX_IO;
    return e;
}

int inbox_finish(struct inbox *s,int (*poll)(void *),void *ctx) {
    if(!s || !s->active || s->fd<0) return INBOX_BUSY;
    if(s->received!=s->size) return fail(s,INBOX_BAD_SIZE);
    if(poll && poll(ctx)) return fail(s,INBOX_CANCELLED);
    uint8_t wire_digest[32], disk_digest[32];
    if(!hash_end(&s->hash,wire_digest)) return fail(s,INBOX_IO);
    hash_free(&s->hash); s->hashing=0;
    if(s->has_expected && memcmp(wire_digest,s->expected,32)) return fail(s,INBOX_BAD_DIGEST);
    if(fsync(s->fd)) return fail(s,io_error());
    int closed=close(s->fd); s->fd=-1;
    if(closed) return fail(s,INBOX_IO);
    int e=readback(s,disk_digest,poll,ctx);
    if(e) return fail(s,e);
    if(memcmp(wire_digest,disk_digest,32)) return fail(s,INBOX_BAD_DIGEST);
    if(poll && poll(ctx)) return fail(s,INBOX_CANCELLED);
    e=no_collision(s);
    if(e) return fail(s,e);
#ifdef HOST_TEST
    /* Linux rename would replace an existing file. link() publishes only a
     * new name. The root is trusted, dedicated and single-writer. */
    if(link(s->part,s->final)) return fail(s,errno==EEXIST ? INBOX_COLLISION : io_error());
    s->active=0;
    int rootfd=open(s->root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(rootfd<0) return INBOX_COMMIT_UNCERTAIN;
    int synced=fsync(rootfd);
    if(synced) { close(rootfd); return INBOX_COMMIT_UNCERTAIN; }
    if(unlink(s->part) || fsync(rootfd)) { close(rootfd); return INBOX_COMMIT_UNCERTAIN; }
    if(close(rootfd)) return INBOX_COMMIT_UNCERTAIN;
#else
    /* BlocksDS libnds fat_rename calls FatFs f_rename directly; pre-check
     * and sole-writer policy are mandatory. Real FAT power-loss/alias
     * semantics are not proven here. No replace or backup mode exists. */
    if(rename(s->part,s->final)) {
        e=errno==EEXIST ? INBOX_COLLISION : INBOX_COMMIT_UNCERTAIN;
        if(e==INBOX_COMMIT_UNCERTAIN) { s->active=0; return e; }
        return fail(s,e);
    }
    s->active=0;
#endif
    return INBOX_OK;
}
