// Local loopback test harness for the exact ARM HTTP server/parser/inbox.
#define _POSIX_C_SOURCE 200809L
#include "../dsi_localsend/source/ls_server.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <openssl/rand.h>
static uint32_t now(void *ctx){
    (void)ctx;struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint32_t)((uint64_t)ts.tv_sec*1000u+(uint32_t)ts.tv_nsec/1000000);
}
static int tick(void *ctx){(void)ctx;struct timespec ts={0,500000};nanosleep(&ts,NULL);return 0;}
static int consent(void *ctx,const struct ls_batch *offer,uint32_t peer){
    (void)ctx;(void)offer;(void)peer;return getenv("REJECT")==NULL;
}
static void random_bytes(void *ctx,uint8_t *buf,size_t n){(void)ctx;if(RAND_bytes(buf,(int)n)!=1)abort();}
static void progress(void *ctx,uint32_t received,uint32_t total){(void)ctx;(void)received;(void)total;}
static void notice(void *ctx,const char *msg){(void)ctx;(void)msg;}
int main(int argc,char **argv){
    if(argc!=2)return 1;
    signal(SIGPIPE,SIG_IGN);
    static struct ls_server s;
    static const struct ls_callbacks cb={now,tick,consent,random_bytes,progress,notice,NULL,NULL};
    ls_server_init(&s,argv[1],&cb,NULL);
    int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return 2;
    struct sockaddr_in sa={0};sa.sin_family=AF_INET;sa.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(bind(fd,(struct sockaddr*)&sa,sizeof sa)||listen(fd,16))return 3;
    socklen_t n=sizeof sa;if(getsockname(fd,(struct sockaddr*)&sa,&n))return 4;
    printf("%u\n",ntohs(sa.sin_port));fflush(stdout);
    for(;;){
        fd_set set;FD_ZERO(&set);FD_SET(fd,&set);struct timeval tv={0,100000};
        ls_server_expire(&s);
        int rc=select(fd+1,&set,NULL,NULL,&tv);if(rc<=0)continue;
        struct sockaddr_in peer={0};socklen_t len=sizeof peer;
        int c=accept(fd,(struct sockaddr*)&peer,&len);if(c<0)continue;
        if(fcntl(c,F_SETFL,O_NONBLOCK)==0)ls_server_handle(&s,c,peer.sin_addr.s_addr);
        close(c);
    }
}
