// SPDX-License-Identifier: MIT
// Explicitly INSECURE LocalSend HTTP bidirectional lab. Never a TLS fallback.
#include <nds.h>
#include <dswifi9.h>
#include <fat.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include "ls_server.h"
#include "ls_client.h"
#include "ls_gallery.h"
#include "ls_ui.h"
#include "ls_touch.h"
#include "power_protocol.h"
#include <nds/arm9/sdmmc.h>
#define ROOT "sd:/DSiLinkInbox"
#define GROUP "224.0.0.167"
extern uint32_t Wifi_Random(void); /* SDK PRNG; only non-secret HTTP correlation */
#define PEERS 16
struct peer_entry { struct ls_peer peer;uint32_t ip,seen; };
static struct ls_catalog catalog;
static struct ls_send_item selected[LS_BATCH_MAX];
struct app {
    struct ls_server server;
    struct in_addr address,mask;
    int cancel,exit,mode,tcp,udp;
    struct ls_touch touch;
    int touch_pressed,touch_x,touch_y,touch_cancel;
    unsigned keys,recv_index,recv_count,send_index,send_count;
    struct peer_entry peers[PEERS];
    unsigned peers_count;
    uint32_t last_announce,last_reply;
    uint32_t last_draw,received,total;
    char status[96],filename[121];
};
static struct app app;
static volatile uint32_t power_action;
static void power_message(uint32_t value,void *ctx){
    (void)ctx;
    if(value==DSILINK_POWER_OFF||(value==DSILINK_POWER_EXIT&&!power_action))
        power_action=value;
}
static int observe_power(struct app *a){
    if(!power_action)return 0;
    a->exit=1;a->cancel=1;return 1;
}
static void shutdown_if_requested(void){
    if(power_action!=DSILINK_POWER_OFF)return;
    ls_ui_begin(LS_UI_TOP,LS_UI_TOP_BG);
    ls_ui_text(LS_UI_TOP,20,72,"Powering off",LS_UI_TOP_TEXT,2);
    ls_ui_text(LS_UI_TOP,20,105,"Transfers and files closed.",LS_UI_TOP_MUTED,1);
    ls_ui_present(LS_UI_TOP);
    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,16,80,"Please wait...",LS_UI_TEXT,2);
    ls_ui_present(LS_UI_BOTTOM);
    // Send only once the app has closed files and sockets. Retry FIFO enqueue
    // if full, then keep ARM9 alive while ARM7 handles the PM request.
    while(!fifoSendValue32(FIFO_PM,PM_REQ_SHUTDOWN))cothread_yield_irq(IRQ_VBLANK);
    for(;;)cothread_yield_irq(IRQ_VBLANK);
}
/* Call once per input sample. Do not restart the touch latch on a new
 * screen: a stylus held across a modal transition must not consent again. */
static unsigned input_keys(struct app *a){
    scanKeys();
    const unsigned k=keysDown();
    const int held=(keysHeld()&KEY_TOUCH)!=0;
    touchPosition p={0};
    if(held)touchRead(&p);
    ls_touch_update(&a->touch,held,p.px,p.py);
    a->touch_pressed=a->touch.pressed;
    a->touch_x=a->touch.x;a->touch_y=a->touch.y;
    return k;
}
static int tapped(struct app *a,int x,int y,int w,int h){
    struct ls_touch tap={.pressed=a->touch_pressed,.x=a->touch_x,.y=a->touch_y};
    return ls_touch_hit(&tap,x,y,w,h);
}
static uint32_t millis(void *ctx){
    (void)ctx;
    struct timeval tv;
    if(gettimeofday(&tv,NULL))return (uint32_t)time(NULL)*1000u;
    return (uint32_t)((uint64_t)tv.tv_sec*1000u+(unsigned)tv.tv_usec/1000u);
}
static void printable(char *out,const char *in,size_t cap){
    size_t i=0;for(;i+1<cap&&in[i];i++){unsigned char c=(unsigned char)in[i];out[i]=(c>=32&&c<=126)?(char)c:'?';}out[i]=0;
}

/* The flow screens share this visual vocabulary. Text wraps rather than exposing
 * filenames/aliases to printf formatting, and all hit rectangles are explicit. */
#define FLOW_TOP LS_UI_TOP
#define FLOW_BOTTOM LS_UI_BOTTOM
#define FLOW_DARK_PANEL LS_UI_RGB(32,43,55)
#define FLOW_DARK_LINE LS_UI_RGB(58,72,83)

