// SPDX-License-Identifier: MIT
// Experimental DL02 client: synthetic bytes only. Never enable user files.
#include <nds.h>
#include <dswifi9.h>
#include <fat.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <mbedtls/build_info.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <psa/crypto.h>

#define ROOT "sd:/DSiLinkTLSLab/"
#define BLOCK 8192
#define NONCE 32
#define HEADER 44
#define TOTAL (3*BLOCK)
#define ALPN "dsilink-lab-dl02"
#define DEADLINE 90  /* seconds; RTC is also used by certificate validity */
#define FAILED (-1)

static unsigned char payload[BLOCK], nonce[NONCE];
static PrintConsole top,bottom;
static time_t started;
static int cancelled;
static unsigned ticks;

static int tick(void) {
    cothread_yield_irq(IRQ_VBLANK);
    scanKeys();
    time_t now=time(NULL);
    if (keysHeld() & (KEY_B|KEY_START)) cancelled=1;
    return cancelled || ++ticks>=DEADLINE*60u || now<started || now-started>=DEADLINE;
}

static int readwrite(mbedtls_ssl_context *ssl, unsigned char *data, size_t len, int writing) {
    while (len) {
        if (tick()) return FAILED;
        int ret=writing ? mbedtls_ssl_write(ssl,data,len) : mbedtls_ssl_read(ssl,data,len);
        if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (ret <= 0 || (size_t)ret > len) return FAILED;
        data+=ret; len-=(size_t)ret;
    }
    return 0;
}

static int recv_frame(mbedtls_ssl_context *ssl, unsigned op,unsigned seq,unsigned len,int hello) {
    unsigned char h[HEADER];
    if (readwrite(ssl,h,sizeof h,0)!=0) return FAILED;
    uint32_t n=((uint32_t)h[8]<<24)|((uint32_t)h[9]<<16)|((uint32_t)h[10]<<8)|h[11];
    if(memcmp(h,"DL02",4)||h[4]!=op||h[5]||h[6]!=(seq>>8)||h[7]!=(seq&255)||n!=len||n>BLOCK) return FAILED;
    if(hello) memcpy(nonce,h+12,NONCE);
    else if(memcmp(nonce,h+12,NONCE)) return FAILED;
    return readwrite(ssl,payload,len,0);
}

static int send_frame(mbedtls_ssl_context *ssl,unsigned op,unsigned seq,unsigned len) {
    unsigned char h[HEADER]={ 'D','L','0','2' };
    if(len>BLOCK) return FAILED;
    h[4]=(unsigned char)op; h[6]=(unsigned char)(seq>>8); h[7]=(unsigned char)seq;
    h[8]=(unsigned char)(len>>24);h[9]=(unsigned char)(len>>16);
    h[10]=(unsigned char)(len>>8);h[11]=(unsigned char)len;
    memcpy(h+12,nonce,NONCE);
    return readwrite(ssl,h,sizeof h,1) || readwrite(ssl,payload,len,1) ? FAILED : 0;
}

static int probe(mbedtls_ssl_context *ssl) {
    unsigned char digest[32];
    int rc=FAILED;
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    if(mbedtls_sha256_starts(&sha,0)) goto end;
    if(recv_frame(ssl,1,1,0,1)||send_frame(ssl,2,1,0)) goto end;
    for(unsigned i=0;i<3;i++) {
        if(recv_frame(ssl,3,i+2,BLOCK,0)) goto end;
        for(unsigned j=0;j<BLOCK;j++) if(payload[j]!=(i*BLOCK+j)%251) goto end;
        if(mbedtls_sha256_update(&sha,payload,BLOCK)||send_frame(ssl,4,i+2,BLOCK)) goto end;
        printf("Echoed %u / 24 KiB\n",(i+1)*8);
    }
    if(mbedtls_sha256_finish(&sha,digest)||recv_frame(ssl,5,5,sizeof digest,0)||
       memcmp(digest,payload,sizeof digest)||send_frame(ssl,6,5,0)) goto end;
    printf("Synthetic digest verified.\n");
    rc=0;
end:
    mbedtls_sha256_free(&sha);
    return rc;
}

static int is_private(uint32_t h) {
    return (h>>24)==10 || (h>>20)==0xac1 || (h>>16)==0xc0a8;
}
static int bounded(const char *path, size_t limit) {
    struct stat st;
    return !stat(path,&st) && S_ISREG(st.st_mode) && st.st_size>0 && (size_t)st.st_size<=limit;
}

