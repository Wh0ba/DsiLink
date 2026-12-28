// SPDX-License-Identifier: MIT
#ifndef LS_UI_HEADER_H
#define LS_UI_HEADER_H

#include <stdint.h>

enum { LS_UI_TOP = 0, LS_UI_BOTTOM = 1 };
#define LS_UI_W 256
#define LS_UI_H 192
#define LS_UI_RGB(r,g,b) ((uint16_t)(0x8000u | (((uint32_t)(r)&255u)>>3) | ((((uint32_t)(g)&255u)>>3)<<5) | ((((uint32_t)(b)&255u)>>3)<<10)))

/* Quiet slate surfaces, teal actions, and a dark image/progress stage.
 * All colors include the direct-color bitmap visibility bit. */
#define LS_UI_BG          LS_UI_RGB(232,240,242)
#define LS_UI_PANEL       LS_UI_RGB(255,255,255)
#define LS_UI_TEXT        LS_UI_RGB(24,45,51)
#define LS_UI_MUTED       LS_UI_RGB(74,98,104)
#define LS_UI_ACCENT      LS_UI_RGB(16,120,112)
#define LS_UI_ACCENT_TEXT LS_UI_RGB(255,255,255)
#define LS_UI_LINE        LS_UI_RGB(201,215,219)
#define LS_UI_TOP_BG      LS_UI_RGB(16,25,34)
#define LS_UI_TOP_TEXT    LS_UI_RGB(245,251,251)
#define LS_UI_TOP_MUTED   LS_UI_RGB(168,192,197)
#define LS_UI_DANGER      LS_UI_RGB(181,52,61)

void ls_ui_init(void);
void ls_ui_begin(int screen, uint16_t color);
void ls_ui_present(int screen);
uint16_t *ls_ui_pixels(int screen);

/* Pixel coordinates, clipped to the 256x192 visible screen. */
void ls_ui_rect(int screen,int x,int y,int w,int h,uint16_t color);
void ls_ui_round(int screen,int x,int y,int w,int h,int radius,uint16_t color);
/* ASCII bitmap font: glyphs 5x7, cell 6x8, multiplied by scale.
 * Unsupported bytes render as '?'. Only scale 1 through 4 is supported.
 * text_fit is single-line and ellipsizes within width pixels. */
void ls_ui_text(int screen,int x,int y,const char *text,uint16_t color,int scale);
void ls_ui_text_fit(int screen,int x,int y,int width,const char *text,uint16_t color,int scale);
void ls_ui_button(int screen,int x,int y,int w,int h,const char *label,int primary);

#endif