static void flow_wrap_impl(int screen,int x,int y,int width,int maxrows,
                           const char *text,uint16_t color,int words){
    const int n=width/6;
    if(n<1)return;
    for(int row=0;row<maxrows&&text[0];row++){
        char line[44];int u=0;
        while(u<n&&u<(int)sizeof(line)-1&&text[u])u++;
        if(words&&text[u]){
            int cut=u;
            while(cut>0&&text[cut]!=' ')cut--;
            if(cut>0)u=cut;
        }
        for(int i=0;i<u;i++){
            unsigned char c=text[i];line[i]=(c>=32&&c<=126)?(char)c:'?';
        }
        line[u]=0;text+=u;
        if(words)while(*text==' ')text++;
        if(row==maxrows-1&&text[0]&&u>=3){
            line[u-3]='.';line[u-2]='.';line[u-1]='.';
        }
        ls_ui_text_fit(screen,x,y+row*10,width,line,color,1);
    }
}
static void flow_wrap(int screen,int x,int y,int width,int maxrows,
                      const char *text,uint16_t color){
    flow_wrap_impl(screen,x,y,width,maxrows,text,color,1);
}
static void flow_wrap_exact(int screen,int x,int y,int width,int maxrows,
                            const char *text,uint16_t color){
    flow_wrap_impl(screen,x,y,width,maxrows,text,color,0);
}
static void flow_header(int screen,const char *title,const char *right){
    int top_screen=screen==FLOW_TOP;
    ls_ui_begin(screen,top_screen?LS_UI_TOP_BG:LS_UI_BG);
    ls_ui_text_fit(screen,12,8,right?172:232,title,top_screen?LS_UI_TOP_TEXT:LS_UI_TEXT,1);
    if(right)ls_ui_text_fit(screen,190,8,54,right,top_screen?LS_UI_TOP_MUTED:LS_UI_MUTED,1);
    ls_ui_rect(screen,12,21,232,1,top_screen?FLOW_DARK_LINE:LS_UI_LINE);
}
static void flow_progress(int screen,uint32_t done,uint32_t total,int y){
    char buf[48];unsigned percent=total?(unsigned)(((uint64_t)done*100)/total):0;
    if(percent>100)percent=100;
    if(total){
        snprintf(buf,sizeof buf,"%u%%",percent);
        ls_ui_text_fit(screen,16,y,80,buf,LS_UI_TOP_TEXT,2);
    }else ls_ui_text(screen,16,y+4,"Waiting",LS_UI_TOP_MUTED,1);
    snprintf(buf,sizeof buf,"%lu / %lu KiB",(unsigned long)(done/1024),(unsigned long)((total+1023)/1024));
    ls_ui_text_fit(screen,120,y+5,120,buf,LS_UI_TOP_MUTED,1);
    ls_ui_round(screen,16,y+22,224,12,6,FLOW_DARK_LINE);
    if(total){
        unsigned fill=(unsigned)((uint64_t)percent*224/100);
        if(fill)ls_ui_round(screen,16,y+22,(int)fill,12,fill<12?(int)fill/2:6,LS_UI_ACCENT);
    }
}
static void flow_transfer_bottom(const char *heading,const char *detail,const char *note){
    flow_header(FLOW_BOTTOM,"DSi Link", "HTTP");
    ls_ui_text_fit(FLOW_BOTTOM,12,30,232,heading,LS_UI_TEXT,2);
    ls_ui_round(FLOW_BOTTOM,12,57,232,70,8,LS_UI_PANEL);
    flow_wrap(FLOW_BOTTOM,22,68,212,3,detail,LS_UI_TEXT);
    flow_wrap(FLOW_BOTTOM,22,102,212,2,note,LS_UI_MUTED);
    ls_ui_button(FLOW_BOTTOM,12,144,232,36,"Cancel (B)",0);
    ls_ui_text(FLOW_BOTTOM,12,182,"START exits",LS_UI_MUTED,1);
}
static void flow_tile(int y,const char *title,const char *subtitle,const char *key,int icon){
    ls_ui_round(FLOW_BOTTOM,12,y,232,36,7,LS_UI_PANEL);
    ls_ui_round(FLOW_BOTTOM,19,y+5,26,26,6,LS_UI_ACCENT);
    /* Small geometric pictograms indicating the three actions, not text glyph art. */
    if(icon==0){
        ls_ui_round(FLOW_BOTTOM,24,y+13,16,12,2,LS_UI_ACCENT_TEXT);
        ls_ui_round(FLOW_BOTTOM,28,y+10,8,4,1,LS_UI_ACCENT_TEXT);
        ls_ui_round(FLOW_BOTTOM,29,y+15,6,6,3,LS_UI_ACCENT);
    }else if(icon==1){
        ls_ui_round(FLOW_BOTTOM,24,y+11,16,15,2,LS_UI_ACCENT_TEXT);
        for(int j=0;j<3;j++)ls_ui_rect(FLOW_BOTTOM,27+j*4,y+12,2,4,LS_UI_ACCENT);
        ls_ui_rect(FLOW_BOTTOM,27,y+20,10,2,LS_UI_ACCENT);
    }else{
        ls_ui_round(FLOW_BOTTOM,24,y+12,16,13,2,LS_UI_ACCENT_TEXT);
        ls_ui_rect(FLOW_BOTTOM,27,y+15,4,4,LS_UI_ACCENT);
        ls_ui_rect(FLOW_BOTTOM,27,y+21,10,2,LS_UI_ACCENT);
    }
    ls_ui_text_fit(FLOW_BOTTOM,54,y+4,166,title,LS_UI_TEXT,2);
    ls_ui_text_fit(FLOW_BOTTOM,54,y+22,164,subtitle,LS_UI_MUTED,1);
    ls_ui_text(FLOW_BOTTOM,226,y+14,key,LS_UI_MUTED,1);
}
static void ui(struct app *a){
    char line[80];
    int receiving=a->server.active;
    a->touch_cancel=receiving;
    flow_header(FLOW_TOP,"LOCAL TRANSFER","HTTP");
    if(receiving){
        ls_ui_text(FLOW_TOP,12,30,"Receiving",LS_UI_TOP_TEXT,2);
        if(a->recv_count){
            snprintf(line,sizeof line,"File %u of %u",a->recv_index,a->recv_count);
            ls_ui_text(FLOW_TOP,16,57,line,LS_UI_TOP_MUTED,1);
        }else ls_ui_text(FLOW_TOP,16,57,"Batch approved",LS_UI_TOP_MUTED,1);
        flow_wrap_exact(FLOW_TOP,16,70,224,3,a->filename,LS_UI_TOP_TEXT);
        flow_progress(FLOW_TOP,a->received,a->total,112);
        flow_wrap(FLOW_TOP,16,158,224,3,a->status,LS_UI_TOP_MUTED);
        flow_transfer_bottom("Incoming files","Save only to SD:/DSiLinkInbox. Do not remove SD card.","HTTP not encrypted");
    }else{
        ls_ui_text_fit(FLOW_TOP,12,29,232,"Ready to receive",LS_UI_TOP_TEXT,2);
        flow_wrap(FLOW_TOP,12,54,232,2,a->status,LS_UI_TOP_MUTED);
        ls_ui_round(FLOW_TOP,12,79,232,53,8,FLOW_DARK_PANEL);
        ls_ui_text(FLOW_TOP,22,87,"LOCAL ADDRESS",LS_UI_TOP_MUTED,1);
        snprintf(line,sizeof line,"%s:%u",inet_ntoa(a->address),LS_PORT);
        ls_ui_text_fit(FLOW_TOP,22,101,212,line,LS_UI_TOP_TEXT,strlen(line)>17?1:2);
        if(a->server.last_error[0]){
            ls_ui_text(FLOW_TOP,12,142,"LAST ERROR",LS_UI_TOP_MUTED,1);
            flow_wrap(FLOW_TOP,12,154,232,3,a->server.last_error,LS_UI_TOP_TEXT);
        }else{
            ls_ui_text_fit(FLOW_TOP,12,143,232,"Waiting for a LocalSend device",LS_UI_TOP_TEXT,1);
            ls_ui_text(FLOW_TOP,12,160,"Same trusted WLAN only",LS_UI_TOP_MUTED,1);
            ls_ui_text(FLOW_TOP,12,173,"Turn LocalSend encryption off",LS_UI_TOP_MUTED,1);
        }
        flow_header(FLOW_BOTTOM,"DSi Link","HTTP");
        ls_ui_text(FLOW_BOTTOM,12,26,"Send or view files",LS_UI_MUTED,1);
        flow_tile(38,"Camera photos","NAND photos, read-only","X",0);
        flow_tile(80,"SD files","Choose files to send","Y",1);
        flow_tile(122,"Inbox photos","View inbox images","L",2);
        ls_ui_button(FLOW_BOTTOM,176,166,68,22,"Exit",0);
        ls_ui_text(FLOW_BOTTOM,12,171,"Not encrypted",LS_UI_MUTED,1);
    }
    ls_ui_present(FLOW_TOP);ls_ui_present(FLOW_BOTTOM);
    a->last_draw=millis(a);
}
static int ui_poll(void *ctx){
    struct app *a=ctx;if(observe_power(a))return 1;
    cothread_yield_irq(IRQ_VBLANK);
    unsigned k=input_keys(a);if(observe_power(a))return 1;
    if(a->touch_cancel&&tapped(a,12,144,232,36))k|=KEY_B;
    a->keys=k;
    if(k&KEY_START){a->exit=1;a->cancel=1;}
    if(k&KEY_B)a->cancel=1;
    return a->cancel;
}
static void rand_bytes(void *ctx,uint8_t *out,size_t n){
    (void)ctx;
    /* Ephemeral correlation tokens and self-discovery fingerprint ONLY.
       WiFi_Random is not cryptographically secure; HTTP is unencrypted. */
    for(size_t i=0;i<n;i++)out[i]=(uint8_t)Wifi_Random();
}
static void notice(void *ctx,const char *msg){
    struct app *a=ctx;printable(a->status,msg,sizeof a->status);if(!a->mode)ui(a);
}
static void progress(void *ctx,uint32_t done,uint32_t total){
    struct app *a=ctx;a->received=done;a->total=total;
    if(!a->mode&&((uint32_t)(millis(a)-a->last_draw)>150||done==total))ui(a);
}
static void receive_file(void *ctx,const struct ls_offer *file,unsigned index,unsigned count){
    struct app *a=ctx;printable(a->filename,file->name,sizeof a->filename);
    a->recv_index=index;a->recv_count=count;a->total=file->size;a->received=0;
}

