// SPDX-License-Identifier: MIT
#ifndef LS_IMAGE_H
#define LS_IMAGE_H
#include "ls_catalog.h"
#include <stdint.h>
#define LS_PNG_MAX_FILE (3u*1024u*1024u)
#define LS_PNG_MAX_PIXELS 1500000u
#define LS_PNG_HEAP (8u*1024u*1024u)
#define LS_JPEG_MAX_PIXELS (24u*1024u*1024u)
enum ls_image_status { LS_IMAGE_OK=0, LS_IMAGE_OPEN, LS_IMAGE_UNSUPPORTED,
    LS_IMAGE_LIMIT, LS_IMAGE_BAD, LS_IMAGE_CANCEL };
struct ls_image_info { unsigned width,height; int png; };
/* RGB555 with bit 15 set, aspect-fit to an opaque black rectangle.
 * Exactly one local read-only decode at a time. No source writes. */
int ls_image_render(const struct ls_source *,uint16_t *,unsigned width,unsigned height,
                    unsigned stride,struct ls_image_info *,int (*poll)(void *),void *);
const char *ls_image_error(int);
int ls_image_name(const char *);
#endif
