// SPDX-License-Identifier: MIT
#ifndef LS_GALLERY_H
#define LS_GALLERY_H
#include "ls_image.h"
#define LS_GALLERY_PAGE 9u
#define LS_THUMB_W 80u
#define LS_THUMB_H 60u
/* UI-only framebuffer helpers. No I/O except explicit image decode. */
void ls_gallery_reset(void);
int ls_gallery_slot_load(const struct ls_catalog *,unsigned first,unsigned slot,int (*poll)(void *),void *);
int ls_gallery_slot_status(unsigned slot);
int ls_gallery_slot_loaded(unsigned slot);
const struct ls_image_info *ls_gallery_slot_info(unsigned slot);
/* Returns the read-only cached pixels only after successful decode. */
const uint16_t *ls_gallery_slot_pixels(unsigned slot);
const uint16_t *ls_gallery_grid(const struct ls_catalog *,unsigned first,unsigned cursor);
uint16_t *ls_gallery_preview_buffer(void);
void ls_gallery_error_preview(void);
#endif