static int approve(void *ctx,const struct ls_batch *batch,uint32_t peer){
    struct app *a=ctx;if(a->mode||observe_power(a))return 0;
    a->touch_cancel=0;
    char alias[65],line[64];printable(alias,batch->alias,sizeof alias);
    unsigned index=0;uint32_t begin=millis(a);int confirmed=0,released=0,redraw=1;
    while(!observe_power(a)&&(uint32_t)(millis(a)-begin)<45000u){
        if(redraw){
            const struct ls_offer *o=&batch->files[index];
            struct in_addr ip={.s_addr=peer};
            flow_header(FLOW_TOP,"INCOMING REQUEST","HTTP");
            ls_ui_text_fit(FLOW_TOP,12,29,232,"Receive files?",LS_UI_TOP_TEXT,2);
            flow_wrap_exact(FLOW_TOP,12,51,232,2,alias,LS_UI_TOP_TEXT);
            ls_ui_text_fit(FLOW_TOP,12,72,232,inet_ntoa(ip),LS_UI_TOP_MUTED,1);
            snprintf(line,sizeof line,"%u files / %lu KiB total",batch->count,(unsigned long)((batch->total+1023)/1024));
            ls_ui_text_fit(FLOW_TOP,12,86,232,line,LS_UI_TOP_MUTED,1);
            ls_ui_round(FLOW_TOP,12,100,232,82,7,FLOW_DARK_PANEL);
            snprintf(line,sizeof line,"File %u of %u",index+1,batch->count);
            ls_ui_text(FLOW_TOP,22,110,line,LS_UI_TOP_MUTED,1);
            flow_wrap_exact(FLOW_TOP,22,123,212,4,o->name,LS_UI_TOP_TEXT);
            snprintf(line,sizeof line,"%lu bytes / SHA-256 %s",(unsigned long)o->size,o->has_sha?"yes":"no");
            ls_ui_text_fit(FLOW_TOP,22,166,212,line,LS_UI_TOP_MUTED,1);
            flow_header(FLOW_BOTTOM,"Review transfer","HTTP");
            ls_ui_round(FLOW_BOTTOM,12,30,232,60,7,LS_UI_PANEL);
            ls_ui_text(FLOW_BOTTOM,20,38,"Unverified sender",LS_UI_DANGER,1);
            ls_ui_text(FLOW_BOTTOM,20,51,"Traffic is not encrypted.",LS_UI_TEXT,1);
            ls_ui_text_fit(FLOW_BOTTOM,20,64,216,"Inbox only. No overwrite.",LS_UI_TEXT,1);
            ls_ui_text_fit(FLOW_BOTTOM,20,77,216,"Offer expires in 45 sec.",LS_UI_MUTED,1);
            ls_ui_button(FLOW_BOTTOM,12,99,112,31,"< Previous",0);
            ls_ui_button(FLOW_BOTTOM,132,99,112,31,"Next >",0);
            ls_ui_button(FLOW_BOTTOM,12,145,80,35,"Decline",0);
            snprintf(line,sizeof line,"Accept all %u",batch->count);
            ls_ui_button(FLOW_BOTTOM,100,145,144,35,line,1);
            ls_ui_present(FLOW_TOP);ls_ui_present(FLOW_BOTTOM);
            redraw=0;
        }
        cothread_yield_irq(IRQ_VBLANK);
        unsigned k=input_keys(a);
        if(observe_power(a))break;
        if(k&KEY_START){a->exit=1;break;}
        /* Consent requires a completely fresh press or tap after the prompt
         * appears: a touch used to open a previous screen cannot accept. */
        if(!(keysHeld()&(KEY_A|KEY_B|KEY_START|KEY_TOUCH)))released=1;
        if(!released)continue;
        if(k&KEY_B||tapped(a,12,145,80,35))break;
        if(k&KEY_A||tapped(a,100,145,144,35)){confirmed=1;break;}
        if(k&KEY_DOWN||tapped(a,132,99,112,31)){index=(index+1)%batch->count;redraw=1;}
        if(k&KEY_UP||tapped(a,12,99,112,31)){index=(index+batch->count-1)%batch->count;redraw=1;}
    }
    // Only a locally accepted incoming transfer may create the SD inbox.
    // Camera/SD sending has no mkdir, staging file or source-file writes.
    if(observe_power(a))confirmed=0;
    if(confirmed){
        struct stat st;
        if((mkdir(ROOT,0777)&&errno!=EEXIST)||stat(ROOT,&st)||!S_ISDIR(st.st_mode)){
            confirmed=0;snprintf(a->server.last_error,sizeof a->server.last_error,"Cannot create SD inbox");
        }
    }
    a->cancel=0;a->received=0;a->total=batch->total;a->recv_index=0;a->recv_count=0;
    snprintf(a->filename,sizeof a->filename,"%u approved file(s)",batch->count);
    printable(a->status,confirmed?"Approved batch":"Offer declined",sizeof a->status);
    ui(a);return confirmed;
}
static int private_ip(uint32_t h){return (h>>24)==10||(h>>20)==0xac1||(h>>16)==0xc0a8;}
static int same_lan(const struct app *a,uint32_t addr){
    uint32_t x=ntohl(addr),l=ntohl(a->address.s_addr),m=ntohl(a->mask.s_addr);
    return private_ip(x)&&private_ip(l)&&m&&m!=UINT32_MAX&&!((~m)&((~m)+1u))&&
        !((x^l)&m)&&x!=l&&(x&~m)!=0&&(x&~m)!=~m;
}
static int nonblock(int fd){int one=1;return ioctl(fd,FIONBIO,(char*)&one);}
static int listener(struct in_addr ip){
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0)return -1;
    struct sockaddr_in sa={0};sa.sin_family=AF_INET;sa.sin_port=htons(LS_PORT);sa.sin_addr=ip;
    if(bind(fd,(struct sockaddr*)&sa,sizeof sa)||listen(fd,8)||nonblock(fd)){close(fd);return -1;}
    return fd;
}
static int udp_listener(struct in_addr ip){
    int fd=socket(AF_INET,SOCK_DGRAM,0);
    if(fd<0)return -1;
    struct sockaddr_in sa={0};sa.sin_family=AF_INET;sa.sin_port=htons(LS_PORT);sa.sin_addr.s_addr=htonl(INADDR_ANY);
    ip_mreq join;inet_pton(AF_INET,GROUP,&join.imr_multiaddr);join.imr_interface=ip;
    if(bind(fd,(struct sockaddr*)&sa,sizeof sa)||setsockopt(fd,IPPROTO_IP,IP_ADD_MEMBERSHIP,&join,sizeof join)||nonblock(fd)){
        close(fd);return -1;
    }
    return fd;
}
static void announce(struct app *a,int fd,int flag){
    if(fd<0)return;
    char json[512];int n=ls_peer_json(&a->server,json,sizeof json,flag);if(n<0)return;
    struct sockaddr_in group={0};group.sin_family=AF_INET;group.sin_port=htons(LS_PORT);
    if(inet_pton(AF_INET,GROUP,&group.sin_addr)==1)sendto(fd,json,(size_t)n,0,(struct sockaddr*)&group,sizeof group);
}
static void peer_seen(void *ctx,const struct ls_peer *p,uint32_t ip){
    struct app *a=ctx;if(!same_lan(a,ip)||!strcmp(p->fingerprint,a->server.fingerprint))return;
    unsigned j,old=0;uint32_t now=millis(a);
    for(j=0;j<a->peers_count;j++){
        if(a->peers[j].ip==ip&&a->peers[j].peer.port==p->port)break;
        if((uint32_t)(now-a->peers[j].seen)>(uint32_t)(now-a->peers[old].seen))old=j;
    }
    if(j==a->peers_count){if(a->peers_count<PEERS)a->peers_count++;else j=old;}
    a->peers[j]=(struct peer_entry){*p,ip,now};
}
static void discovery(struct app *a,int fd,uint32_t *last_reply){
    if(fd<0)return;
    static char datagram[1024];
    struct sockaddr_in remote={0};socklen_t alen=sizeof remote;
    int n=recvfrom(fd,datagram,sizeof datagram,0,(struct sockaddr*)&remote,&alen);
    if(n<=0||n>=(int)sizeof datagram||!same_lan(a,remote.sin_addr.s_addr))return;
    struct ls_peer peer;
    if(!ls_parse_peer(datagram,(size_t)n,&peer)){
        peer_seen(a,&peer,remote.sin_addr.s_addr);
        if(peer.announce&&strcmp(peer.fingerprint,a->server.fingerprint)&&(uint32_t)(millis(a)-*last_reply)>=1000){
            *last_reply=millis(a);announce(a,fd,0);
        }
    }
}
/* Process register and discovery callbacks while choosing a destination.
 * Incoming offers are declined while a local sender selection is open. */
static void pump(struct app *a){
    if(observe_power(a))return;
    ls_server_expire(&a->server);
    uint32_t now=millis(a);
    if((uint32_t)(now-a->last_announce)>=10000u&&!a->server.active){a->last_announce=now;announce(a,a->udp,1);}
    discovery(a,a->udp,&a->last_reply);
    struct sockaddr_in from={0};socklen_t len=sizeof from;
    int fd=accept(a->tcp,(struct sockaddr*)&from,&len);
    if(fd>=0){
        if(same_lan(a,from.sin_addr.s_addr)&&!nonblock(fd))ls_server_handle(&a->server,fd,from.sin_addr.s_addr);
        close(fd);
    }
}
static unsigned modal_keys(struct app *a){
    if(observe_power(a))return 0;
    cothread_yield_irq(IRQ_VBLANK);unsigned k=input_keys(a);if(observe_power(a))return 0;
    if(k&KEY_START)a->exit=1;
    return k;
}

static void modal_message(struct app *a,const char *msg){
    a->touch_cancel=0;
    flow_header(FLOW_BOTTOM,"DSi Link","HTTP");
    ls_ui_round(FLOW_BOTTOM,12,30,232,102,8,LS_UI_PANEL);
    flow_wrap(FLOW_BOTTOM,24,53,208,6,msg,LS_UI_TEXT);
    ls_ui_button(FLOW_BOTTOM,12,144,232,36,"OK (A / B)",1);
    ls_ui_present(FLOW_BOTTOM);
    int released=0;
    while(!a->exit){
        unsigned k=modal_keys(a);
        if(!(keysHeld()&(KEY_A|KEY_B|KEY_TOUCH)))released=1;
        if(released&&((k&(KEY_A|KEY_B))||tapped(a,12,144,232,36)))break;
    }
}
static unsigned selection(uint32_t *size){
    unsigned n=0;*size=0;
    for(unsigned j=0;j<catalog.count;j++)if(catalog.items[j].selected){n++;*size+=catalog.items[j].size;}
    return n;
}
/* The top bitmap engine is a dedicated image stage throughout browsing.
 * Controls, thumbnail focus and file selection all live on the touch screen. */
