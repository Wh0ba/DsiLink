// Host harness exercises exact native client and directory catalog.
#define _POSIX_C_SOURCE 200809L
#include "../dsi_localsend/source/ls_client.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <signal.h>
#include <string.h>
static uint32_t ms(void *ctx){(void)ctx;struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint32_t)((uint64_t)t.tv_sec*1000u+t.tv_nsec/1000000u);}
static int poll_ui(void *ctx){(void)ctx;struct timespec t={0,250000};nanosleep(&t,NULL);return 0;}
static void note(void *ctx,const char *s){(void)ctx;fprintf(stderr,"%s\n",s);}
static void progress(void *ctx,const char *name,unsigned i,unsigned count,uint32_t done,uint32_t size){(void)ctx;(void)name;(void)i;(void)count;(void)done;(void)size;}
static const char identity[]="{\"alias\":\"DSi Link HTTP\",\"version\":\"2.2\",\"deviceModel\":\"Nintendo DSi\",\"deviceType\":\"headless\",\"fingerprint\":\"fixture-dsi\",\"port\":53317,\"protocol\":\"http\",\"download\":false}";
int main(int argc,char **argv){
    if(argc!=4)return 2;
    int camera=atoi(argv[2]),port=atoi(argv[3]);
    signal(SIGPIPE,SIG_IGN);
    static struct ls_catalog c;
    static struct ls_send_item items[LS_BATCH_MAX];
    if(ls_catalog_scan(&c,argv[1],camera))return 3;
    for(unsigned i=0;i<c.count;i++)if(!c.items[i].directory)c.items[i].selected=1;
    unsigned count=0;uint32_t total=0;
    if(ls_catalog_collect(&c,items,&count,&total))return 4;
    static const struct ls_sender_callbacks cb={ms,poll_ui,note,progress};
    struct ls_peer peer;
    if(ls_client_register(htonl(INADDR_LOOPBACK),(uint16_t)port,identity,&cb,NULL,&peer)){puts("register failed");return 5;}
    struct ls_send_result r;
    int rc=ls_client_send(htonl(INADDR_LOOPBACK),(uint16_t)port,identity,items,count,&cb,NULL,&r);
    printf("count=%u accepted=%u sent=%u skipped=%u http=%d rc=%d %s\n",count,r.accepted,r.sent,r.skipped,r.http_status,rc,r.message);
    return rc?6:0;
}
