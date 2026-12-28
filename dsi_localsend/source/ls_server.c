/* Explicit, insecure LocalSend v2 HTTP receive-only laboratory.
 * Session IDs/tokens correlate an approved transfer; they are NOT authentication. */
#include "ls_server.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/socket.h>
#include <limits.h>

#define IDLE_MS 15000u
#define HEADER_MS 8000u
#define OFFER_MS 90000u
#define XFER_MS 900000u
#define META_MS 30000u
#define IO_CHUNK 8192u
struct request {
    char method[8], target[512];
    uint32_t length;
    int have_length, chunked, expect;
    const char *error;
    size_t wire_pos,wire_used;
    size_t used, body_start, pos;
    unsigned char head[LS_HEADER_MAX+1];
};
static struct request req;
static char meta[LS_JSON_MAX+1], answer[4096];
static unsigned char block[IO_CHUNK],wire[IO_CHUNK];

static int past(uint32_t now,uint32_t end) { return (int32_t)(now-end)>=0; }
static uint32_t now(struct ls_server *s) { return s->cb->now_ms(s->ctx); }
static int stopped(struct ls_server *s) { return s->cb->poll(s->ctx); }
static void note(struct ls_server *s,const char *t){if(s->cb->notice)s->cb->notice(s->ctx,t);}
static void make_token(struct ls_server *s,char *out) {
    uint8_t buf[LS_TOKEN_LEN/2]; static const char h[]="0123456789abcdef";
    s->cb->random_bytes(s->ctx,buf,sizeof buf);
    for(unsigned i=0;i<sizeof buf;i++){out[2*i]=h[buf[i]>>4];out[2*i+1]=h[buf[i]&15];}
    out[LS_TOKEN_LEN]='\0';
}
void ls_server_init(struct ls_server *s,const char *root,const struct ls_callbacks *cb,void *ctx){
    memset(s,0,sizeof *s); s->root=root;s->cb=cb;s->ctx=ctx;make_token(s,s->fingerprint);
}
void ls_server_stop(struct ls_server *s){
    if(s->inbox.active)inbox_abort(&s->inbox);
    s->active=0;s->peer=0;s->expiry=0;
    memset(&s->batch,0,sizeof s->batch);memset(s->session,0,sizeof s->session);memset(s->tokens,0,sizeof s->tokens);
    memset(s->complete,0,sizeof s->complete);s->remaining=0;
}
void ls_server_expire(struct ls_server *s) {
    if(s->active&&past(now(s),s->expiry)){ls_server_stop(s);note(s,"Offer expired");}
}
int ls_peer_json(const struct ls_server *s,char *out,size_t cap,int announce){
    int n=snprintf(out,cap,"{\"alias\":\"DSi Link HTTP\",\"version\":\"2.2\",\"deviceModel\":\"Nintendo DSi\",\"deviceType\":\"headless\",\"fingerprint\":\"%s\",\"port\":53317,\"protocol\":\"http\",\"download\":false%s}",s->fingerprint,announce<0?"":announce?",\"announce\":true":",\"announce\":false");
    return n>0&&(size_t)n<cap?n:-1;
}
static int io(struct ls_server *s,int fd,void *p,size_t n,int out,uint32_t end){
    uint32_t idle=now(s)+IDLE_MS;
    size_t done=0;
    while(done<n){
        if(stopped(s)||past(now(s),end)||past(now(s),idle))return -1;
        int k=out?send(fd,(const char*)p+done,n-done,0):recv(fd,(char*)p+done,n-done,0);
        if(k>0){done+=(size_t)k;idle=now(s)+IDLE_MS;continue;}
        if(!k)return -1;
        if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)return -1;
    }
    return 0;
}
static const char *phrase(int status){
    switch(status){
        case 200:return "OK";case 400:return "Bad Request";case 403:return "Forbidden";
        case 404:return "Not Found";case 405:return "Method Not Allowed";case 409:return "Conflict";
        case 411:return "Length Required";case 413:return "Payload Too Large";case 422:return "Unprocessable Content";
        case 500:return "Internal Server Error";case 507:return "Insufficient Storage";default:return "Error";
    }
}
static int reply(struct ls_server *s,int fd,int status,const char *body){
    char h[256];size_t n=body?strlen(body):0;
    int k=snprintf(h,sizeof h,"HTTP/1.1 %d %s\r\nContent-Length: %u\r\n%sConnection: close\r\nCache-Control: no-store\r\n\r\n",status,phrase(status),(unsigned)n,n?"Content-Type: application/json\r\n":"");
    uint32_t end=now(s)+3000;
    if(k<0||(size_t)k>=sizeof h||io(s,fd,h,(size_t)k,1,end)||(n&&io(s,fd,(void*)body,n,1,end)))return -1;
    return status;
}
static int reject(struct ls_server *s,int fd,int status,const char *why){
    char body[160];
    snprintf(s->last_error,sizeof s->last_error,"%d %s",status,why);
    note(s,s->last_error);
    snprintf(body,sizeof body,"{\"message\":\"%s\"}",why);
    return reply(s,fd,status,body);
}
static int interim(struct ls_server *s,int fd){char cont[]="HTTP/1.1 100 Continue\r\n\r\n";return io(s,fd,cont,sizeof cont-1,1,now(s)+3000);}
static int is_tokenchar(unsigned char c){
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';
}
static int digits(const char *p,uint32_t *v){
    uint32_t x=0;if(!*p)return -1;
    for(;*p;p++){unsigned d=(unsigned char)*p-'0';if(d>9||x>(UINT32_MAX-d)/10u)return -1;x=x*10+d;}
    *v=x;return 0;
}
static int header_name(const char *p){if(!*p)return 0;for(;*p;p++)if(!is_tokenchar((unsigned char)*p)&&!strchr("!#$%&'*+^`|~",*p))return 0;return 1;}
static int read_head(struct ls_server *s,int fd,struct request *r){
    memset(r,0,sizeof *r);uint32_t end=now(s)+HEADER_MS;
    while(r->used<LS_HEADER_MAX){
        if(stopped(s)||past(now(s),end))return -1;
        int n=recv(fd,r->head+r->used,LS_HEADER_MAX-r->used,0);
        if(n==0)return -1;
        if(n<0){if(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR)continue;return -1;}
        size_t old=r->used;r->used+=(size_t)n;
        for(size_t i=old>3?old-3:0;i+3<r->used;i++){
            if(!memcmp(r->head+i,"\r\n\r\n",4)){r->body_start=i+4;break;}
        }
        if(r->body_start)break;
    }
    if(!r->body_start){r->error="Headers exceed 8 KiB";return 413;}
    /* The only allowed header controls are CR/LF and horizontal tab. */
    for(size_t i=0;i<r->body_start;i++){
        unsigned c=r->head[i];if((c<32&&c!='\r'&&c!='\n'&&c!='\t')||c==127){r->error="Invalid header bytes";return 400;}
        if(c=='\r'&&(i+1>=r->body_start||r->head[i+1]!='\n'))return 400;
        if(c=='\n'&&(!i||r->head[i-1]!='\r'))return 400;
    }
    char *start=(char*)r->head;char *line=strstr(start,"\r\n");
    if(!line)return 400;
    *line='\0';
    char *sp=strchr(start,' ');if(!sp||(size_t)(sp-start)>=sizeof r->method||sp==start)return 400;
    *sp++='\0';char *ver=strchr(sp,' ');if(!ver||(size_t)(ver-sp)>=sizeof r->target||ver==sp)return 400;
    *ver++='\0';if(strcmp(ver,"HTTP/1.1")&&strcmp(ver,"HTTP/1.0"))return 400;
    if(sp[0]!='/'||strchr(sp,'\t'))return 400;
    strcpy(r->method,start);strcpy(r->target,sp);
    char *cur=line+2;char *last=(char*)r->head+r->body_start-2;
    while(cur<last){
        line=strstr(cur,"\r\n");if(!line||line>last)return 400;
        *line='\0';char *colon=strchr(cur,':');if(!colon)return 400;
        *colon++='\0';if(!header_name(cur))return 400;
        while(*colon==' '||*colon=='\t')colon++;
        char *tail=colon+strlen(colon);while(tail>colon&&(tail[-1]==' '||tail[-1]=='\t'))*--tail='\0';
        if(!strcasecmp(cur,"Content-Length")){
            if(r->have_length||digits(colon,&r->length)){r->error="Invalid Content-Length";return 400;}
            r->have_length=1;
        }else if(!strcasecmp(cur,"Transfer-Encoding")){
            if(r->chunked||strcasecmp(colon,"chunked")){r->error="Unsupported Transfer-Encoding";return 400;}
            r->chunked=1;
        }
        else if(!strcasecmp(cur,"Expect")){if(r->expect||strcasecmp(colon,"100-continue")){r->error="Unsupported Expect header";return 400;}r->expect=1;}
        cur=line+2;
    }
    if(r->chunked&&r->have_length){r->error="Both length and chunked framing";return 400;}
    if(!r->chunked&&r->used-r->body_start>r->length){r->error="Body exceeds Content-Length";return 400;}
    r->pos=r->body_start;
    return 0;
}
static int body_read(struct ls_server *s,int fd,struct request *r,void *out,size_t n,uint32_t end){
    size_t avail=r->used-r->pos;if(avail>n)avail=n;
    if(avail){memcpy(out,r->head+r->pos,avail);r->pos+=avail;}
    return n==avail?0:io(s,fd,(unsigned char*)out+avail,n-avail,0,end);
}
/* Read chunk framing from a bounded read-ahead buffer. Unlike a byte-at-a-time
 * socket call, this avoids a VBlank delay for every digit of a chunk line. */