static int endpoint(struct in_addr *addr, unsigned *port) {
    // Exactly two LF-delimited ASCII lines. No name lookup or arbitrary paths.
    char ip[32], p[12];
    if(!bounded(ROOT "endpoint.txt",48)) return FAILED;
    FILE *f=fopen(ROOT "endpoint.txt","rb");
    if(!f) return FAILED;
    int ok=fgets(ip,sizeof ip,f)&&fgets(p,sizeof p,f)&&fgetc(f)==EOF;
    fclose(f);
    if(!ok||!strchr(ip,'\n')||!strchr(p,'\n')) return FAILED;
    *strchr(ip,'\n')=0; *strchr(p,'\n')=0;
    if(inet_pton(AF_INET,ip,addr)!=1||!is_private(ntohl(addr->s_addr))) return FAILED;
    if(!p[0]||strspn(p,"0123456789")!=strlen(p)||strlen(p)>5) return FAILED;
    unsigned long value=strtoul(p,NULL,10);
    if(value<1||value>65535) return FAILED;
    *port=(unsigned)value;
    return 0;
}

static int dial(mbedtls_net_context *net,struct in_addr addr,unsigned port) {
    struct sockaddr_in sa={0};
    sa.sin_family=AF_INET; sa.sin_addr=addr; sa.sin_port=htons((uint16_t)port);
    net->fd=socket(AF_INET,SOCK_STREAM,0);
    if(net->fd<0||mbedtls_net_set_nonblock(net)) return FAILED;
    if(connect(net->fd,(struct sockaddr*)&sa,sizeof sa)==0) return 0;
    if(errno!=EINPROGRESS&&errno!=EWOULDBLOCK&&errno!=EALREADY) return FAILED;
    while(!tick()) {
        fd_set w,e; FD_ZERO(&w); FD_ZERO(&e); FD_SET(net->fd,&w);FD_SET(net->fd,&e);
        struct timeval tv={0,0};
        int ret=select(net->fd+1,NULL,&w,&e,&tv);
        if(ret<0) return FAILED;
        if(ret>0) {
            int error=0;socklen_t len=sizeof error;
            if(getsockopt(net->fd,SOL_SOCKET,SO_ERROR,&error,&len)||error) return FAILED;
            return FD_ISSET(net->fd,&w)?0:FAILED;
        }
    }
    return FAILED;
}

static int confirm_host(const mbedtls_x509_crt *host, struct in_addr addr,unsigned port) {
    unsigned char hash[32];
    if(mbedtls_sha256(host->raw.p,host->raw.len,hash,0)) return FAILED;
    consoleSelect(&top);
    printf("DSi Link TLS lab / DL02\n");
    printf("SDK RNG NOT SECURE\n");
    printf("No personal files.\n");
    printf("Host %s:%u\n",inet_ntoa(addr),port);
    printf("Compare host SHA-256:\n");
    for(unsigned i=0;i<32;i++){printf("%02x",hash[i]);if((i&7)==7)printf("\n");}
    consoleSelect(&bottom);
    printf("Isolated LAN only.\n\nCompare fingerprint with PC.\n");
    printf("A = confirm exact match\nB = abort\n");
    while(1) {
        cothread_yield_irq(IRQ_VBLANK);
        scanKeys();
        if(keysDown()&(KEY_B|KEY_START)) return FAILED;
        if(keysDown()&KEY_A) return 0;
    }
}

