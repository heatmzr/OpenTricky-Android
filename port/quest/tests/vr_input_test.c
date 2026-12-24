/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * vr_input_test.c -- host test of the Touch -> pad adapter (port/src/quest/ot_vr_input.c).
 *
 *   cc -std=c11 -I port/src/quest port/quest/tests/vr_input_test.c port/src/quest/ot_vr_input.c -lm -o vr_input_test
 *   ./vr_input_test
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "ot_vr_input.h"

#define PAD_DUP    0x0001
#define PAD_DDOWN  0x0002
#define PAD_DLEFT  0x0004
#define PAD_DRIGHT 0x0008
#define PAD_START  0x0010
#define PAD_BACK   0x0020
#define PAD_LTHUMB 0x0040
#define PAD_LSHLDR 0x0100
#define PAD_RSHLDR 0x0200
#define PAD_A      0x1000
#define PAD_X      0x4000
#define PAD_Y      0x8000

static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); fails++; } } while (0)

static OtVrRaw idle(void)
{
    OtVrRaw r;
    memset(&r, 0, sizeof r);
    r.active[0] = r.active[1] = 1;
    return r;
}

int main(void)
{
    OtVrAdapter a;
    OtVrRaw r;
    OtXrPad p;
    int mask;

    ot_vr_adapter_init(&a, NULL);

    /* deadzone: 0.1 is nothing, full stays full, up is positive */
    r = idle(); r.lx = 0.10f;
    ot_vr_adapter_step(&a, &r, 0, &p);
    CHECK(p.lx == 0, "deadzone");
    r = idle(); r.ly = 1.0f;
    ot_vr_adapter_step(&a, &r, 10, &p);
    CHECK(p.ly == 32767, "full up");

    /* past the game's 0.3805 dead zone: a small push already
     * turns, a hard right with a little up is no flip, OT_VR_GAME_DEADZONE=0
     * keeps the old curve */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.lx = 0.35f;
    ot_vr_adapter_step(&a, &r, 0, &p);
    CHECK(p.lx > (int)(0.3805f * 32767) && p.lx < 20000, "small push lands past the game dead zone");
    r = idle(); r.lx = -0.35f;
    ot_vr_adapter_step(&a, &r, 1, &p);
    CHECK(p.lx < -(int)(0.3805f * 32767), "same to the left");
    r = idle(); r.lx = 1.0f; r.ly = 0.12f;
    ot_vr_adapter_step(&a, &r, 2, &p);
    CHECK(p.lx > 32000 && p.ly < (int)(0.3805f * 32767), "hard right with a little up: no flip");
    /* Y is not lifted: a 40% forward lean stays under the game's 0.38 (a
     * bump threw riders up and the resting lean flipped them) */
    r = idle(); r.ly = 0.40f;
    ot_vr_adapter_step(&a, &r, 3, &p);
    CHECK(p.ly > 0 && p.ly < (int)(0.3805f * 32767), "40% forward lean stays under the game dead zone");
    r = idle(); r.lx = 0.2f;
    ot_vr_adapter_step(&a, &r, 3, &p);
    CHECK(p.lx == 0, "inside the dead zones: nothing");
    {
        OtVrConfig c;
        ot_vr_config_default(&c);
        c.game_deadzone = 0.0f;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.lx = 0.35f;
        ot_vr_adapter_step(&a, &r, 4, &p);
        CHECK(p.lx > 0 && p.lx < (int)(0.3805f * 32767), "game dead zone off: old curve");
    }
    ot_vr_adapter_init(&a, NULL);

    /* A -> A, B -> X (Square), X -> L3 */
    r = idle(); r.a = 1; r.b = 1; r.x = 1;
    ot_vr_adapter_step(&a, &r, 20, &p);
    CHECK(p.buttons & PAD_A, "A");
    CHECK(p.buttons & PAD_X, "B -> Square");
    CHECK(p.buttons & PAD_LTHUMB, "X -> L3");

    /* all 15 grab masks pass through */
    ot_vr_adapter_init(&a, NULL);
    for (mask = 1; mask < 16; mask++) {
        r = idle();
        r.lgrip = (mask & 1) ? 1.0f : 0.0f;
        r.ltrig = (mask & 2) ? 1.0f : 0.0f;
        r.rgrip = (mask & 4) ? 1.0f : 0.0f;
        r.rtrig = (mask & 8) ? 1.0f : 0.0f;
        ot_vr_adapter_step(&a, &r, 100u + (unsigned)mask, &p);
        CHECK(!!(p.buttons & PAD_LSHLDR) == !!(mask & 1), "L1");
        CHECK((p.lt == 255) == !!(mask & 2), "L2");
        CHECK(!!(p.buttons & PAD_RSHLDR) == !!(mask & 4), "R1");
        CHECK((p.rt == 255) == !!(mask & 8), "R2");
    }

    /* grip hysteresis: on at 0.6, stays on at 0.5, off below 0.4 */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.lgrip = 0.55f; ot_vr_adapter_step(&a, &r, 0, &p);
    CHECK(!(p.buttons & PAD_LSHLDR), "below on");
    r.lgrip = 0.65f; ot_vr_adapter_step(&a, &r, 1, &p);
    CHECK(p.buttons & PAD_LSHLDR, "on");
    r.lgrip = 0.5f; ot_vr_adapter_step(&a, &r, 2, &p);
    CHECK(p.buttons & PAD_LSHLDR, "held in band");
    r.lgrip = 0.3f; ot_vr_adapter_step(&a, &r, 3, &p);
    CHECK(!(p.buttons & PAD_LSHLDR), "off");

    /* right stick rotates only in the window: not on the ground, yes while
     * charging and shortly after the jump, not after the window */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.rx = 1.0f; r.lx = 0.0f;
    ot_vr_adapter_step(&a, &r, 1000, &p);
    CHECK(p.lx == 0 && p.rx == 32767, "no rotation on the ground");
    r.a = 1; ot_vr_adapter_step(&a, &r, 1010, &p);
    CHECK(p.lx == 32767, "preload while charging");
    r.a = 0; ot_vr_adapter_step(&a, &r, 1020, &p);
    CHECK(p.lx == 32767, "rotation after release");
    ot_vr_adapter_step(&a, &r, 1020 + 1600, &p);
    CHECK(p.lx == 0, "window closed");

    /* Y tap -> Triangle pulse; Y held 600 ms -> Select once, no Triangle */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.y = 1; ot_vr_adapter_step(&a, &r, 0, &p);
    r.y = 0; ot_vr_adapter_step(&a, &r, 50, &p);
    CHECK(p.buttons & PAD_Y, "tap -> Triangle");
    ot_vr_adapter_step(&a, &r, 200, &p);
    CHECK(!(p.buttons & PAD_Y), "pulse ends");
    r.y = 1; ot_vr_adapter_step(&a, &r, 1000, &p);
    ot_vr_adapter_step(&a, &r, 1599, &p);
    CHECK(!(p.buttons & PAD_BACK), "not yet");
    ot_vr_adapter_step(&a, &r, 1600, &p);
    CHECK(p.buttons & PAD_BACK, "hold -> Select");
    r.y = 0; ot_vr_adapter_step(&a, &r, 1650, &p);
    CHECK(!(p.buttons & PAD_Y), "no Triangle after a hold");

    /* right stick click: one Start press on release (it may begin the two-stick combo), not held */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.rclick = 1; ot_vr_adapter_step(&a, &r, 0, &p);
    CHECK(!(p.buttons & PAD_START), "no Start while down");
    r.rclick = 0; ot_vr_adapter_step(&a, &r, 100, &p);
    CHECK(p.buttons & PAD_START, "comfort pause press");
    ot_vr_adapter_step(&a, &r, 600, &p);
    CHECK(!(p.buttons & PAD_START), "not held");

    /* after a release, a button held through it does nothing until let go */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.a = 1; r.rgrip = 1.0f;
    ot_vr_adapter_step(&a, &r, 0, &p);
    ot_vr_adapter_release(&a);
    ot_vr_adapter_step(&a, &r, 10, &p);
    CHECK(!(p.buttons & PAD_A) && !(p.buttons & PAD_RSHLDR), "held through release: ignored");
    r.a = 0; r.rgrip = 0.0f; ot_vr_adapter_step(&a, &r, 20, &p);
    r.a = 1; r.rgrip = 1.0f; ot_vr_adapter_step(&a, &r, 30, &p);
    CHECK((p.buttons & PAD_A) && (p.buttons & PAD_RSHLDR), "fresh press acts");

    /* no controller: everything released */
    r = idle(); r.active[0] = r.active[1] = 0; r.a = 1;
    ot_vr_adapter_step(&a, &r, 40, &p);
    CHECK(p.buttons == 0 && p.lx == 0, "inactive -> released");

    /* Menu: a tap is one Start press, on release */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.menu = 1; ot_vr_adapter_step(&a, &r, 0, &p);
    CHECK(!(p.buttons & PAD_START), "Menu down: no Start yet");
    r.menu = 0; ot_vr_adapter_step(&a, &r, 100, &p);
    CHECK(p.buttons & PAD_START, "Menu tapped: Start");
    CHECK(a.pick_seq == 0, "a tap picks nothing");

    /* Menu held: the picker; up then let go picks flat (0), the game gets nothing meanwhile */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.menu = 1; ot_vr_adapter_step(&a, &r, 0, &p);
    ot_vr_adapter_step(&a, &r, 400, &p);
    CHECK(a.picker_open, "held: picker open");
    r.ry = 1.0f; r.a = 1; ot_vr_adapter_step(&a, &r, 450, &p);
    CHECK(p.buttons == 0 && p.ry == 0, "picker open: nothing reaches the game");
    CHECK(a.pick == 0, "up = flat");
    r.ry = 0.0f; r.rx = -1.0f; ot_vr_adapter_step(&a, &r, 500, &p);
    CHECK(a.pick == 3, "left = POV");
    r.rx = 0.0f; ot_vr_adapter_step(&a, &r, 550, &p);
    CHECK(a.pick == 3, "stick back to centre keeps the pick");
    r.menu = 0; ot_vr_adapter_step(&a, &r, 600, &p);
    CHECK(a.pick_seq == 1 && a.pick_mode == 3 && !a.picker_open, "let go: POV applied");
    CHECK(!(p.buttons & PAD_START), "a hold is no Start");

    /* held and let go with nothing picked: nothing */
    r = idle(); r.menu = 1; ot_vr_adapter_step(&a, &r, 1000, &p);
    ot_vr_adapter_step(&a, &r, 1400, &p);
    r.menu = 0; ot_vr_adapter_step(&a, &r, 1500, &p);
    CHECK(a.pick_seq == 1, "nothing picked: unchanged");

    /* left stick works too: down = chase (2) */
    r = idle(); r.menu = 1; ot_vr_adapter_step(&a, &r, 2000, &p);
    ot_vr_adapter_step(&a, &r, 2400, &p);
    r.ly = -1.0f; ot_vr_adapter_step(&a, &r, 2450, &p);
    r.menu = 0; r.ly = 0.0f; ot_vr_adapter_step(&a, &r, 2500, &p);
    CHECK(a.pick_seq == 2 && a.pick_mode == 2, "left stick down = chase");

    /* Menu let go with the picking stick and a button still held: the game
     * gets neither until each is let go; the other stick steers on */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.menu = 1; ot_vr_adapter_step(&a, &r, 3000, &p);
    ot_vr_adapter_step(&a, &r, 3400, &p);
    r.rx = -1.0f; r.a = 1; ot_vr_adapter_step(&a, &r, 3450, &p);
    r.menu = 0; ot_vr_adapter_step(&a, &r, 3500, &p);
    CHECK(a.pick_seq == 1 && a.pick_mode == 3, "picked with the stick still pushed");
    CHECK(p.rx == 0 && !p.buttons, "on closing: nothing reaches the game");
    r.lx = 0.8f; ot_vr_adapter_step(&a, &r, 3600, &p);
    CHECK(p.rx == 0 && p.lx > 0 && !p.buttons, "still pushed: kept back, the left stick steers");
    r.rx = 0.0f; r.a = 0; ot_vr_adapter_step(&a, &r, 3700, &p);
    r.rx = -1.0f; r.a = 1; ot_vr_adapter_step(&a, &r, 3750, &p);
    CHECK(p.rx < -30000 && (p.buttons & PAD_A), "let go once: both work again");


    /* ── motion (off by default) ─────────────────────────────────────── */
    {
        OtVrConfig c;
        /* a hand rolled (about its forward -z axis) by deg: right side down = +deg */
        #define ROLLQ(q, deg) do { float h_ = -(deg) * 0.0087266f; \
            q[0] = 0; q[1] = 0; q[2] = sinf(h_); q[3] = cosf(h_); } while (0)
        float q[4];
        float roll;

        ROLLQ(q, 20.0f);
        roll = ot_vr_hand_roll_deg(q);
        CHECK(roll > 19.0f && roll < 21.0f, "roll helper: right side down is positive");

        /* off by default: a rolled hand on the ground changes nothing */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.hand_valid[0] = r.hand_valid[1] = 1;
        ROLLQ(r.hand_q[0], 30.0f); r.hand_q[1][3] = 1.0f;
        ot_vr_adapter_step(&a, &r, 1000, &p);
        CHECK(p.lx == 0 && p.ly == 0, "motion off by default");

        ot_vr_config_default(&c);
        c.motion_steer = 1;
        c.smooth_ms = 0.0f;
        ot_vr_adapter_init(&a, &c);
        ot_vr_adapter_step(&a, &r, 1000, &p);
        CHECK(p.lx > (int)(0.3805f * 32767) && p.lx < 32767, "roll steers right, past the game dead zone");
        CHECK(a.tick_seq == 1, "one buzz when motion steering takes over");
        r.hand_q[0][2] = -r.hand_q[0][2];                   /* rolled the other way */
        ot_vr_adapter_step(&a, &r, 1010, &p);
        CHECK(p.lx < -(int)(0.3805f * 32767), "roll left steers left");
        CHECK(a.tick_seq == 1, "no buzz on every turn");
        ROLLQ(r.hand_q[0], 3.0f);
        ot_vr_adapter_step(&a, &r, 1020, &p);
        CHECK(p.lx == 0, "a small roll is nothing");
        ROLLQ(r.hand_q[0], 60.0f);
        ot_vr_adapter_step(&a, &r, 1030, &p);
        CHECK(p.lx == 32767, "35 degrees and past: full lock");
        r.lx = -0.6f;                                       /* the stick wins */
        ot_vr_adapter_step(&a, &r, 1040, &p);
        CHECK(p.lx < 0, "a pushed stick wins over the hand");
        r.lx = 0.0f;
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 1050, &p);
        CHECK(p.lx == 0, "no motion steering in the air");
        r.rider = OT_VR_RIDER_GROUND; r.a = 1;
        ot_vr_adapter_step(&a, &r, 1060, &p);
        CHECK(p.lx == 0, "no motion steering in the charge");
        r.a = 0; r.in_menu = 1;
        ot_vr_adapter_step(&a, &r, 1070, &p);
        CHECK(p.lx == 0, "no motion steering in a menu");
        r.in_menu = 0; r.hand_valid[0] = 0;
        ot_vr_adapter_step(&a, &r, 1080, &p);
        CHECK(p.lx == 0, "no motion steering without tracking");
        /* a recentre takes the hand's roll then as straight */
        r.hand_valid[0] = 1; r.recenter = 1;
        ot_vr_adapter_step(&a, &r, 1090, &p);
        r.recenter = 1;
        ot_vr_adapter_step(&a, &r, 1100, &p);
        CHECK(p.lx == 0, "recentre: the resting roll is straight");

        /* twist: only while A is held or in the air */
        ot_vr_config_default(&c);
        c.motion_spin = 1;
        c.smooth_ms = 0.0f;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.hand_valid[0] = r.hand_valid[1] = 1;
        r.hand_q[0][3] = 1.0f; r.hand_q[1][3] = 1.0f;
        ot_vr_adapter_step(&a, &r, 2000, &p);
        r.hand_q[1][1] = -sinf(0.5f * 0.6981f); r.hand_q[1][3] = cosf(0.5f * 0.6981f);  /* 40 deg right */
        ot_vr_adapter_step(&a, &r, 2010, &p);
        CHECK(p.lx == 0, "twist on the ground without A: nothing");
        r.hand_q[1][1] = 0.0f; r.hand_q[1][3] = 1.0f;
        r.a = 1;                                            /* A held: the reference */
        ot_vr_adapter_step(&a, &r, 2020, &p);
        CHECK(p.lx == 0, "A pressed: no twist yet");
        r.hand_q[1][1] = -sinf(0.5f * 0.1745f); r.hand_q[1][3] = cosf(0.5f * 0.1745f);  /* 10 deg */
        ot_vr_adapter_step(&a, &r, 2030, &p);
        CHECK(p.lx == 0, "10 degrees: inside the twist dead zone");
        r.hand_q[1][1] = -sinf(0.5f * 0.6981f); r.hand_q[1][3] = cosf(0.5f * 0.6981f);  /* 40 deg right */
        ot_vr_adapter_step(&a, &r, 2040, &p);
        CHECK(p.lx > (int)(0.3805f * 32767), "40 degrees right while charging: spin right");
        CHECK(a.tick_seq == 1, "a buzz when the twist is recognised");
        r.a = 0; r.rider = OT_VR_RIDER_AIR;                 /* jumped: still the same reference */
        ot_vr_adapter_step(&a, &r, 2050, &p);
        CHECK(p.lx > (int)(0.3805f * 32767), "still spinning in the air");
        r.hand_q[1][1] = -sinf(0.5f * 0.2443f); r.hand_q[1][3] = cosf(0.5f * 0.2443f);  /* back to 14 deg */
        ot_vr_adapter_step(&a, &r, 2060, &p);
        CHECK(p.lx == 0, "hysteresis: lets go below three quarters of the dead zone");
        r.rider = OT_VR_RIDER_GROUND;                       /* landed */
        r.hand_q[1][1] = -sinf(0.5f * 0.6981f); r.hand_q[1][3] = cosf(0.5f * 0.6981f);
        ot_vr_adapter_step(&a, &r, 2070, &p);
        CHECK(p.lx == 0, "landed: no twist");
        /* tip forward in the air: a front flip (stick up) */
        r.hand_q[1][1] = 0.0f; r.hand_q[1][3] = 1.0f;
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 2080, &p);
        r.hand_q[1][0] = -sinf(0.5f * 0.6981f); r.hand_q[1][3] = cosf(0.5f * 0.6981f);  /* tipped 40 deg down */
        ot_vr_adapter_step(&a, &r, 2090, &p);
        CHECK(p.ly > (int)(0.3805f * 32767) && p.lx == 0, "tip forward: front flip");
        /* the right stick still takes over */
        r.ry = -1.0f; r.a = 1;
        ot_vr_adapter_step(&a, &r, 2100, &p);
        CHECK(p.ly < 0, "the right stick wins over the twist");
        #undef ROLLQ
    }

    /* ── the air latch (on by default; OT_VR_AIR_LATCH=0 off) ──────────── */
    {
        OtVrConfig c;
        ot_vr_config_default(&c);
        CHECK(c.air_latch == 1 && c.air_latch_ms == 500u, "latch on by default, 500 ms cap");
        c.air_latch = 0;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, 3000, &p);
        r.rider = OT_VR_RIDER_LIFTOFF;
        ot_vr_adapter_step(&a, &r, 3010, &p);
        CHECK(p.ly > 30000, "latch off: a held stick flips");

        /* a bump: the game's event 13 (LIFTOFF), then the air (16) */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 3000, &p);
        r.rider = OT_VR_RIDER_LIFTOFF;
        ot_vr_adapter_step(&a, &r, 3010, &p);
        CHECK(p.ly < 0.3805f * 32767, "latched at lift-off");
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 3020, &p);
        CHECK(p.ly == 0, "latched: the resting forward stick does not flip");
        r.lx = 1.0f; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 3030, &p);
        CHECK(p.lx > 0, "latched: spins still work");
        r.lx = 0.0f; r.ly = 0.0f;                           /* back to the centre */
        ot_vr_adapter_step(&a, &r, 3040, &p);
        r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, 3050, &p);
        CHECK(p.ly > 30000, "after the centre: a deliberate push flips");

        /* held forward the whole time: let go after the cap (a real drop can flip) */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 5000, &p);
        r.rider = OT_VR_RIDER_LIFTOFF;
        ot_vr_adapter_step(&a, &r, 5010, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 5400, &p);
        CHECK(p.ly == 0, "still latched before the cap");
        ot_vr_adapter_step(&a, &r, 5520, &p);
        CHECK(p.ly > 0, "the cap: the held stick flips again");
        ot_vr_adapter_step(&a, &r, 5600, &p);
        CHECK(p.ly > 0, "once per air: no re-latch");

        /* a bump while landing (event 11/12) also latches */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_LANDING; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 6000, &p);
        r.rider = OT_VR_RIDER_LIFTOFF;
        ot_vr_adapter_step(&a, &r, 6010, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 6020, &p);
        CHECK(p.ly == 0, "a bump from a landing state latches");

        /* the one-tick LIFTOFF missed: straight to the air, no A: latches */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 7000, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 7010, &p);
        CHECK(p.ly == 0, "missed LIFTOFF sample: still latches");

        /* a real jump (A released, through the take-off, event 10): no latch */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_CROUCH; r.a = 1; r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, 4000, &p);
        r.a = 0; r.rider = OT_VR_RIDER_TAKEOFF;
        ot_vr_adapter_step(&a, &r, 4100, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 4120, &p);
        CHECK(p.ly > 30000, "a real jump: no latch");

        /* a missed 13 straight after landing: latches */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_LANDING; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 8000, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 8010, &p);
        CHECK(p.ly == 0, "missed LIFTOFF after landing: latches");

        /* off a rail (15) into the air: no latch */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_RAIL; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 9000, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 9010, &p);
        CHECK(p.ly > 0, "off a rail: no latch");

        /* a jump with the take-off frame missed (charge 14 straight to 16): no latch */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_CROUCH; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 9500, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 9510, &p);
        CHECK(p.ly > 0, "from the charge: no latch");
    }

    /* ── flip assists (docs/re/notes/vr-flips.md, section 3) ── */
    {
        OtVrConfig c;
        unsigned t0;
        #define ROLLQ(q, deg) do { float h_ = -(deg) * 0.0087266f; \
            q[0] = 0; q[1] = 0; q[2] = sinf(h_); q[3] = cosf(h_); } while (0)
        ot_vr_config_default(&c);
        CHECK(c.flip_snap == 1 && c.flip_hold_ms == 0u && c.flip_buzz == 1 && c.crouch_lift_y == 1,
              "assist defaults: snap, buzz, crouch lift on; hold off");

        /* F1 in the air: a thumb arc 27 degrees off vertical is a pure flip */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_AIR; r.lx = 0.4f; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 20000, &p);
        CHECK(p.ly == 32767 && p.lx == 0, "air: near vertical snaps to a pure flip");
        r.lx = -0.8f; r.ly = -0.3f;                 /* 21 degrees off horizontal */
        ot_vr_adapter_step(&a, &r, 20016, &p);
        CHECK(p.lx == -32767 && p.ly == 0, "air: near horizontal snaps to a pure spin");
        r.lx = 0.7f; r.ly = -0.7f;                  /* the diagonal: a cork, on purpose */
        ot_vr_adapter_step(&a, &r, 20032, &p);
        CHECK(p.lx == 32767 && p.ly == -32767, "air: diagonal gives both");
        r.lx = 0.0f; r.ly = 0.45f;                  /* under the game's 0.5: no new flip */
        ot_vr_adapter_step(&a, &r, 20048, &p);
        CHECK(p.ly > 0 && p.ly < 16384, "air: a light push is left alone");

        /* F1 off: the arc goes through as it is */
        c.flip_snap = 0;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_AIR; r.lx = 0.4f; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 20100, &p);
        CHECK(p.lx != 0 && p.ly < 32767, "snap off: unchanged");
        c.flip_snap = 1;

        /* F1 in the crouch: Y snaps, X stays analog (it steers) */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_CROUCH; r.a = 1; r.lx = 0.3f; r.ly = 0.7f;
        ot_vr_adapter_step(&a, &r, 21000, &p);
        CHECK(p.ly == 32767 && p.lx > 0 && p.lx < 32767, "crouch: Y full, X analog");

        /* riding, no A: never snapped, Y never lifted (the bump fix) */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.lx = 0.2f; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 22000, &p);
        CHECK(p.ly > 0 && p.ly < 32767, "riding: no snap");
        r.lx = 0.0f; r.ly = 0.3f;
        ot_vr_adapter_step(&a, &r, 22016, &p);
        CHECK(p.ly < (int)(0.3805f * 32767.0f), "riding: Y not lifted");

        /* F5: crouched with A held, a light Y is lifted past the game's dead zone */
        /* (with the wind guard off: the guard leaves a light push to the
         * game's own dead zone, as on a pad) */
        c.wind_guard = 0;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_CROUCH; r.a = 1; r.ly = 0.3f;
        ot_vr_adapter_step(&a, &r, 23000, &p);
        CHECK(p.ly > (int)(0.3805f * 32767.0f), "crouch + A: Y lifted");
        c.crouch_lift_y = 0;
        ot_vr_adapter_init(&a, &c);
        ot_vr_adapter_step(&a, &r, 23100, &p);
        CHECK(p.ly < (int)(0.3805f * 32767.0f), "crouch lift off: plain");
        c.crouch_lift_y = 1;
        c.wind_guard = 1;
        ot_vr_adapter_init(&a, &c);
        ot_vr_adapter_step(&a, &r, 23200, &p);
        CHECK(p.ly < (int)(0.3805f * 32767.0f), "wind guard: a light lean winds no flip");

        /* the wind guard, both sticks, every direction: 20 degrees off
         * sideways winds a spin only, 20 off up / down a full flip only,
         * 45 both; in the air the same, stick and D-pad agreeing */
        {
            const float dz = 0.3805f * 32767.0f;
            int k, q, t = 23300;
            for (k = 0; k < 2; k++) for (q = 0; q < 4; q++) {
                static const float deg[3] = { 20.0f, 70.0f, 45.0f };
                int n;
                for (n = 0; n < 3; n++) {
                    float x = cosf(deg[n] / 57.29578f) * (q & 1 ? -1 : 1), y = sinf(deg[n] / 57.29578f) * (q & 2 ? -1 : 1);
                    int spin, flip;
                    ot_vr_adapter_init(&a, NULL);
                    r = idle(); r.rider = OT_VR_RIDER_CROUCH; r.a = 1;
                    if (k) { r.rx = x; r.ry = y; } else { r.lx = x; r.ly = y; }
                    ot_vr_adapter_step(&a, &r, t += 16, &p);
                    spin = abs(p.lx) >= dz; flip = abs(p.ly) >= dz;
                    if (n == 0) CHECK(spin && p.ly == 0, "sideways: a spin, no flip wound");
                    if (n == 1) CHECK(!spin && abs(p.ly) == 32767, "up / down: a full flip, no spin wound");
                    if (n == 2) CHECK(spin && flip, "diagonal: both (a cork)");
                    CHECK(p.lx * x >= 0.0f && p.ly * y >= 0.0f, "wind signs");
                    r.a = 0; r.rider = OT_VR_RIDER_AIR;
                    a.prev_rider = OT_VR_RIDER_TAKEOFF;
                    ot_vr_adapter_step(&a, &r, t += 16, &p);
                    CHECK((abs(p.lx) >= 16384) == (n != 1) && (abs(p.ly) >= 16384) == (n != 0), "air: stick");
                    CHECK(((p.buttons & (PAD_DLEFT | PAD_DRIGHT)) != 0) == (n != 1) &&
                          ((p.buttons & (PAD_DUP | PAD_DDOWN)) != 0) == (n != 0), "air: D-pad");
                }
            }
        }

        /* F2 off by default: a flick comes back at once */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_AIR; r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, 24000, &p);
        r.ly = 0.0f;
        ot_vr_adapter_step(&a, &r, 24050, &p);
        CHECK(p.ly == 0, "hold off: released at once");

        /* F2 on: kept 180 ms, then let go */
        c.flip_hold_ms = 180u;
        ot_vr_adapter_init(&a, &c);
        t0 = 25000u;
        r = idle(); r.rider = OT_VR_RIDER_AIR; r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, t0, &p);
        r.ly = 0.0f;
        ot_vr_adapter_step(&a, &r, t0 + 16u, &p);
        CHECK(p.ly == 32767, "hold: kept after release");
        ot_vr_adapter_step(&a, &r, t0 + 170u, &p);
        CHECK(p.ly == 32767, "hold: kept to 180 ms");
        ot_vr_adapter_step(&a, &r, t0 + 190u, &p);
        CHECK(p.ly == 0, "hold: let go after 180 ms");
        /* a flick the other way during the hold cancels it and goes through */
        r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, t0 + 300u, &p);
        r.ly = -1.0f;
        ot_vr_adapter_step(&a, &r, t0 + 340u, &p);
        CHECK(p.ly == -32767, "hold: the other way goes through");
        /* landing ends any hold */
        r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, t0 + 600u, &p);
        r.ly = 0.0f; r.rider = OT_VR_RIDER_LANDING;
        ot_vr_adapter_step(&a, &r, t0 + 616u, &p);
        CHECK(p.ly == 0 && a.hold_dir == 0, "hold: ends on landing");

        /* F2 + the air latch: a bump with the stick forward still gives no flip */
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 26000, &p);
        r.rider = OT_VR_RIDER_LIFTOFF;
        ot_vr_adapter_step(&a, &r, 26016, &p);
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 26032, &p);
        CHECK(p.ly == 0, "latch wins over snap and hold");
        c.flip_hold_ms = 0u;

        /* F3: one buzz when the wind-up reaches 0.9, again after it drops */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_CROUCH; r.a = 1; r.ly = 1.0f; r.wind_flip = 0.5f;
        ot_vr_adapter_step(&a, &r, 27000, &p);
        CHECK(a.tick_seq == 0u, "wind 0.5: no buzz");
        r.wind_flip = 0.92f;
        ot_vr_adapter_step(&a, &r, 27016, &p);
        CHECK(a.tick_seq == 1u && a.tick_hand == 1, "wind 0.9: one buzz, right hand");
        r.wind_flip = 1.0f;
        ot_vr_adapter_step(&a, &r, 27032, &p);
        CHECK(a.tick_seq == 1u, "still full: no second buzz");
        r.wind_flip = 0.2f;
        ot_vr_adapter_step(&a, &r, 27048, &p);
        r.wind_spin = -0.95f;
        ot_vr_adapter_step(&a, &r, 27064, &p);
        CHECK(a.tick_seq == 2u, "a new wind-up (spin): buzzes again");
        r.rider = OT_VR_RIDER_AIR; r.wind_spin = 0.0f;
        ot_vr_adapter_step(&a, &r, 27080, &p);
        r.wind_flip = 0.99f;
        ot_vr_adapter_step(&a, &r, 27096, &p);
        CHECK(a.tick_seq == 2u, "not crouched: no buzz");
        c.flip_buzz = 0;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_CROUCH; r.a = 1; r.wind_flip = 0.95f;
        ot_vr_adapter_step(&a, &r, 28000, &p);
        CHECK(a.tick_seq == 0u, "buzz off: none");
    }

    /* ── tilt grabs (OT_VR_TILT_GRAB, Blur scheme) ─────────────────────── */
    {
        OtVrConfig c;
        /* a hand tipped about x by deg: + = nose up */
        #define PITCHQ(q, deg) do { float h_ = (deg) * 0.0087266f; \
            q[0] = sinf(h_); q[1] = 0; q[2] = 0; q[3] = cosf(h_); } while (0)
        unsigned t0;
        #define ROLLQ(q, deg) do { float h_ = -(deg) * 0.0087266f; \
            q[0] = 0; q[1] = 0; q[2] = sinf(h_); q[3] = cosf(h_); } while (0)

        /* off by default: the left grip in the air is plain L1, whatever the tilt */
        ot_vr_adapter_init(&a, NULL);
        r = idle(); r.rider = OT_VR_RIDER_AIR; r.hand_valid[0] = r.hand_valid[1] = 1;
        r.hand_q[0][3] = 1.0f; r.hand_q[1][3] = 1.0f; r.lgrip = 1.0f;
        ot_vr_adapter_step(&a, &r, 30000, &p);
        PITCHQ(r.hand_q[0], -40.0f);
        ot_vr_adapter_step(&a, &r, 30016, &p);
        CHECK((p.buttons & PAD_LSHLDR) && !(p.buttons & PAD_RSHLDR), "tilt grab off: plain L1");

        ot_vr_config_default(&c);
        c.tilt_grab = 1;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_AIR; r.hand_valid[0] = r.hand_valid[1] = 1;
        r.hand_q[0][3] = 1.0f; r.hand_q[1][3] = 1.0f; r.lgrip = 1.0f;
        ot_vr_adapter_step(&a, &r, 31000, &p);
        CHECK((p.buttons & PAD_LSHLDR) && !(p.buttons & PAD_RSHLDR) && p.lt == 0 && p.rt == 0, "level: L1");
        t0 = a.tick_seq;
        PITCHQ(r.hand_q[0], -40.0f);                    /* tipped forward */
        ot_vr_adapter_step(&a, &r, 31016, &p);
        CHECK(!(p.buttons & PAD_LSHLDR) && (p.buttons & PAD_RSHLDR), "tip forward: R1");
        CHECK(a.tick_seq == t0 + 1u, "a buzz on the pick");
        PITCHQ(r.hand_q[0], 40.0f);                     /* tipped back */
        ot_vr_adapter_step(&a, &r, 31032, &p);
        CHECK(!(p.buttons & PAD_LSHLDR) && p.rt == 255 && !(p.buttons & PAD_RSHLDR), "tip back: R2");
        ROLLQ(r.hand_q[0], 40.0f);                      /* rolled right */
        ot_vr_adapter_step(&a, &r, 31048, &p);
        CHECK(!(p.buttons & PAD_LSHLDR) && p.lt == 255, "roll right: L2");
        ROLLQ(r.hand_q[0], 10.0f);                      /* under the 25 degrees */
        ot_vr_adapter_step(&a, &r, 31064, &p);
        CHECK((p.buttons & PAD_LSHLDR) && p.lt == 0, "small roll: back to L1");
        /* another grab button still adds (combos) */
        PITCHQ(r.hand_q[0], -40.0f); r.rtrig = 1.0f;
        ot_vr_adapter_step(&a, &r, 31080, &p);
        CHECK((p.buttons & PAD_RSHLDR) && p.rt == 255, "tilt pick + R2 trigger: both");
        r.rtrig = 0.0f;
        /* on the ground: plain L1 */
        r.rider = OT_VR_RIDER_GROUND;
        ot_vr_adapter_step(&a, &r, 31096, &p);
        CHECK((p.buttons & PAD_LSHLDR) && !(p.buttons & PAD_RSHLDR), "ground: plain L1");
        /* back in the air, the reference is taken again at the grip: tipped now = level */
        r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 31112, &p);
        CHECK((p.buttons & PAD_LSHLDR) && !(p.buttons & PAD_RSHLDR), "new air: pose at the grip is level");
        /* untracked hand: plain L1 */
        r.hand_valid[0] = 0;
        ot_vr_adapter_step(&a, &r, 31128, &p);
        CHECK((p.buttons & PAD_LSHLDR), "untracked: plain L1");
    }

    /* ── tilt brake, blend, rail spin (Blur scheme, part 2) ───────────── */
    {
        OtVrConfig c;
        int i;
        ot_vr_config_default(&c);
        c.tilt_brake = 1; c.smooth_ms = 0.0f;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.hand_valid[0] = r.hand_valid[1] = 1;
        r.hand_q[0][3] = 1.0f; r.hand_q[1][3] = 1.0f;
        ot_vr_adapter_step(&a, &r, 40000, &p);
        CHECK(p.ly == 0, "brake: level hand, nothing");
        PITCHQ(r.hand_q[0], 20.0f);
        ot_vr_adapter_step(&a, &r, 40016, &p);
        CHECK(p.ly == 0, "brake: 20 deg back, under 30, nothing");
        PITCHQ(r.hand_q[0], 60.0f);
        ot_vr_adapter_step(&a, &r, 40032, &p);
        CHECK(p.ly <= -32000, "brake: 60 deg back, full brake");
        PITCHQ(r.hand_q[0], -60.0f);
        ot_vr_adapter_step(&a, &r, 40048, &p);
        CHECK(p.ly == 0, "brake: tipped forward, nothing");
        PITCHQ(r.hand_q[0], 60.0f); r.ly = 0.8f;
        ot_vr_adapter_step(&a, &r, 40064, &p);
        CHECK(p.ly > 0, "brake: the stick pushed wins");
        r.ly = 0.0f; r.rider = OT_VR_RIDER_AIR;
        ot_vr_adapter_step(&a, &r, 40080, &p);
        CHECK(p.ly == 0, "brake: not in the air");

        /* blend: 0.5 mixes hand and stick; 1 (default) the stick wins */
        ot_vr_config_default(&c);
        c.motion_steer = 1; c.smooth_ms = 0.0f;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_GROUND; r.hand_valid[0] = r.hand_valid[1] = 1;
        ROLLQ(r.hand_q[0], 40.0f); r.hand_q[1][3] = 1.0f; r.lx = -1.0f;
        ot_vr_adapter_step(&a, &r, 41000, &p);
        CHECK(p.lx <= -32000, "blend 1: the stick wins");
        c.motion_blend = 0.5f;
        ot_vr_adapter_init(&a, &c);
        for (i = 0; i < 3; i++) ot_vr_adapter_step(&a, &r, 41100 + 16 * i, &p);
        CHECK(p.lx > -3000 && p.lx < 3000, "blend 0.5: full hand right + full stick left = about straight");

        /* rail: twist spins, tip does nothing; a fresh reference on the rail */
        ot_vr_config_default(&c);
        c.motion_spin = 1; c.smooth_ms = 0.0f;
        ot_vr_adapter_init(&a, &c);
        r = idle(); r.rider = OT_VR_RIDER_AIR; r.hand_valid[0] = r.hand_valid[1] = 1;
        r.hand_q[0][3] = 1.0f; r.hand_q[1][3] = 1.0f;
        ot_vr_adapter_step(&a, &r, 42000, &p);
        r.hand_q[1][1] = -sinf(0.5f * 0.6981f); r.hand_q[1][3] = cosf(0.5f * 0.6981f);  /* 40 deg right in the air */
        ot_vr_adapter_step(&a, &r, 42016, &p);
        CHECK(p.lx > 0, "air twist spins");
        r.rider = OT_VR_RIDER_RAIL;                                                       /* lands on a rail, hand still turned */
        ot_vr_adapter_step(&a, &r, 42032, &p);
        CHECK(p.lx == 0, "onto the rail: the turned hand is the new straight");
        r.hand_q[1][1] = 0.0f; r.hand_q[1][3] = 1.0f;                                     /* twist back 40 deg = left */
        ot_vr_adapter_step(&a, &r, 42048, &p);
        CHECK(p.lx < 0, "rail twist spins");
        PITCHQ(r.hand_q[1], -50.0f);
        ot_vr_adapter_step(&a, &r, 42064, &p);
        CHECK(p.ly == 0, "rail tip: no flip");
        c.motion_rail = 0;
        ot_vr_adapter_init(&a, &c);
        r.hand_q[1][0] = 0; r.hand_q[1][1] = 0; r.hand_q[1][2] = 0; r.hand_q[1][3] = 1.0f;
        ot_vr_adapter_step(&a, &r, 43000, &p);
        r.hand_q[1][1] = -sinf(0.5f * 0.6981f); r.hand_q[1][3] = cosf(0.5f * 0.6981f);
        ot_vr_adapter_step(&a, &r, 43016, &p);
        CHECK(p.lx == 0, "rail motion off: nothing");
    }

    /* both hands go inactive with a Start pulse pending: the adapter must still
     * send it. (The pause on focus loss itself is in ot_xr.c, poll_events and
     * ot_xr_get_pad, and needs a headset to test.) */
    {
        uint32_t t = 50000u;
        ot_vr_adapter_init(&a, NULL);
        r = idle();
        ot_vr_adapter_step(&a, &r, t, &p);
        ot_vr_adapter_release(&a);
        a.pulse_start_until = t + 150u;
        r.active[0] = r.active[1] = 0;
        ot_vr_adapter_step(&a, &r, t + 10u, &p);
        CHECK(p.buttons & PAD_START, "focus lost: Start goes out with both hands inactive");
        ot_vr_adapter_step(&a, &r, t + 20u, &p);
        CHECK(p.buttons & PAD_START, "focus lost: Start held for the pulse");
        ot_vr_adapter_step(&a, &r, t + 200u, &p);
        CHECK(!(p.buttons & PAD_START), "focus lost: Start ends after the pulse");
        r.active[0] = r.active[1] = 0;
        ot_vr_adapter_release(&a);
        ot_vr_adapter_step(&a, &r, t + 300u, &p);
        CHECK(p.buttons == 0, "hands inactive, no pulse: nothing pressed");
    }

    /* a clock past 2^31 ms (about 25 days awake): unset deadlines (0) are not pending */
    {
        uint32_t t = 0x80000000u + 1234u;
        ot_vr_adapter_init(&a, NULL);
        r = idle();
        ot_vr_adapter_step(&a, &r, t, &p);
        CHECK(!(p.buttons & (PAD_START | PAD_BACK | PAD_Y)), "big clock: no phantom Start/Back/Y");
        ot_vr_adapter_step(&a, &r, 0xFFFFFF00u, &p);
        CHECK(!(p.buttons & (PAD_START | PAD_BACK | PAD_Y)), "near wrap: no phantom presses");
        a.pulse_start_until = 0xFFFFFF00u + 100u;
        ot_vr_adapter_step(&a, &r, 0xFFFFFF00u + 10u, &p);
        CHECK(p.buttons & PAD_START, "near wrap: a real pulse still fires");
    }

    /* Touch has no D-pad: in the air a firm stick push also presses it, so
     * an air-started flip keeps turning (the game's LateFlip reads the D-pad
     * only); a light push, or the ground, presses nothing */
    {
        OtVrAdapter a;
        OtVrRaw r;
        OtXrPad p;
        const uint16_t dpad = PAD_DUP | PAD_DDOWN | PAD_DLEFT | PAD_DRIGHT;
        uint32_t t = 5000;
        ot_vr_adapter_init(&a, NULL);
        r = idle();
        r.rider = OT_VR_RIDER_TAKEOFF;                  /* a jump: the bump latch stays off */
        ot_vr_adapter_step(&a, &r, t += 16, &p);
        r.rider = OT_VR_RIDER_AIR;
        r.ly = -1.0f;
        ot_vr_adapter_step(&a, &r, t += 16, &p);
        CHECK((p.buttons & dpad) == PAD_DDOWN, "air, stick down: D-pad down only");
        r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, t += 16, &p);
        CHECK((p.buttons & dpad) == PAD_DUP, "air, stick up: D-pad up");
        r.ly = 0.0f; r.lx = 0.8f;
        ot_vr_adapter_step(&a, &r, t += 16, &p);
        CHECK((p.buttons & dpad) == PAD_DRIGHT, "air, stick right: D-pad right");
        r.lx = 0.0f; r.ly = 0.45f;
        ot_vr_adapter_step(&a, &r, t += 16, &p);
        CHECK(!(p.buttons & dpad), "air, light push: no D-pad (tilt only)");
        r.rider = OT_VR_RIDER_GROUND; r.ly = 1.0f;
        ot_vr_adapter_step(&a, &r, t += 16, &p);
        CHECK(!(p.buttons & dpad), "ground: no D-pad");
    }
    {   /* a bump (liftoff) with the stick resting forward: the latch still
         * holds D-pad up/down back */
        OtVrAdapter a;
        OtVrRaw r;
        OtXrPad p;
        ot_vr_adapter_init(&a, NULL);
        r = idle();
        r.rider = OT_VR_RIDER_GROUND; r.ly = 0.9f;
        ot_vr_adapter_step(&a, &r, 6000, &p);
        r.rider = OT_VR_RIDER_LIFTOFF;
        ot_vr_adapter_step(&a, &r, 6016, &p);
        CHECK(!(p.buttons & (PAD_DUP | PAD_DDOWN)), "bump: no D-pad flip from a resting thumb");
    }
    {   /* the D-pad splits its directions where the snap does: a push that
         * snaps to one axis never presses the other's */
        const uint16_t dpad = PAD_DUP | PAD_DDOWN | PAD_DLEFT | PAD_DRIGHT;
        OtVrAdapter a;
        OtVrRaw r;
        OtXrPad p;
        int deg, bad = 0;
        for (deg = 0; deg < 360; deg++) {
            int off = deg % 90, axis = off < 29 || off > 61, cork = off > 31 && off < 59, n;
            uint16_t b;
            ot_vr_adapter_init(&a, NULL);
            r = idle();
            r.rider = OT_VR_RIDER_TAKEOFF;
            ot_vr_adapter_step(&a, &r, 6500, &p);
            r.rider = OT_VR_RIDER_AIR;
            r.lx = cosf((float)deg * 0.0174533f); r.ly = sinf((float)deg * 0.0174533f);
            ot_vr_adapter_step(&a, &r, 6516, &p);
            b = p.buttons & dpad;
            n = !!(b & PAD_DUP) + !!(b & PAD_DDOWN) + !!(b & PAD_DLEFT) + !!(b & PAD_DRIGHT);
            if ((axis && (n != 1 || (p.lx && p.ly))) || (cork && (n != 2 || !p.lx || !p.ly))) bad++;
            if ((b & PAD_DUP && p.ly <= 0) || (b & PAD_DDOWN && p.ly >= 0) ||
                (b & PAD_DRIGHT && p.lx <= 0) || (b & PAD_DLEFT && p.lx >= 0)) bad++;
        }
        CHECK(!bad, "all round: the stick and the D-pad agree");
    }
    {   /* OT_VR_STICK_DPAD=0 turns it off */
        OtVrConfig c;
        OtVrAdapter a;
        OtVrRaw r;
        OtXrPad p;
        ot_vr_config_default(&c);
        c.stick_dpad = 0;
        ot_vr_adapter_init(&a, &c);
        r = idle();
        r.rider = OT_VR_RIDER_TAKEOFF;
        ot_vr_adapter_step(&a, &r, 7000, &p);
        r.rider = OT_VR_RIDER_AIR; r.ly = -1.0f;
        ot_vr_adapter_step(&a, &r, 7016, &p);
        CHECK(!(p.buttons & (PAD_DUP | PAD_DDOWN | PAD_DLEFT | PAD_DRIGHT)), "stick_dpad off: no D-pad");
    }

    /* the D-pad splits where the stick does: 26 degrees off is still pure */
    ot_vr_adapter_init(&a, NULL);
    r = idle(); r.rider = OT_VR_RIDER_AIR; r.lx = 0.90f; r.ly = 0.44f;
    a.prev_rider = OT_VR_RIDER_TAKEOFF;
    ot_vr_adapter_step(&a, &r, 30000, &p);
    CHECK((p.buttons & 0x000F) == PAD_DRIGHT && p.ly == 0, "26 degrees off sideways: a spin only");

    if (fails) { printf("%d failure(s)\n", fails); return 1; }
    printf("vr_input_test: all passed\n");
    return 0;
}
