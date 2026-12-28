#define _POSIX_C_SOURCE 200809L
#include "../dsi_localsend/source/inbox.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static struct inbox box;
static char root[]="/tmp/dsilink-inbox-XXXXXX";
static char part[256], final[256];
static uint8_t bytes[65539], hash[32];
static int full, sync_fail, count;

int __real_statvfs(const char *, struct statvfs *);
int __wrap_statvfs(const char *path, struct statvfs *st) {
    int result=__real_statvfs(path,st);
    if(!result && full) st->f_bavail=0;
    return result;
}
int __real_fsync(int);
int __wrap_fsync(int fd) {
    if(sync_fail) {errno=EIO; return -1;}
    return __real_fsync(fd);
}

#define CHECK(call,expected) do { int got=(call); if(got!=(expected)){ \
    fprintf(stderr,"line %d: %s returned %d, wanted %d\n",__LINE__,#call,got,expected); abort(); } \
} while(0)
#define OK(call) CHECK(call,INBOX_OK)
static void path(char *out,const char *name) {
    assert(snprintf(out,256,"%s/%s",root,name)>0);
}
static int exists(const char *p){struct stat st;return lstat(p,&st)==0;}
static void make_file(const char *p,const uint8_t *data,size_t n) {
    int fd=open(p,O_WRONLY|O_CREAT|O_EXCL,0600);
    assert(fd>=0&&write(fd,data,n)==(ssize_t)n&&!close(fd));
}
static void check_file(const char *p,size_t n,const uint8_t *expected) {
    int fd=open(p,O_RDONLY|O_NOFOLLOW);
    uint8_t block[8192];
    assert(fd>=0);
    size_t offset=0;
    while(offset<n){
        size_t take=n-offset<sizeof(block)?n-offset:sizeof(block);
        ssize_t got=read(fd,block,take);
        assert(got>0&&!memcmp(block,expected+offset,(size_t)got));
        offset+=(size_t)got;
    }
    assert(read(fd,block,1)==0&&!close(fd));
}
static void send_file(size_t n,const uint8_t *digest){
    OK(inbox_start(&box,root,"received.dat",(uint32_t)n,digest));
    for(size_t off=0;off<n;){
        size_t take=n-off<8192?n-off:8192;
        OK(inbox_append(&box,bytes+off,take));
        off+=take;
    }
}
static void clean(void){ assert(!box.active&&!exists(part)&&!exists(final)); }
static int poll_cancel(void *x){(void)x; return ++count>=2;}

int main(void){
    assert(mkdtemp(root));
    path(part,INBOX_STAGE); path(final,"received.dat");
    for(size_t i=0;i<sizeof(bytes);++i) bytes[i]=(uint8_t)(i%251);
    const char *bad[]={"", ".", "..", "x/y","x\\y","a%2fb","a:b",".foo",
        "foo.", " foo","foo ","COM1.bin","PRN","AUX .sav","NUL","LPT0",
        "foo~1", "x?y","a\r", "caf\xc3\xa9"};
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);++i)
        CHECK(inbox_start(&box,root,bad[i],1,NULL),INBOX_BAD_NAME);
    char long_name[122];memset(long_name,'a',121);long_name[121]=0;
    CHECK(inbox_start(&box,root,long_name,1,NULL),INBOX_BAD_NAME);
    CHECK(inbox_start(&box,root,"received.dat",INBOX_MAX_SIZE+1,NULL),INBOX_BAD_SIZE);
    clean();puts("PASS filename traversal/reserved names, ASCII and size limits");
    for(unsigned i=0;i<3;++i){
        size_t n=i==0?0:i==1?1:sizeof(bytes);
        SHA256(bytes,n,hash);send_file(n,i==1?NULL:hash);
        assert(exists(part)&&!exists(final)); OK(inbox_finish(&box,NULL,NULL));
        check_file(final,n,bytes); assert(!unlink(final));clean();
    }
    puts("PASS empty, one-byte/no hash, multi-chunk with optional hash");
    make_file(final,bytes+1,1);
    CHECK(inbox_start(&box,root,"received.dat",1,NULL),INBOX_COLLISION);
    CHECK(inbox_start(&box,root,"RECEIVED.DAT",1,NULL),INBOX_COLLISION);
    check_file(final,1,bytes+1); assert(!unlink(final));
    assert(!symlink("missing",final));
    CHECK(inbox_start(&box,root,"received.dat",1,NULL),INBOX_COLLISION);
    assert(!unlink(final)); clean();puts("PASS existing file, case and symlink collision");
    send_file(1,NULL);
    struct inbox other={0};
    CHECK(inbox_start(&box,root,"other.dat",1,NULL),INBOX_BUSY);
    CHECK(inbox_start(&other,root,"other.dat",1,NULL),INBOX_BUSY);
    inbox_abort(&box);clean();
    make_file(part,bytes+1,1);
    CHECK(inbox_start(&box,root,"received.dat",1,NULL),INBOX_BUSY);
    inbox_abort(&box); check_file(part,1,bytes+1); assert(!unlink(part));
    clean();puts("PASS exclusive active session, stale stage not deleted");
    SHA256(bytes+1,1,hash);send_file(1,hash);
    CHECK(inbox_finish(&box,NULL,NULL),INBOX_BAD_DIGEST);clean();
    send_file(1,NULL);
    int fd=open(part,O_WRONLY);assert(fd>=0&&write(fd,bytes+1,1)==1&&!close(fd));
    CHECK(inbox_finish(&box,NULL,NULL),INBOX_BAD_DIGEST);clean();
    send_file(1,NULL); fd=open(part,O_WRONLY|O_APPEND);
    assert(fd>=0&&write(fd,bytes+1,1)==1&&!close(fd));
    CHECK(inbox_finish(&box,NULL,NULL),INBOX_BAD_SIZE);clean();
    puts("PASS wrong declared digest or staged bytes/length");
    OK(inbox_start(&box,root,"received.dat",1,NULL));
    CHECK(inbox_finish(&box,NULL,NULL),INBOX_BAD_SIZE);clean();
    OK(inbox_start(&box,root,"received.dat",1,NULL));
    CHECK(inbox_append(&box,bytes,2),INBOX_BAD_SIZE);clean();
    OK(inbox_start(&box,root,"received.dat",sizeof(bytes),NULL));
    CHECK(inbox_append(&box,bytes,INBOX_MAX_CHUNK+1),INBOX_BAD_SIZE);clean();
    puts("PASS incomplete/oversized input and chunk bounds");
    full=1; CHECK(inbox_start(&box,root,"received.dat",1,NULL),INBOX_NO_SPACE);
    full=0;clean();send_file(1,NULL);sync_fail=1;
    CHECK(inbox_finish(&box,NULL,NULL),INBOX_IO);sync_fail=0;clean();
    puts("PASS injected free space and file fsync failure");
    send_file(sizeof(bytes),NULL);count=0;
    CHECK(inbox_finish(&box,poll_cancel,NULL),INBOX_CANCELLED);clean();
    send_file(1,NULL);make_file(final,bytes+1,1);
    CHECK(inbox_finish(&box,NULL,NULL),INBOX_COLLISION);
    check_file(final,1,bytes+1);assert(!unlink(final));clean();
    puts("PASS cancellation during readback and late collision");
    assert(!rmdir(root));
    puts("8 LocalSend inbox regression groups passed (Linux, UBSan; FAT unvalidated)");
    return 0;
}
