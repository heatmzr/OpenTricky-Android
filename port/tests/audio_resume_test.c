/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * audio_resume_test.c -- host test of port/src/android/ot_audio_resume.h:
 * when the game takes the audio focus to pause the player's music app (the
 * menu hold) and gives it back, and the log-only watch afterwards.
 *
 *   gcc -std=c11 -O2 -Wall -Wextra -I port/src/android port/tests/audio_resume_test.c \
 *       -o audio_resume_test.exe && ./audio_resume_test.exe
 *
 * Part 1 drives ot_menu_hold_step through scripted menus and races, counting
 * TAKE and GIVE. Part 2 adds a small model of Android's focus stack, to show
 * which app hears what: the app on top loses the focus for a while when the
 * game takes it, and is the one told to go on when the game gives it back;
 * an app that lost the focus for good earlier is no longer in the stack.
 * The model is this test's reading of AOSP's MediaFocusControl, not Android
 * itself; the real check is on a phone. Part 3 checks the watch.
 */
#include <stdio.h>
#include <string.h>
#include "ot_audio_resume.h"

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

/* ── A model of the focus stack (apps 'A', 'B', 'G' = the game) ── */
/* an app that follows Android's rules goes on after a focus loss for a
 * while only if that loss paused it (by_loss); a "careless" one goes on
 * whenever it gets the focus back, even after the player paused it */
typedef struct { char app[8]; int n; char playing[8]; int resumes[128]; int pauses[128]; int by_loss[128]; int careless[128]; } focus;
static int  is_playing(focus *f, char a) { return strchr(f->playing, a) != NULL; }
static void set_playing(focus *f, char a, int on)
{
    char *p = strchr(f->playing, a);
    if (on && !p) { size_t l = strlen(f->playing); f->playing[l] = a; f->playing[l + 1] = 0; }
    if (!on && p) memmove(p, p + 1, strlen(p));
}
/* an app (or the game, transient) asks for the focus */
static void request(focus *f, char a, int transient)
{
    if (f->n) {
        char top = f->app[f->n - 1];
        if (is_playing(f, top)) { set_playing(f, top, 0); f->pauses[(int)top]++; if (transient) f->by_loss[(int)top] = 1; }
        if (!transient) f->n = 0;               /* a permanent gain: the others lose it for good */
    }
    f->app[f->n++] = a;
}
static void abandon(focus *f, char a)
{
    int i, top = f->n && f->app[f->n - 1] == a;
    for (i = 0; i < f->n; i++) if (f->app[i] == a) { memmove(&f->app[i], &f->app[i + 1], (size_t)(f->n - i - 1)); f->n--; break; }
    if (top && f->n) {                          /* the new top gets the focus back */
        char t = f->app[f->n - 1];
        if (t != 'G' && !is_playing(f, t) && (f->by_loss[(int)t] || f->careless[(int)t])) {
            set_playing(f, t, 1); f->resumes[(int)t]++;
        }
        f->by_loss[(int)t] = 0;
    }
}
/* the player starts or pauses an app by hand */
static void user_play(focus *f, char a) { request(f, a, 0); set_playing(f, a, 1); }
static void user_pause(focus *f, char a) { set_playing(f, a, 0); f->by_loss[(int)a] = 0; }   /* keeps its focus, as many apps do */

/* runs menus (secs) then a race (secs) then menus, four checks a second,
 * with the game's hold acting on the model; others = debounced 1 s */
static void play_out(focus *f, int *take, int *give, int menus1, int race1, int menus2)
{
    ot_menu_hold m = OT_MENU_HOLD_INIT;
    int others = 0, seen, steady = 0, t, total = (menus1 + race1 + menus2) * 4;
    *take = *give = 0;
    for (t = 0; t < total; t++) {
        int race = t >= menus1 * 4 && t < (menus1 + race1) * 4, rose = 0, r;
        char other = 0;
        for (const char *p = f->playing; *p; p++) if (*p != 'G') other = *p;
        seen = other != 0;
        steady = seen == others ? 0 : steady + 1;
        if (seen != others && steady >= 4) { others = seen; if (others) rose = 1; }
        r = ot_menu_hold_step(&m, race, others, seen, rose, 1, 1);
        if (r == OT_HOLD_TAKE) { (*take)++; request(f, 'G', 1); }
        if (r == OT_HOLD_GIVE) { (*give)++; abandon(f, 'G'); }
    }
}

