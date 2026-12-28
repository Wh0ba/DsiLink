#ifndef DSILINK_STORAGE_POSIX_H
#define DSILINK_STORAGE_POSIX_H
#include "../dsi/source/staged_storage.h"

/* Reference/test backend ONLY: one trusted local root, no concurrent external
 * writers, no untrusted user allowed to rename/remove files in the root.
 * Linux directory FD, linkat and directory fsync are not FAT/libnds evidence. */
struct test_storage_root {
    int fd, granted, busy;
    unsigned faults;
};
enum test_storage_fault {
    TEST_NO_SPACE = 1,
    TEST_WRITE_FAIL = 2,
    TEST_SEAL_FAIL = 4,
    TEST_PUBLISH_UNCERTAIN = 8
};
int test_storage_root_open(struct test_storage_root *r, const char *local_path);
int test_storage_root_close(struct test_storage_root *r);
extern const struct ds_store_ops test_storage_posix_ops;
#endif
