#define _POSIX_C_SOURCE 200809L
#include "storage_posix.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

struct posix_stage {
    struct test_storage_root *root;
    char part[64];
    int fd;
    dev_t dev;
    ino_t ino;
};

int test_storage_root_open(struct test_storage_root *r, const char *local_path) {
    memset(r, 0, sizeof(*r));
    r->fd = open(local_path, O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    r->granted = r->fd >= 0;
    return r->fd < 0 ? -1 : 0;
}

int test_storage_root_close(struct test_storage_root *r) {
    if (r->busy || r->fd < 0) return -1;
    int n = close(r->fd);
    r->fd = -1;
    r->granted = 0;
    return n;
}

static enum ds_store_status auth(void *root, const char *name) {
    struct test_storage_root *r = root;
    if (!r->granted || r->fd < 0) return DS_STORE_DENIED;
    return ds_store_safe_name((const uint8_t *)name, strlen(name)) ?
           DS_STORE_OK : DS_STORE_NAME;
}

static int ascii_eq(const char *a, const char *b) {
    while (*a && *b) {
        unsigned char x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x >= 'a' && x <= 'z') x -= 'a' - 'A';
        if (y >= 'a' && y <= 'z') y -= 'a' - 'A';
        if (x != y) return 0;
    }
    return *a == *b;
}

/* A streaming directory scan models ASCII case-insensitive collision only;
 * actual FAT Unicode, hidden attributes and short names need HW testing. */
static enum ds_store_status no_collision(struct test_storage_root *r, const char *name) {
    int fd = openat(r->fd, ".", O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if (fd < 0) return DS_STORE_IO;
    DIR *dir = fdopendir(fd);
    if (!dir) { close(fd); return DS_STORE_IO; }
    enum ds_store_status e = DS_STORE_OK;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            if (errno) e = DS_STORE_IO;
            break;
        }
        if (ascii_eq(item->d_name, name)) { e = DS_STORE_COLLISION; break; }
    }
    if (closedir(dir) && !e) e = DS_STORE_IO;
    return e;
}

static enum ds_store_status begin(void *root, const char *name,
                                  uint64_t length, void **stage) {
    struct test_storage_root *r = root;
    if (r->busy) return DS_STORE_STATE;
    enum ds_store_status e = auth(root, name);
    if (e != DS_STORE_OK) return e;
    e = no_collision(r, name);
    if (e != DS_STORE_OK) return e;
    struct statvfs fs;
    if (fstatvfs(r->fd, &fs) || !fs.f_frsize) return DS_STORE_IO;
    uint64_t need = length + 65536;
    if ((r->faults & TEST_NO_SPACE) ||
        fs.f_bavail < need/fs.f_frsize + !!(need%fs.f_frsize)) return DS_STORE_SPACE;
    struct posix_stage *s = calloc(1, sizeof(*s));
    if (!s) return DS_STORE_IO;
    s->fd = -1;
    s->root = r;
    for (unsigned i=0; i<8; ++i) {
        unsigned char bytes[8];
        if (RAND_bytes(bytes, sizeof(bytes)) != 1) break;
        snprintf(s->part, sizeof(s->part),
            ".dsilink-%02x%02x%02x%02x%02x%02x%02x%02x.part",
            (unsigned)bytes[0],(unsigned)bytes[1],(unsigned)bytes[2],(unsigned)bytes[3],
            (unsigned)bytes[4],(unsigned)bytes[5],(unsigned)bytes[6],(unsigned)bytes[7]);
        s->fd = openat(r->fd, s->part, O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if (s->fd >= 0 || errno != EEXIST) break;
    }
    if (s->fd < 0) { free(s); return DS_STORE_IO; }
    struct stat st;
    if (fstat(s->fd, &st) || !S_ISREG(st.st_mode)) {
        close(s->fd);
        int failed = unlinkat(r->fd, s->part, 0) || fsync(r->fd);
        free(s);
        return failed ? DS_STORE_CLEANUP : DS_STORE_IO;
    }
    s->dev = st.st_dev;
    s->ino = st.st_ino;
    r->busy = 1;
    *stage = s;
    return DS_STORE_OK;
}

static int same_inode(struct posix_stage *s, const struct stat *st) {
    return S_ISREG(st->st_mode) && st->st_dev == s->dev && st->st_ino == s->ino;
}

static enum ds_store_status append(void *stage, const uint8_t *data, size_t count) {
    struct posix_stage *s = stage;
    if (s->root->faults & TEST_WRITE_FAIL) return DS_STORE_IO;
    while (count) {
        ssize_t written = write(s->fd, data, count);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return errno == ENOSPC ? DS_STORE_SPACE : DS_STORE_IO;
        data += written;
        count -= (size_t)written;
    }
    return DS_STORE_OK;
}

static enum ds_store_status seal(void *stage) {
    struct posix_stage *s = stage;
    int ok = fsync(s->fd) == 0;
    if (close(s->fd)) ok = 0;
    s->fd = -1;
    if (!ok || (s->root->faults & TEST_SEAL_FAIL)) return DS_STORE_IO;
    s->fd = openat(s->root->fd, s->part, O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    struct stat st;
    if (s->fd < 0 || fstat(s->fd, &st) || !same_inode(s, &st)) return DS_STORE_IO;
    return DS_STORE_OK;
}

static enum ds_store_status read_stage(void *stage, uint8_t *data,
                                      size_t capacity, size_t *count) {
    struct posix_stage *s = stage;
    ssize_t n;
    do n = read(s->fd, data, capacity); while (n < 0 && errno == EINTR);
    if (n < 0) return DS_STORE_IO;
    *count = (size_t)n;
    return DS_STORE_OK;
}

static enum ds_store_status publish(void *root, void *stage, const char *name) {
    struct test_storage_root *r = root;
    struct posix_stage *s = stage;
    enum ds_store_status e = auth(root, name);
    if (e != DS_STORE_OK) return e;
    e = no_collision(r, name);
    if (e != DS_STORE_OK) return e;
    struct stat st;
    if (fstatat(r->fd, s->part, &st, AT_SYMLINK_NOFOLLOW) ||
        !same_inode(s, &st)) return DS_STORE_IO;
    /* Unlike rename(), linkat never replaces an existing same-spelling target.
     * Case-insensitive aliases require the stated single-writer assumption. */
    if (linkat(r->fd, s->part, r->fd, name, 0))
        return errno == EEXIST ? DS_STORE_COLLISION : DS_STORE_IO;
    if ((r->faults & TEST_PUBLISH_UNCERTAIN) || fsync(r->fd))
        return DS_STORE_COMMIT_UNCERTAIN;
    return DS_STORE_OK;
}

static enum ds_store_status release(void *stage, int remove_stage) {
    struct posix_stage *s = stage;
    struct test_storage_root *r = s->root;
    int failed = s->fd >= 0 && close(s->fd);
    if (remove_stage) {
        struct stat st;
        if (fstatat(r->fd, s->part, &st, AT_SYMLINK_NOFOLLOW) ||
            !same_inode(s, &st) ||
            unlinkat(r->fd, s->part, 0) || fsync(r->fd)) failed = 1;
    }
    r->busy = 0;
    free(s);
    return failed ? DS_STORE_CLEANUP : DS_STORE_OK;
}

const struct ds_store_ops test_storage_posix_ops = {
    .authorize = auth, .begin = begin, .write = append, .seal = seal,
    .read = read_stage, .publish = publish, .release = release
};