#include "ls_gallery_ui.h"
static unsigned gallery_pending;
static int gallery_touch_pending,gallery_touch_x,gallery_touch_y;
static void gallery_capture(struct app *a,unsigned k){
    const unsigned mask=KEY_START|KEY_SELECT|KEY_A|KEY_B|KEY_X|KEY_Y|
        KEY_UP|KEY_DOWN|KEY_LEFT|KEY_RIGHT|KEY_L|KEY_R;
    gallery_pending|=k&mask;
    if(a->touch_pressed&&!gallery_touch_pending){
        gallery_touch_pending=1;gallery_touch_x=a->touch_x;gallery_touch_y=a->touch_y;
    }
    a->touch_pressed=0;
    if(k&KEY_START)a->exit=1;
}
static int gallery_poll(void *ctx){
    struct app *a=ctx;
    if(observe_power(a))return 1;
    gallery_capture(a,input_keys(a));
    /* Cancel an in-flight decode on navigation. Latch the input so the
     * controller handles even a short press before another screen redraw. */
    return a->exit||gallery_pending||gallery_touch_pending;
}
static void gallery_toggle(unsigned index){
    uint32_t bytes;unsigned n=selection(&bytes);
    struct ls_source *f=&catalog.items[index];
    if(f->selected)f->selected=0;
    else if(n<LS_BATCH_MAX&&f->size<=LS_BATCH_BYTES-bytes)f->selected=1;
}
static void gallery_stage(const char *heading,const char *detail){
    ls_gallery_ui_stage(heading,detail);
    ls_ui_present(LS_UI_TOP);
}
static int photo_gallery(struct app *a,int camera,unsigned *count,uint32_t *total){
    a->touch_cancel=0;
    a->touch_pressed=0;
    gallery_pending=0;gallery_touch_pending=0;
    // Replace the old menu while the filesystem is being enumerated.
    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,12,12,camera?"Camera photos":"Received photos",LS_UI_TEXT,2);
    ls_ui_text(LS_UI_BOTTOM,12,54,"Reading album...",LS_UI_MUTED,1);
    ls_ui_text(LS_UI_BOTTOM,12,72,"Read-only photo access",LS_UI_TEXT,1);
    ls_ui_present(LS_UI_BOTTOM);
    if(camera){
        gallery_stage("Camera photos","Mounting internal NAND read-only...");
        if(!nandInit(true)){modal_message(a,"Cannot mount camera NAND");return 0;}
        nand_WriteProtect(true);
    }
    int mode=camera?LS_CATALOG_CAMERA:LS_CATALOG_INBOX_IMAGES;
    if(ls_catalog_scan(&catalog,camera?LS_CAMERA_ROOT:ROOT,mode)||!catalog.count){
        gallery_stage("No photos",camera?"Camera NAND gallery is empty":"Receive a JPG or PNG first");
        modal_message(a,camera?"Cannot find camera JPEGs":"Receive a JPG or PNG first");return 0;
    }
    unsigned cursor=0,cached_first=UINT32_MAX;
    int result=0,redraw=1,preview_valid=0,preview_err=LS_IMAGE_CANCEL;
    struct ls_image_info preview_info={0};
    while(!a->exit){
        if(observe_power(a))break;
        const unsigned first=cursor/LS_GALLERY_MODERN_PAGE*LS_GALLERY_MODERN_PAGE;
        if(cached_first!=first){ls_gallery_reset();cached_first=first;redraw=1;}
        if(redraw){
            uint32_t bytes;unsigned chosen=selection(&bytes);
            ls_gallery_ui_bottom(&catalog,first,cursor,camera,chosen,bytes,
                !preview_valid,preview_err,&preview_info);
            ls_ui_present(LS_UI_BOTTOM);redraw=0;
        }
        /* A cursor movement invalidates just the top image, not the page's
         * thumbnails. Decode directly into its screen buffer (no second copy). */
        if(!preview_valid&&!gallery_pending&&!gallery_touch_pending){
            gallery_stage("Decoding preview",catalog.items[cursor].name);
            memset(&preview_info,0,sizeof(preview_info));
            preview_err=ls_image_render(&catalog.items[cursor],ls_ui_pixels(LS_UI_TOP),
                                        LS_UI_W,LS_UI_H,LS_UI_W,&preview_info,gallery_poll,a);
            if(observe_power(a)||a->exit)break;
            if(preview_err!=LS_IMAGE_CANCEL){
                preview_valid=1;
                if(preview_err==LS_IMAGE_OK)ls_ui_present(LS_UI_TOP);
                else gallery_stage("Preview unavailable",ls_image_error(preview_err));
                redraw=1;
            }
        }
        if(!gallery_pending&&!gallery_touch_pending)
            gallery_capture(a,modal_keys(a));
        if(a->exit)break;
        unsigned k=gallery_pending,slot=0;gallery_pending=0;
        enum ls_gallery_action action=LS_GALLERY_NONE;
        if(gallery_touch_pending)
            action=ls_gallery_ui_hit(camera,catalog.count-first,gallery_touch_x,gallery_touch_y,&slot);
        gallery_touch_pending=0;
        // Physical buttons are always available. Explicit send/mark actions
        // are required; tapping a thumbnail changes focus only.
        if(k&KEY_B)action=LS_GALLERY_BACK;
        else if(camera&&(k&KEY_Y))action=LS_GALLERY_SEND;
        else if(camera&&(k&KEY_A))action=LS_GALLERY_MARK;
        else if(camera&&(k&KEY_X))action=LS_GALLERY_MARK_PAGE;
        else if(k&KEY_L)action=LS_GALLERY_PAGE_PREV;
        else if(k&KEY_R)action=LS_GALLERY_PAGE_NEXT;
        else if(k&KEY_LEFT)action=LS_GALLERY_PREV;
        else if(k&KEY_RIGHT)action=LS_GALLERY_NEXT;
        if((k&KEY_SELECT)||(!camera&&(k&KEY_A))){
            // The preview already occupies the top. SELECT (or A in inbox)
            // retries an unsupported/cancelled preview instead of changing screens.
            if(preview_err!=LS_IMAGE_OK){preview_valid=0;redraw=1;}
        }
        unsigned old=cursor;
        switch(action){
        case LS_GALLERY_BACK: {
            uint32_t bytes;
            if(camera&&selection(&bytes)){
                for(unsigned j=0;j<catalog.count;j++)catalog.items[j].selected=0;
                redraw=1;continue;
            }
            goto done;
        }
        case LS_GALLERY_SEND: {
            uint32_t bytes;
            if(camera&&selection(&bytes)){
                if(!ls_catalog_collect(&catalog,selected,count,total)){
                    result=1;goto done;
                }
                modal_message(a,"Cannot prepare selected batch");
                preview_valid=0;redraw=1;
            }
            break;
        }
        case LS_GALLERY_MARK:
            if(camera){gallery_toggle(cursor);redraw=1;}
            break;
        case LS_GALLERY_MARK_PAGE: {
            if(!camera)break;
            uint32_t bytes;unsigned chosen=selection(&bytes);
            for(unsigned j=first;j<catalog.count&&j<first+LS_GALLERY_MODERN_PAGE&&chosen<LS_BATCH_MAX;j++){
                struct ls_source *f=&catalog.items[j];
                if(!f->selected&&f->size<=LS_BATCH_BYTES-bytes){f->selected=1;chosen++;bytes+=f->size;}
            }
            redraw=1;break;
        }
        case LS_GALLERY_FOCUS:
            if(first+slot<catalog.count)cursor=first+slot;
            break;
        case LS_GALLERY_PAGE_PREV:
            if(first>0)cursor-=LS_GALLERY_MODERN_PAGE;
            break;
        case LS_GALLERY_PAGE_NEXT:
            if(first+LS_GALLERY_MODERN_PAGE<catalog.count)
                cursor=cursor+LS_GALLERY_MODERN_PAGE<catalog.count?cursor+LS_GALLERY_MODERN_PAGE:catalog.count-1;
            break;
        case LS_GALLERY_PREV:
            cursor=cursor?cursor-1:catalog.count-1;break;
        case LS_GALLERY_NEXT:
            cursor=(cursor+1)%catalog.count;break;
        case LS_GALLERY_NONE:
        default:
            if(k&KEY_UP)cursor=cursor>=3?cursor-3:0;
            else if(k&KEY_DOWN)cursor=cursor+3<catalog.count?cursor+3:catalog.count-1;
            break;
        }
        if(old!=cursor){
            preview_valid=0;preview_err=LS_IMAGE_CANCEL;redraw=1;continue;
        }
        if(!preview_valid||a->exit)continue;
        // Load one thumbnail per idle iteration, prioritizing the focused
        // slot. Cache reset does not write to SD/NAND.
        unsigned load=cursor-first;
        if(ls_gallery_slot_loaded(load)){
            for(load=0;load<LS_GALLERY_MODERN_PAGE&&first+load<catalog.count;load++)
                if(!ls_gallery_slot_loaded(load))break;
        }
        if(load<LS_GALLERY_MODERN_PAGE&&first+load<catalog.count&&!ls_gallery_slot_loaded(load)){
            ls_gallery_slot_load(&catalog,first,load,gallery_poll,a);
            redraw=1;
        }
        if(!a->exit&&!gallery_pending&&!gallery_touch_pending&&
            (uint32_t)(millis(a)-a->last_announce)>=10000u){
            pump(a);a->cancel=0;
        }
    }