static int raw_read(struct ls_server *s,int fd,struct request *r,void *out,size_t n,uint32_t end){
    unsigned char *dst=out;
    uint32_t idle=now(s)+IDLE_MS;
    while(n){
        if(past(now(s),end))return -1;
        if(r->pos<r->used){
            size_t k=r->used-r->pos;if(k>n)k=n;
            memcpy(dst,r->head+r->pos,k);r->pos+=k;dst+=k;n-=k;continue;
        }
        if(r->wire_pos<r->wire_used){
            size_t k=r->wire_used-r->wire_pos;if(k>n)k=n;
            memcpy(dst,wire+r->wire_pos,k);r->wire_pos+=k;dst+=k;n-=k;continue;
        }
        if(stopped(s)||past(now(s),end)||past(now(s),idle))return -1;
        int k=recv(fd,wire,sizeof wire,0);
        if(k==0)return -1;
        if(k<0){if(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR)continue;return -1;}
        r->wire_pos=0;r->wire_used=(size_t)k;idle=now(s)+IDLE_MS;
    }
    return 0;
}
static int raw_line(struct ls_server *s,int fd,struct request *r,char *line,size_t cap,uint32_t end){
    size_t n=0;
    while(n+1<cap){
        unsigned char c;
        if(raw_read(s,fd,r,&c,1,end))return -1;
        if(c=='\r'){
            if(raw_read(s,fd,r,&c,1,end))return -1;
            if(c!='\n')return 400;
            line[n]=0;return 0;
        }
        if(c<32||c>=127)return 400;
        line[n++]=(char)c;
    }
    return 400;
}
static int chunk_count(const char *line,uint32_t *size){
    uint32_t v=0;unsigned n=0;
    for(;*line&&*line!=';';line++){
        unsigned c=(unsigned char)*line,h;
        if(c>='0'&&c<='9')h=c-'0';
        else if(c>='a'&&c<='f')h=c-'a'+10;
        else if(c>='A'&&c<='F')h=c-'A'+10;
        else return 400;
        if(v>(UINT32_MAX-h)/16u)return 400;
        v=v*16u+h;n++;
    }
    if(!n)return 400;
    *size=v;return 0;
}
/* Exactly one framing mode; decoded byte count never exceeds approved limit.
 * For metadata the limit is a cap; for uploads it is the exact offered size. */
