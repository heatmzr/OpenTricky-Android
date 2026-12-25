/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_guide.h -- the touch guide: four short pages on the touch controls, and
 * one-line hints on screens where the game shows no prompt. Off unless
 * OT_TOUCH_GUIDE is set. See docs/android/TOUCH-GUIDE.md.
 */
#ifndef OT_GUIDE_H
#define OT_GUIDE_H

#include "ot_touch.h"
#include "../ot_guide_pages.h"

/* Once, after env.txt is read: base_dir holds the file that says the pages
 * were seen. */
void ot_guide_init(const char *base_dir);
void ot_guide_restart(const char *base_dir);     /* after a change in Options > Extras */
/* Every shown frame, before drawing: reads the game's state. */
void ot_guide_frame(const OtTouchView *v, int w, int h);
/* A finger, as ot_touch_finger gets it. 1: the guide took it. */
int  ot_guide_finger(int down, int up, long long id, float x, float y);
/* The system Back. 1: the guide took it (and closed). */
int  ot_guide_back(void);
/* Last of all, over the touch controls. */
void ot_guide_draw(const OtGuideDraw *d);

#endif
