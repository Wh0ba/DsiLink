#define _POSIX_C_SOURCE 200809L
#include "storage_posix.h"
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static struct test_storage_root root;
static struct ds_store store;
static char dir[] = "/tmp/dsilink-storage-XXXXXX";
static uint8_t bytes[65539], scratch[8192], digest[32];

#define RESULT(expr, expected) do { \
    enum ds_store_status actual = (expr); \
    if (actual != (expected)) { \
        fprintf(stderr,"%s:%d: %s returned %d, expected %d\n", \
            __FILE__,__LINE__,#expr,actual,(expected)); abort(); \
    } \
} while (0)
#define OK(expr) RESULT(expr, DS_STORE_OK)
#define CASE(title) puts("PASS " title)

static int exists(const char *name) {
    struct stat st;
    return fstatat(root.fd, name, &st, AT_SYMLINK_NOFOLLOW) == 0;
}

static int stages(char name[128]) {
    int fd = openat(root.fd,".",O_DIRECTORY|O_RDONLY);
    assert(fd >= 0);
    DIR *d = fdopendir(fd);
    assert(d);
    int count = 0;
    struct dirent *entry;
    while ((entry=readdir(d))) {
        if (!strncmp(entry->d_name,".dsilink-",9)) {
            ++count;
            if (name) { assert(strlen(entry->d_name)<128); strcpy(name,entry->d_name); }
        }
    }
    assert(!closedir(d));
    return count;
}

static void remove_file(const char *name) { assert(!unlinkat(root.fd,name,0)); }

static void make_file(const char *name, const uint8_t *p, size_t n) {
    int fd = openat(root.fd,name,O_WRONLY|O_CREAT|O_EXCL,0600);
    assert(fd >= 0);
    assert(write(fd,p,n)==(ssize_t)n);
    assert(!close(fd));
}

static void compare(const char *name, const uint8_t *p, size_t len) {
    unsigned char b[8192];
    int fd = openat(root.fd,name,O_RDONLY|O_NOFOLLOW);
    assert(fd >= 0);
    for (size_t off=0;off<len;) {
        size_t n = len-off < sizeof(b) ? len-off : sizeof(b);
        ssize_t got = read(fd,b,n);
        assert(got>0 && !memcmp(b,p+off,(size_t)got));
        off += (size_t)got;
    }
    assert(read(fd,b,1)==0);
    assert(!close(fd));
}

static enum ds_store_status begin(const char *name, uint64_t n, const uint8_t hash[32]) {
    return ds_store_begin(&store,(const uint8_t *)name,strlen(name),n,hash);
}

static void verify(void) {
    enum ds_store_status e;
    do e = ds_store_verify_tick(&store,scratch,sizeof(scratch));
    while (e == DS_STORE_MORE);
    assert(e==DS_STORE_OK);
}

static void prep(const char *name, size_t n) {
    SHA256(bytes,n,digest);
    OK(begin(name,n,digest));
    for (size_t off=0;off<n;) {
        size_t len = n-off < DS_STORE_MAX_CHUNK ? n-off : DS_STORE_MAX_CHUNK;
        OK(ds_store_append(&store,off,bytes+off,len));
        off += len;
    }
    OK(ds_store_seal(&store));
    verify();
}

static void clean_state(void) {
    assert(!stages(NULL) && store.state==DS_STORE_IDLE && !root.busy);
}