done:
    gallery_pending=0;gallery_touch_pending=0;
    a->touch_pressed=0;
    return result;
}
static void run_received_gallery(struct app *a){
    a->mode=1;a->cancel=0;
    (void)photo_gallery(a,0,NULL,NULL);
    a->cancel=0;a->mode=0;ui(a);
}

static int file_picker(struct app *a,int camera,unsigned *count,uint32_t *total){
    a->touch_cancel=0;
    if(camera)return photo_gallery(a,1,count,total);
    char path[LS_SOURCE_PATH];strcpy(path,"sd:/");
    unsigned cursor=0;int rescan=1,redraw=1;
    enum {PAGE=5};
    while(!a->exit){
        if(rescan){
            flow_header(FLOW_TOP,"SD CARD",NULL);
            ls_ui_text(FLOW_TOP,12,44,"Reading directory...",LS_UI_TOP_TEXT,1);
            ls_ui_present(FLOW_TOP);
            if(ls_catalog_scan(&catalog,path,camera)){modal_message(a,"Cannot read selected directory");return 0;}
            cursor=0;rescan=0;redraw=1;
        }
        uint32_t bytes;unsigned chosen=selection(&bytes),first=cursor/PAGE*PAGE;
        if(redraw){
            char line[64];
            flow_header(FLOW_TOP,"SD CARD","FILES");
            ls_ui_text_fit(FLOW_TOP,12,29,232,"Select files",LS_UI_TOP_TEXT,2);
            const char *tail=path;size_t plen=strlen(path);if(plen>37)tail=path+plen-37;
            ls_ui_text_fit(FLOW_TOP,12,53,232,tail,LS_UI_TOP_MUTED,1);
            ls_ui_round(FLOW_TOP,12,70,232,74,7,FLOW_DARK_PANEL);
            if(catalog.count){
                struct ls_source *f=&catalog.items[cursor];
                ls_ui_text(FLOW_TOP,22,78,f->directory?"FOLDER":"FILE",LS_UI_TOP_MUTED,1);
                flow_wrap_exact(FLOW_TOP,22,91,212,4,f->name,LS_UI_TOP_TEXT);
                if(!f->directory){
                    snprintf(line,sizeof line,"%lu KiB",(unsigned long)((f->size+1023)/1024));
                    ls_ui_text_fit(FLOW_TOP,22,133,212,line,LS_UI_TOP_MUTED,1);
                }
            }else ls_ui_text(FLOW_TOP,22,96,"No eligible files",LS_UI_TOP_MUTED,1);
            snprintf(line,sizeof line,"%u / %u selected   %lu KiB",chosen,LS_BATCH_MAX,(unsigned long)((bytes+1023)/1024));
            ls_ui_text_fit(FLOW_TOP,12,155,232,line,LS_UI_TOP_TEXT,1);
            if(catalog.truncated)ls_ui_text(FLOW_TOP,12,174,"List capped at 1024 entries",LS_UI_TOP_MUTED,1);
            else if(catalog.skipped){
                snprintf(line,sizeof line,"%u skipped",catalog.skipped);
                ls_ui_text_fit(FLOW_TOP,12,174,232,line,LS_UI_TOP_MUTED,1);
            }else ls_ui_text(FLOW_TOP,12,174,"Original files stay intact",LS_UI_TOP_MUTED,1);
            snprintf(line,sizeof line,"%u/%u",catalog.count?first/PAGE+1:0,(catalog.count+PAGE-1)/PAGE);
            flow_header(FLOW_BOTTOM,"SD file browser",line);
            for(unsigned q=first;q<catalog.count&&q<first+PAGE;q++){
                struct ls_source *f=&catalog.items[q];int y=27+(int)(q-first)*22;
                uint16_t bg=q==cursor?LS_UI_LINE:LS_UI_PANEL;
                ls_ui_round(FLOW_BOTTOM,8,y,240,21,4,bg);
                if(q==cursor)ls_ui_rect(FLOW_BOTTOM,8,y+4,3,13,LS_UI_ACCENT);
                ls_ui_text(FLOW_BOTTOM,16,y+6,f->directory?"/":f->selected?"Y":"-",f->selected?LS_UI_ACCENT:LS_UI_MUTED,1);
                ls_ui_text_fit(FLOW_BOTTOM,34,y+6,205,f->name,LS_UI_TEXT,1);
            }
            if(!catalog.count)ls_ui_text(FLOW_BOTTOM,12,66,"No files here",LS_UI_MUTED,1);
            ls_ui_button(FLOW_BOTTOM,8,140,58,23,"Back",0);
            ls_ui_button(FLOW_BOTTOM,70,140,44,23,"<",0);
            ls_ui_button(FLOW_BOTTOM,118,140,44,23,">",0);
            ls_ui_button(FLOW_BOTTOM,166,140,82,23,"Mark page",0);
            ls_ui_button(FLOW_BOTTOM,8,166,128,23,catalog.count&&catalog.items[cursor].directory?"Open (A)":"Mark (A)",0);
            ls_ui_button(FLOW_BOTTOM,140,166,108,23,"Send (Y)",chosen!=0);
            ls_ui_present(FLOW_TOP);ls_ui_present(FLOW_BOTTOM);redraw=0;
        }
        unsigned k=modal_keys(a);if(a->exit)break;
        if(a->touch_pressed){
            if(tapped(a,8,140,58,23))k|=KEY_B;
            else if(tapped(a,70,140,44,23))k|=KEY_L;
            else if(tapped(a,118,140,44,23))k|=KEY_R;
            else if(tapped(a,166,140,82,23))k|=KEY_X;
            else if(tapped(a,8,166,128,23))k|=KEY_A;
            else if(tapped(a,140,166,108,23))k|=KEY_Y;
            else for(unsigned q=first;q<catalog.count&&q<first+PAGE;q++){
                if(tapped(a,8,27+(int)(q-first)*22,240,21)){cursor=q;redraw=1;break;}
            }
        }
        if(k&KEY_B){
            if(chosen){for(unsigned u=0;u<catalog.count;u++)catalog.items[u].selected=0;redraw=1;continue;}
            if(!strcmp(path,"sd:/"))break;
            char *slash=strrchr(path,'/');if(slash==path+3)path[4]=0;else *slash=0;
            rescan=1;continue;
        }
        if(k&KEY_Y){if(chosen&&!ls_catalog_collect(&catalog,selected,count,total))return 1;redraw=1;continue;}
        if(!catalog.count)continue;
        if(k&KEY_UP){cursor=(cursor+catalog.count-1)%catalog.count;redraw=1;}
        if(k&KEY_DOWN){cursor=(cursor+1)%catalog.count;redraw=1;}
        if(k&KEY_L){cursor=cursor>=PAGE?cursor-PAGE:0;redraw=1;}
        if(k&KEY_R){cursor=cursor+PAGE<catalog.count?cursor+PAGE:catalog.count-1;redraw=1;}
        if(k&KEY_A){
            struct ls_source *f=&catalog.items[cursor];
            if(f->directory){if(!chosen){strcpy(path,f->path);rescan=1;}}
            else if(f->selected)f->selected=0;
            else if(chosen<LS_BATCH_MAX&&f->size<=LS_BATCH_BYTES-bytes)f->selected=1;
            redraw=1;
        }
        if(k&KEY_X){
            for(unsigned q=first;q<catalog.count&&q<first+PAGE&&chosen<LS_BATCH_MAX;q++){
                struct ls_source *f=&catalog.items[q];
                if(!f->directory&&!f->selected&&f->size<=LS_BATCH_BYTES-bytes){f->selected=1;chosen++;bytes+=f->size;}
            }
            redraw=1;
        }
        if((uint32_t)(millis(a)-a->last_announce)>=10000u)pump(a);
    }
    return 0;
}

