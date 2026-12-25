/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_guide.c -- the touch guide (ot_guide.h, docs/android/TOUCH-GUIDE.md).
 *
 *   OT_TOUCH_GUIDE=0      off (the default)
 *   OT_TOUCH_GUIDE=1      the pages once, on Select Mode; the hints always
 *   OT_TOUCH_GUIDE=again  the pages once every start; the hints always
 *   OT_TOUCH_GUIDE=hints  only the hints
 *
 * The words and the layout are in ../ot_guide_pages.c, shared with the Quest.
 * It reads the game and never writes to it, and it presses nothing: while the
 * pages are up it keeps the fingers to itself, so nothing reaches the game.
 * Frame and draw run on the GL thread, finger and back on the event thread;
 * what they share is a few ints under one lock.
 */
#if !defined(__ANDROID__) || defined(OT_PHONE)

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ot_guide.h"

#define SETTLE_FRAMES  20               /* the page has slid in */

/* ── State ──────────────────────────────────────────────────────────── */
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static int  s_pages, s_hints;           /* what is switched on */
static int  s_again;                    /* do not remember that they were seen */
static char s_seen[512];
static int  s_page = -1;                /* the page wanted, -1 none */
static int  s_up;                       /* it is on screen now */
static int  s_settle;
static int  s_w, s_h, s_float = 1;
static const char *s_hint;              /* GL thread only */
#define MAXTAKEN 10
static struct { int on; long long id; int skip; } s_taken[MAXTAKEN];

void ot_guide_init(const char *base_dir)
{
    const char *e = getenv("OT_TOUCH_GUIDE");
    FILE *f;
    pthread_mutex_lock(&s_mx);
    s_pages = s_hints = s_again = 0;
    s_page = -1; s_up = 0; s_settle = 0; s_hint = NULL;
    memset(s_taken, 0, sizeof s_taken);
    if (e && *e && strcmp(e, "0") != 0) {
        s_hints = 1;
        s_again = !strcmp(e, "again");
        s_pages = strcmp(e, "hints") != 0;
        snprintf(s_seen, sizeof s_seen, "%s/touch_guide_seen", base_dir ? base_dir : ".");
        if (s_pages && !s_again && (f = fopen(s_seen, "rb"))) { fclose(f); s_pages = 0; }
        printf("[guide] touch guide: pages %s, hints on\n", s_pages ? "on" : "off");
    }
    pthread_mutex_unlock(&s_mx);
}

/* Options > Extras changed OT_TOUCH_GUIDE (extras.c, the game's thread): the
 * pages come up again on the next Select Mode, also when they were seen. */
void ot_guide_restart(const char *base_dir)
{
    char p[512];
    snprintf(p, sizeof p, "%s/touch_guide_seen", base_dir ? base_dir : ".");
    remove(p);
    ot_guide_init(base_dir);
}

/* closed for good (this start, and later ones unless "again"); under the lock */
static void finish(void)
{
    FILE *f;
    s_page = -1; s_up = 0; s_pages = 0;
    if (s_again) return;
    f = fopen(s_seen, "wb");
    if (f) { fputs("1\n", f); fclose(f); }
    else printf("[guide] could not write %s: the pages will show again\n", s_seen);
}

/* ── Every frame ───────────────────────────────────────────────────── */
void ot_guide_frame(const OtTouchView *v, int w, int h)
{
    int shown;
    pthread_mutex_lock(&s_mx);
    s_hint = NULL;
    s_up = 0;
    if (s_pages || s_hints) {
        s_w = w; s_h = h;
        s_float = v->stick_float;
        shown = v->visible && !v->editing && w > 0 && h > 0;    /* touch in use, no video */
        if (s_pages) {
            if (ot_guide_fe_page() == OTG_VT_SELECT_MODE && v->layout == TL_MENU) {
                if (s_settle < SETTLE_FRAMES) s_settle++;
            } else s_settle = 0;
            if (shown && s_settle >= SETTLE_FRAMES) {
                if (s_page < 0) s_page = 0;
                s_up = 1;
            }
        }
        if (shown && !s_up && s_hints) {
            s_hint = ot_guide_hint(v->labels ? "A" : "X");
            /* by touch, Options takes taps and may show no D-pad (ot_tapmenu.c) */
            if (s_hint && ot_guide_fe_page() == 0x199918u) s_hint = "TAP LEFT OR RIGHT OF A VALUE TO CHANGE IT";
        }
    }
    pthread_mutex_unlock(&s_mx);
}

/* ── Fingers ────────────────────────────────────────────────────────── */
int ot_guide_finger(int down, int up, long long id, float x, float y)
{
    int i, slot = -1, took = 0;
    pthread_mutex_lock(&s_mx);
    if (id == -1) {                         /* everything up: ot_touch.c needs it too */
        memset(s_taken, 0, sizeof s_taken);
        pthread_mutex_unlock(&s_mx);
        return 0;
    }
    for (i = 0; i < MAXTAKEN; i++) if (s_taken[i].on && s_taken[i].id == id) slot = i;
    if (down) {
        if (slot >= 0) s_taken[slot].on = 0;    /* its release was lost */
        if (s_up) {
            took = 1;
            for (i = 0; i < MAXTAKEN && s_taken[i].on; i++) {}
            if (i < MAXTAKEN) {
                s_taken[i].on = 1;
                s_taken[i].id = id;
                s_taken[i].skip = ot_guide_in_skip(x, y);
            }
        }
    } else if (slot >= 0) {
        /* a finger that went down on the guide stays its own to the end; one
         * that was down before it opened goes on to ot_touch.c, so no button
         * is left held */
        took = 1;
        if (up) {
            int skip = s_taken[slot].skip;
            s_taken[slot].on = 0;
            if (s_up) {
                if (skip || s_page >= ot_guide_page_count() - 1) finish();
                else s_page++;
            }
        }
    }
    pthread_mutex_unlock(&s_mx);
    return took;
}

int ot_guide_back(void)
{
    int took;
    pthread_mutex_lock(&s_mx);
    took = s_up;
    if (took) finish();
    pthread_mutex_unlock(&s_mx);
    return took;
}

/* ── Drawing ────────────────────────────────────────────────────────── */
void ot_guide_draw(const OtGuideDraw *d)
{
    int page, up, fl;
    float w, h;
    pthread_mutex_lock(&s_mx);
    page = s_page; up = s_up; fl = s_float;
    w = (float)s_w; h = (float)s_h;
    pthread_mutex_unlock(&s_mx);
    if (up) ot_guide_page_draw(d, fl ? OTG_TOUCH : OTG_TOUCH_FIXED, page, w, h);
    else if (s_hint) ot_guide_hint_draw(d, s_hint, w, h);
}

#endif /* !__ANDROID__ || OT_PHONE */
