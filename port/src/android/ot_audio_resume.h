/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/* ot_audio_resume.h -- when the game pauses the player's music app and gives
 * it back, kept apart from SDL, JNI and Android so that
 * port/tests/audio_resume_test.c can check the rules on a PC.
 *
 * How it pauses: AudioMix.hold(1) holds a transient audio focus request, so
 * Android pauses the app that holds the focus (the one playing); hold(0)
 * gives it back, and Android tells only that app it may go on. The game sends
 * no media keys: a play key goes to whichever app last had a media session,
 * which can be one the player paused themselves.
 *
 * 1. The menu hold (OT_MUSIC_MENUS=pause, auto mode).
 *   - Taken once per stretch of menus, only while another app's music has
 *     been playing steadily (the debounced "others") and still is ("seen").
 *     Nothing playing: nothing is taken, so nothing is given back later.
 *   - Given back at the next ride's start, or when "plays on" is chosen in
 *     the game's Options in a menu (taken again if "pauses" is chosen again).
 *   - Music started again by hand while it is held takes the focus from the
 *     game: the hold counts as gone, and nothing is given back.
 *
 * 2. After the focus is given back: the watch. It only logs whether the
 *   music came back within OT_RESUME_WAIT_MS. It sends nothing, ever: an app
 *   that doesn't go on by itself stays paused, which is better than starting
 *   the wrong one. */
#ifndef OT_AUDIO_RESUME_H
#define OT_AUDIO_RESUME_H

#include <stdint.h>

/* ── 1. The menu hold ───────────────────────────────────────────────── */
enum { OT_HOLD_NONE, OT_HOLD_TAKE, OT_HOLD_GIVE };

typedef struct {
    int held;        /* our focus request is out (as far as the game knows) */
    int done;        /* taken once in this stretch of menus */
    int last_race;   /* -1 before the first call */
} ot_menu_hold;

#define OT_MENU_HOLD_INIT { 0, 0, -1 }

/* Once a frame. race: riding now. others: another app's music, steady
 * (debounced). seen: the same, latest answer. others_rose: "others" went to 1
 * at this frame's check. menus_pause: OT_MUSIC_MENUS=pause (or the Options
 * switch on "pauses"). active: auto mode and no Tricky pause of ours.
 * Returns what to do with the focus now; at most one thing per call. */
static inline int ot_menu_hold_step(ot_menu_hold *m, int race, int others, int seen,
                                    int others_rose, int menus_pause, int active)
{
    if (others_rose) m->held = 0;               /* started again by hand: theirs */
    if (race != m->last_race) {
        int was = m->last_race;
        m->last_race = race;
        m->done = 0;
        if (race && was >= 0 && m->held) { m->held = 0; return OT_HOLD_GIVE; }
    }
    if (m->held && !menus_pause && !race) {      /* "plays on" chosen in a menu */
        m->held = 0;
        m->done = 0;                            /* "pauses" again takes it again */
        return OT_HOLD_GIVE;
    }
    if (active && menus_pause && !race && !m->done && others == 1 && seen == 1 && !m->held) {
        m->held = 1;
        m->done = 1;
        return OT_HOLD_TAKE;
    }
    return OT_HOLD_NONE;
}

/* ── 2. The watch after giving the focus back ───────────────────────── */
#define OT_RESUME_WAIT_MS 5000u

enum { OT_RESUME_IDLE, OT_RESUME_WAIT, OT_RESUME_BACK, OT_RESUME_LATE };

typedef struct {
    int      watching;   /* focus given back, no music seen since */
    uint32_t since;      /* ms when it was given back */
} ot_resume;

static inline void ot_resume_sent(ot_resume *r, uint32_t now)
{
    r->watching = 1;
    r->since = now;
}

/* playing: another app's music in Android's list now (not debounced).
 * still: the game is still where the focus was given back (the same race, or
 * the menus with "plays on" still chosen). BACK: seen, watch over. LATE: not
 * back within the wait, watch over (log it; send nothing). */
static inline int ot_resume_step(ot_resume *r, uint32_t now, int playing, int still)
{
    if (!r->watching) return OT_RESUME_IDLE;
    if (playing) { r->watching = 0; return OT_RESUME_BACK; }
    if (!still) { r->watching = 0; return OT_RESUME_IDLE; }
    if ((uint32_t)(now - r->since) < OT_RESUME_WAIT_MS) return OT_RESUME_WAIT;
    r->watching = 0;
    return OT_RESUME_LATE;
}

#endif