static int manual_ip(struct app *a,uint32_t *ip,uint16_t *port){
    a->touch_cancel=0;
    uint32_t n=ntohl(a->address.s_addr);unsigned v[5]={n>>24,(n>>16)&255,(n>>8)&255,1,LS_PORT},field=3;
    int redraw=1;
    while(!a->exit){
        if(redraw){
            char line[64];
            flow_header(FLOW_TOP,"MANUAL RECEIVER","HTTP");
            ls_ui_text_fit(FLOW_TOP,12,30,232,"Receiver address",LS_UI_TOP_TEXT,2);
            snprintf(line,sizeof line,"%u.%u.%u.%u:%u",v[0],v[1],v[2],v[3],v[4]);
            ls_ui_round(FLOW_TOP,12,62,232,39,7,FLOW_DARK_PANEL);
            ls_ui_text_fit(FLOW_TOP,22,75,212,line,LS_UI_TOP_TEXT,strlen(line)>17?1:2);
            flow_wrap(FLOW_TOP,12,119,232,3,"Find the receiver's IPv4 address and port in LocalSend. Same private subnet only.",LS_UI_TOP_MUTED);
            ls_ui_text(FLOW_TOP,12,171,"Encryption must be off.",LS_UI_TOP_MUTED,1);
            flow_header(FLOW_BOTTOM,"Edit IPv4 / port",NULL);
            ls_ui_text(FLOW_BOTTOM,12,30,"Tap a field, then adjust",LS_UI_MUTED,1);
            for(unsigned i=0;i<5;i++){
                int x=8+(int)i*46,w=i==4?56:42;
                ls_ui_text(FLOW_BOTTOM,x+4,48,i==4?"PORT":"IP",LS_UI_MUTED,1);
                snprintf(line,sizeof line,"%u",v[i]);
                ls_ui_button(FLOW_BOTTOM,x,60,w,34,line,field==i);
            }
            ls_ui_button(FLOW_BOTTOM,8,106,57,31,"-10",0);
            ls_ui_button(FLOW_BOTTOM,69,106,57,31,"-1",0);
            ls_ui_button(FLOW_BOTTOM,130,106,57,31,"+1",0);
            ls_ui_button(FLOW_BOTTOM,191,106,57,31,"+10",0);
            ls_ui_button(FLOW_BOTTOM,8,149,80,33,"Back (B)",0);
            ls_ui_button(FLOW_BOTTOM,92,149,156,33,"Connect (A)",1);
            ls_ui_present(FLOW_TOP);ls_ui_present(FLOW_BOTTOM);redraw=0;
        }
        unsigned k=modal_keys(a);if(a->exit)break;
        if(tapped(a,8,149,80,33))k|=KEY_B;
        if(tapped(a,92,149,156,33))k|=KEY_A;
        if(tapped(a,8,106,57,31))k|=KEY_L;
        if(tapped(a,69,106,57,31))k|=KEY_DOWN;
        if(tapped(a,130,106,57,31))k|=KEY_UP;
        if(tapped(a,191,106,57,31))k|=KEY_R;
        for(unsigned i=0;i<5;i++){
            if(tapped(a,8+(int)i*46,60,i==4?56:42,34)){field=i;redraw=1;break;}
        }
        if(k&KEY_B)break;
        if(k&KEY_LEFT){field=(field+4)%5;redraw=1;}
        if(k&KEY_RIGHT){field=(field+1)%5;redraw=1;}
        unsigned max=field==4?65535:255,min=field==4?1:0;
        int delta=(k&KEY_UP)?1:(k&KEY_DOWN)?-1:(k&KEY_R)?10:(k&KEY_L)?-10:0;
        if(delta){int x=(int)v[field]+delta;if(x<(int)min)x=min;if(x>(int)max)x=max;v[field]=(unsigned)x;redraw=1;}
        if(k&KEY_A){
            uint32_t result=htonl(v[0]<<24|v[1]<<16|v[2]<<8|v[3]);
            if(same_lan(a,result)){*ip=result;*port=(uint16_t)v[4];return 1;}
            modal_message(a,"Not a valid local peer");redraw=1;
        }
    }
    return 0;
}

static int choose_peer(struct app *a,uint32_t *ip,uint16_t *port){
    a->touch_cancel=0;
    enum {PAGE=4};unsigned cursor=0;uint32_t draw=0;
    announce(a,a->udp,1);
    while(!a->exit){
        unsigned k=draw?modal_keys(a):0;if(a->exit)return 0;
        unsigned first=cursor/PAGE*PAGE;
        if(draw){
        if(tapped(a,8,166,74,23))k|=KEY_B;
        if(tapped(a,86,166,162,23))k|=KEY_A;
        if(tapped(a,8,139,56,24))k|=KEY_L;
        if(tapped(a,68,139,56,24))k|=KEY_R;
        if(tapped(a,128,139,56,24))k|=KEY_Y;
        if(tapped(a,188,139,60,24))k|=KEY_X;
        for(unsigned j=first;j<a->peers_count&&j<first+PAGE;j++){
            if(tapped(a,8,28+(int)(j-first)*26,240,25)){cursor=j;draw=0;break;}
        }
        }
        if(k&KEY_B)return 0;
        if(k&KEY_X){if(manual_ip(a,ip,port))return 1;draw=0;continue;}
        if(k&KEY_Y){announce(a,a->udp,1);draw=0;}
        if(a->peers_count){
            if(k&KEY_DOWN){cursor=(cursor+1)%a->peers_count;draw=0;}
            if(k&KEY_UP){cursor=(cursor+a->peers_count-1)%a->peers_count;draw=0;}
            if(k&KEY_L){cursor=cursor>=PAGE?cursor-PAGE:0;draw=0;}
            if(k&KEY_R){cursor=cursor+PAGE<a->peers_count?cursor+PAGE:a->peers_count-1;draw=0;}
            if(k&KEY_A){struct peer_entry *p=&a->peers[cursor];if(same_lan(a,p->ip)){*ip=p->ip;*port=p->peer.port;return 1;}}
        }
        pump(a);
        if((uint32_t)(millis(a)-draw)>=500||!draw){
            char line[64];
            draw=millis(a);
            flow_header(FLOW_TOP,"SEND TO","HTTP");
            if(a->peers_count){
                struct peer_entry *p=&a->peers[cursor];
                char alias[65];printable(alias,p->peer.alias,sizeof alias);
                struct in_addr addr={.s_addr=p->ip};
                ls_ui_text_fit(FLOW_TOP,12,30,232,"Choose receiver",LS_UI_TOP_TEXT,2);
                ls_ui_round(FLOW_TOP,12,61,232,64,8,FLOW_DARK_PANEL);
                flow_wrap_exact(FLOW_TOP,22,70,212,2,alias,LS_UI_TOP_TEXT);
                snprintf(line,sizeof line,"%s:%u",inet_ntoa(addr),p->peer.port);
                ls_ui_text_fit(FLOW_TOP,22,98,212,line,LS_UI_TOP_MUTED,1);
                ls_ui_text(FLOW_TOP,22,112,"Identity not verified",LS_UI_TOP_MUTED,1);
            }else{
                ls_ui_text_fit(FLOW_TOP,12,30,232,"Finding devices",LS_UI_TOP_TEXT,2);
                ls_ui_round(FLOW_TOP,12,61,232,64,8,FLOW_DARK_PANEL);
                flow_wrap(FLOW_TOP,22,73,212,3,"No receiver yet. Open LocalSend to receive or use manual address.",LS_UI_TOP_TEXT);
            }
            flow_wrap(FLOW_TOP,12,141,232,3,"Turn encryption OFF in LocalSend. Use a trusted private network.",LS_UI_TOP_MUTED);
            first=cursor/PAGE*PAGE;
            snprintf(line,sizeof line,"%u/%u",a->peers_count?first/PAGE+1:0,(a->peers_count+PAGE-1)/PAGE);
            flow_header(FLOW_BOTTOM,"Nearby devices",line);
            for(unsigned j=first;j<a->peers_count&&j<first+PAGE;j++){
                int y=28+(int)(j-first)*26;
                char alias[65];printable(alias,a->peers[j].peer.alias,sizeof alias);
                struct in_addr addr={.s_addr=a->peers[j].ip};
                ls_ui_round(FLOW_BOTTOM,8,y,240,25,4,j==cursor?LS_UI_LINE:LS_UI_PANEL);
                if(j==cursor)ls_ui_rect(FLOW_BOTTOM,8,y+4,3,17,LS_UI_ACCENT);
                ls_ui_text_fit(FLOW_BOTTOM,17,y+4,222,alias,LS_UI_TEXT,1);
                snprintf(line,sizeof line,"%s:%u",inet_ntoa(addr),a->peers[j].peer.port);
                ls_ui_text_fit(FLOW_BOTTOM,17,y+14,222,line,LS_UI_MUTED,1);
            }
            if(!a->peers_count)ls_ui_text(FLOW_BOTTOM,12,68,"Waiting for devices...",LS_UI_MUTED,1);
            ls_ui_button(FLOW_BOTTOM,8,139,56,24,"<",0);
            ls_ui_button(FLOW_BOTTOM,68,139,56,24,">",0);
            ls_ui_button(FLOW_BOTTOM,128,139,56,24,"Scan",0);
            ls_ui_button(FLOW_BOTTOM,188,139,60,24,"Manual",0);
            ls_ui_button(FLOW_BOTTOM,8,166,74,23,"Back",0);
            ls_ui_button(FLOW_BOTTOM,86,166,162,23,"Select (A)",a->peers_count!=0);
            ls_ui_present(FLOW_TOP);ls_ui_present(FLOW_BOTTOM);
        }
    }
    return 0;
}