int main(void)
{
    int take, give;

    /* 1. the user paused app A earlier; nothing plays */
    {
        focus f = {0};
        user_play(&f, 'A'); user_pause(&f, 'A');
        play_out(&f, &take, &give, 10, 20, 10);
        check(take == 0 && give == 0, "A paused by the user, nothing plays: no focus taken or given");
        check(!is_playing(&f, 'A') && f.resumes['A'] == 0, "A paused by the user stays paused");
    }
    /* 2. app B plays; A was paused before (B took the focus from it for good) */
    {
        focus f = {0};
        user_play(&f, 'A'); user_pause(&f, 'A'); user_play(&f, 'B');
        play_out(&f, &take, &give, 10, 20, 0);
        check(take == 1 && give == 1, "B plays, A paused: taken once in the menus, given once at the race");
        check(f.pauses['B'] == 1 && f.resumes['B'] == 1 && is_playing(&f, 'B'), "B is paused in the menus and goes on at the race");
        check(f.resumes['A'] == 0 && !is_playing(&f, 'A'), "A, paused by the user, is never started");
    }
    /* 3. A was paused by the user but kept the focus; B plays without asking for it */
    {
        focus f = {0};
        user_play(&f, 'A'); user_pause(&f, 'A');
        set_playing(&f, 'B', 1);                /* B plays, A still holds the focus */
        play_out(&f, &take, &give, 10, 20, 0);
        check(take == 1 && give == 1, "B plays without focus: one take, one give");
        check(f.resumes['A'] == 0, "A (holding the focus, paused by the user) is not started by the give");
        check(is_playing(&f, 'B'), "B, playing without focus, can't be paused this way (keeps playing)");
    }
    /* 3b. the known limit: the same, with A careless */
    {
        focus f = {0};
        f.careless['A'] = 1;
        user_play(&f, 'A'); user_pause(&f, 'A');
        set_playing(&f, 'B', 1);
        play_out(&f, &take, &give, 10, 20, 0);
        check(f.resumes['A'] == 1, "known limit: a careless A that keeps the focus while paused starts at the give");
    }
    /* 3c. B plays with the focus and is careless: still only B goes on */
    {
        focus f = {0};
        f.careless['B'] = 1;
        user_play(&f, 'A'); user_pause(&f, 'A'); user_play(&f, 'B');
        play_out(&f, &take, &give, 10, 20, 0);
        check(f.resumes['A'] == 0 && f.resumes['B'] == 1, "careless B with the focus: only B goes on");
    }
    /* 4. the user starts the music again by hand in the menus */
    {
        ot_menu_hold m = OT_MENU_HOLD_INIT;
        int r1 = ot_menu_hold_step(&m, 0, 1, 1, 0, 1, 1);          /* menus, music: take */
        int r2 = ot_menu_hold_step(&m, 0, 0, 0, 0, 1, 1);          /* paused by Android */
        int r3 = ot_menu_hold_step(&m, 0, 1, 1, 1, 1, 1);          /* started by hand */
        int r4 = ot_menu_hold_step(&m, 1, 1, 1, 0, 1, 1);          /* race */
        check(r1 == OT_HOLD_TAKE && r2 == OT_HOLD_NONE && r3 == OT_HOLD_NONE && r4 == OT_HOLD_NONE,
              "music started by hand in a menu: not taken again, nothing given at the race");
    }
    /* 5. the Options switch, pressed back and forth */
    {
        ot_menu_hold m = OT_MENU_HOLD_INIT;
        int acts = 0, r;
        r = ot_menu_hold_step(&m, 0, 1, 1, 0, 1, 1); acts += r != OT_HOLD_NONE;   /* take */
        r = ot_menu_hold_step(&m, 0, 0, 0, 0, 0, 1); acts += r != OT_HOLD_NONE;   /* plays on: give */
        check(r == OT_HOLD_GIVE, "\"plays on\" chosen while held: given back");
        r = ot_menu_hold_step(&m, 0, 0, 0, 0, 1, 1); acts += r != OT_HOLD_NONE;   /* pauses, music not back yet */
        check(r == OT_HOLD_NONE, "\"pauses\" again before the music is back: nothing yet");
        r = ot_menu_hold_step(&m, 0, 1, 1, 1, 1, 1); acts += r != OT_HOLD_NONE;   /* music back */
        check(r == OT_HOLD_TAKE, "music back with \"pauses\" chosen: taken again");
        check(acts == 3, "three presses' worth: take, give, take (never more)");
    }
    /* 6. a race start with nothing held, and the game starting in a race */
    {
        ot_menu_hold m = OT_MENU_HOLD_INIT;
        int r1 = ot_menu_hold_step(&m, 1, 1, 1, 0, 1, 1);
        int r2 = ot_menu_hold_step(&m, 0, 0, 0, 0, 1, 1);
        int r3 = ot_menu_hold_step(&m, 1, 0, 0, 0, 1, 1);
        check(r1 == OT_HOLD_NONE && r2 == OT_HOLD_NONE && r3 == OT_HOLD_NONE, "nothing held: nothing given at any race start");
    }
    /* 7. not auto mode, or our own Tricky pause: nothing taken */
    {
        ot_menu_hold m = OT_MENU_HOLD_INIT;
        check(ot_menu_hold_step(&m, 0, 1, 1, 0, 1, 0) == OT_HOLD_NONE, "inactive (game/mine mode, Tricky pause): nothing taken");
        check(ot_menu_hold_step(&m, 0, 1, 1, 0, 0, 1) == OT_HOLD_NONE, "\"plays on\": nothing taken");
    }
    /* 8. the watch only reports */
    {
        ot_resume r = {0};
        int a, b, c;
        ot_resume_sent(&r, 0xFFFFF000u);                           /* also across the clock wrap */
        a = ot_resume_step(&r, 0xFFFFF000u + 4000u, 0, 1);
        b = ot_resume_step(&r, 0xFFFFF000u + 5000u, 0, 1);
        c = ot_resume_step(&r, 0xFFFFF000u + 60000u, 0, 1);
        check(a == OT_RESUME_WAIT && b == OT_RESUME_LATE && c == OT_RESUME_IDLE, "not back in 5 s: reported once, then nothing");
        ot_resume_sent(&r, 0);
        check(ot_resume_step(&r, 1000u, 1, 1) == OT_RESUME_BACK, "back: watch over");
        ot_resume_sent(&r, 0);
        check(ot_resume_step(&r, 1000u, 0, 0) == OT_RESUME_IDLE && ot_resume_step(&r, 9000u, 0, 1) == OT_RESUME_IDLE,
              "left the race or menu: watch over, nothing reported");
    }
    printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
