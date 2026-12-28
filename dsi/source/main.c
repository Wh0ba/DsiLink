#include <nds.h>
#include <dswifi9.h>
#include <fat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/time.h>
#include <unistd.h>
#include <stdio.h>
#include <sys/stat.h>
#include <errno.h>

extern int probe(int fd);
static PrintConsole top,bottom;
#include "art.h"
static int addr[]={192,168,1,2,4747};

static unsigned pollKeys(void){
    cothread_yield_irq(IRQ_VBLANK);
    scanKeys();
    return keysDownRepeat() | keysDown();
}
#include "ui.h"
int progress(unsigned done){
    meter(done);
    pollKeys();
    return keysHeld()&KEY_B;
}
static int session(void){
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0)return 1;
    struct timeval tv={15,0};
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
    struct sockaddr_in sa={0};
    sa.sin_family=AF_INET;
    sa.sin_port=htons(addr[4]);
    sa.sin_addr.s_addr=htonl(((uint32_t)addr[0]<<24)|(addr[1]<<16)|(addr[2]<<8)|addr[3]);
    int e=1;
    if(!connect(fd,(struct sockaddr*)&sa,sizeof sa)){
        status("Connected");
        e=probe(fd);
    }
    close(fd);
    return e;
}
int main(void){
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    consoleInit(&top,0,BgType_Text4bpp,BgSize_T_256x256,31,0,true,true);
    consoleInit(&bottom,0,BgType_Text4bpp,BgSize_T_256x256,31,0,false,true);
    BG_PALETTE[0]=RGB15(3,4,10);
    BG_PALETTE_SUB[0]=RGB15(3,7,10);
    BG_PALETTE[127]=RGB15(27,29,31);
    BG_PALETTE_SUB[127]=RGB15(23,31,29);
    BG_PALETTE[255]=RGB15(12,31,27);
    BG_PALETTE_SUB[255]=RGB15(23,31,29);
    keysSetRepeat(18,3);
    status("Checking SD");
    if(!isDSiMode()||!fatInitDefault()||(mkdir("sd:/DSiLink",0777)&&errno!=EEXIST)){
        status("Need DSi mode + writable SD");
        goto exit_screen;
    }
    int field=0,wifi=0;
    const char *msg="Disconnected";
    for(;;){
        status(msg);
        controls(field);
        unsigned k;
        unsigned frame=0;
        do {
            k=pollKeys();
            if(++frame%12==0) devices((frame/12)%6);
        } while(!k);
        if(k&KEY_TOUCH){
            touchPosition t;
            touchRead(&t);
            if(t.py>=48&&t.py<128) {
                field=(t.py-48)/16;
                if(t.px<68) k|=KEY_DOWN;
                if(t.px>182) k|=KEY_UP;
            } else if(t.py>=152&&t.px<144) k|=KEY_A;
        }
        if(k&KEY_START)return 0;
        if(k&KEY_LEFT) field=(field+4)%5;
        if(k&KEY_RIGHT)field=(field+1)%5;
        int max=field==4?65535:256,min=field==4;
        int step=(k&KEY_UP)?1:(k&KEY_DOWN)?-1:(k&KEY_L)?-100:(k&KEY_R)?100:0;
        addr[field]=(addr[field]-min+step+max)%max+min;
        if(k&KEY_A){
            while(keysHeld() & (KEY_A|KEY_TOUCH)) pollKeys();
            if(!(addr[0]==10||(addr[0]==172&&addr[1]>=16&&addr[1]<=31)||
                (addr[0]==192&&addr[1]==168))){msg="Use a private IPv4 address";continue;}
            status("Connecting to Wi-Fi");
            if(!wifi && !Wifi_InitDefault(WFC_CONNECT|WIFI_ATTEMPT_DSI_MODE)){
                status("Wi-Fi failed. Check setup");
                goto exit_screen;
            }
            wifi=1;
            status("Connecting to host");
            const char *result[]={"Verified / saved","Disconnected / retry","Protocol error","Name in use","SD write or read error","Data mismatch","Check free SD space","Cancelled"};
            msg=result[session()];
            do {pollKeys();} while(keysHeld() & (KEY_A|KEY_TOUCH));
        }
    }
exit_screen:
    printf("  START  Exit");
    while(!(pollKeys()&KEY_START)){}
    return 0;
}
