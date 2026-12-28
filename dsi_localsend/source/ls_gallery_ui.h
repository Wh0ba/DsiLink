// SPDX-License-Identifier: MIT
#ifndef LS_GALLERY_UI_H
#define LS_GALLERY_UI_H
#include "ls_gallery.h"

#define LS_GALLERY_MODERN_PAGE 6u
enum ls_gallery_action {
    LS_GALLERY_NONE, LS_GALLERY_FOCUS, LS_GALLERY_BACK,
    LS_GALLERY_PAGE_PREV, LS_GALLERY_PAGE_NEXT,
    LS_GALLERY_MARK, LS_GALLERY_MARK_PAGE, LS_GALLERY_SEND,
    LS_GALLERY_PREV, LS_GALLERY_NEXT
};
/* Touch hitboxes exactly match their visible controls. Empty tile slots
 * are inert. A focus tap alone never selects a file for transfer. */
enum ls_gallery_action ls_gallery_ui_hit(int camera,unsigned visible,int x,int y,unsigned *slot);
/* Pure drawing into ls_ui bitmap; no filesystem or network operations. */
void ls_gallery_ui_bottom(const struct ls_catalog *c,unsigned first,unsigned cursor,
                          int camera,unsigned chosen,uint32_t bytes,int loading,int status,
                          const struct ls_image_info *info);
/* Loading and failure states for the top photo-only stage. */
void ls_gallery_ui_stage(const char *heading,const char *detail);
#endif
