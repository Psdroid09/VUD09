// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
typedef struct { uint32_t last; int ready; } VudPad;
// Require a release after opening the app or leaving the text editor.
static inline uint32_t vud_edges(VudPad *p,uint32_t buttons,int blocked){
 uint32_t edges=buttons & ~p->last;
 p->last=buttons;
 if(blocked){ p->ready=0; return 0; }
 if(!p->ready){ p->ready=buttons==0; return 0; }
 return edges;
}



// One snapshot for the sleep gesture; a failed sample is not a release.
enum { VUD_REST_VALID=1, VUD_REST_SELECT=2, VUD_REST_OTHER=4 };