int main(void) {
    defaultExceptionHandler();
    videoSetMode(MODE_0_2D);videoSetModeSub(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);vramSetBankC(VRAM_C_SUB_BG);
    consoleInit(&top,0,BgType_Text4bpp,BgSize_T_256x256,31,0,true,true);
    consoleInit(&bottom,0,BgType_Text4bpp,BgSize_T_256x256,31,0,false,true);
    consoleSelect(&top);
    int rc=FAILED, wifi=0, ret=0;
    struct in_addr addr={0};unsigned port=0;
    mbedtls_net_context net;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_x509_crt host,device;
    mbedtls_pk_context key;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_net_init(&net);mbedtls_entropy_init(&entropy);mbedtls_ctr_drbg_init(&drbg);
    mbedtls_x509_crt_init(&host);mbedtls_x509_crt_init(&device);mbedtls_pk_init(&key);
    mbedtls_ssl_init(&ssl);mbedtls_ssl_config_init(&conf);
    if(!isDSiMode()||!fatInitDefault()) {printf("Need DSi mode and SD.\n");goto done;}
    if(endpoint(&addr,&port)||!bounded(ROOT "host.pem",8192)||!bounded(ROOT "device.pem",8192)||
       !bounded(ROOT "device.key",8192)){printf("Invalid/missing lab profile.\n");goto done;}
    if(mbedtls_x509_crt_parse_file(&host,ROOT "host.pem")||host.next||
       mbedtls_x509_crt_parse_file(&device,ROOT "device.pem")||device.next){
        printf("Certificate parse failed.\n");goto done;}
    if(confirm_host(&host,addr,port)) goto done;
    consoleSelect(&bottom);consoleClear();
    printf("Initializing WiFi...\n");
    // Existing baseline WiFi path; firmware association may block briefly.
    if(!Wifi_InitDefault(WFC_CONNECT|WIFI_ATTEMPT_DSI_MODE)){printf("WiFi failed.\n");goto done;}
    wifi=1;
    struct in_addr mask={0}, gateway={0}, dns1={0}, dns2={0};
    struct in_addr local=Wifi_GetIPInfo(&gateway,&mask,&dns1,&dns2);
    uint32_t l=ntohl(local.s_addr),a=ntohl(addr.s_addr),m=ntohl(mask.s_addr);
    if(!m||m==0xffffffffu||((~m)&((~m)+1))||!is_private(l)||((l^a)&m)||l==a||
       (a&~m)==0||(a&~m)==~m){printf("Not same private subnet.\n");goto done;}
    started=time(NULL);
    printf("Weak SDK RNG experiment...\n");
    // Known weak Wifi_Random-based entropy/DRBG path, only in this separate
    // synthetic lab. Fail closed; never substitute clock/MAC/random fallback.
    const char pers[]="DSiLink-DL02-lab";
    if(psa_crypto_init()!=PSA_SUCCESS) {printf("PSA init failed.\n");goto done;}
    if((ret=mbedtls_ctr_drbg_seed(&drbg,mbedtls_entropy_func,&entropy,
                                (const unsigned char*)pers,sizeof pers-1))||
       (ret=mbedtls_pk_parse_keyfile(&key,ROOT "device.key",NULL,mbedtls_ctr_drbg_random,&drbg))||
       (ret=mbedtls_ssl_config_defaults(&conf,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT))) goto tls_error;
    mbedtls_ssl_conf_authmode(&conf,MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf,&host,NULL);
    mbedtls_ssl_conf_rng(&conf,mbedtls_ctr_drbg_random,&drbg);
    mbedtls_ssl_conf_min_tls_version(&conf,MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_max_tls_version(&conf,MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_tls13_key_exchange_modes(&conf,MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_EPHEMERAL);
    mbedtls_ssl_conf_session_tickets(&conf,MBEDTLS_SSL_SESSION_TICKETS_DISABLED);
    static const char *alpn[]={ALPN,NULL};
    if((ret=mbedtls_ssl_conf_alpn_protocols(&conf,alpn))||
       (ret=mbedtls_ssl_conf_own_cert(&conf,&device,&key))||
       (ret=mbedtls_ssl_setup(&ssl,&conf))||(ret=mbedtls_ssl_set_hostname(&ssl,"host"))) goto tls_error;
    if(dial(&net,addr,port)){printf("TCP failed/timeout.\n");goto done;}
    mbedtls_ssl_set_bio(&ssl,&net,mbedtls_net_send,mbedtls_net_recv,NULL);
    time_t handshake_start=time(NULL);
    printf("TLS 1.3 handshake...\n");
    do{
        if(tick())goto done;
        ret=mbedtls_ssl_handshake(&ssl);
    }while(ret==MBEDTLS_ERR_SSL_WANT_READ||ret==MBEDTLS_ERR_SSL_WANT_WRITE);
    if(ret)goto tls_error;
    const mbedtls_x509_crt *peer=mbedtls_ssl_get_peer_cert(&ssl);
    const char *negotiated=mbedtls_ssl_get_alpn_protocol(&ssl);
    if(mbedtls_ssl_get_verify_result(&ssl)||mbedtls_ssl_get_version_number(&ssl)!=MBEDTLS_SSL_VERSION_TLS1_3||
       !negotiated||strcmp(negotiated,ALPN)||!peer||
       peer->raw.len!=host.raw.len||memcmp(peer->raw.p,host.raw.p,host.raw.len)){
        printf("Peer verification failed.\n");goto done;}
    printf("Peer match. TLS: %ld sec\n",(long)(time(NULL)-handshake_start));
    time_t transfer_start=time(NULL);
    if(probe(&ssl)){printf("Probe failed/cancelled.\n");goto done;}
    printf("24 KiB x2: %ld sec\n",(long)(time(NULL)-transfer_start));
    rc=0;
    (void)mbedtls_ssl_close_notify(&ssl);
    goto done;
tls_error:
    printf("TLS failed: -0x%x\n",(unsigned)-ret);
    printf("Check clock/profile.\n");
done:
    mbedtls_net_free(&net);
    mbedtls_ssl_free(&ssl);mbedtls_ssl_config_free(&conf);
    mbedtls_pk_free(&key);mbedtls_x509_crt_free(&device);mbedtls_x509_crt_free(&host);
    mbedtls_ctr_drbg_free(&drbg);mbedtls_entropy_free(&entropy);
    if(wifi){Wifi_DisconnectAP();Wifi_DisableWifi();}
    consoleSelect(&bottom);
    printf("\n%s\n",rc==0?"DL02 PROBE OK":"LAB NOT COMPLETED");
    printf("Weak RNG: lab only.\nNo intentional file writes.\nSTART = exit\n");
    while(1){cothread_yield_irq(IRQ_VBLANK);scanKeys();if(keysDown()&KEY_START)break;}
    return 0;
}
