/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * test_padrumble.c -- one rumble state per controller (ot_padrumble.c),
 * built and run on a PC:
 *
 *   gcc -O1 -Wall -Wextra -I port/src/android port/android/tests/test_padrumble.c \
 *       port/src/android/ot_padrumble.c -o build/test_padrumble && build/test_padrumble
 */
#include <stdio.h>
#include "ot_padrumble.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, m); } } while (0)

int main(void)
{
    int i;
    /* two pads: each one's first levels are sent */
    CHECK(ot_padrumble_should_send(1, 200, 100, 1000), "pad 1 starts");
    CHECK(ot_padrumble_should_send(2, 0, 0, 1000), "pad 2's first stop is sent too");
    /* the same levels again: nothing to send, for either pad */
    CHECK(!ot_padrumble_should_send(1, 200, 100, 1016), "pad 1 unchanged");
    CHECK(!ot_padrumble_should_send(2, 0, 0, 1016), "pad 2 unchanged");
    /* the bug: player 2's (0,0) every frame used to clear player 1's state,
     * so the shared state flipped and both pads got every change */
    for (i = 0; i < 10; i++) {
        CHECK(!ot_padrumble_should_send(2, 0, 0, 1032 + 16u * i), "pad 2 idle: nothing sent");
        CHECK(!ot_padrumble_should_send(1, 200, 100, 1032 + 16u * i), "pad 1 rumbling: not resent every frame");
    }
    /* a change on one pad is sent; the other stays quiet */
    CHECK(ot_padrumble_should_send(2, 50, 0, 1300), "pad 2 starts");
    CHECK(!ot_padrumble_should_send(1, 200, 100, 1300), "pad 1 not disturbed");
    /* a long rumble is renewed after 4 s (Android gives each 5 s) */
    CHECK(!ot_padrumble_should_send(1, 200, 100, 4999), "pad 1 at 4 s: not yet");
    CHECK(ot_padrumble_should_send(1, 200, 100, 5001), "pad 1 renewed after 4 s");
    /* a stopped pad is not renewed */
    CHECK(ot_padrumble_should_send(2, 0, 0, 5001), "pad 2 stops");
    CHECK(!ot_padrumble_should_send(2, 0, 0, 20000), "pad 2 stopped: never resent");
    /* a pad that went away and came back starts fresh */
    ot_padrumble_forget(2);
    CHECK(ot_padrumble_should_send(2, 0, 0, 20016), "pad 2 back: its first state is sent");
    /* more pads than slots: no crash, a new pad is still sent */
    for (i = 10; i < 10 + OT_PADRUMBLE_PADS + 3; i++)
        CHECK(ot_padrumble_should_send(i, 10, 10, 30000u + (unsigned)i), "many pads: each new pad sent");
    if (fails) { printf("FAILED: %d failure(s)\n", fails); return 1; }
    printf("ok: 0 failure(s)\n");
    return 0;
}
