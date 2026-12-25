/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_pads.h -- Quest: the two Touch controllers shown in the menus, where
 * they really are, so that pointing explains itself. OT_VR_SHOW_PADS=1 (off
 * by default). Shapes of our own (ot_vr_pads_art.h): a handle that always faces
 * you and a plate with the stick and the lettered buttons on top. Look at one
 * and a card beside it says what each control does, in the menus or, in the
 * pause menu, while riding; a control you press lights up. They are layers the headset
 * places for each eye itself, as the beam is: the game's picture and how it
 * is drawn do not change.
 *
 * Shown while a menu is up (the front end, or an in-race menu) and the Touch
 * controllers are in charge. Not while riding, not while a Bluetooth pad
 * plays, not without focus or tracking, not under the view picker.
 *
 * With them the menu pointer (ot_vr_point.h) also shows its beam as soon as
 * a menu opens, thin until the pointer is used (its "idle" beam).
 *
 * Pure maths and logic, no OpenXR: port/quest/tests/vr_pads_test.c.
 */
#ifndef OT_VR_PADS_H
#define OT_VR_PADS_H

typedef struct OtVrPadPlace {
    int   front;            /* the plate is seen from its buttons' side */
    float plate[3], plate_q[4];
    float handle[3], handle_q[4], handle_len;
} OtVrPadPlace;

#define OT_VR_PAD_PLATE_R  0.033f   /* metres */
#define OT_VR_PAD_HANDLE_W 0.034f

/* OT_VR_SHOW_PADS, read once. */
int  ot_vr_pads_on(void);

int  ot_vr_pads_visible(int menu_up, int pad_in_charge, int focused, int picker);

/* From the grip pose (its -z runs along the handle to the thumb, OpenXR) and
 * the aim's orientation (-z ahead, +y out of the button side). */
void ot_vr_pads_place(const float grip_p[3], const float grip_q[4], const float aim_q[4],
                      const float eye[3], OtVrPadPlace *o);

/* Are you looking at it (head_q: the head's orientation)? was: the last
 * answer, so the card does not flicker at the edge. */
int  ot_vr_pads_looked(int was, const float eye[3], const float head_q[4], const OtVrPadPlace *p);

/* A place on the plate, x right and y ahead in plate radii, just above it. */
void ot_vr_pads_on_plate(const OtVrPadPlace *p, float x, float y, float o[3]);

#endif
