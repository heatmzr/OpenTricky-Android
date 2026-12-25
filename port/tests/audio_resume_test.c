/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * audio_resume_test.c -- host test of ot_resume_step (port/src/android/
 * ot_audio_resume.h): after the game's "play" to the user's music app, at
 * most one more "play", and none once the music has been seen or the race
 * is over.
 *
 *   gcc -std=c11 -O2 -Wall -Wextra -I port/src/android port/tests/audio_resume_test.c \
 *       -o audio_resume_test.exe && ./audio_resume_test.exe
 *
 * Each case feeds checks four times a second (as ot_audio_mix.c does) and
 * counts the extra "play" keys the rule asks for.
 */
#include <stdio.h>
#include "ot_audio_resume.h"

static int fails;

/* playing(t) / race(t): the music app's state and the race at ms t after
 * our "play". Returns the number of REPEATs; *last = the final result seen
 * other than WAIT/IDLE (IDLE if none). */
static int run(int (*playing)(uint32_t), int (*race)(uint32_t), uint32_t until, int *last)
{
    ot_resume r = {0};
    uint32_t t0 = 1000000u, t;   /* any start time */
    int repeats = 0, res;
    *last = OT_RESUME_IDLE;
    ot_resume_sent(&r, t0);
    for (t = 0; t <= until; t += 250u) {
        res = ot_resume_step(&r, t0 + t, playing(t), race(t));
        if (res == OT_RESUME_REPEAT) repeats++;
        if (res != OT_RESUME_WAIT && res != OT_RESUME_IDLE) *last = res;
    }
    return repeats;
}

static void check(const char *what, int repeats, int last, int want_repeats, int want_last)
{
    int ok = repeats == want_repeats && last == want_last;
    printf("%s %-58s repeats %d, last %d%s\n", ok ? "ok  " : "FAIL", what, repeats, last, ok ? "" : "  (unexpected)");
    if (!ok) fails++;
}

static int riding(uint32_t t) { (void)t; return 1; }
static int ends_at_3s(uint32_t t) { return t < 3000u; }
static int never(uint32_t t) { (void)t; return 0; }
static int back_at_2s(uint32_t t) { return t >= 2000u; }
static int back_at_7s(uint32_t t) { return t >= 7000u; }
static int blip_at_1s(uint32_t t) { return t == 1000u; }   /* starts and is stopped by the player */
static int on_and_off(uint32_t t) { return t >= 1000u && t < 4000u; }

int main(void)
{
    int last, n;
    n = run(back_at_2s, riding, 30000u, &last);
    check("music back after 2 s: no repeat", n, last, 0, OT_RESUME_BACK);
    n = run(back_at_7s, riding, 30000u, &last);
    check("music back only after the repeat (7 s): one repeat", n, last, 1, OT_RESUME_BACK);
    n = run(never, riding, 60000u, &last);
    check("music never back: one repeat, then left alone", n, last, 1, OT_RESUME_GAVE_UP);
    n = run(blip_at_1s, riding, 30000u, &last);
    check("music seen for a moment (player stopped it): no repeat", n, last, 0, OT_RESUME_BACK);
    n = run(on_and_off, riding, 30000u, &last);
    check("music back, then stopped by the player: no repeat", n, last, 0, OT_RESUME_BACK);
    n = run(never, ends_at_3s, 30000u, &last);
    check("race over before 5 s: no repeat", n, last, 0, OT_RESUME_IDLE);
    {   /* a second "play" of ours (the Tricky pause ending) starts a new watch */
        ot_resume r = {0};
        ot_resume_sent(&r, 0);
        n = 0;
        for (uint32_t t = 0; t <= 20000u; t += 250u) n += ot_resume_step(&r, t, 0, 1) == OT_RESUME_REPEAT;
        ot_resume_sent(&r, 30000u);
        for (uint32_t t = 30000u; t <= 50000u; t += 250u) n += ot_resume_step(&r, t, 0, 1) == OT_RESUME_REPEAT;
        check("two separate plays of ours: one repeat each", n, OT_RESUME_IDLE, 2, OT_RESUME_IDLE);
    }
    {   /* the millisecond clock wrapping during the wait */
        ot_resume r = {0};
        ot_resume_sent(&r, 0xFFFFF000u);
        int a = ot_resume_step(&r, 0xFFFFF000u + 4000u, 0, 1);
        int b = ot_resume_step(&r, 0xFFFFF000u + 5000u, 0, 1);
        check("clock wraps: waits 5 s, then repeats", a == OT_RESUME_WAIT, b, 1, OT_RESUME_REPEAT);
    }
    {   /* never watching: nothing happens */
        ot_resume r = {0};
        check("no play of ours: nothing", 0, ot_resume_step(&r, 99999u, 0, 1), 0, OT_RESUME_IDLE);
    }
    printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