int main(void) {
    assert(mkdtemp(dir));
    assert(!test_storage_root_open(&root,dir));
    ds_store_init(&store,&test_storage_posix_ops,&root);
    for (size_t i=0;i<sizeof(bytes);++i) bytes[i]=(uint8_t)(i%251);
    SHA256(bytes,0,digest);
    const char *bad[] = {"", ".", "..", "../x", "A/B", "a\\b", "/file",
        "sd:/a", "C:foo", "%2f", "a%5Cb", ".hidden", "a.", " a", "a ",
        "AUX", "com1.sav", "LPT9.txt", "NUL .txt", "CoN", "prn", "com0",
        "X~1.DAT", "x?y", "x*y", "x\"y", "x|y", "x>y", "x<y","caf\xc3\xa9"};
    for (size_t i=0;i<sizeof(bad)/sizeof(*bad);++i)
        RESULT(begin(bad[i],0,digest),DS_STORE_NAME);
    const uint8_t nul[] = {'x',0,'y'};
    RESULT(ds_store_begin(&store,nul,sizeof(nul),0,digest),DS_STORE_NAME);
    char too_long[DS_STORE_MAX_NAME+2];
    memset(too_long,'a',sizeof(too_long)); too_long[sizeof(too_long)-1]=0;
    RESULT(begin(too_long,0,digest),DS_STORE_NAME);
    RESULT(begin("Big.bin",DS_STORE_MAX_FILE+1,digest),DS_STORE_RANGE);
    RESULT(begin("Big.bin",UINT64_MAX,digest),DS_STORE_RANGE);
    clean_state(); CASE("bounded ASCII name/FAT device names and size");

    for (unsigned i=0;i<3;++i) {
        size_t n = i==0 ? 0 : i==1 ? 1 : sizeof(bytes);
        char name[32];
        snprintf(name,sizeof(name),"Sample %u.sav",i);
        prep(name,n);
        assert(!exists(name) && stages(NULL)==1);
        OK(ds_store_commit(&store));
        compare(name,bytes,n); remove_file(name); clean_state();
    }
    CASE("empty/one-byte/multi-chunk SHA-256 readback");

    SHA256(bytes,1,digest);
    make_file("Save.sav",bytes,1);
    RESULT(begin("save.SAV",1,digest),DS_STORE_COLLISION);
    RESULT(begin("Save.sav",1,digest),DS_STORE_COLLISION);
    assert(!symlinkat("missing",root.fd,"symlink.bin"));
    RESULT(begin("symlink.bin",1,digest),DS_STORE_COLLISION);
    compare("Save.sav",bytes,1); remove_file("Save.sav"); remove_file("symlink.bin");
    clean_state(); CASE("case-insensitive and symlink collision");

    const char *name = "upload.dat";
    OK(begin(name,1,digest));
    struct ds_store second;
    ds_store_init(&second,&test_storage_posix_ops,&root);
    RESULT(ds_store_begin(&second,(const uint8_t *)"other.dat",9,1,digest),DS_STORE_STATE);
    RESULT(begin("another.dat",1,digest),DS_STORE_STATE);
    RESULT(ds_store_commit(&store),DS_STORE_STATE);
    OK(ds_store_cancel(&store)); clean_state(); CASE("single active transaction and commit gate");

    OK(begin(name,1,digest));
    RESULT(ds_store_append(&store,UINT64_MAX,bytes,1),DS_STORE_RANGE); clean_state();
    OK(begin(name,1,digest));
    RESULT(ds_store_append(&store,0,bytes,0),DS_STORE_RANGE); clean_state();
    OK(begin(name,sizeof(bytes),digest));
    RESULT(ds_store_append(&store,0,bytes,DS_STORE_MAX_CHUNK+1),DS_STORE_RANGE); clean_state();
    OK(begin(name,1,digest));
    RESULT(ds_store_append(&store,0,bytes,2),DS_STORE_RANGE); clean_state();
    OK(begin(name,1,digest));
    RESULT(ds_store_seal(&store),DS_STORE_RANGE); clean_state();
    assert(!exists(name)); CASE("offset/oversize/empty chunk/truncated input");

    OK(begin(name,1,digest));
    OK(ds_store_append(&store,0,bytes+1,1));
    OK(ds_store_seal(&store));
    RESULT(ds_store_verify_tick(&store,scratch,sizeof(scratch)),DS_STORE_MORE);
    RESULT(ds_store_verify_tick(&store,scratch,sizeof(scratch)),DS_STORE_DIGEST);
    clean_state(); assert(!exists(name));
    OK(begin(name,1,digest));
    OK(ds_store_append(&store,0,bytes,1));
    char part[128];
    assert(stages(part)==1);
    int fd = openat(root.fd,part,O_WRONLY|O_APPEND);
    assert(fd>=0 && write(fd,bytes,1)==1 && !close(fd));
    OK(ds_store_seal(&store));
    RESULT(ds_store_verify_tick(&store,scratch,sizeof(scratch)),DS_STORE_MORE);
    RESULT(ds_store_verify_tick(&store,scratch,sizeof(scratch)),DS_STORE_DIGEST);
    clean_state(); CASE("bad digest and unexpected trailing byte");

    root.faults=TEST_NO_SPACE;
    RESULT(begin(name,1,digest),DS_STORE_SPACE); clean_state();
    root.faults=TEST_WRITE_FAIL;
    OK(begin(name,1,digest));
    RESULT(ds_store_append(&store,0,bytes,1),DS_STORE_IO); clean_state();
    root.faults=TEST_SEAL_FAIL;
    OK(begin(name,1,digest));
    OK(ds_store_append(&store,0,bytes,1));
    RESULT(ds_store_seal(&store),DS_STORE_IO); clean_state();
    root.faults=0; assert(!exists(name)); CASE("low-space, write and flush failures");

    root.granted=0; RESULT(begin(name,1,digest),DS_STORE_DENIED);
    root.granted=1; OK(begin(name,1,digest));
    root.granted=0; RESULT(ds_store_append(&store,0,bytes,1),DS_STORE_DENIED); clean_state();
    root.granted=1; OK(begin(name,1,digest)); OK(ds_store_append(&store,0,bytes,1));
    root.granted=0; RESULT(ds_store_seal(&store),DS_STORE_DENIED); clean_state();
    root.granted=1; OK(begin(name,1,digest)); OK(ds_store_append(&store,0,bytes,1));
    OK(ds_store_seal(&store)); root.granted=0;
    RESULT(ds_store_verify_tick(&store,scratch,sizeof(scratch)),DS_STORE_DENIED); clean_state();
    root.granted=1; prep(name,1); root.granted=0;
    RESULT(ds_store_commit(&store),DS_STORE_DENIED); clean_state();
    root.granted=1; assert(!exists(name)); CASE("root revocation checked at each stage");

    prep(name,1); make_file("UPLOAD.DAT",bytes+1,1);
    RESULT(ds_store_commit(&store),DS_STORE_COLLISION);
    compare("UPLOAD.DAT",bytes+1,1); assert(!exists(name));
    remove_file("UPLOAD.DAT"); clean_state(); CASE("late collision preserves existing file");

    OK(begin(name,1,digest)); OK(ds_store_append(&store,0,bytes,1));
    OK(ds_store_seal(&store));
    RESULT(ds_store_verify_tick(&store,scratch,sizeof(scratch)),DS_STORE_MORE);
    OK(ds_store_cancel(&store)); clean_state();
    assert(!exists(name)); CASE("cancel during verification");

    make_file(".dsilink-stale.part",bytes+1,1);
    OK(begin(name,1,digest)); OK(ds_store_cancel(&store));
    compare(".dsilink-stale.part",bytes+1,1); remove_file(".dsilink-stale.part");
    clean_state(); CASE("stale stage untouched");

    prep(name,1);
    root.faults=TEST_PUBLISH_UNCERTAIN;
    RESULT(ds_store_commit(&store),DS_STORE_COMMIT_UNCERTAIN);
    compare(name,bytes,1);
    assert(stages(part)==1); compare(part,bytes,1);
    remove_file(name); remove_file(part);
    root.faults=0; clean_state(); CASE("uncertain commit never acknowledged and stage retained");

    /* Deterministic byte fuzz: parser should never accept controls, separators,
     * NULs, non-ASCII or out-of-range names and must handle arbitrary lengths. */
    uint32_t rng=0x715924ab;
    for (unsigned k=0;k<20000;++k) {
        uint8_t v[128];
        size_t n = k%sizeof(v);
        for (size_t j=0;j<n;++j) {
            rng = rng*UINT32_C(1664525)+UINT32_C(1013904223);
            v[j]=(uint8_t)(rng>>24);
        }
        if (ds_store_safe_name(v,n)) {
            assert(n > 0 && n <= DS_STORE_MAX_NAME);
            for (size_t j=0;j<n;++j) assert(v[j]>=32 && v[j]<127 && v[j]!='/' && v[j]!='\\');
        }
    }
    CASE("20,000 deterministic malformed-name checks");
    assert(!test_storage_root_close(&root));
    assert(!rmdir(dir));
    puts("13 M2 storage groups passed (Linux prototype; no DSi/FAT evidence)");
    return 0;
}
