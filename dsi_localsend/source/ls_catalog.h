#ifndef LS_CATALOG_H
#define LS_CATALOG_H
#include "ls_json.h"
#define LS_CATALOG_MAX 1024u
#define LS_SOURCE_PATH 384u
#define LS_CATALOG_SD 0
#define LS_CATALOG_CAMERA 1
#define LS_CATALOG_INBOX_IMAGES 2
#define LS_CAMERA_ROOT "nand2:/photo/DCIM"
struct ls_source {
    char path[LS_SOURCE_PATH], name[121], folder[121];
    uint32_t size;
    unsigned char directory, selected;
};
struct ls_catalog {
    struct ls_source items[LS_CATALOG_MAX];
    unsigned count, skipped, truncated;
};
struct ls_send_item { char path[LS_SOURCE_PATH], name[121]; uint32_t size; };
/* Only local UI may supply a root. Camera mode visits one directory level,
 * selects JPEG files only. Never create, unlink or open a source for writing. */
int ls_catalog_scan(struct ls_catalog *, const char *root,int mode);
int ls_catalog_collect(const struct ls_catalog *,struct ls_send_item out[LS_BATCH_MAX],unsigned *count,uint32_t *total);
int ls_source_open(const struct ls_send_item *);
#endif
