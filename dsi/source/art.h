// 20 x 5 custom tiles, kept outside the text font.
static void box(int x,int y,int w,int h,int color){
    for(int j=y;j<y+h;j++) for(int i=x;i<x+w;i++){
        int tile = 256+(j/8)*20+i/8;
        u16 *p=top.fontBgGfx+tile*16+(j%8)*2+(i%8)/4;
        unsigned shift=(i%4)*4;
        *p=(*p&~(15u<<shift))|(color<<shift);
    }
}
static void devices(unsigned phase){
    BG_PALETTE[1]=RGB15(17,20,31);
    BG_PALETTE[2]=RGB15(5,9,17);
    BG_PALETTE[3]=RGB15(10,30,25);
    BG_PALETTE[4]=RGB15(28,29,31);
    box(0,0,160,40,0);
    box(14,2,20,36,1);
    box(16,5,16,28,2);
    box(22,35,4,1,4);
    box(23,14,2,11,3);
    for(int i=0;i<5;i++) box(19+i,18-i,10-2*i,2,3);
    box(112,1,38,17,1);
    box(109,19,44,20,1);
    box(120,3,22,13,2);
    box(120,22,22,14,2);
    box(112,28,6,2,2);
    box(114,26,2,6,2);
    box(144,29,2,2,2);
    box(147,26,2,2,2);
    box(127,28,8,2,3);
    box(130,25,2,8,3);
    for(int i=0;i<6;i++)box(45+10*i,18,5,3,i<=phase?3:2);
    for(int j=0;j<5;j++)for(int i=0;i<20;i++)
        top.fontBgMap[(18+j)*32+6+i]=256+20*j+i;
}
