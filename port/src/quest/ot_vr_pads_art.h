/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_pads_art.h -- the pictures of the two Touch controllers shown in the
 * menus (ot_vr_pads.h): the button side with its letters, and the same with a
 * card saying what each control does, in the menus or while riding. Drawn
 * here from our own shapes, no picture files. Pure, no OpenXR or OpenGL:
 * port/quest/tests/vr_pads_test.c.
 */
#ifndef OT_VR_PADS_ART_H
#define OT_VR_PADS_ART_H

#include <stdint.h>

#define OT_VPA_W 2368               /* one hand's sheet, pixels, RGBA */
#define OT_VPA_H 448
#define OT_VPA_CELL_W 640           /* a button side with room for its card */
#define OT_VPA_R 102                /* the plate's radius in it, pixels */

enum { OT_VPA_PLAIN, OT_VPA_MENU, OT_VPA_RIDE, OT_VPA_HANDLE, OT_VPA_BACK, OT_VPA_GLOW };
/* Where a picture (OT_VPA_*) is in the sheet; all are as high as the sheet. */
void ot_vpa_cell(int what, int *x, int *w);

enum { OT_VPA_STICK, OT_VPA_HI, OT_VPA_LO, OT_VPA_SYS, OT_VPA_TRIGGER, OT_VPA_GRIP, OT_VPA_NCTL };
/* A control's place from the plate's middle, in plate radii (x right, y
 * ahead), and its size. HI is Y / B, LO is X / A, SYS is Menu / Meta. */
void ot_vpa_control(int ctl, int hand, float *x, float *y, float *r);

/* Fills OT_VPA_W * OT_VPA_H * 4 bytes, the first row at the top, alpha
 * premultiplied (in linear light when srgb is set). hand: 0 left, 1 right.
 * pointer: the trigger
 * chooses (OT_VR_POINT). */
void ot_vpa_draw(uint8_t *rgba, int hand, int srgb, int pointer);

#endif