static void send_draw(struct app *a){
    char line[64];a->touch_cancel=1;
    flow_header(FLOW_TOP,"OUTGOING TRANSFER","HTTP");
    ls_ui_text(FLOW_TOP,12,30,"Sending",LS_UI_TOP_TEXT,2);
    if(a->send_count){
        snprintf(line,sizeof line,"File %u of %u",a->send_index,a->send_count);
        ls_ui_text(FLOW_TOP,16,57,line,LS_UI_TOP_MUTED,1);
    }else ls_ui_text(FLOW_TOP,16,57,"Contacting receiver",LS_UI_TOP_MUTED,1);
    flow_wrap_exact(FLOW_TOP,16,70,224,3,a->filename,LS_UI_TOP_TEXT);
    flow_progress(FLOW_TOP,a->received,a->total,112);
    flow_wrap(FLOW_TOP,16,158,224,3,a->status,LS_UI_TOP_MUTED);
    flow_transfer_bottom("Outgoing files","Accept the transfer on your phone or PC.","Read-only originals. HTTP not encrypted.");
    ls_ui_present(FLOW_TOP);ls_ui_present(FLOW_BOTTOM);
    a->last_draw=millis(a);
}
static void send_status(void *ctx,const char *msg){
    struct app *a=ctx;printable(a->status,msg,sizeof a->status);send_draw(a);
}
static void send_progress(void *ctx,const char *name,unsigned index,unsigned count,uint32_t done,uint32_t total){
    struct app *a=ctx;printable(a->filename,name,sizeof a->filename);a->send_index=index;a->send_count=count;a->received=done;a->total=total;
    if((uint32_t)(millis(a)-a->last_draw)>150||done==total)send_draw(a);
}

