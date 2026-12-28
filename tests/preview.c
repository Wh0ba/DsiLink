// Host rendering of the lab UI. Reads the standard libnds font as gray8 on stdin.
#include <stdio.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
typedef uint16_t u16;
typedef struct {u16 fontBgGfx[8192],fontBgMap[1024],pixels[192][256];int x,y;} Screen;
static Screen top,bottom,*selected;
static u16 BG_PALETTE[256];
#define RGB15(r,g,b) ((r)|((g)<<5)|((b)<<10))
static unsigned char font[24][256];
static void consoleSelect(Screen *s){selected=s;}
static void consoleClear(void){memset(selected,0,sizeof *selected);}
static void emit(int c){
    if(c=='\n'){selected->x=0;selected->y+=8;return;}
    for(int y=0;y<8;y++)for(int x=0;x<8;x++)
        if(font[(c-32)/32*8+y][c%32*8+x]>100)
            selected->pixels[selected->y+y][selected->x+x]=selected==&top?RGB15(12,31,27):RGB15(23,31,29);
    selected->x+=8;
}
static void label(const char *fmt,...){
    va_list ap;
    va_start(ap,fmt);
    char buf[512];
    vsnprintf(buf,sizeof buf,fmt,ap);
    va_end(ap);
    for(char *p=buf;*p;p++)emit(*p);
}
static int addr[]={192,168,1,2,4747};
#define printf label
#define putchar emit
#include "../dsi/source/art.h"
#include "../dsi/source/ui.h"
#undef printf
#undef putchar
int main(){
    if(fread(font,1,sizeof font,stdin)!=sizeof font)return 1;
    meter(16384);
    controls(0);
    printf("P6\n256 392\n255\n");
    for(int y=0;y<392;y++)for(int x=0;x<256;x++){
        u16 color=RGB15(1,2,5);
        if(y<192){
            int tile=top.fontBgMap[y/8*32+x/8];
            unsigned p=top.fontBgGfx[tile*16+y%8*2+x%8/4];
            color=top.pixels[y][x];
            if(tile)color=BG_PALETTE[(p>>(4*(x%4)))&15];
            if(!color)color=RGB15(3,4,10);
        } else if(y>=200){
            color=bottom.pixels[y-200][x];
            if(!color)color=RGB15(3,7,10);
        }
        for(int i=0;i<3;i++)putchar(((color>>(i*5))&31)*255/31);
    }
}
