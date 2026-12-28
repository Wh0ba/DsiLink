#!/bin/bash
# Only for melonDS with a clean, disposable DLDI image. Never run on hardware.
set -eu
dest=$(mktemp -d)
mkdir "$dest/source"
cp dsi/Makefile dsi/icon.gif "$dest"
sed -i 's/^NAME .*/NAME := FATtest/' "$dest/Makefile"
sed -e 's@"sd:/DSiLink/"@"fat:/DSiLab/"@' -e 's/recv(fd,/fake_recv(fd,/' -e 's/send(fd,/fake_send(fd,/' dsi/source/probe.c > "$dest/source/core.h"
python3 - "$dest" <<'PY'
import sys,hashlib
sys.path.insert(0,'desktop')
from dsilink import HEADER
data=bytes(i%251 for i in range(24576))
packet=bytearray()
for seq in range(1,9):
    op=[1,2,2,2,3,4,4,4][seq-1]
    offset=[0,0,8192,16384,24576,0,8192,16384][seq-1]
    body={2:data[offset:offset+8192],3:hashlib.sha256(data).digest()}.get(op,b'')
    packet+=HEADER.pack(b'DL01',op,0,seq,1,offset,len(body))+body
open(sys.argv[1]+'/source/bytes.h','w').write(','.join(str(i) for i in packet))
PY
cat >"$dest/source/main.c" <<'C'
#include <nds.h>
#include <fat.h>
#include <stdio.h>
#include <string.h>
static const unsigned char stream[]={
#include "bytes.h"
};
static unsigned cursor,expected;
static int fake_recv(int fd,unsigned char *p,unsigned n,int flags){
    if(n>500)n=500;
    if(n>sizeof stream-cursor)return -1;
    memcpy(p,stream+cursor,n);
    cursor+=n;
    return n;
}
static int fake_send(int fd,unsigned char *p,unsigned n,int flags){
    if(n==8192){
        for(int i=0;i<8192;i++)if(p[i]!=(expected+i)%251)return -1;
        expected+=n;
    }
    return n;
}
int progress(unsigned done){printf("  Wrote %u bytes\n",done);return 0;}
#include "core.h"
int main(void){
    consoleDemoInit();
    printf("\n  DSi Link / FAT test\n  melonDS DLDI only\n\n");
    if(isDSiMode()||!fatInitDefault())printf("  Need disposable DLDI\n");
    else {
        mkdir("fat:/DSiLab",0777);
        int result=probe(-1);
        printf("  Read back %u bytes\n  Result %d\n",expected,result);
        if(result==0 && expected==24576){
            cursor=0;
            int duplicate=probe(-1);
            printf("  Duplicate code %d\n",duplicate);
            if(duplicate==3) printf("\n  PASS\n");
        }
    }
    while(1)swiWaitForVBlank();
}
C
make -C "$dest"
echo "$dest/FATtest.nds"
