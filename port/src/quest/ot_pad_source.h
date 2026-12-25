/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_pad_source.h -- Quest: which controller drives player 1, the Touch
 * controllers or a Bluetooth pad (a DualSense, through SDL's Android
 * game-controller driver), and the pad's view-mode chord.
 *
 * The last one used wins: a pad that connects, or any button or stick past
 * half way on it, takes over; any Touch button or stick takes it back. The
 * pad's state goes to the game as SDL reads it -- the game's own dead zone,
 * no Touch adapter in between (no air latch: the pad never needed it).
 *
 * On the pad, both sticks clicked and held 1 s is the next view mode, as on
 * the Touch controllers; neither click reaches the game while both are down.
 * Pure logic, no SDL or OpenXR: port/quest/tests/vr_input_test.c tests it.
 */
#ifndef OT_PAD_SOURCE_H
#define OT_PAD_SOURCE_H

#include <stdint.h>

enum { OT_SRC_TOUCH = 0, OT_SRC_PAD = 1 };

typedef struct OtPadSource {
    int      src;            /* OT_SRC_* */
    int      had_pad;        /* a pad was connected last step */
    int      chord_down;     /* both stick clicks held */
    uint32_t chord_since;    /* ms */
    int      chord_fired;    /* this hold has cycled the mode already */
    unsigned switches;       /* how many times src changed (for the log) */
} OtPadSource;

/* One controller's state, as XInput gives it. */
typedef struct OtPadState {
    uint16_t buttons;
    uint8_t  lt, rt;
    int16_t  lx, ly, rx, ry;
} OtPadState;

void ot_pad_source_init(OtPadSource *s);

/* Something done on this controller: a button, a trigger past a quarter,
 * a stick past half way. */
int  ot_pad_state_used(const OtPadState *p);

/* One step: pad_on = a pad is connected, pad/touch = their states (touch may
 * be NULL when the Touch controllers are off). Returns OT_SRC_*. */
int  ot_pad_source_step(OtPadSource *s, int pad_on, const OtPadState *pad, const OtPadState *touch);

/* Which of n Bluetooth pads speaks for player 1 (a headset has one player, so
 * no pad is ever player 2): the one in use (cur) stays while it is connected
 * and used, or no other is used. on[i] = connected. Returns cur, or another
 * one's number; -1 with no pad. */
int  ot_pad_pick(int cur, int n, const int *on, const OtPadState *st);

/* The pad's view-mode chord: strips both stick clicks from *pad while both
 * are held; returns 1 once when they have been held 1 s. */
int  ot_pad_chord_step(OtPadSource *s, OtPadState *pad, uint32_t now_ms);

/* A controller name that is a Meta Touch controller (Oculus, Quest, Touch
 * Plus/Pro), case ignored: never a Bluetooth pad. */
int  ot_pad_name_is_touch(const char *name);

#endif
