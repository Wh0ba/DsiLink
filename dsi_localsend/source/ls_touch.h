// SPDX-License-Identifier: MIT
#ifndef LS_TOUCH_H
#define LS_TOUCH_H
/* One activation per physical stylus press, independent of screen changes.
 * Coordinates from libnds are valid on the touchscreen only. */
struct ls_touch {
    int held,pressed,x,y;
};
static inline void ls_touch_update(struct ls_touch *t,int held,int x,int y){
    t->pressed=held&&!t->held&&x>=0&&x<256&&y>=0&&y<192;
    t->held=!!held;
    if(t->pressed){t->x=x;t->y=y;}
}
static inline int ls_touch_hit(const struct ls_touch *t,int x,int y,int w,int h){
    return t->pressed&&w>0&&h>0&&t->x>=x&&t->x-x<w&&t->y>=y&&t->y-y<h;
}
#endif
