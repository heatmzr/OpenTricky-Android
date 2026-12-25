/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_guide_pages.h -- the controls guide's pages and hint lines: the words and
 * where they go, shared by the phone (android/ot_guide.c) and the Quest. The
 * caller decides when to show a page, and lends its own box and text drawing.
 * See docs/android/TOUCH-GUIDE.md.
 */
#ifndef OT_GUIDE_PAGES_H
#define OT_GUIDE_PAGES_H

#include <stdint.h>

/* Drawing on a surface of any size, y down, in its pixels. text: centred on
 * (x, y), cap_h high, each character 6/7 of cap_h wide (a 5 x 7 font in a cell
 * of 6). Characters used: A-Z 0-9 - + / and the space. */
typedef struct {
    void (*box)(float x, float y, float w, float h, float corner, float r, float g, float b, float a);
    void (*text)(float x, float y, float cap_h, const char *s, float r, float g, float b, float a);
} OtGuideDraw;

enum {
    OTG_TOUCH,          /* touch screen, the floating stick */
    OTG_TOUCH_FIXED,    /* touch screen, the stick in one place */
    OTG_QUEST,          /* Touch controllers */
    OTG_DEVICES
};

int  ot_guide_page_count(void);
/* One whole page over a w x h surface, its background included. */
void ot_guide_page_draw(const OtGuideDraw *d, int device, int page, float w, float h);
/* The page's SKIP corner (touch only), x and y in 0..1. */
int  ot_guide_in_skip(float x, float y);

/* The hint for the screen the game shows now, or NULL. Reads the game's
 * memory, writes nothing; call it on the thread that runs the game's frame.
 * jump_name: the button that sends Xbox A here, "X" on PlayStation names, "A"
 * otherwise (Quest: "A"). */
const char *ot_guide_hint(const char *jump_name);
/* That line, in a dark strip along the top edge of a w x h surface. */
void ot_guide_hint_draw(const OtGuideDraw *d, const char *hint, float w, float h);

/* The vtable of the front-end page on top, 0 for none. */
uint32_t ot_guide_fe_page(void);
#define OTG_VT_SELECT_MODE 0x1993B8u

#endif
