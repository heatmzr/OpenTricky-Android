/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_point.h -- Quest: pointing at the menus, or the stick? The smaller
 * choice inside "the Touch controllers are in charge" (ot_pad_source.h makes
 * the bigger one, Touch or a Bluetooth pad).
 *
 * The thing used last wins:
 *   - a stick past half way or any button: the stick has the menu, no beam
 *     (not the grips: a hand holding a controller rests on them);
 *   - a controller turned on purpose (8 degrees within a third of a second)
 *     while it aims at the screen, no stick or button for a second: the beam;
 *   - a Bluetooth pad in charge: no beam, and motion is ignored.
 * Aiming away only hides the beam; aiming back shows it again.
 *
 * With in.idle_beam (the controllers are shown, ot_vr_pads.h) a beam is there
 * as soon as a menu opens, and again a second after the stick or a button:
 * out.idle. It marks nothing, so the stick's choice stays; pulling its
 * trigger chooses there, and turning the hand on purpose works as above.
 *
 * Pure logic, no OpenXR and no game memory: port/quest/tests/vr_point_test.c.
 *
 * Each pad read, on the game's thread, after ot_pad_source_step (which must
 * see the triggers as they are, before the masking here):
 *
 *   ot_vr_point_step(&s, &in, &out);
 *   if (out.cancel) ot_tapmenu_cancel();
 *   if (out.event)  ot_tapmenu_point(out.ev_x, out.ev_y, out.event);
 *   if (out.mask[0]) lt = 0;   if (out.mask[1]) rt = 0;
 *   buttons |= ot_tapmenu_pad(now_ms);
 */
#ifndef OT_VR_POINT_H
#define OT_VR_POINT_H

#include <stdint.h>

/* out.event; the same numbers as OT_TMP_* in android/ot_tapmenu.h */
enum { OT_VRP_NONE = 0, OT_VRP_HOVER = 1, OT_VRP_CLICK = 2, OT_VRP_DRAG = 3 };

typedef struct OtVrPointHand {
    int     tracked;        /* active, its aim pose valid and tracked */
    float   dir[3];         /* where it aims, a unit vector, the screen's space */
    int     hit;            /* the aim meets the menu picture */
    float   mx, my;         /* there, in the menus' 640 x 480 space (smoothed lightly) */
    uint8_t trigger;        /* 0..255, as read */
} OtVrPointHand;

typedef struct OtVrPointIn {
    uint32_t now_ms;
    int      pad_in_charge; /* ot_pad_source_step gave OT_SRC_PAD */
    int      idle_beam;     /* also show a beam that waits (out.idle) */
    int      blocked;       /* no pointing now: riding, a screen without taps
                             * (!ot_tapmenu_can_point()), the view picker, the guide */
    uint16_t buttons;       /* the Touch controllers' buttons, triggers not among them */
    int16_t  lx, ly, rx, ry;
    OtVrPointHand hand[2];  /* 0 left, 1 right */
} OtVrPointIn;

typedef struct OtVrPointOut {
    int   show;             /* draw the beam and the dot */
    int   idle;             /* or this: the waiting beam, never both */
    int   hand;             /* of this hand */
    int   event;            /* OT_VRP_*: hand it to ot_tapmenu_point */
    float ev_x, ev_y;
    int   cancel;           /* drop what the pointer had under way */
    int   mask[2];          /* keep this hand's trigger from the game */
} OtVrPointOut;

#define OT_VRP_RING 40
typedef struct OtVrPoint {
    int      pointing;      /* the pointer has the menu, not the stick */
    int      hand, shown, was_pad;
    int      down[2], mask[2];
    uint32_t used_ms;       /* a stick or a button was last used */
    int      used_any;
    float    ring[2][OT_VRP_RING][3];
    uint32_t ring_ms[2][OT_VRP_RING];
    int      ring_n[2], ring_at[2];
    float    rest_x, rest_y;    /* the spot being rested on, since rest_ms */
    uint32_t rest_ms;
    int      sent;              /* that spot was already handed over */
    float    sent_x, sent_y;
    int      drag;              /* the trigger is held from a click */
    int      idle, idle_hand;   /* the waiting beam was shown last time */
    int      was_blocked, opened;   /* a menu came up and nothing was pressed since */
    int      was_used;
} OtVrPoint;

void ot_vr_point_init(OtVrPoint *s);
void ot_vr_point_step(OtVrPoint *s, const OtVrPointIn *in, OtVrPointOut *out);

#endif
