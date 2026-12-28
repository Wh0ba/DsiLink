#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#ifdef HOST_TEST
#include <openssl/sha.h>
#define ROOT "./"
#else
#include <mbedtls/sha256.h>
#define ROOT "sd:/DSiLink/"
#endif
#define TOTAL 24576
#define BLOCK 8192
static unsigned char block[BLOCK];
extern int progress(unsigned done);
static int exact(int fd, unsigned char *buf, unsigned len, int out) {
    while (len) {
        int n = out ? send(fd,buf,len,0) : recv(fd,buf,len,0);
        if (n<=0) return -1;
        buf+=n;
        len-=n;
    }
    return 0;
}
static unsigned get32(unsigned char *p) {
    return ((uint32_t)p[0]<<24)|(p[1]<<16)|(p[2]<<8)|p[3];
}
static void put32(unsigned char *p,unsigned v) {
    for(int i=3;i>=0;i--){p[i]=v;v>>=8;}
}
static int reply(int fd,unsigned char *h,int code,unsigned char *data,unsigned n){
    h[4]=code;
    put32(h+16,n);
    return exact(fd,h,20,1)||exact(fd,data,n,1);
}
// Validate all bytes again on readback before returning any data to the peer.
static int readback(const char *path,unsigned char *digest) {
    FILE *f=fopen(path,"rb");
    if(!f) return 4;
#ifdef HOST_TEST
    SHA256_CTX ctx;
    SHA256_Init(&ctx);
#else
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    if(mbedtls_sha256_starts(&ctx,0)){fclose(f);return 4;}
#endif
    int err=0;
    for(unsigned off=0;off<TOTAL && !err;off+=BLOCK){
        if(fread(block,1,BLOCK,f)!=BLOCK){err=4;break;}
        for(unsigned i=0;i<BLOCK;i++)
            if(block[i]!=(off+i)%251){err=5;break;}
#ifdef HOST_TEST
        SHA256_Update(&ctx,block,BLOCK);
#else
        if(mbedtls_sha256_update(&ctx,block,BLOCK)) err=4;
#endif
    }
    if(fgetc(f)!=EOF || ferror(f)) err=4;
    if(fclose(f)) err=4;
#ifdef HOST_TEST
    SHA256_Final(digest,&ctx);
#else
    if(mbedtls_sha256_finish(&ctx,digest)) err=4;
    mbedtls_sha256_free(&ctx);
#endif
    return err;
}
int probe(int fd) {
    unsigned char h[20],digest[32],expected[32];
    unsigned id=0,done=0;
    char part[64],final[64];
    int file=-1;
    int err=1,owned=0;
    for(unsigned seq=1;seq<=5;seq++){
        err=1;
        if(exact(fd,h,20,0)) goto end;
        unsigned len=get32(h+16);
        if(seq==1) id=get32(h+8);
        err=2;
        if(memcmp(h,"DL01",4)||h[5]||h[6]||h[7]!=seq||!id||get32(h+8)!=id||
           get32(h+12)!=done||
           h[4]!=(seq==1?1:seq==5?3:2)||len!=(seq==1?0:seq==5?32:BLOCK)) goto reject;
        if(seq==1){
            struct statvfs fs;
            struct stat st;
            snprintf(part,sizeof part,ROOT "%08x.tmp",id);
            snprintf(final,sizeof final,ROOT "%08x.bin",id);
            if(!stat(final,&st)||errno!=ENOENT||!stat(part,&st)||errno!=ENOENT){err=3;goto reject;}
            if(statvfs(ROOT,&fs)||(uint64_t)fs.f_bavail*fs.f_frsize<TOTAL+65536){err=6;goto reject;}
            file=open(part,O_WRONLY|O_CREAT|O_TRUNC|O_EXCL,0600);
            if(file<0){err=4;goto reject;}
            owned=1;
        } else if(seq<5){
            err=1;
            if(exact(fd,block,BLOCK,0)) goto end;
            for(unsigned i=0;i<BLOCK;i++)
                if(block[i]!=(done+i)%251){err=5;goto reject;}
            if(write(file,block,BLOCK)!=BLOCK){err=4;goto reject;}
            done+=BLOCK;
            if(progress(done)){err=7;goto reject;}
        } else {
            err=1;
            if(exact(fd,expected,32,0)) goto end;
            int failed=close(file);
            file=-1;
            if(failed){err=4;goto reject;}
            err=readback(part,digest);
            if(err) goto reject;
            if(memcmp(digest,expected,32)){err=5;goto reject;}
            struct stat st;
            if(!stat(final,&st)||errno!=ENOENT||rename(part,final)){err=4;goto reject;}
            owned=0;
        }
        put32(h+12,done);
        err=1;
        if(reply(fd,h,128,digest,seq==5?32:0)) goto end;
    }
    // Only the just-committed synthetic file can be returned.
    file=open(final,O_RDONLY);
    if(file<0) return 4;
    for(unsigned seq=6;seq<=8;seq++){
        err=1;
        if(exact(fd,h,20,0)) goto end;
        unsigned off=(seq-6)*BLOCK;
        err=2;
        if(memcmp(h,"DL01",4)||h[4]!=4||h[5]||h[6]||h[7]!=seq||
           get32(h+8)!=id||get32(h+12)!=off||get32(h+16)) goto reject;
        err=4;
        if(read(file,block,BLOCK)!=BLOCK) goto reject;
        for(unsigned i=0;i<BLOCK;i++)
            if(block[i]!=(off+i)%251){err=5;goto reject;}
        put32(h+12,off+BLOCK);
        err=1;
        if(reply(fd,h,128,block,BLOCK)) goto end;
    }
    close(file);
    return 0;
reject:
    reply(fd,h,128+err,NULL,0);
end:
    if(file>=0) close(file);
    if(owned) remove(part);
    return err;
}
