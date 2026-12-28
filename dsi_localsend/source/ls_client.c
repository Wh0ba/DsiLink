// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L
#include "ls_client.h"
#include "inbox.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <stdint.h>
#ifdef HOST_TEST
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif
#define BUF 8192u
#define WAIT 120000u
#define TRANSFER 900000u
#define PREFIX "/api/localsend/v2/"
struct client { uint32_t ip;uint16_t port;const struct ls_sender_callbacks *cb;void *ctx; };
struct response { unsigned char buf[4096];size_t pos,used;int fd; };
static unsigned char block[BUF];
static char json[LS_JSON_MAX+1],reply[LS_JSON_MAX+1];
static char ids[LS_BATCH_MAX][97],hashes[LS_BATCH_MAX][65];
static int expired(struct client *c,uint32_t end){return (int32_t)(c->cb->now_ms(c->ctx)-end)>=0;}
static uint32_t deadline(struct client *c,uint32_t ms){return c->cb->now_ms(c->ctx)+ms;}
static int stop(struct client *c){return c->cb->poll(c->ctx);}
static int transient(void){return errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR;}
static void status(struct client *c,const char *msg){if(c->cb->status)c->cb->status(c->ctx,msg);}
static void progress(struct client *c,const char *name,unsigned index,unsigned count,uint32_t done,uint32_t size){
    if(c->cb->progress)c->cb->progress(c->ctx,name,index,count,done,size);
}
static int local_ip(uint32_t ip){
    uint32_t n=ntohl(ip);
#ifdef HOST_TEST
    if((n>>24)==127)return 1;
#endif
    return (n>>24)==10||(n>>20)==0xac1||(n>>16)==0xc0a8;
}
static int connect_peer(struct client *c){
    if(!local_ip(c->ip)||!c->port)return -1;
    int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return -1;
    int one=1;
    if(ioctl(fd,FIONBIO,(char*)&one)){close(fd);return -1;}
    struct sockaddr_in sa={0};sa.sin_family=AF_INET;sa.sin_port=htons(c->port);sa.sin_addr.s_addr=c->ip;
    if(!connect(fd,(struct sockaddr*)&sa,sizeof sa))return fd;
    if(errno!=EINPROGRESS&&errno!=EALREADY&&!transient()){close(fd);return -1;}
    uint32_t end=deadline(c,12000u);
    while(!expired(c,end)&&!stop(c)){
        struct pollfd p={.fd=fd,.events=POLLOUT};
        int rc=poll(&p,1,0);
        if(rc<0&&!transient())break;
        if(rc>0&&(p.revents&(POLLOUT|POLLERR|POLLHUP|POLLNVAL))){
            int e=0;socklen_t len=sizeof e;
            if((p.revents&POLLOUT)&&!getsockopt(fd,SOL_SOCKET,SO_ERROR,&e,&len)&&!e)return fd;
            break;
        }
    }
    close(fd);return -1;
}
static int write_all(struct client *c,int fd,const void *data,size_t n,uint32_t end){
    const unsigned char *p=data;uint32_t idle=deadline(c,15000);
    while(n){
        if(stop(c)||expired(c,end)||expired(c,idle))return -1;
        ssize_t rc=send(fd,p,n,SEND_FLAGS);
        if(rc>0){p+=rc;n-=(size_t)rc;idle=deadline(c,15000);continue;}
        if(rc==0||!transient())return -1;
    }
    return 0;
}
static int request_head(struct client *c,int fd,const char *path,const char *type,uint32_t size,uint32_t end){
    char header[768],ip[INET_ADDRSTRLEN];struct in_addr a={.s_addr=c->ip};
    if(!inet_ntop(AF_INET,&a,ip,sizeof ip))return -1;
    int n=snprintf(header,sizeof header,"POST " PREFIX "%s HTTP/1.1\r\nHost: %s:%u\r\nContent-Type: %s\r\nContent-Length: %lu\r\nConnection: close\r\nUser-Agent: DSiLink/0.5.1\r\n\r\n",path,ip,c->port,type,(unsigned long)size);
    return n>0&&(size_t)n<sizeof header?write_all(c,fd,header,(size_t)n,end):-1;
}
/* bounded buffered response reader, 0=EOF, negative=network failure */
static int take(struct client *c,struct response *r,unsigned char *out,size_t max,uint32_t end){
    if(!max)return 0;
    while(r->pos==r->used){
        if(stop(c)||expired(c,end))return -1;
        ssize_t n=recv(r->fd,r->buf,sizeof r->buf,0);
        if(n==0)return 0;
        if(n<0){if(transient())continue;return -1;}
        r->pos=0;r->used=(size_t)n;
    }
    size_t n=r->used-r->pos;if(n>max)n=max;
    memcpy(out,r->buf+r->pos,n);r->pos+=n;return (int)n;
}
static int exact(struct client *c,struct response *r,void *data,size_t n,uint32_t end){
    unsigned char *p=data;
    while(n){int k=take(c,r,p,n,end);if(k<=0)return -1;p+=k;n-=(size_t)k;}
    return 0;
}
static int line(struct client *c,struct response *r,char *out,size_t cap,uint32_t end){
    size_t n=0;
    while(n+1<cap){
        unsigned char ch;if(exact(c,r,&ch,1,end))return -1;
        if(ch=='\r'){if(exact(c,r,&ch,1,end)||ch!='\n')return -1;out[n]=0;return 0;}
        if((ch<32&&ch!='\t')||ch==127)return -1;
        out[n++]=(char)ch;
    }
    return -1;
}
static int number(const char *s,unsigned base,uint32_t *out){
    unsigned count=0;uint32_t v=0;
    for(;*s;s++){
        unsigned ch=(unsigned char)*s,d;
        if(base==16&&ch==';')break;
        if(ch>='0'&&ch<='9')d=ch-'0';
        else if(ch>='A'&&ch<='F')d=ch-'A'+10;
        else if(ch>='a'&&ch<='f')d=ch-'a'+10;
        else return -1;
        if(d>=base||v>(UINT32_MAX-d)/base)return -1;
        v=v*base+d;count++;
    }
    if(!count)return -1;
    *out=v;return 0;
}
static int response_read(struct client *c,int fd,char *out,size_t cap,uint32_t timeout,int *http,size_t *length){
    struct response r={.fd=fd};char l[1024];uint32_t end=deadline(c,timeout),len=0;
    int have=0,chunked=0;unsigned fields=0;size_t head_bytes=0,used=0;
    *http=0;*length=0;if(cap)out[0]=0;
    if(line(c,&r,l,sizeof l,end)||strlen(l)<12||(strncmp(l,"HTTP/1.1 ",9)&&strncmp(l,"HTTP/1.0 ",9)))return -1;
    if(l[9]<'1'||l[9]>'5'||l[10]<'0'||l[10]>'9'||l[11]<'0'||l[11]>'9'||(l[12]&&l[12]!=' '))return -1;
    *http=(l[9]-'0')*100+(l[10]-'0')*10+l[11]-'0';
    for(;;){
        if(line(c,&r,l,sizeof l,end))return -1;
        if(!l[0])break;
        head_bytes+=strlen(l);if(++fields>64||head_bytes>8192)return -1;
        char *colon=strchr(l,':');if(!colon)return -1;*colon++=0;
        while(*colon==' '||*colon=='\t')colon++;
        char *tail=colon+strlen(colon);while(tail>colon&&(tail[-1]==' '||tail[-1]=='\t'))*--tail=0;
        if(!strcasecmp(l,"Content-Length")){if(have||number(colon,10,&len))return -1;have=1;}
        else if(!strcasecmp(l,"Transfer-Encoding")){if(chunked||strcasecmp(colon,"chunked"))return -1;chunked=1;}
        else if(!strcasecmp(l,"Content-Encoding")&&strcasecmp(colon,"identity"))return -1;
    }
    if(have&&chunked)return -1;
    if(*http==204||*http==304){return 0;}
    if(*http<200)return -1;
    if(!cap)return -1;
    if(have){if(len>=cap||exact(c,&r,out,len,end))return -1;used=len;}
    else if(chunked){
        unsigned chunks=0;
        for(;;){
            if(++chunks>8192||line(c,&r,l,sizeof l,end)||number(l,16,&len)||len>cap-1-used)return -1;
            if(!len){
                unsigned trailers=0;
                do{if(line(c,&r,l,sizeof l,end)||++trailers>17)return -1;}while(l[0]);
                break;
            }
            if(exact(c,&r,out+used,len,end))return -1;
            used+=len;char crlf[2];if(exact(c,&r,crlf,2,end)||memcmp(crlf,"\r\n",2))return -1;
        }
    }else{
        for(;;){
            unsigned char x;int n=take(c,&r,&x,1,end);if(n<0)return -1;if(!n)break;
            if(used==cap-1)return -1;
            out[used++]=(char)x;
        }
    }
    out[used]=0;*length=used;return 0;
}
static int post(struct client *c,const char *route,const char *body,int *http,size_t *n){
    int fd=connect_peer(c);if(fd<0)return -1;
    uint32_t end=deadline(c,30000);size_t len=strlen(body);
    int rc=request_head(c,fd,route,"application/json",(uint32_t)len,end);
    if(!rc&&len)rc=write_all(c,fd,body,len,end);
    if(!rc)rc=response_read(c,fd,reply,sizeof reply,WAIT,http,n);
    close(fd);return rc;
}
#ifdef HOST_TEST
static int hash_init(inbox_hash *h){return SHA256_Init(h)!=1;}
static int hash_add(inbox_hash *h,const void *d,size_t n){return SHA256_Update(h,d,n)!=1;}
static int hash_finish(inbox_hash *h,unsigned char *d){return SHA256_Final(d,h)!=1;}
static void hash_free(inbox_hash *h){(void)h;}
#else
static int hash_init(inbox_hash *h){mbedtls_sha256_init(h);return mbedtls_sha256_starts(h,0);}
static int hash_add(inbox_hash *h,const void *d,size_t n){return mbedtls_sha256_update(h,d,n);}
static int hash_finish(inbox_hash *h,unsigned char *d){return mbedtls_sha256_finish(h,d);}
static void hash_free(inbox_hash *h){mbedtls_sha256_free(h);}
#endif
static int digest_file(struct client *c,const struct ls_send_item *item,unsigned index,unsigned count,char hex[65]){
    int fd=ls_source_open(item);if(fd<0)return -1;
    inbox_hash hash;int rc=hash_init(&hash);uint32_t done=0;
    while(!rc&&done<item->size){
        if(stop(c)){rc=-1;break;}
        size_t n=item->size-done;if(n>sizeof block)n=sizeof block;
        ssize_t k=read(fd,block,n);if(k<0&&errno==EINTR)continue;
        if(k<=0||hash_add(&hash,block,(size_t)k)){rc=-1;break;}
        done+=(uint32_t)k;progress(c,item->name,index,count,done,item->size);
    }
    unsigned char digest[32];unsigned char extra;
    if(!rc&&(read(fd,&extra,1)!=0||hash_finish(&hash,digest)))rc=-1;
    hash_free(&hash);
    if(close(fd))rc=-1;
    if(!rc){static const char h[]="0123456789abcdef";for(unsigned j=0;j<32;j++){hex[2*j]=h[digest[j]>>4];hex[2*j+1]=h[digest[j]&15];}hex[64]=0;}
    return rc;
}
static const char *mime(const char *name){
    const char *s=strrchr(name,'.');if(!s)return "application/octet-stream";
    if(!strcasecmp(s,".jpg")||!strcasecmp(s,".jpeg"))return "image/jpeg";
    if(!strcasecmp(s,".png"))return "image/png";
    if(!strcasecmp(s,".gif"))return "image/gif";
    if(!strcasecmp(s,".txt"))return "text/plain";
    if(!strcasecmp(s,".pdf"))return "application/pdf";
    if(!strcasecmp(s,".mp4"))return "video/mp4";
    if(!strcasecmp(s,".mp3"))return "audio/mpeg";
    return "application/octet-stream";
}
static int append(size_t *used,const char *fmt,...){
    va_list ap;va_start(ap,fmt);int n=vsnprintf(json+*used,sizeof json-*used,fmt,ap);va_end(ap);
    if(n<0||(size_t)n>=sizeof json-*used)return -1;
    *used+=(size_t)n;return 0;
}
static int upload(struct client *c,const struct ls_send_item *item,const char *path,unsigned index,unsigned count,int *http,const char *expected){
    int src=ls_source_open(item);if(src<0)return -1;
    int fd=connect_peer(c);if(fd<0){close(src);return -1;}
    uint32_t end=deadline(c,TRANSFER),done=0;
    inbox_hash h;int rc=hash_init(&h);
    if(!rc)rc=request_head(c,fd,path,"application/octet-stream",item->size,end);
    progress(c,item->name,index,count,0,item->size);
    while(!rc&&done<item->size){
        if(stop(c)||expired(c,end)){rc=-1;break;}
        size_t n=item->size-done;if(n>sizeof block)n=sizeof block;
        ssize_t k=read(src,block,n);if(k<0&&errno==EINTR)continue;
        if(k<=0||hash_add(&h,block,(size_t)k)||write_all(c,fd,block,(size_t)k,end)){rc=-1;break;}
        done+=(uint32_t)k;progress(c,item->name,index,count,done,item->size);
    }
    unsigned char dg[32],extra;
    if(!rc&&(read(src,&extra,1)!=0||hash_finish(&h,dg)))rc=-1;
    hash_free(&h);
    if(close(src))rc=-1;
    if(!rc){
        char actual[65];static const char chars[]="0123456789abcdef";
        for(unsigned j=0;j<32;j++){actual[2*j]=chars[dg[j]>>4];actual[2*j+1]=chars[dg[j]&15];}actual[64]=0;
        if(strcmp(actual,expected))rc=-1;
    }
    size_t len;
    if(!rc)rc=response_read(c,fd,reply,sizeof reply,WAIT,http,&len);
    close(fd);return rc;
}
int ls_client_register(uint32_t ip,uint16_t port,const char *identity,const struct ls_sender_callbacks *cb,void *ctx,struct ls_peer *peer){
    struct client c={ip,port,cb,ctx};int http=0;size_t n=0;
    if(!cb||!identity||!peer)return -1;
    if(post(&c,"register",identity,&http,&n)||http!=200||ls_parse_peer_response(reply,n,port,peer))return -1;
    return 0;
}
int ls_client_send(uint32_t ip,uint16_t port,const char *identity,const struct ls_send_item *items,unsigned count,const struct ls_sender_callbacks *cb,void *ctx,struct ls_send_result *r){
    if(!r)return -1;
    memset(r,0,sizeof *r);strcpy(r->message,"Invalid selection");
    if(!cb||!cb->poll||!cb->now_ms||!local_ip(ip)||!port||!identity||!items||!count||count>LS_BATCH_MAX)return -1;
    struct client c={ip,port,cb,ctx};uint32_t total=0;size_t used=0,n=0;
    for(unsigned j=0;j<count;j++){
        if(!inbox_safe_name(items[j].name)||items[j].size>LS_MAX_FILE||items[j].size>LS_BATCH_BYTES-total)return -1;
        for(unsigned k=0;k<j;k++)if(!strcasecmp(items[k].name,items[j].name))return -1;
        total+=items[j].size;snprintf(ids[j],sizeof ids[j],"file-%u",j+1);
        status(&c,"Hashing source (read-only)");
        if(digest_file(&c,&items[j],j+1,count,hashes[j])){strcpy(r->message,"Source read failed or cancelled");return -1;}
    }
    if(append(&used,"{\"info\":%s,\"files\":{",identity))return -1;
    for(unsigned j=0;j<count;j++)
        if(append(&used,"%s\"%s\":{\"id\":\"%s\",\"fileName\":\"%s\",\"fileType\":\"%s\",\"size\":%lu,\"sha256\":\"%s\"}",j?",":"",ids[j],ids[j],items[j].name,mime(items[j].name),(unsigned long)items[j].size,hashes[j]))return -1;
    if(append(&used,"}}"))return -1;
    status(&c,"Waiting for receiver approval");
    if(post(&c,"prepare-upload",json,&r->http_status,&n)){strcpy(r->message,"Prepare failed or cancelled");return -1;}
    if(r->http_status==204){r->skipped=count;strcpy(r->message,"Receiver says no upload needed");return 0;}
    if(r->http_status!=200){snprintf(r->message,sizeof r->message,"Prepare HTTP %d",r->http_status);return -1;}
    static struct ls_acceptance a;
    if(ls_parse_acceptance(reply,n,ids,count,&a)){strcpy(r->message,"Invalid approval response");return -1;}
    r->accepted=a.count;r->skipped=count-a.count;
    for(unsigned j=0;j<count;j++){
        if(!a.tokens[j][0])continue;
        char path[512];int k=snprintf(path,sizeof path,"upload?sessionId=%s&fileId=%s&token=%s",a.session,ids[j],a.tokens[j]);
        status(&c,"Uploading selected file");
        r->http_status=0;
        if(k<0||(size_t)k>=sizeof path||upload(&c,&items[j],path,j+1,count,&r->http_status,hashes[j])||(r->http_status!=200&&r->http_status!=204)){
            if(r->http_status)snprintf(r->message,sizeof r->message,"Upload HTTP %d; batch stopped",r->http_status);
            else strcpy(r->message,"Transfer stopped or unconfirmed");
            /* Best effort notification, without ignoring a local cancellation. */
            if(!stop(&c)){
                int code=0;size_t sz;snprintf(path,sizeof path,"cancel?sessionId=%s",a.session);
                (void)post(&c,path,"",&code,&sz);
            }
            return -1;
        }
        r->sent++;
    }
    strcpy(r->message,"Receiver confirmed accepted files");return 0;
}
