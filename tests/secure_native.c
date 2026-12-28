/* HOST-ONLY DL02 interoperability harness. Never compiled into the NDS.
 * Uses an inherited private socketpair, test identities and fixed synthetic
 * data; there is no network listener, remote filename, or user-file command. */
#define _POSIX_C_SOURCE 200809L
#include <openssl/ssl.h>
#include <openssl/pem.h>
#include <openssl/crypto.h>
#include <openssl/sha.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <signal.h>
#include "storage_posix.h"

enum { HEADER=44, BLOCK=8192, TOTAL=3*BLOCK, NONCE=32 };
enum { HELLO=1, ACCEPT, PROBE, ECHO, DIGEST, FINISH };
static const unsigned char alpn[] = "\x10""dsilink-lab-dl02";

static int io(SSL *s, uint8_t *b, size_t n, int writing) {
    while(n) {
        size_t got=0;
        int ok=writing?SSL_write_ex(s,b,n,&got):SSL_read_ex(s,b,n,&got);
        if(ok!=1 || !got || got>n) return 0;
        b+=got; n-=got;
    }
    return 1;
}
static int frame(SSL *s, uint8_t op, uint16_t seq, uint8_t *nonce,
                 uint8_t *payload, uint32_t len, int writing) {
    uint8_t h[HEADER]={0};
    if(len>BLOCK || (len && !payload) || seq<1 || seq>5) return 0;
    if(writing) {
        memcpy(h,"DL02",4); h[4]=op; h[6]=(uint8_t)(seq>>8); h[7]=(uint8_t)seq;
        for(unsigned i=0;i<4;i++) h[8+i]=(uint8_t)(len>>(24-8*i));
        memcpy(h+12,nonce,NONCE);
    }
    if(!io(s,h,sizeof h,writing)) return 0;
    if(!writing) {
        uint32_t actual=((uint32_t)h[8]<<24)|((uint32_t)h[9]<<16)|((uint32_t)h[10]<<8)|h[11];
        uint16_t request=(uint16_t)(((unsigned)h[6]<<8)|h[7]);
        if(memcmp(h,"DL02",4)||h[4]!=op||h[5]||request!=seq||actual!=len) return 0;
        if(op==HELLO) memcpy(nonce,h+12,NONCE);
        else if(CRYPTO_memcmp(nonce,h+12,NONCE)) return 0;
    }
    return !len || io(s,payload,len,writing);
}
static int exact_peer(SSL *s, const char *path) {
    FILE *f=fopen(path,"r");
    if(!f) return 0;
    X509 *pin=PEM_read_X509(f,NULL,NULL,NULL);
    fclose(f);
    X509 *actual=SSL_get1_peer_certificate(s);
    unsigned char *a=NULL,*b=NULL;
    int n=actual?i2d_X509(actual,&a):-1, m=pin?i2d_X509(pin,&b):-1;
    int ok=n>0 && n==m && !CRYPTO_memcmp(a,b,(size_t)n);
    OPENSSL_free(a); OPENSSL_free(b); X509_free(pin); X509_free(actual);
    return ok;
}
static int protocol(SSL *s,const char *root_path) {
    uint8_t nonce[NONCE],buf[BLOCK],expected[32],received[32];
    struct test_storage_root root;
    struct ds_store store;
    SHA256_CTX hash;
    if(!SHA256_Init(&hash)) return 0;
    for(unsigned i=0;i<3;i++){
        for(unsigned j=0;j<BLOCK;j++) buf[j]=(uint8_t)((i*BLOCK+j)%251);
        if(!SHA256_Update(&hash,buf,BLOCK)) return 0;
    }
    if(!SHA256_Final(expected,&hash)) return 0;
    if(test_storage_root_open(&root,root_path)) return 0;
    ds_store_init(&store,&test_storage_posix_ops,&root);
    int ok=0;
    if(!frame(s,HELLO,1,nonce,NULL,0,0)||
       ds_store_begin(&store,(const uint8_t*)"synthetic.bin",13,TOTAL,expected)!=DS_STORE_OK||
       !frame(s,ACCEPT,1,nonce,NULL,0,1)) goto done;
    for(unsigned i=0;i<3;i++) {
        if(!frame(s,PROBE,(uint16_t)(i+2),nonce,buf,BLOCK,0)) goto done;
        for(unsigned j=0;j<BLOCK;j++) if(buf[j]!=(i*BLOCK+j)%251) goto done;
        if(ds_store_append(&store,i*BLOCK,buf,BLOCK)!=DS_STORE_OK||
           !frame(s,ECHO,(uint16_t)(i+2),nonce,buf,BLOCK,1)) goto done;
    }
    if(!frame(s,DIGEST,5,nonce,received,32,0)||
       CRYPTO_memcmp(expected,received,32)||
       ds_store_seal(&store)!=DS_STORE_OK) goto done;
    enum ds_store_status e;
    do e=ds_store_verify_tick(&store,buf,BLOCK); while(e==DS_STORE_MORE);
    if(e!=DS_STORE_OK||ds_store_commit(&store)!=DS_STORE_OK) goto done;
    if(!frame(s,FINISH,5,nonce,NULL,0,1)) goto done;
    ok=1;
done:
    if(ds_store_cancel(&store)!=DS_STORE_OK) ok=0;
    if(test_storage_root_close(&root)) ok=0;
    return ok;
}
int main(int argc,char **argv) {
    if(argc!=6) return 2;
    char *end; long fd=strtol(argv[1],&end,10);
    if(*end||fd<0||fd>65535) return 2;
    struct sockaddr_storage sa;
    socklen_t sl=sizeof sa;
    if(getsockname((int)fd,(struct sockaddr*)&sa,&sl)||sa.ss_family!=AF_UNIX) return 2;
    signal(SIGPIPE,SIG_IGN);
    struct timeval timeout={3,0};
    if(setsockopt((int)fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout)||
       setsockopt((int)fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout)) return 2;
    int ok=0;
    SSL_CTX *ctx=SSL_CTX_new(TLS_client_method()); SSL *tls=NULL;
    if(!ctx) goto done;
    SSL_CTX_set_verify(ctx,SSL_VERIFY_PEER,NULL);
    SSL_CTX_set_options(ctx,SSL_OP_NO_TICKET);
    if(!SSL_CTX_set_min_proto_version(ctx,TLS1_3_VERSION)||
       !SSL_CTX_set_max_proto_version(ctx,TLS1_3_VERSION)||
       SSL_CTX_use_certificate_chain_file(ctx,argv[2])!=1||
       SSL_CTX_use_PrivateKey_file(ctx,argv[3],SSL_FILETYPE_PEM)!=1||
       !SSL_CTX_check_private_key(ctx)||
       SSL_CTX_load_verify_locations(ctx,argv[4],NULL)!=1) goto done;
    tls=SSL_new(ctx);
    if(!tls||SSL_set_fd(tls,(int)fd)!=1||SSL_set1_host(tls,"host")!=1||
       !SSL_set_tlsext_host_name(tls,"host")||
       SSL_set_alpn_protos(tls,alpn,sizeof(alpn)-1)!=0||SSL_connect(tls)!=1||
       SSL_get_verify_result(tls)!=X509_V_OK||SSL_session_reused(tls)||
       !exact_peer(tls,argv[4])) goto done;
    const unsigned char *selected=NULL; unsigned int len=0;
    SSL_get0_alpn_selected(tls,&selected,&len);
    if(len!=sizeof(alpn)-2||memcmp(selected,alpn+1,len)) goto done;
    ok=protocol(tls,argv[5]);
    if(ok) SSL_shutdown(tls);
done:
    SSL_free(tls); SSL_CTX_free(ctx); close((int)fd);
    if(!ok) fputs("Protected synthetic transfer rejected or interrupted\n",stderr);
    return ok?0:1;
}
