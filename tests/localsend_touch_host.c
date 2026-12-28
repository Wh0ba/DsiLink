// SPDX-License-Identifier: MIT
#include "../dsi_localsend/source/ls_touch.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    struct ls_touch t={0};
    ls_touch_update(&t,0,12,45);
    assert(!ls_touch_hit(&t,12,38,232,36));
    ls_touch_update(&t,1,12,38);
    assert(ls_touch_hit(&t,12,38,232,36));
    assert(!ls_touch_hit(&t,12,80,232,36));
    ls_touch_update(&t,1,12,144);
    /* Dragging or holding across a screen switch cannot activate SEND. */
    assert(!t.pressed&&!ls_touch_hit(&t,12,144,232,36));
    ls_touch_update(&t,0,12,144);
    ls_touch_update(&t,1,243,179);
    assert(ls_touch_hit(&t,12,144,232,36));
    ls_touch_update(&t,0,0,0);
    ls_touch_update(&t,1,244,180);
    assert(t.pressed&&!ls_touch_hit(&t,12,144,232,36));
    ls_touch_update(&t,0,0,0);
    ls_touch_update(&t,1,256,192);
    assert(!t.pressed);
    ls_touch_update(&t,1,20,20);
    assert(!t.pressed);
    ls_touch_update(&t,0,0,0);
    ls_touch_update(&t,1,0,0);
    assert(t.pressed&&ls_touch_hit(&t,0,0,1,1));
    puts("touch: bounds, exclusive edge activation, held/dragged stylus, release, re-press");
    return 0;
}