static void run_sender(struct app *a,int camera){
    a->mode=1;a->cancel=0;a->touch_cancel=0;
    unsigned count=0;uint32_t total=0;
    if(!file_picker(a,camera,&count,&total)||a->exit)goto done;
    a->cancel=0;
    uint32_t ip;uint16_t port;
    if(!choose_peer(a,&ip,&port)||a->exit)goto done;
    static const struct ls_sender_callbacks cb={millis,ui_poll,send_status,send_progress};
    struct ls_peer peer;char identity[512];
    if(ls_peer_json(&a->server,identity,sizeof identity,-1)<0)goto done;
    a->filename[0]=0;a->cancel=0;a->total=a->received=0;
    a->send_index=a->send_count=0;
    send_status(a,"Contacting selected receiver");
    if(ls_client_register(ip,port,identity,&cb,a,&peer)){
        a->cancel=0;
        if(!a->exit)modal_message(a,"HTTP receiver not reachable");
        goto done;
    }
    a->touch_cancel=0;
    char alias[65],line[80];printable(alias,peer.alias,sizeof alias);struct in_addr addr={.s_addr=ip};
    flow_header(FLOW_TOP,"CONFIRM SEND","HTTP");
    ls_ui_text_fit(FLOW_TOP,12,29,232,"Send files?",LS_UI_TOP_TEXT,2);
    ls_ui_round(FLOW_TOP,12,56,232,63,8,FLOW_DARK_PANEL);
    flow_wrap_exact(FLOW_TOP,22,64,212,2,alias,LS_UI_TOP_TEXT);
    snprintf(line,sizeof line,"%s:%u",inet_ntoa(addr),port);
    ls_ui_text_fit(FLOW_TOP,22,91,212,line,LS_UI_TOP_MUTED,1);
    ls_ui_text(FLOW_TOP,22,104,"Identity not verified",LS_UI_TOP_MUTED,1);
    snprintf(line,sizeof line,"%u files / %lu KiB",count,(unsigned long)((total+1023)/1024));
    ls_ui_text_fit(FLOW_TOP,12,134,232,line,LS_UI_TOP_TEXT,1);
    ls_ui_text_fit(FLOW_TOP,12,151,232,camera?"Camera originals from NAND":"Selected SD files",LS_UI_TOP_MUTED,1);
    ls_ui_text(FLOW_TOP,12,173,"No original files will change.",LS_UI_TOP_MUTED,1);
    flow_header(FLOW_BOTTOM,"Confirm transfer","HTTP");
    ls_ui_round(FLOW_BOTTOM,12,31,232,88,8,LS_UI_PANEL);
    ls_ui_text(FLOW_BOTTOM,22,42,"Not encrypted",LS_UI_DANGER,1);
    flow_wrap(FLOW_BOTTOM,22,58,212,4,"Send only to the intended device on a trusted private network.",LS_UI_TEXT);
    ls_ui_button(FLOW_BOTTOM,12,145,80,35,"Back (B)",0);
    ls_ui_button(FLOW_BOTTOM,100,145,144,35,"Send files (A)",1);
    ls_ui_present(FLOW_TOP);ls_ui_present(FLOW_BOTTOM);
    int confirmed=0,released=0;
    while(!a->exit){
        unsigned k=modal_keys(a);
        if(!(keysHeld()&(KEY_A|KEY_B|KEY_TOUCH)))released=1;
        if(!released)continue;
        if(k&KEY_B||tapped(a,12,145,80,35))break;
        if(k&KEY_A||tapped(a,100,145,144,35)){confirmed=1;break;}
    }
    if(!confirmed||a->exit)goto done;
    a->cancel=0;struct ls_send_result r;
    /* Switch the confirmation controls to a cancel-only transfer screen
     * before any poll can interpret touch coordinates as cancellation. */
    send_status(a,"Preparing selected files");
    int rc=ls_client_send(ip,port,identity,selected,count,&cb,a,&r);
    a->cancel=0;a->touch_cancel=0;
    flow_header(FLOW_TOP,"TRANSFER RESULT","HTTP");
    ls_ui_text_fit(FLOW_TOP,12,31,232,rc?"Batch stopped":"Batch complete",LS_UI_TOP_TEXT,2);
    ls_ui_round(FLOW_TOP,12,61,232,76,8,FLOW_DARK_PANEL);
    snprintf(line,sizeof line,"Accepted: %u / %u",r.accepted,count);
    ls_ui_text_fit(FLOW_TOP,22,73,212,line,LS_UI_TOP_TEXT,1);
    snprintf(line,sizeof line,"Confirmed sent: %u",r.sent);
    ls_ui_text_fit(FLOW_TOP,22,94,212,line,LS_UI_TOP_TEXT,1);
    snprintf(line,sizeof line,"Skipped: %u",r.skipped);
    ls_ui_text_fit(FLOW_TOP,22,115,212,line,LS_UI_TOP_TEXT,1);
    flow_wrap(FLOW_TOP,12,147,232,4,r.message,LS_UI_TOP_MUTED);
    ls_ui_present(FLOW_TOP);
    if(!a->exit)modal_message(a,"Original files left intact");
done:
    a->cancel=0;a->touch_cancel=0;a->mode=0;a->filename[0]=0;a->received=a->total=0;
    printable(a->status,"Ready - send or receive",sizeof a->status);ui(a);
}
// Shared boot/shutdown screens use the same original DSi Link palette.
static void boot_hero(const char *title,const char *subtitle){
    ls_ui_begin(LS_UI_TOP,LS_UI_TOP_BG);
    // Two simple devices and a link; original UI artwork.
    ls_ui_round(LS_UI_TOP,26,20,56,42,8,LS_UI_RGB(40,61,75));
    ls_ui_round(LS_UI_TOP,32,26,44,13,3,LS_UI_RGB(113,203,186));
    ls_ui_round(LS_UI_TOP,32,43,44,13,3,LS_UI_RGB(71,130,141));
    ls_ui_round(LS_UI_TOP,177,15,33,52,7,LS_UI_RGB(40,61,75));
    ls_ui_round(LS_UI_TOP,182,22,23,36,3,LS_UI_RGB(113,203,186));
    for(int i=0;i<5;i++)ls_ui_round(LS_UI_TOP,91+i*16,38,7,7,3,LS_UI_RGB(113,203,186));
    ls_ui_text_fit(LS_UI_TOP,18,80,220,title,LS_UI_TOP_TEXT,3);
    ls_ui_text_fit(LS_UI_TOP,20,112,216,subtitle,LS_UI_TOP_MUTED,1);
    ls_ui_round(LS_UI_TOP,18,132,220,47,7,LS_UI_RGB(40,61,75));
    ls_ui_text(LS_UI_TOP,29,142,"By Abdulwahab Fanar",LS_UI_TOP_TEXT,1);
    ls_ui_text(LS_UI_TOP,207,142,"0.5.1",LS_UI_TOP_MUTED,1);
    ls_ui_text(LS_UI_TOP,29,161,"github.com/Wh0ba/DSiLink",LS_UI_RGB(113,203,186),1);
    ls_ui_present(LS_UI_TOP);
}
static void boot_warning(void){
    boot_hero("DSi Link","Send and receive on your network");
    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,12,12,"Connect to LocalSend",LS_UI_TEXT,2);
    ls_ui_round(LS_UI_BOTTOM,12,35,232,86,7,LS_UI_PANEL);
    ls_ui_text(LS_UI_BOTTOM,21,44,"HTTP - NOT ENCRYPTED",LS_UI_DANGER,1);
    ls_ui_text(LS_UI_BOTTOM,21,58,"Use a trusted private LAN only.",LS_UI_TEXT,1);
    ls_ui_text(LS_UI_BOTTOM,21,69,"Turn encryption OFF in LocalSend.",LS_UI_TEXT,1);
    ls_ui_text(LS_UI_BOTTOM,21,80,"Peer identity is not verified.",LS_UI_TEXT,1);
    ls_ui_text(LS_UI_BOTTOM,21,97,"Camera NAND stays read-only.",LS_UI_MUTED,1);
    ls_ui_text(LS_UI_BOTTOM,12,130,"A: enable  /  START: exit",LS_UI_MUTED,1);
    ls_ui_button(LS_UI_BOTTOM,12,144,142,36,"Enable HTTP",1);
    ls_ui_button(LS_UI_BOTTOM,164,144,80,36,"Exit",0);
    ls_ui_present(LS_UI_BOTTOM);
}
static void boot_progress(const char *message,unsigned step){
    boot_hero("Connecting",message);
    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,12,12,"Getting ready",LS_UI_TEXT,2);
    const char *labels[]={"Mount local storage","Connect saved Wi-Fi","Start LocalSend"};
    for(unsigned i=0;i<3;i++){
        int y=42+(int)i*35;
        ls_ui_round(LS_UI_BOTTOM,12,y,232,29,6,LS_UI_PANEL);
        ls_ui_round(LS_UI_BOTTOM,22,y+8,13,13,6,i<=step?LS_UI_ACCENT:LS_UI_LINE);
        ls_ui_text(LS_UI_BOTTOM,44,y+11,labels[i],LS_UI_TEXT,1);
    }
    ls_ui_text(LS_UI_BOTTOM,12,161,"Power: stop when ready",LS_UI_MUTED,1);
    ls_ui_present(LS_UI_BOTTOM);
}
static void stopped_screen(const char *message){
    ls_ui_begin(LS_UI_TOP,LS_UI_TOP_BG);
    ls_ui_text(LS_UI_TOP,18,62,"Offline",LS_UI_TOP_TEXT,3);
    ls_ui_text_fit(LS_UI_TOP,18,104,220,message,LS_UI_TOP_MUTED,1);
    ls_ui_present(LS_UI_TOP);
    ls_ui_begin(LS_UI_BOTTOM,LS_UI_BG);
    ls_ui_text(LS_UI_BOTTOM,12,12,"LocalSend is stopped",LS_UI_TEXT,2);
    ls_ui_round(LS_UI_BOTTOM,12,40,232,62,7,LS_UI_PANEL);
    ls_ui_text_fit(LS_UI_BOTTOM,22,54,212,message,LS_UI_TEXT,1);
    ls_ui_text(LS_UI_BOTTOM,22,74,"Return to your homebrew menu.",LS_UI_MUTED,1);
    ls_ui_button(LS_UI_BOTTOM,12,144,232,36,"Exit  (START)",1);
    ls_ui_present(LS_UI_BOTTOM);
}
int main(void){
    defaultExceptionHandler();
    fifoSetValue32Handler(DSILINK_POWER_CHANNEL,power_message,NULL);
    ls_ui_init();
    (void)input_keys(&app); /* Prime the stylus latch before the consent screen. */
    boot_warning();
    int start=0,wifi=0,tcp=-1,udp=-1,released=0;
    const char *stop="HTTP stopped.";
    while(!start){
        cothread_yield_irq(IRQ_VBLANK);unsigned k=input_keys(&app);
        if(observe_power(&app))goto done;
        if((k&KEY_START)||tapped(&app,164,144,80,36)){app.exit=1;goto done;}
        if(!(keysHeld()&(KEY_A|KEY_TOUCH)))released=1;
        if(released&&((k&KEY_A)||tapped(&app,12,144,142,36)))start=1;
    }
    boot_progress("Mounting local storage...",0);
    if(!isDSiMode()||!fatInitDefault()){stop="Need DSi mode and filesystem";goto done;}
    if(observe_power(&app))goto done;
    boot_progress("Connecting saved Wi-Fi...",1);
    if(!Wifi_InitDefault(WFC_CONNECT|WIFI_ATTEMPT_DSI_MODE)){stop="Wi-Fi connection failed";goto done;}
    wifi=1;if(observe_power(&app))goto done;struct in_addr gateway={0},dns1={0},dns2={0};
    app.address=Wifi_GetIPInfo(&gateway,&app.mask,&dns1,&dns2);
    uint32_t ip=ntohl(app.address.s_addr),mask=ntohl(app.mask.s_addr);
    if(!private_ip(ip)||!mask||mask==UINT32_MAX||((~mask)&((~mask)+1u))){stop="Need private LAN IPv4";goto done;}
    boot_progress("Starting LocalSend...",2);
    static const struct ls_callbacks callbacks={millis,ui_poll,approve,rand_bytes,progress,notice,peer_seen,receive_file};
    ls_server_init(&app.server,ROOT,&callbacks,&app);
    tcp=listener(app.address);
    if(tcp<0){stop="HTTP listener failed";goto done;}
    udp=udp_listener(app.address);
    app.tcp=tcp;app.udp=udp;
    printable(app.status,udp>=0?"Ready / discovering":"Ready / use manual IP",sizeof app.status);ui(&app);
    app.last_announce=millis(&app);app.last_reply=app.last_announce-1000;announce(&app,udp,1);
    while(!app.exit){
        ui_poll(&app);
        if(app.cancel){ls_server_stop(&app.server);app.cancel=0;notice(&app,"Cancelled");
            if(app.exit)break;
            continue; /* Do not reinterpret a transfer-cancel tap as a home tap. */
        }
        if(app.exit)break;
        unsigned k=app.keys;
        if(!app.server.active){
            // Home buttons are not active on approval/progress or gallery screens.
            if(tapped(&app,12,38,232,36))k|=KEY_X;
            else if(tapped(&app,12,80,232,36))k|=KEY_Y;
            else if(tapped(&app,12,122,232,36))k|=KEY_L;
            else if(tapped(&app,176,166,68,22))k|=KEY_START;
            if(k&KEY_START){app.exit=1;break;}
            if(k&(KEY_X|KEY_Y)){app.touch_cancel=0;run_sender(&app,(k&KEY_X)!=0);continue;}
            if(k&KEY_L){app.touch_cancel=0;run_received_gallery(&app);continue;}
        }
        pump(&app);
        if(app.cancel){ls_server_stop(&app.server);app.cancel=0;notice(&app,"Cancelled");}
    }
    ls_server_stop(&app.server);
done:
    if(udp>=0)close(udp);
    if(tcp>=0)close(tcp);
    if(wifi){Wifi_DisconnectAP();Wifi_DisableWifi();}
    if(!app.exit)stopped_screen(stop);
    while(!app.exit){
        cothread_yield_irq(IRQ_VBLANK);unsigned k=input_keys(&app);
        if(observe_power(&app)||(k&KEY_START)||tapped(&app,12,144,232,36))break;
    }
    shutdown_if_requested();
    return 0;
}
