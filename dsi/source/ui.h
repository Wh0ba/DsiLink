static void status(const char *s){
    consoleSelect(&top);
    consoleClear();
    devices(0);
    printf("\n  DSi LINK        /  LAB 01\n\n  ----------------------------\n\n");
    printf("  %s\n\n  %d.%d.%d.%d : %d\n\n",addr[0]?s:"Check address",addr[0],addr[1],addr[2],addr[3],addr[4]);
    printf("  SD  /  DSiLink  /  24 KiB\n\n");
}
static void meter(unsigned done){
    status("Transferring");
    printf("  ");
    for(unsigned i=0;i<24;i++) putchar(i<done/1024?'#':'-');
    printf("\n\n  %u / 24 KiB\n\n  B  Cancel",done/1024);
    devices(done/4096-1);
}
static void controls(int field){
        consoleSelect(&bottom);
        consoleClear();
        printf("\n  CONNECT      /  Test only\n\n  Isolated LAN required\n  No encryption or pairing\n\n");
        for(int i=0;i<5;i++)
            printf("  -  %c %-8s  %5d   +\n\n",field==i?'>':' ',(const char*[]){"Octet 1","Octet 2","Octet 3","Octet 4","Port"}[i],addr[i]);
        printf("  Left/right   Select\n  Up/down      Change\n  L/R          -/+ 100\n\n  A  Run test    START  Exit");
}
