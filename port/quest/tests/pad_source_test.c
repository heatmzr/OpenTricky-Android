/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * pad_source_test.c -- host test of Touch-or-pad switching (port/src/quest/ot_pad_source.c).
 *
 *   cc -std=c11 -Wall -I port/src/quest port/quest/tests/pad_source_test.c port/src/quest/ot_pad_source.c -o pad_source_test
 *   ./pad_source_test
 */
#include <stdio.h>
#include <string.h>
#include "ot_pad_source.h"

static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); fails++; } } while (0)

static OtPadState zero(void) { OtPadState p; memset(&p, 0, sizeof p); return p; }

int main(void)
{
    OtPadSource s;
    OtPadState pad = zero(), touch = zero();

    ot_pad_source_init(&s);
    CHECK(ot_pad_source_step(&s, 0, &pad, &touch) == OT_SRC_TOUCH, "no pad: Touch");

    /* a pad connects: it takes over at once, idle */
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_PAD, "pad connects: pad");
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_PAD, "idle: stays pad");

    /* small Touch stick drift doesn't take it back; a real push does */
    touch.ly = 8000;
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_PAD, "Touch drift: stays pad");
    touch = zero(); touch.buttons = 0x1000;
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_TOUCH, "Touch A: Touch");
    touch = zero();
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_TOUCH, "idle: stays Touch");

    /* pad stick inside the game's dead zone doesn't switch; past half way does */
    pad.lx = 12000;
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_TOUCH, "pad drift: stays Touch");
    pad.lx = -20000;
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_PAD, "pad stick: pad");

    /* both used together: no change */
    pad = zero(); pad.rt = 200; touch = zero(); touch.buttons = 0x0010;
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_PAD, "both: no change");

    /* Touch controllers off (NULL): the pad keeps it */
    pad = zero();
    CHECK(ot_pad_source_step(&s, 1, &pad, NULL) == OT_SRC_PAD, "Touch off: pad");

    /* pad disconnects: back to Touch; reconnects: pad again */
    CHECK(ot_pad_source_step(&s, 0, &pad, &touch) == OT_SRC_TOUCH, "pad gone: Touch");
    CHECK(ot_pad_source_step(&s, 1, &pad, &touch) == OT_SRC_PAD, "pad back: pad");
    CHECK(s.switches == 5, "switch count");

    /* trigger threshold: a quarter */
    pad = zero(); pad.lt = 40;
    CHECK(!ot_pad_state_used(&pad), "light trigger: unused");
    pad.lt = 64;
    CHECK(ot_pad_state_used(&pad), "trigger quarter: used");
    CHECK(!ot_pad_state_used(NULL), "NULL: unused");

    /* view-mode chord: both clicks stripped, fires once after 1 s */
    {
        int fired = 0, t;
        ot_pad_source_init(&s);
        for (t = 0; t <= 2000; t += 16) {
            pad = zero(); pad.buttons = 0x00C0 | 0x1000;
            fired += ot_pad_chord_step(&s, &pad, 5000u + (unsigned)t);
            CHECK(pad.buttons == 0x1000, "clicks stripped, A kept");
            if (t < 992) CHECK(fired == 0, "not before 1 s");
        }
        CHECK(fired == 1, "fires once per hold");
        pad = zero(); pad.buttons = 0x0040;
        CHECK(ot_pad_chord_step(&s, &pad, 7100) == 0 && pad.buttons == 0x0040, "one click: passes");
        fired = 0;
        for (t = 0; t <= 1100; t += 16) {
            pad = zero(); pad.buttons = 0x00C0;
            fired += ot_pad_chord_step(&s, &pad, 8000u + (unsigned)t);
        }
        CHECK(fired == 1, "second hold fires again");
        CHECK(ot_pad_chord_step(&s, NULL, 0) == 0 && !s.chord_down, "NULL resets");
        /* the clock wrapping past 2^32 */
        fired = 0;
        for (t = 0; t <= 1100; t += 16) {
            pad = zero(); pad.buttons = 0x00C0;
            fired += ot_pad_chord_step(&s, &pad, 0xFFFFFE00u + (unsigned)t);
        }
        CHECK(fired == 1, "wraps");
    }

    /* Touch controller names are never a pad */
    CHECK(ot_pad_name_is_touch("Oculus Touch Controller"), "Oculus");
    CHECK(ot_pad_name_is_touch("Meta Quest Touch Plus"), "Quest");
    CHECK(!ot_pad_name_is_touch("DualSense Wireless Controller"), "DualSense");
    CHECK(!ot_pad_name_is_touch("PS5 Controller"), "PS5");
    CHECK(!ot_pad_name_is_touch("Xbox Wireless Controller"), "Xbox");
    CHECK(!ot_pad_name_is_touch(NULL), "NULL name");

    if (fails) { printf("%d FAILED\n", fails); return 1; }
    printf("pad_source_test: all passed\n");
    return 0;
}