static int receive_payload(struct ls_server *s,int fd,struct request *r,uint32_t limit,
                           int uploading,uint32_t end,uint32_t *count){
    uint32_t done=0,chunks=0;
    if(!r->have_length&&!r->chunked){r->error="Missing body framing";return 411;}
    if(r->have_length&&(r->length>limit||(uploading&&r->length!=limit))){
        r->error="Content-Length differs from offer";return uploading?400:413;
    }
    if(r->expect&&interim(s,fd))return -1;
    for(;;){
        uint32_t left;char line[256];
        if(r->chunked){
            int rc=raw_line(s,fd,r,line,sizeof line,end);
            if(rc){r->error="Invalid or interrupted chunk header";return rc;}
            if(chunk_count(line,&left)){r->error="Invalid chunk size";return 400;}
            if(!left){
                /* Permit bounded ordinary trailers, never another framing hint. */
                unsigned trailers=0;
                for(;;){
                    rc=raw_line(s,fd,r,line,sizeof line,end);
                    if(rc){r->error="Invalid chunk terminator";return rc;}
                    if(!line[0])break;
                    char *colon=strchr(line,':');
                    if(++trailers>16||!colon){r->error="Invalid chunk trailer";return 400;}
                    *colon=0;
                    if(!header_name(line)||!strcasecmp(line,"Content-Length")||
                       !strcasecmp(line,"Transfer-Encoding")||!strcasecmp(line,"Host")){
                        r->error="Forbidden chunk trailer";return 400;
                    }
                }
                if(r->pos!=r->used||r->wire_pos!=r->wire_used){r->error="Unexpected data after final chunk";return 400;}
                break;
            }
            if(++chunks>262144u||left>limit-done){r->error="Chunked bytes exceed offer or limit";return uploading?400:413;}
        }else left=r->length;
        while(left){
            size_t n=left>sizeof block?sizeof block:left;
            int rc=r->chunked?raw_read(s,fd,r,block,n,end):body_read(s,fd,r,block,n,end);
            if(rc){r->error="Transfer body interrupted";return -1;}
            if(uploading){
                int err=inbox_append(&s->inbox,block,n);
                if(err){r->error="Inbox write failed";return err==INBOX_NO_SPACE?507:500;}
            }else memcpy(meta+done,block,n);
            done+=(uint32_t)n;left-=(uint32_t)n;
            if(uploading&&s->cb->progress)s->cb->progress(s->ctx,done,limit);
        }
        if(!r->chunked)break;
        unsigned char endchunk[2];
        if(raw_read(s,fd,r,endchunk,2,end)){r->error="Missing chunk terminator";return -1;}
        if(memcmp(endchunk,"\r\n",2)){r->error="Invalid chunk terminator";return 400;}
    }
    if(uploading&&done!=limit){r->error="Decoded bytes differ from offer";return 400;}
    *count=done;return 0;
}
static int metadata(struct ls_server *s,int fd,struct request *r){
    uint32_t n=0;
    int rc=receive_payload(s,fd,r,LS_JSON_MAX,0,now(s)+META_MS,&n);
    if(rc)return rc;
    if(!n){r->error="Empty metadata";return 400;}
    r->length=n;meta[n]=0;return 0;
}
struct query {char session[LS_TOKEN_LEN+1],file[97],token[LS_TOKEN_LEN+1];unsigned mask;};
static int query(const char *q,struct query *x){
    memset(x,0,sizeof *x);if(!q||!*q)return -1;
    while(*q){
        const char *eq=strchr(q,'='),*amp=strchr(q,'&');
        if(!eq||(amp&&eq>amp)||eq==q)return -1;
        const char *v=eq+1;size_t n=amp?(size_t)(amp-v):strlen(v);
        size_t k=(size_t)(eq-q),cap=0;char *out=NULL;unsigned bit=0;
        if(k==9&&!memcmp(q,"sessionId",9)){out=x->session;cap=sizeof x->session;bit=1;}
        else if(k==6&&!memcmp(q,"fileId",6)){out=x->file;cap=sizeof x->file;bit=2;}
        else if(k==5&&!memcmp(q,"token",5)){out=x->token;cap=sizeof x->token;bit=4;}
        else return -1;
        if((x->mask&bit)||!n||n>=cap)return -1;
        for(size_t i=0;i<n;i++)if(!is_tokenchar((unsigned char)v[i]))return -1;
        memcpy(out,v,n);out[n]='\0';x->mask|=bit;
        if(!amp)return 0;
        if(!amp[1])return -1;
        q=amp+1;
    }
    return -1;
}
static int matches(const struct ls_server *s,uint32_t peer,const struct query *q){
    return s->active&&s->peer==peer&&!strcmp(s->session,q->session);
}
static int verify_poll(void *p){return stopped(p);}
static int upload(struct ls_server *s,int fd,struct request *r,const struct query *q,uint32_t peer){
    if(q->mask!=7)return reject(s,fd,400,"Upload query missing fields");
    if(!matches(s,peer,q))return reject(s,fd,403,"Upload session or token mismatch");
    unsigned index;
    for(index=0;index<s->batch.count;index++)if(!strcmp(s->batch.files[index].file_id,q->file))break;
    if(index==s->batch.count||s->complete[index]||strcmp(s->tokens[index],q->token))return reject(s,fd,403,"Upload session or token mismatch");
    const struct ls_offer *offer=&s->batch.files[index];
    int start=inbox_start(&s->inbox,s->root,offer->name,offer->size,offer->has_sha?offer->sha:NULL);
    if(start){ls_server_stop(s);note(s,"Inbox unavailable");return reply(s,fd,start==INBOX_COLLISION?409:start==INBOX_NO_SPACE?507:500,NULL);}
    if(s->cb->begin_file)s->cb->begin_file(s->ctx,offer,s->batch.count-s->remaining+1,s->batch.count);
    uint32_t limit=offer->size,done=0;
    int code=200;
    if(s->cb->progress)s->cb->progress(s->ctx,0,limit);
    note(s,r->chunked?"Receiving chunked upload":"Receiving fixed upload");
    int received=receive_payload(s,fd,r,limit,1,now(s)+XFER_MS,&done);
    if(received){
        ls_server_stop(s);
        if(received<0){snprintf(s->last_error,sizeof s->last_error,"%s",r->error?r->error:"Upload interrupted");note(s,s->last_error);return -1;}
        return reject(s,fd,received,r->error?r->error:"Upload framing error");
    }
    note(s,"Verifying SD readback");
    int rc=inbox_finish(&s->inbox,verify_poll,s);
    if(rc!=0){
        code=(rc==INBOX_BAD_DIGEST)?422:rc==INBOX_COLLISION?409:rc==INBOX_NO_SPACE?507:500;
        if(rc==INBOX_COMMIT_UNCERTAIN||rc==INBOX_CLEANUP_FAILED){ls_server_stop(s);note(s,"Commit uncertain; inspect SD");return reject(s,fd,code,"Commit uncertain; inspect SD");}
        goto failed;
    }
    /* State is cleared even if final reply is lost; committed file is untouched. */
    s->complete[index]=1;s->remaining--;
    if(!s->remaining){ls_server_stop(s);note(s,"Batch saved / verified");}
    else{s->expiry=now(s)+OFFER_MS;note(s,"Saved; waiting for next file");}
    return reply(s,fd,200,NULL);
failed:
    ls_server_stop(s);return reject(s,fd,code,code==422?"Digest mismatch":"Storage rejected");
}
int ls_server_handle(struct ls_server *s,int fd,uint32_t peer){
    ls_server_expire(s);int rc=read_head(s,fd,&req);
    if(rc)return rc<0?-1:reject(s,fd,rc,req.error?req.error:"Malformed HTTP header");
    ls_server_expire(s);
    char *q=strchr(req.target,'?');if(q)*q++='\0';
    const char *path=req.target;
    int post=!strcmp(req.method,"POST"),get=!strcmp(req.method,"GET");
    if(!strcmp(path,"/api/localsend/v2/info")){
        if(!get||q||req.length||req.chunked)return reject(s,fd,400,"Invalid info request");
        if(ls_peer_json(s,answer,sizeof answer,-1)<0)return reply(s,fd,500,NULL);
        return reply(s,fd,200,answer);
    }
    if(!post)return reject(s,fd,405,"Unsupported method");
    if(!strcmp(path,"/api/localsend/v2/register")){
        if(q)return reject(s,fd,400,"Invalid register metadata");
        rc=metadata(s,fd,&req);if(rc)return rc<0?-1:reject(s,fd,rc,req.error?req.error:"Metadata body rejected");
        struct ls_peer other;
        if(ls_parse_peer(meta,req.length,&other))return reject(s,fd,400,"Invalid register metadata");
        if(s->cb->peer_seen)s->cb->peer_seen(s->ctx,&other,peer);
        if(ls_peer_json(s,answer,sizeof answer,-1)<0)return reply(s,fd,500,NULL);
        return reply(s,fd,200,answer);
    }
    if(!strcmp(path,"/api/localsend/v2/prepare-upload")){
        if(q)return reject(s,fd,400,"Unexpected query");
        if(s->active)return reply(s,fd,409,NULL);
        rc=metadata(s,fd,&req);if(rc)return rc<0?-1:reject(s,fd,rc,req.error?req.error:"Metadata body rejected");
        static struct ls_batch batch;
        if(ls_parse_batch(meta,req.length,&batch))return reject(s,fd,400,"Invalid prepare metadata");
        s->last_error[0]=0;
        if(!s->cb->approve(s->ctx,&batch,peer)){note(s,"Offer declined");return reply(s,fd,403,NULL);}
        for(unsigned j=0;j<batch.count;j++){
            const struct ls_offer *o=&batch.files[j];
            rc=inbox_preflight(s->root,o->name,o->size,batch.total);
            if(rc){note(s,"Inbox unavailable");return reply(s,fd,rc==INBOX_COLLISION?409:rc==INBOX_NO_SPACE?507:500,NULL);}
        }
        s->active=1;s->peer=peer;s->batch=batch;s->remaining=batch.count;s->expiry=now(s)+OFFER_MS;
        make_token(s,s->session);
        size_t used=0;
        int n=snprintf(answer,sizeof answer,"{\"sessionId\":\"%s\",\"files\":{",s->session);
        if(n<0||(size_t)n>=sizeof answer){ls_server_stop(s);return reply(s,fd,500,NULL);}
        used=(size_t)n;
        for(unsigned j=0;j<batch.count;j++){
            make_token(s,s->tokens[j]);
            n=snprintf(answer+used,sizeof answer-used,"%s\"%s\":\"%s\"",j?",":"",batch.files[j].file_id,s->tokens[j]);
            if(n<0||(size_t)n>=sizeof answer-used){ls_server_stop(s);return reply(s,fd,500,NULL);}
            used+=(size_t)n;
        }
        if(used+3>sizeof answer){ls_server_stop(s);return reply(s,fd,500,NULL);}
        memcpy(answer+used,"}}",3);
        note(s,"Waiting for approved upload");rc=reply(s,fd,200,answer);if(rc<0)ls_server_stop(s);return rc;
    }
    if(!strcmp(path,"/api/localsend/v2/upload")){
        struct query x;if(query(q,&x))return reject(s,fd,400,"Malformed upload query");
        return upload(s,fd,&req,&x,peer);
    }
    if(!strcmp(path,"/api/localsend/v2/cancel")){
        struct query x;if(req.length||req.chunked||query(q,&x)||x.mask!=1)return reject(s,fd,400,"Malformed cancel request");
        if(!matches(s,peer,&x))return reply(s,fd,403,NULL);
        ls_server_stop(s);note(s,"Cancelled");return reply(s,fd,200,NULL);
    }
    return reject(s,fd,404,"Unsupported API path");
}
