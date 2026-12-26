/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_tapmenu.c -- tap the menus directly on the phone (OT_PHONE).
 * See docs/android/TAP-MENUS.md for the findings and the reasons.
 *
 * A short tap in the menus that lands on no button of the touch overlay
 * comes here (ot_touch.c, finger_up). On the game's thread, the next time the
 * pad is read (ot_touch_get_pad), it is matched against the menu page on
 * top, read from guest memory (nothing is written there):
 *
 *   app  = [0x1E3C7C]; ui = [app + 4]
 *   page = [[ui + 0xC0] + 8]           the page on top of the page stack
 *   list = [page + 0x28]               its list (vtable 0x197C80):
 *          +0x0FC .. +0x10C            the items' chain (first [+0x108],
 *                                      ends at the marker +0x10C)
 *          +0x120                      the item that is current
 *   item   +0x0C next, +0x70 / +0x74   x, y in the menus' 640 x 480 space
 *   page children [page + 0x28 .. + 0x44]: the button legend (vtable
 *          0x197908, its items' +0x04 = the button: 2 select, 8 previous,
 *          0x2000 options, 0x8000 tutorial)
 *
 * The answer is pad presses, never a write: a burst of D-pad presses, each
 * held until the game's current item changes, then released, until the
 * tapped item is current; a tap on the item that is already current presses
 * Cross. A list laid out across (all items on one row: the mode and course
 * carousels) is stepped left / right by a tap on that side; its middle
 * chooses. A tap on the legend presses its button (Circle = back).
 *
 * Research aid (OT_TAPMENU_PROBE=1 in env.txt, never on by default): a
 * thread waits for a file "tapmenu_dump" in the game's folder, copies the
 * first 64 MB of guest memory to "tapmenu_<word>.bin" and deletes the
 * request. Two dumps around one D-pad press, diffed on the PC, show where a
 * screen keeps its selection.
 *
 * Off: OT_TAPMENU=0 in env.txt.
 *
 * On the Quest (OT_XR) the same reader and presses serve a controller that
 * points at the menu screen: ot_tapmenu_point.
 * There it is off unless OT_VR_POINT=1 (or "all", every screen) is set.
 */
#if defined(__ANDROID__) && (defined(OT_PHONE) || defined(OT_XR))
#include <windows.h>
#include <xinput.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ot_posix.h"
#include "recomp/recomp_types.h"
#include "ot_touch.h"
#include "ot_tapmenu.h"
#include "../ot_racemenu.h"

#ifndef OT_PHONE
#define ot_phone_haptic(kind) ((void)0)     /* the headset's glue does its own */
#endif

#define GUEST_RAM   0x04000000u
#define VT_LIST     0x00197C80u     /* a menu list */
#define VT_LEGEND   0x00197908u     /* the button legend (bottom right) */

/* The menus' 640 x 480 space fills the TV safe area of the 4:3 frame:
 * 0.90625 (580 / 640) of it, centred (measured on the emulator, docs). */
#define SAFE_K      0.90625f

#define VT_OPTIONS  0x00199918u     /* the Options page */
#define VT_TRICKBOOK 0x00198278u    /* the Trick Book page */
#define VT_SLIDER   0x00198728u     /* a slider on an Options row */

/* ── Guest memory, read only, every pointer checked ─────────────────── */
static int ok(uint32_t p)
{
    p &= 0x7FFFFFFFu;                       /* the uncached alias 0x8xxxxxxx */
    return p >= 0x10000u && p < GUEST_RAM - 0x200u && !(p & 3u);
}
static uint32_t rd(uint32_t p) { return ok(p) ? MEM32(p & 0x7FFFFFFFu) : 0u; }
static float rdf(uint32_t p)
{
    uint32_t u = rd(p);
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static uint32_t ptr(uint32_t p) { uint32_t v = rd(p); return ok(v) ? (v & 0x7FFFFFFFu) : 0u; }

static uint32_t top_page(void)
{
    uint32_t app = ptr(0x001E3C7Cu), ui, end;
    if (!app || !(ui = ptr(app + 4u)) || !(end = ptr(ui + 0xC0u))) return 0;
    return ptr(end + 8u);
}

#define MAXI 48
typedef struct {
    uint32_t list, cur;
    int n, cur_i;
    uint32_t item[MAXI];
    float x[MAXI], y[MAXI];
    int across;                             /* one row: a carousel */
} List;

/* Options: the open sub-page's row list (Sound, Game Options...), 0 = none
 * open. page+0x70 is its index (-1: the main list), page+0x78 + 12 * index
 * its list. These lists carry the legend's vtable number, but are laid out
 * as any list; the main list stays among the children, hidden (emulator
 * dumps, 2026-12-22). */
static uint32_t options_rows(uint32_t page)
{
    uint32_t k = rd(page + 0x70u);
    if (rd(page) != VT_OPTIONS || k > 4u) return 0;
    return ptr(page + 0x78u + 12u * k);
}
/* is this child the button legend, and not an Options sub-page's rows? */
static int is_legend(uint32_t page, uint32_t lg)
{
    uint32_t k;
    if (!lg || rd(lg) != VT_LEGEND || ptr(lg + 0xD4u) != page) return 0;
    if (rd(page) == VT_OPTIONS)
        for (k = 0; k < 5u; k++) if (ptr(page + 0x78u + 12u * k) == lg) return 0;
    return 1;
}

static int read_list(uint32_t page, uint32_t lw, List *L)
{
    uint32_t p, end;
    int i;
    memset(L, 0, sizeof *L);
    if (!lw || ptr(lw + 0xD4u) != page) return 0;
    if (rd(lw) != VT_LIST && !(rd(lw) == VT_LEGEND && lw == options_rows(page))) return 0;
    end = lw + 0x10Cu;
    L->list = lw;
    L->cur = ptr(lw + 0x120u);
    L->cur_i = -1;
    for (p = ptr(lw + 0x108u); p && p != end && L->n < MAXI; p = ptr(p + 0x0Cu)) {
        L->item[L->n] = p;
        L->x[L->n] = rdf(p + 0x70u);
        L->y[L->n] = rdf(p + 0x74u);
        if (p == L->cur) L->cur_i = L->n;
        L->n++;
    }
    if (p != end || L->n < 1) return 0;     /* not a whole chain: not a list */
    L->across = L->n > 1;
    for (i = 1; i < L->n; i++) if (L->y[i] != L->y[0]) L->across = 0;
    return 1;
}

/* the page's list: the child at +0x28, else the first list among its children */
static int page_list(uint32_t page, List *L)
{
    uint32_t o, rows = options_rows(page);
    if (rows) return read_list(page, rows, L) && L->cur_i >= 0;     /* never the hidden main list */
    for (o = 0x28u; o <= 0x44u; o += 4u)
        if (read_list(page, ptr(page + o), L) && L->cur_i >= 0) return 1;
    return 0;
}

/* the legend's button under (ux, uy), 0 = none */
/* Does the page's button legend show this button (2 select, 8 previous,
 * 0x2000 options)? */
static int legend_has(uint32_t page, uint32_t want)
{
    uint32_t o;
    for (o = 0x28u; o <= 0x44u; o += 4u) {
        uint32_t lg = ptr(page + o), p, end;
        int n = 0;
        if (!is_legend(page, lg)) continue;
        end = lg + 0x10Cu;
        for (p = ptr(lg + 0x108u); p && p != end && n < 8; p = ptr(p + 0x0Cu), n++)
            if (rd(p + 4u) == want) return 1;
    }
    return 0;
}

static uint16_t legend_button(uint32_t page, float ux, float uy)
{
    uint32_t o;
    for (o = 0x28u; o <= 0x44u; o += 4u) {
        uint32_t lg = ptr(page + o), p, end;
        int n = 0;
        if (!is_legend(page, lg)) continue;
        end = lg + 0x10Cu;
        for (p = ptr(lg + 0x108u); p && p != end && n < 8; p = ptr(p + 0x0Cu), n++) {
            float x = rdf(p + 0x70u), y = rdf(p + 0x74u);
            uint32_t id = rd(p + 4u);
            /* the word is drawn to the left of the button's picture */
            if (ux < x - 110.0f || ux > x + 30.0f || uy < y - 4.0f || uy > y + 20.0f) continue;
            if (id == 2u)      return XINPUT_GAMEPAD_A;
            if (id == 8u)      return XINPUT_GAMEPAD_B;
            if (id == 0x2000u) return XINPUT_GAMEPAD_X;
            if (id == 0x8000u) return XINPUT_GAMEPAD_X;     /* the Trick Book's "tutorial" */
        }
    }
    return 0;
}

/* ── Taps (any thread, under ot_touch.c's lock) and the burst (the game's
 * thread, also under that lock: ot_touch_get_pad) ───────────────────── */
static int   s_on = -1;
static int   s_tap;                         /* a tap waits */
static int   s_swipe;                       /* a swipe waits: -1 to the left, 1 to the right */
static float s_tx, s_ty;                    /* in the menus' 640 x 480 space */
/* A pointer's events (ot_tapmenu_point). A click replaces the job under way,
 * as a tap; a hover or a drag waits until nothing is, the newest one only. */
static int   s_mode;                        /* what resolve() is working on: 0 a tap, OT_TMP_* */
static int   s_click, s_soft;               /* a click waits; a hover or drag waits (OT_TMP_*) */
static float s_cx, s_cy, s_sx, s_sy;
static uint32_t s_click_place;              /* the screen the last click was on */
#ifndef OT_PHONE
/* Letters clicked while an earlier one is still being typed, in order: none
 * is lost. Only while a keyboard is up. */
#define MAXCLICK 12
static struct { float x, y; } s_ck[MAXCLICK];
static int   s_ckn;
#endif
static uint32_t s_let_t, s_let_f;           /* when the last press was let go (time, frame) */
static int   s_wait;                        /* the tap or click waits for a carousel to stop */
static uint32_t s_wait_t, s_wait_page;      /* since when, on which page */

enum { J_NONE, J_MOVE, J_STEP, J_PRESS, J_KEY, J_ROW, J_SLIDE };
static struct {
    int kind;
    uint32_t page, list, target, last_cur;
    uint16_t dir, press;                    /* the D-pad bit (STEP), the button (PRESS) */
    int held, polls;                        /* pressing now; polls in this phase */
    uint32_t phase_t, phase_f, deadline;    /* phase start: ms, frame */
    uint32_t then_list, then_target;        /* after a J_STEP: a J_MOVE in this list (jukebox) */
    int race;                               /* 1: J_KEY on the after-race keyboard, 2: J_ROW on the
                                             * points panel (list = the panel), 3: the pause menu,
                                             * 4: its Options page, 5: its question,
                                             * 6: the trick tutorial's menu, 7: its question,
                                             * 8: a card before the race */
    uint32_t sig, gen;                      /* 6, 7: lesson_sig and s_les_gen at the tap */
    uint32_t step_t, step_f;                /* when the last step was taken: ms, frame */
    int then_press;                         /* a click: J_MOVE, then Cross */
    int mark_only;                          /* a hover: J_KEY without typing */
    int key;                                /* J_PRESS of a letter: a short one off the phone */
} J;

static int enabled(void)
{
    if (s_on < 0) {
#ifdef OT_PHONE
        const char *e = getenv("OT_TAPMENU");
#else
        const char *e = getenv("OT_VR_POINT");
        if (!e || !*e) e = "0";
#endif
        s_on = (e && *e == '0') ? 0 : (e && strcmp(e, "all") == 0) ? 2 : 1;
        printf("[tapmenu] tapping the menus %s\n", s_on == 0 ? "off" :
               s_on == 2 ? "on, every screen (for testing)" : "on, tested screens only");
    }
    return s_on;
}

/* screen pixels to the menus' 640 x 480 space; 0 outside the 4:3 frame */
static int to_menu(float x, float y, int sw, int sh, float *mx, float *my)
{
    float fw, fx0, u, v;
    if (sw <= 0 || sh <= 0) return 0;
    /* the 4:3 frame, the screen's full height, centred */
    fw = (float)sh * 4.0f / 3.0f;
    fx0 = ((float)sw - fw) * 0.5f;
    u = (x - fx0) / fw;
    v = y / (float)sh;
    if (u < 0.0f || u > 1.0f) return 0;
    *mx = (u - (1.0f - SAFE_K) * 0.5f) / SAFE_K * 640.0f;
    *my = (v - (1.0f - SAFE_K) * 0.5f) / SAFE_K * 480.0f;
    return 1;
}

int ot_tapmenu_tap(float x, float y, int sw, int sh)
{
    float mx, my;
    if (!enabled() || !to_menu(x, y, sw, sh, &mx, &my)) return 0;
    s_tx = mx;
    s_ty = my;
    s_wait = 0;
    s_tap = 1;
    return 1;
}

int ot_tapmenu_swipe(int dir)
{
    if (!enabled() || !dir) return 0;
    s_swipe = dir < 0 ? -1 : 1;
    return 1;
}

#ifndef OT_PHONE
static int keyboard_up(void);
#endif
void ot_tapmenu_point(float mx, float my, int kind)
{
    if (!enabled()) return;
#ifndef OT_PHONE
    if (kind == OT_TMP_CLICK && keyboard_up()) {
        if (s_ckn < MAXCLICK) { s_ck[s_ckn].x = mx; s_ck[s_ckn].y = my; s_ckn++; }
        s_click = s_soft = 0;
        return;
    }
#endif
    if (kind == OT_TMP_CLICK) { s_click = 1; s_soft = 0; s_wait = 0; s_cx = mx; s_cy = my; }
    else if (kind == OT_TMP_HOVER || kind == OT_TMP_DRAG) { s_soft = kind; s_sx = mx; s_sy = my; }
}

void ot_tapmenu_cancel(void)
{
    s_click = s_soft = 0;
#ifndef OT_PHONE
    s_ckn = 0;
#endif
    s_wait = 0;
    J.kind = J_NONE;
}

static uint32_t frames(void);
static void start(int kind, uint32_t page, const List *L, uint32_t target, uint16_t bit, uint32_t now)
{
    memset(&J, 0, sizeof J);
    J.kind = kind;
    J.page = page;
    J.list = L ? L->list : 0;
    J.last_cur = L ? L->cur : 0;
    J.target = target;
    if (kind == J_STEP) J.dir = bit; else J.press = bit;
    J.phase_t = J.step_t = now; J.phase_f = J.step_f = frames();
    J.deadline = now + (kind == J_MOVE || kind == J_ROW ? 4000u : kind == J_KEY ? 6000u :
                        kind == J_PRESS ? 3000u : 1500u);
    J.held = 1;
}

/* A swipe across a carousel steps it: a swipe to the left brings the next
 * item in from the right (→), as on a phone's own carousels. Elsewhere a
 * swipe does nothing. */
/* Only the screens tested on a device take taps (a wrong press would be
 * worse than none); OT_TAPMENU=all opens every screen, for testing. A tap
 * elsewhere is ignored and its page's vtable logged, to add it once tested.
 * Pages by vtable: */
static const uint32_t k_tested[] = {
    0x199498u,                              /* title: Start Game / DVD Content */
    0x1993B8u,                              /* Select Mode (carousel) */
    0x1985D0u,                              /* Character Select (carousel of riders) */
    /* the rest were used on a Galaxy S26 (log of 2026-12-19) and did the
     * right thing: steps, moves and chooses */
    0x198438u,                              /* course select (carousel of 10) */
    0x198198u,                              /* list of 6 after Character Select */
    0x1983C8u,                              /* list of 3 ('f3stvid' state) */
    0x199428u,                              /* list of 3 */
    0x199348u,                              /* DVD Content (lists of 8 and 10) */
    /* used on the Android Emulator (2026-12-22), and did the right thing */
    0x198208u,                              /* Setup Character, accept page (Continue) */
    0x198358u,                              /* Customize Outfit (carousel) */
    0x1986B0u,                              /* Customize Board (carousel) */
    0x1982E8u,                              /* Rider Profile (carousel of tabs) */
    0x1984A8u,                              /* Enter Your Name (keyboard) */
    0x199918u,                              /* Options, and its Sound and Game Options pages */
    0x198278u,                              /* Trick Book (chapters, row of pictures) */
};
static volatile int s_probe_all;            /* probe on and a file tapmenu_all there */
/* The jukebox and the after-race record keyboard. On the headset the pointer
 * works there; on the phone taps still need every screen open. */
static int more_open(void)
{
#ifdef OT_PHONE
    return s_on == 2 || s_probe_all;
#else
    return 1;
#endif
}
/* Lifts' SELECT MOUNTAIN picker (alttracks.c, AltTracksLiftRide=1, off by
 * default): a numply clone whose vtable is a copy inside the object, so
 * [page] == page + 0x4C, a heap address no k_tested entry can match. Its
 * list (2 items) is at +0x34, a plain list down the screen. Our other added
 * pages are made the same way, each with its vtable at a place of its own: a
 * page at any other place is unknown, takes no taps and keeps its buttons. */
static const char *own_page(uint32_t page)
{
    switch ((rd(page) & 0x7FFFFFFFu) - page) {
    case 0x4Cu: return "mountain picker";
    case 0x50u: return "Custom Look";       /* customlook.c, CL_VT */
    case 0x54u: return "Extras";            /* the Extras page in Options */
    default:    return NULL;
    }
}
static int known(uint32_t vt, uint32_t page)
{
    size_t i;
    if (page && own_page(page)) return 1;
    for (i = 0; i < sizeof k_tested / sizeof k_tested[0]; i++)
        if (vt == k_tested[i]) return 1;
    return 0;
}
/* tested() without the log, for the frame cache (boxes_now) */
static int tested_quiet(uint32_t page)
{
    uint32_t vt = rd(page);
    size_t i;
    (void)i;
    if (s_on == 2 || s_probe_all) return 1;
    return known(vt, page);
}
static int tested(uint32_t page)
{
    uint32_t vt = rd(page);
    size_t i;
    if (s_mode == OT_TMP_HOVER || s_mode == OT_TMP_DRAG) return tested_quiet(page);
    if (s_on == 2 || s_probe_all) {
        printf("[tapmenu] page %08x (vtable %06x), every screen open\n", page, vt);
        return 1;
    }
    (void)i;
    if (known(vt, page)) {
        const char *own = own_page(page);
        printf("[tapmenu] page %08x (vtable %06x), %s\n", page, vt, own ? own : "tested");
        return 1;
    }
    printf("[tapmenu] page %08x (vtable %06x) not tested: tap ignored\n", page, vt);
    return 0;
}

static int lesson_swipe(int dir, uint32_t now);
static void resolve_swipe(int dir, uint32_t now)
{
    uint32_t page = top_page();
    List L;
    uint16_t b = dir < 0 ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT;
    if (lesson_swipe(dir, now)) return;
    if (!page || !page_list(page, &L) || !L.across || !tested(page)) return;
    start(J_STEP, page, &L, 0, b, now);
    ot_phone_haptic(OT_HAPTIC_TICK);
    printf("[tapmenu] carousel (%d items, at %d): swipe %s\n", L.n, L.cur_i,
           dir < 0 ? "left (next)" : "right (previous)");
}

/* ── The name-entry keyboard ('f3namEntry', docs/re/notes/keyboard.md)
 * 3 rows x 14 keys: A-Z 0-9, space, ! ( ), delete, END (index 41). The
 * cursor (0..41) is at kb+0xF0; the keys are drawn from the origin kb+0x70,
 * kb+0x74 (a letter's middle, its top), 30 x 25 apart times the scale at kb+0xF8. The D-pad moves the
 * cursor one key, wrapping on every side; Cross types the key. */
#define VT_KEYBOARD 0x199630u
#define KB_COLS 14
#define KB_ROWS 3
static uint32_t page_keyboard(uint32_t page)
{
    uint32_t o;
    for (o = 0x28u; o <= 0x44u; o += 4u) {
        uint32_t kb = ptr(page + o);
        if (kb && rd(kb) == VT_KEYBOARD && ptr(kb + 0xD4u) == page) return kb;
    }
    return 0;
}
static int key_at(uint32_t kb, float tx, float ty)
{
    float ox = rdf(kb + 0x70u), oy = rdf(kb + 0x74u), sc = rdf(kb + 0xF8u);
    float c, r;
    if (!(sc > 0.1f && sc < 10.0f)) sc = 1.0f;
    c = (tx - ox) / (30.0f * sc) + 0.5f;    /* the letters are centred on their x, their y is the top */
    r = (ty - oy) / (25.0f * sc);
    /* a little slack round the grid; END (the last key) runs on to the right */
    if (r < -0.3f || r >= (float)KB_ROWS + 0.2f || c < -0.5f) return -1;
    if (c >= (float)KB_COLS + (r >= KB_ROWS - 1 ? 2.0f : 0.5f)) return -1;
    if (c < 0.0f) c = 0.0f;
    if (r < 0.0f) r = 0.0f;
    if (c > KB_COLS - 1) c = KB_COLS - 1;
    if (r > KB_ROWS - 1) r = KB_ROWS - 1;
    return (int)r * KB_COLS + (int)c;
}
/* one D-pad step from key cur towards key want, the short way round */
static uint16_t key_step(int cur, int want)
{
    int cr = cur / KB_COLS, cc = cur % KB_COLS, wr = want / KB_COLS, wc = want % KB_COLS, d;
    if (cr != wr) {
        d = (wr - cr + KB_ROWS) % KB_ROWS;
        return d <= KB_ROWS - d ? XINPUT_GAMEPAD_DPAD_DOWN : XINPUT_GAMEPAD_DPAD_UP;
    }
    d = (wc - cc + KB_COLS) % KB_COLS;
    return d <= KB_COLS - d ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT;
}

/* ── The after-race record-name keyboard (a race overlay panel, not an FE
 * page; docs/re/notes/keyboard.md section 2). Same 3 x 14 keys; cursor row
 * at panel-0xC4, column at panel-0xC0; keys centred at x 166 + 23 col, top at
 * y 316 + 22 row in 640 x 480. Open while panel+0x10 is set. */
static uint32_t race_keyboard(void) { return otrm_keyboard(); }
#ifndef OT_PHONE
static int keyboard_up(void)
{
    uint32_t page;
    if (race_keyboard()) return 1;
    page = top_page();
    return page && page_keyboard(page) != 0;
}
#endif
static int race_key_cur(uint32_t P)
{
    uint32_t r = rd(P - 0xC4u), c = rd(P - 0xC0u);
    if (r >= KB_ROWS || c >= KB_COLS) return -1;
    return (int)(r * KB_COLS + c);
}
static int race_key_at(float tx, float ty)
{
    float c = (tx - 154.5f) / 23.0f, r = (ty - 316.0f) / 22.0f;
    if (r < -0.3f || r >= (float)KB_ROWS + 0.2f || c < -0.5f) return -1;
    if (c >= (float)KB_COLS + (r >= KB_ROWS - 1 ? 1.5f : 0.5f)) return -1;
    if (c < 0.0f) c = 0.0f;
    if (r < 0.0f) r = 0.0f;
    if (c > KB_COLS - 1) c = KB_COLS - 1;
    if (r > KB_ROWS - 1) r = KB_ROWS - 1;
    return (int)r * KB_COLS + (int)c;
}
static int resolve_race(uint32_t now)
{
    uint32_t P = race_keyboard();
    int k, cur;
    if (!P) return 0;
    if (!more_open()) {                    /* untested by taps */
        printf("[tapmenu] race keyboard not tested: tap ignored\n");
        return 1;
    }
    k = race_key_at(s_tx, s_ty);
    cur = race_key_cur(P);
    printf("[tapmenu] race keyboard: tap (%.0f,%.0f) key %d (at %d)\n", s_tx, s_ty, k, cur);
    if (k < 0 || cur < 0) return 1;
    ot_phone_haptic(OT_HAPTIC_TICK);
    if (k == cur) {
        start(J_PRESS, 0, NULL, 0, XINPUT_GAMEPAD_A, now);
        J.key = 1;
    } else {
        start(J_KEY, 0, NULL, (uint32_t)k, 0, now);
        J.list = P;
        J.race = 1;
        J.last_cur = (uint32_t)cur;
    }
    return 1;
}

/* ── The points screen (circuit modes, after a race with points to spend):
 * race overlay panel 0xF, not an FE page (decomp: docs/re/notes/
 * stats-screen.md). Rows EDGING/SPEED/STABILITY/TRICKS at y 270 + 19 i in
 * 640 x 480; on the cursor row a ◀ is drawn at x 182 and a ▶ at x 455. ↑/↓
 * move the cursor (P-0x10, 0..3, wrapping); → spends a point, ← refunds one.
 * Open while P+0x10 is set; editing while P-0x20 is 0 and no prompt
 * (P+0x320) is up. */
static uint32_t points_panel(void) { return otrm_points(); }
static int resolve_points(uint32_t now)
{
    uint32_t P = points_panel(), cur;
    int r;
    uint16_t dir = 0;
    if (!P) return 0;
    if (!(s_on == 2 || s_probe_all)) {     /* untested: only where every screen is open */
        printf("[tapmenu] points screen not tested: tap ignored\n");
        return 1;
    }
    if (rd(P - 0x20u) != 0 || rd(P + 0x320u)) return 0;   /* its save prompt: the legend's ✕ etc. */
    if (s_ty < 255.0f || s_ty >= 345.0f) return 1;
    r = (int)((s_ty - 261.5f) / 19.0f);
    if (r < 0) r = 0;
    if (r > 3) r = 3;
    if (s_tx >= 145.0f && s_tx < 198.0f)       dir = XINPUT_GAMEPAD_DPAD_LEFT;    /* ◀ refund */
    else if (s_tx >= 435.0f && s_tx < 525.0f)  dir = XINPUT_GAMEPAD_DPAD_RIGHT;   /* ▶ spend */
    cur = rd(P - 0x10u);
    printf("[tapmenu] points: tap (%.0f,%.0f) row %d (at %u) %s\n", s_tx, s_ty, r, cur,
           dir == XINPUT_GAMEPAD_DPAD_LEFT ? "refund" : dir ? "spend" : "move");
    if (cur > 3u) return 1;
    ot_phone_haptic(OT_HAPTIC_TICK);
    if (cur == (uint32_t)r) {
        if (dir) start(J_PRESS, 0, NULL, 0, dir, now);
    } else {
        start(J_ROW, 0, NULL, (uint32_t)r, 0, now);
        J.list = P;
        J.race = 2;
        J.last_cur = cur;
        J.dir = dir;                        /* pressed once the cursor is there */
    }
    return 1;
}

/* ── The in-race pause menu: overlay panel 6 (decomp: docs/re/notes/
 * pause-menu.md). V = [om+0x28] (vtable 0x19CD78), D = V - 0x12EC (vtable
 * 0x19CDC0). Open while V+0x10 is set; a confirm prompt ("Are you sure?",
 * "Save game settings before exit?") is up while V+0x320 is set. Items 0
 * continue, 1 restart, 2 options, 3 quit, 4 trick book; cursor D+0xE9C,
 * ↑/↓ wrap; ✕ runs the current item. Text at x 233; row pitch
 * p = 0.92 H + 4, the five rows centred on y 240, H the font's line height.
 * A prompt has no cursor: ✕ is yes (commit), ○ is no.
 * Safety: a tap on a row only moves the cursor there; a second tap on the
 * current row runs it, so Quit or Restart then still asks. In a prompt only a
 * tap on its "✕ yes" (left half, around y 240) sends ✕; any other tap in the
 * box sends ○. A move or press started on the list is dropped the moment a
 * prompt comes up, so nothing is ever sent into it by itself. */
static uint32_t pause_panel(void) { return otrm_pause(); }
/* Does the pause menu take taps? On the phone always, unless OT_TAPMENU=0:
 * with the race controls left up while paused, a tap on a row did nothing. A
 * pointer (Quest) only where every screen is open. */
static int pause_open(void)
{
#ifdef OT_PHONE
    return 1;
#else
    return s_on == 2 || s_probe_all;
#endif
}
static float pause_pitch(uint32_t V)
{
    uint32_t f = ptr(V + 8u), raw;
    float h;
    if (!f) return 0.0f;
    h = rdf(f + 0xCu);
    raw = rd(f + 0xCu);
    if (!(h >= 6.0f && h <= 80.0f)) h = (raw >= 6u && raw <= 80u) ? (float)raw : 0.0f;
    /* rows 16.1 apart at H 15 (measured on the emulator: centres 204.4 220.0
     * 236.9 252.4 268.9 in 640 x 480) */
    return h > 0.0f ? h + 1.1f : 0.0f;
}
/* What the pause menu shows: 0 its five rows, 1 the Options page, 2 something
 * a tap must leave alone (the trick book, the save screen). A prompt is
 * checked first, by its own flag. */
static int pause_page(uint32_t V)
{
    uint32_t D = V - 0x12ECu, depth = rd(D + 0x12B0u);
    if (rd(D + 0xE7Cu) == 2u || ((rd(D + 0x12B4u) >> 8) & 0xFFu)) return 2;
    return depth <= 1u ? (int)depth : 2;
}
/* The Options page: cursor D+0xFFC, count D+0x1000, rows of 0x18 bytes from
 * D+0x1004 (+8 value, +0xC how many values, byte +0x10 set for a list of
 * words, clear for a bar). Rows 18.3 apart at H 15, centred on y 235; words
 * end at x 271, bars run from 306 to 443, "back" is under the last row
 * (measured on the emulator, 2026-12-22). A tap on a row marks it; on the
 * marked row a bar goes to the tapped place and a word steps, left or right
 * of its middle. Nothing here runs or commits anything. */
#define V_OPT_CUR(V) ((V) - 0x12ECu + 0xFFCu)
#define POPT_ROW(V, i) ((V) - 0x12ECu + 0x1004u + 0x18u * (uint32_t)(i))
static int resolve_pause_options(uint32_t V, uint32_t now)
{
    uint32_t cur = rd(V - 0x12ECu + 0xFFCu), n = rd(V - 0x12ECu + 0x1000u), row, val, range;
    float p = (pause_pitch(V) - 1.1f) * 0.8f + 6.3f, top;
    int r;
    if (p < 10.0f || n < 1u || n > 10u || cur >= n) return 1;
    top = 235.0f - 0.5f * (float)n * p;
    if (s_tx >= 515.0f && s_ty >= top + (float)n * p - 12.0f && s_ty < top + (float)n * p + 20.0f) {
        printf("[tapmenu] pause options: back\n");
        ot_phone_haptic(OT_HAPTIC_TICK);
        start(J_PRESS, 0, NULL, 0, XINPUT_GAMEPAD_B, now);
        J.list = V;
        J.race = 4;
        return 1;
    }
    if (s_tx < 120.0f || s_tx > 500.0f || s_ty < top - 4.0f || s_ty >= top + (float)n * p) return 1;
    r = (int)((s_ty - top) / p);
    if (r < 0) r = 0;
    if (r >= (int)n) r = (int)n - 1;
    if (cur != (uint32_t)r) {
        printf("[tapmenu] pause options: row %u -> %d\n", cur, r);
        ot_phone_haptic(OT_HAPTIC_TICK);
        start(J_ROW, 0, NULL, (uint32_t)r, 0, now);
        J.last_cur = cur;
        J.list = V;
        J.race = 4;
        return 1;
    }
    if (s_tx < 280.0f) return 1;            /* the marked row's own words */
    row = POPT_ROW(V, r);
    val = rd(row + 8u);
    range = rd(row + 0xCu);
    if (!(rd(row + 0x10u) & 0xFFu) && range > 1u && range <= 1000u) {
        float f = (s_tx - 306.0f) / 137.0f;
        uint32_t want;
        if (f < 0.0f) f = 0.0f;
        if (f > 1.0f) f = 1.0f;
        want = (uint32_t)(f * (float)(range - 1u) + 0.5f);
        if (want == val || val >= range) return 1;
        printf("[tapmenu] pause options: bar %u -> %u of %u\n", val, want, range);
        start(J_SLIDE, 0, NULL, want, 0, now);
        J.dir = want > val ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT;
    } else {
        start(J_STEP, 0, NULL, 0, s_tx < 372.0f ? XINPUT_GAMEPAD_DPAD_LEFT : XINPUT_GAMEPAD_DPAD_RIGHT, now);
        printf("[tapmenu] pause options: value %u, %s\n", val, s_tx < 372.0f ? "left" : "right");
    }
    ot_phone_haptic(OT_HAPTIC_TICK);
    J.last_cur = val;
    J.list = V;
    J.race = 4;
    return 1;
}
/* A confirm prompt (0x0D0390, the same for every panel), box centred on (320,240) */
static void resolve_question(uint32_t V, const char *name, int race, uint32_t now)
{
    int yes = s_tx >= 190.0f && s_tx < 315.0f && s_ty >= 222.0f && s_ty < 262.0f;
    int box = s_tx >= 150.0f && s_tx < 490.0f && s_ty >= 180.0f && s_ty < 300.0f;
    printf("[tapmenu] %s prompt: tap (%.0f,%.0f) %s\n", name, s_tx, s_ty,
           yes ? "yes" : box ? "no" : "outside: ignored");
    if (!box) return;
    ot_phone_haptic(OT_HAPTIC_TICK);
    start(J_PRESS, 0, NULL, 0, yes ? XINPUT_GAMEPAD_A : XINPUT_GAMEPAD_B, now);
    J.list = V;
    J.race = race;                          /* let go once the question is answered */
}
static int resolve_pause(uint32_t now)
{
    uint32_t V = pause_panel(), cur;
    float p, top;
    int r;
    if (!V) return 0;
    if (!pause_open()) {
        printf("[tapmenu] pause menu not tested: tap ignored\n");
        return 1;
    }
    if (rd(V + 0x320u)) { resolve_question(V, "pause", 5, now); return 1; }
    if (pause_page(V) == 1) return resolve_pause_options(V, now);
    if (pause_page(V) != 0) {
        printf("[tapmenu] pause menu: trick book or saving: tap ignored\n");
        return 1;
    }
    p = pause_pitch(V);
    cur = rd(V - 0x12ECu + 0xE9Cu);
    if (p <= 0.0f || cur > 4u) {
        printf("[tapmenu] pause menu: line height unreadable or cursor %u: tap ignored\n", cur);
        return 1;
    }
    top = 237.0f - 2.5f * p;           /* the middle row is centred on y 237 */
    if (s_tx < 200.0f || s_tx > 460.0f || s_ty < top - 4.0f || s_ty >= top + 5.0f * p) {
        printf("[tapmenu] pause menu: tap (%.0f,%.0f) off the list (rows %.0f-%.0f)\n",
               s_tx, s_ty, top, top + 5.0f * p);
        return 1;
    }
    r = (int)((s_ty - top) / p);
    if (r < 0) r = 0;
    if (r > 4) r = 4;
    printf("[tapmenu] pause menu: tap (%.0f,%.0f) row %d (at %u, pitch %.1f) %s\n",
           s_tx, s_ty, r, cur, p, cur == (uint32_t)r ? "run it" : "move");
    ot_phone_haptic(OT_HAPTIC_TICK);
    if (cur == (uint32_t)r) {
        start(J_PRESS, 0, NULL, 0, XINPUT_GAMEPAD_A, now);
    } else {
        start(J_ROW, 0, NULL, (uint32_t)r, 0, now);
        J.last_cur = cur;
    }
    J.list = V;
    J.race = 3;
    return 1;
}

/* ── The trick tutorial's menu (Trick Book, "tutorial") ───────────────
 * Overlay panel 0xA (vtable 0x19C6A8), drawn by the lesson manager
 * M = [lvl+0x34] (vtable 0x189E10). M+0xC is the lesson's step: 4 choose a
 * trick, 6 after "show me", 9 the trick was wrong, 0xA it was right; the panel
 * is hidden in the others (5 the demo, 7 and 8 the ride), and only these four
 * count here, so a ride keeps its race controls.
 * Step 4 has three levels, M+0x9C: 0 the chapter (M+0x4F8, 0-5, ← / →), 1 the
 * trick (picture M+0xA0, 0-4: five a chapter, ← / →), 2 the list. ✕ goes on,
 * ○ back. The list: cursor M+0x58, count M+0x5C, ↑ / ↓ without wrapping,
 * right-aligned at x 600, its bottom at (480 + M+0x528) / 2 - 40, rows
 * 0.73 H + 4 apart, H the font's line height (0x0560C0, 0x0D06C0). The
 * pictures: 90 x 70 at y 215, 106.9 apart from x 61 (0x056A60).
 * As in the pause menu a tap marks, and a tap on the marked one chooses. */
static volatile uint32_t s_les_gen;         /* counts its and the cards' openings and closings */
#define LES_STEP(sig)  (((sig) >> 8) & 0xFFu)
#define LES_LEVEL(sig) ((sig) & 0xFFu)
static uint32_t lesson_man(void)
{
    uint32_t app = ptr(0x001E3C7Cu), lvl = app ? ptr(app + 0x72Cu) : 0, M = lvl ? ptr(lvl + 0x34u) : 0;
    return M && rd(M) == 0x189E10u ? M : 0;
}
static uint32_t lesson_panel(void)          /* the panel while one of its menus is up, else 0 */
{
    uint32_t P = otrm_panel(0xA, 0x19C6A8u), M = P ? lesson_man() : 0, st = M ? rd(M + 0xCu) : 0;
    return (st == 4u || st == 6u || st == 9u || st == 0xAu) && rd(M + 0x9Cu) <= 2u ? P : 0;
}
static uint32_t lesson_sig(void)            /* which of its screens */
{
    uint32_t M = lesson_man();
    return M ? 0x10000u | (rd(M + 0xCu) & 0xFFu) << 8 | (rd(M + 0x9Cu) & 0xFFu) : 0;
}
static uint32_t lesson_cur(uint32_t sig)
{
    uint32_t M = lesson_man();
    if (!M) return 0xFFFFFFFFu;
    return LES_STEP(sig) == 4u && LES_LEVEL(sig) == 1u ? rd(M + 0xA0u) : rd(M + 0x58u);
}
/* the list's rows: how many, the first one's top and their distance */
static int lesson_rows(uint32_t P, float *top, float *p)
{
    uint32_t M = lesson_man(), f = ptr(P + 8u), h = f ? rd(f + 0xCu) : 0, n = M ? rd(M + 0x5Cu) : 0;
    float H = M ? rdf(M + 0x528u) : 0.0f;
    if (h < 6u || h > 80u || n < 1u || n > 7u || !(H > 100.0f && H <= 480.0f)) return 0;
    *p = 0.73f * (float)h + 4.0f;
    *top = (480.0f + H) * 0.5f - 40.0f - (float)n * *p;
    return (int)n;
}
#define LES_LIST_X0 485.0f                  /* the list, and "select" in its place */
#define LES_LIST_X1 630.0f
#define LES_BACK_X1 135.0f                  /* "back", at the bottom left */
#define LES_BACK_Y0 380.0f
#define LES_BACK_Y1 425.0f
#define LES_PIC_Y0  200.0f                  /* the pictures and the arrows beside them */
#define LES_PIC_Y1  295.0f
#define LES_CH_X0   110.0f                  /* "Chapter 1" between its arrows */
#define LES_CH_X1   500.0f
#define LES_CH_Y0    98.0f
#define LES_CH_Y1   146.0f
static void lesson_job(int kind, uint32_t P, uint32_t target, uint16_t bit, const char *what, uint32_t now)
{
    uint32_t sig = lesson_sig(), cur = lesson_cur(sig);
    printf("[tapmenu] lesson step %u level %u: tap (%.0f,%.0f) %s, at %u\n", LES_STEP(sig), LES_LEVEL(sig),
           s_tx, s_ty, what, cur);
    ot_phone_haptic(OT_HAPTIC_TICK);
    start(kind, 0, NULL, target, bit, now);
    J.last_cur = cur;
    J.list = P;
    J.race = 6;
    J.sig = sig;
    J.gen = s_les_gen;
}
static int resolve_lesson(uint32_t now)
{
    uint32_t P = lesson_panel(), M, sig, step, level, cur;
    float top = 0.0f, p = 0.0f;
    int n, k;
    if (!P) return 0;
    if (!pause_open()) {
        printf("[tapmenu] trick tutorial not tested: tap ignored\n");
        return 1;
    }
    M = lesson_man();
    sig = lesson_sig();
    step = LES_STEP(sig); level = LES_LEVEL(sig);
    if (rd(P + 0x320u)) {                   /* "quit": are you sure? */
        resolve_question(P, "lesson", 7, now);
        J.gen = s_les_gen;
        return 1;
    }
    n = lesson_rows(P, &top, &p);
    if (n && s_tx >= LES_LIST_X0 && s_tx <= LES_LIST_X1 && s_ty >= top - 10.0f && s_ty <= top + (float)n * p + 12.0f) {
        if (step == 4u && level < 2u) {     /* the one word "select" */
            lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_A, "select", now);
            return 1;
        }
        k = s_ty <= top ? 0 : (int)((s_ty - top) / p);
        if (k >= n) k = n - 1;
        cur = rd(M + 0x58u);
        if (cur >= (uint32_t)n) return 1;
        if ((uint32_t)k == cur) lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_A, "list: run it", now);
        else lesson_job(J_ROW, P, (uint32_t)k, 0, "list: move", now);
        return 1;
    }
    if (step != 4u) return 1;
    if (level && s_tx <= LES_BACK_X1 && s_ty >= LES_BACK_Y0 && s_ty <= LES_BACK_Y1) {
        lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_B, "back", now);
        return 1;
    }
    if (s_ty >= LES_PIC_Y0 && s_ty <= LES_PIC_Y1) {
        if (level == 0u) lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_A, "pictures: this chapter", now);
        else if (level == 2u) lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_B, "pictures: back to them", now);
        else {
            cur = rd(M + 0xA0u);
            if (cur > 4u) return 1;
            /* the arrows, left and right of the pictures: one step */
            k = s_tx < 45.0f ? (int)cur - 1 : s_tx > 588.0f ? (int)cur + 1 : (int)((s_tx - 45.0f) / 106.9f);
            if (k < 0 || (k > 4 && s_tx > 588.0f)) return 1;    /* no more that way */
            if (k > 4) k = 4;
            if ((uint32_t)k == cur) lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_A, "picture: choose", now);
            else lesson_job(J_ROW, P, (uint32_t)k, 0, "picture: move", now);
        }
        return 1;
    }
    if (s_ty >= LES_CH_Y0 && s_ty <= LES_CH_Y1 && s_tx >= LES_CH_X0 && s_tx <= LES_CH_X1) {
        cur = rd(M + 0x4F8u);
        if (level) {
            lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_B, "chapter: back to it", now);
        } else if (s_tx < 212.0f) {
            if (cur > 0u) lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_DPAD_LEFT, "chapter: previous", now);
        } else if (s_tx > 425.0f) {
            if (cur < 5u) lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_DPAD_RIGHT, "chapter: next", now);
        } else lesson_job(J_PRESS, P, 0, XINPUT_GAMEPAD_A, "chapter: choose", now);
    }
    return 1;
}

/* ── The cards before a race ("To Pull Off an UBER TRICK", the riders) ──
 * Overlay panels 0x12 (vtable 0x19C538) and 3 (vtable 0x19C388), shown while
 * the race is still in its first state ([race+0x1C] == 1). The game waits for
 * a new press of ✕ or Start (0x02EDF0), marks it as used and clears the
 * panel's +0x10 at once. Both draw "continue" as a list of one row (0x0DC420,
 * 0x0D120A): right-aligned at x 600, its bottom at (480 + P+0x24) / 2 - 40, one
 * row 0.73 H + 4 high; P+0x24 is the box's height. Only that row takes a tap:
 * the rest of the card is there to be read. */
static volatile uint32_t s_card;            /* the card the last shown frame had (ot_tapmenu_frame) */
static uint32_t card_panel(void)            /* the card on screen, else 0 */
{
    uint32_t app = ptr(0x001E3C7Cu), lvl = app ? ptr(app + 0x72Cu) : 0, race = lvl ? ptr(lvl + 0x1Cu) : 0, P;
    if (!race || rd(race + 0x1Cu) != 1u || !pause_open() || pause_panel()) return 0;
    P = otrm_panel(0x3, 0x19C388u);         /* comes after the other one */
    return P ? P : otrm_panel(0x12, 0x19C538u);
}
static int card_box(uint32_t P, float *x0, float *y0, float *x1, float *y1)
{
    uint32_t f = ptr(P + 8u), h = f ? rd(f + 0xCu) : 0;
    float H = rdf(P + 0x24u), bottom = (480.0f + H) * 0.5f - 40.0f;
    if (h < 6u || h > 80u || !(H > 100.0f && H <= 480.0f)) return 0;
    if (rd(P) == 0x19C388u && rd(P - 0x21Cu) != 1u) return 0;   /* not drawn while the course loads */
    *x0 = 470.0f; *x1 = 630.0f;
    *y0 = bottom - 0.73f * (float)h - 4.0f - 12.0f;
    *y1 = bottom + 14.0f;
    return 1;
}
static int resolve_card(uint32_t now)
{
    uint32_t P = card_panel();
    float x0, y0, x1, y1;
    int hit;
    if (!P) return 0;
    if (P != s_card) return 1;              /* only just up: the tap is older than the card */
    hit = card_box(P, &x0, &y0, &x1, &y1) && s_tx >= x0 && s_tx <= x1 && s_ty >= y0 && s_ty <= y1;
    printf("[tapmenu] card before the race: tap (%.0f,%.0f) %s\n", s_tx, s_ty, hit ? "continue" : "not on continue: ignored");
    if (!hit) return 1;
    ot_phone_haptic(OT_HAPTIC_TICK);
    start(J_PRESS, 0, NULL, 0, XINPUT_GAMEPAD_A, now);
    J.list = P;
    J.race = 8;                             /* let go once the card is gone */
    return 1;
}

/* a swipe on the chapter or the pictures: the next or previous one */
static int lesson_swipe(int dir, uint32_t now)
{
    uint32_t P = pause_panel() || !pause_open() ? 0 : lesson_panel(), sig, at, last;
    if (!P) return 0;
    sig = lesson_sig();
    if (rd(P + 0x320u) || LES_STEP(sig) != 4u || LES_LEVEL(sig) > 1u) return 1;
    at = rd(lesson_man() + (LES_LEVEL(sig) ? 0xA0u : 0x4F8u));
    last = LES_LEVEL(sig) ? 4u : 5u;
    if (dir < 0 ? at < last : at > 0u && at <= last)
        lesson_job(J_PRESS, P, 0, dir < 0 ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT,
                   dir < 0 ? "swipe: next" : "swipe: previous", now);
    return 1;
}

/* a tap that found nothing: every list on the page, for the log */
static void log_miss(uint32_t page, const char *why)
{
    uint32_t o;
    if (s_mode == OT_TMP_HOVER || s_mode == OT_TMP_DRAG) return;
    printf("[tapmenu] tap (%.0f,%.0f) missed (%s), page %08x vtable %06x\n", s_tx, s_ty, why,
           page, rd(page) & 0xFFFFFFu);
    for (o = 0x28u; o <= 0x44u; o += 4u) {
        List M;
        int i;
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        if (!read_list(page, ptr(page + o), &M)) continue;
        for (i = 0; i < M.n; i++) {
            if (M.x[i] < x0) x0 = M.x[i];
            if (M.x[i] > x1) x1 = M.x[i];
            if (M.y[i] < y0) y0 = M.y[i];
            if (M.y[i] > y1) y1 = M.y[i];
        }
        printf("[tapmenu]   list at +%02x: %d items, at %d, x %.0f-%.0f, y %.0f-%.0f\n",
               o, M.n, M.cur_i, x0, x1, y0, y1);
    }
}

/* the row of a list down the screen whose band holds y: from a row's y (the
 * text's top, less 6) to the next row's, the last one as tall as the one
 * above it (or 30); -1 if none */
static int row_at(const List *L, float y)
{
    int i, k, hit = -1;
    float best = 1e9f;
    for (i = 0; i < L->n; i++) {
        float y0 = L->y[i] - 6.0f, h = 30.0f, d;
        for (k = 0; k < L->n; k++)
            if (L->y[k] > L->y[i] && L->y[k] - L->y[i] < h + 30.0f && (h == 30.0f || L->y[k] - L->y[i] < h))
                h = L->y[k] - L->y[i];
        if (y < y0 || y > y0 + h) continue;
        d = y - L->y[i];
        if (d < 0) d = -d;
        if (d < best) { best = d; hit = i; }
    }
    return hit;
}

static float min_x(const List *L)
{
    float m = 1e9f;
    int i;
    for (i = 0; i < L->n; i++) if (L->x[i] < m) m = L->x[i];
    return m;
}

/* A list whose items are lists: DVD Content's JUKEBOX, two columns of tracks
 * (11 at x 40, 10 at x 380, rows 22 apart from y 160; emulator dumps,
 * 2026-12-19). The outer list's current item is the column with focus,
 * moved by left / right. A tap on a track in that column moves to it (or
 * plays it, if current); in the other column, one step across, then the
 * move. Untested on a device: only where every screen is open. */
#define MAXCOL 4
static int is_columns(const List *O)
{
    return O->n >= 2 && O->n <= MAXCOL && rd(O->item[0]) == VT_LIST;
}
static void resolve_columns(uint32_t page, const List *O, uint32_t now)
{
    static List C[MAXCOL];
    int nc = 0, i, col = -1, focus = -1, hit;
    if (!more_open()) { log_miss(page, "columns: untested, every screen not open"); return; }
    for (i = 0; i < O->n; i++) {
        if (!read_list(page, O->item[i], &C[nc]) || C[nc].across || C[nc].cur_i < 0) {
            log_miss(page, "columns: a column is not a list");
            return;
        }
        if (O->item[i] == O->cur) focus = nc;
        nc++;
    }
    /* the column: the rightmost one starting at or left of the tap */
    for (i = 0; i < nc; i++)
        if (s_tx >= min_x(&C[i]) - 30.0f && (col < 0 || min_x(&C[i]) > min_x(&C[col]))) col = i;
    if (col < 0 || focus < 0) { log_miss(page, "columns: left of them"); return; }
    hit = row_at(&C[col], s_ty);
    if (hit < 0) { log_miss(page, "columns: between or past the rows"); return; }
    ot_phone_haptic(OT_HAPTIC_TICK);
    if (col == focus) {
        if (hit == C[col].cur_i) {
            start(J_PRESS, page, &C[col], 0, XINPUT_GAMEPAD_A, now);
            printf("[tapmenu] columns: column %d row %d chosen\n", col, hit);
        } else {
            start(J_MOVE, page, &C[col], C[col].item[hit], 0, now);
            printf("[tapmenu] columns: column %d row %d -> %d\n", col, C[col].cur_i, hit);
        }
        return;
    }
    if (col - focus != 1 && focus - col != 1) { log_miss(page, "columns: not next to the focus"); return; }
    start(J_STEP, page, O, 0, col > focus ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT, now);
    J.then_list = C[col].list;
    J.then_target = C[col].item[hit];
    printf("[tapmenu] columns: column %d -> %d, then row %d\n", focus, col, hit);
}

/* Options' rows start left of their x (the words are right-aligned there) */
static float rows_left(uint32_t page, const List *L)
{
    return L->list == options_rows(page) ? 100.0f : min_x(L) - 60.0f;
}

/* A tap on the current row of an Options sub-page, if the row has a value
 * (row+0xF4): a slider goes to the tapped place, a value list steps (its
 * left arrow back, anything else on). 0: no value (DONE, Save / Load). */
static int resolve_value(uint32_t page, uint32_t row, uint32_t now)
{
    uint32_t v;
    float x;
    if (rd(row) != 0x00197F18u || !(v = ptr(row + 0xF4u))) return 0;
    x = rdf(v + 0x70u);
    if (rd(v) == VT_SLIDER) {
        float w = rdf(v + 0xE0u), cur = rdf(v + 0x140u), t;
        if (!(w > 20.0f && w < 400.0f) || s_tx < x - 15.0f) return 1;   /* on the words: nothing */
        t = (s_tx - x) / w;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        start(J_SLIDE, page, NULL, 0, t > cur ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT, now);
        J.dir = J.press;
        J.list = v;
        memcpy(&J.target, &t, 4);
        J.last_cur = rd(v + 0x140u);
        ot_phone_haptic(OT_HAPTIC_TICK);
        printf("[tapmenu] slider: %.2f -> %.2f\n", cur, t);
        return 1;
    }
    {
        static List V;
        uint16_t b = s_tx >= x - 25.0f && s_tx < x + 8.0f ? XINPUT_GAMEPAD_DPAD_LEFT : XINPUT_GAMEPAD_DPAD_RIGHT;
        if (!read_list(page, v, &V) || V.cur_i < 0) return 1;
        start(J_STEP, page, &V, 0, b, now);
        ot_phone_haptic(OT_HAPTIC_TICK);
        printf("[tapmenu] value (%d, at %d): %s\n", V.n, V.cur_i, b == XINPUT_GAMEPAD_DPAD_LEFT ? "left" : "right");
    }
    return 1;
}

/* The Trick Book's row of trick pictures (items 99 apart at y 315): a tap on
 * a picture moves to it, or chooses it if current; past either end, one step
 * that way; on the big picture above, choose. 1: the tap was handled. */
static int resolve_pictures(uint32_t page, const List *L, uint32_t now)
{
    int i, hit = -1;
    if (rd(page) != VT_TRICKBOOK || !L->across || L->y[0] < 200.0f || L->cur_i < 0) return 0;
    if (s_ty >= 105.0f && s_ty <= 285.0f && s_tx >= 185.0f && s_tx <= 460.0f) {
        hit = L->cur_i;
    } else if (s_ty < L->y[0] - 10.0f || s_ty > L->y[0] + 65.0f) {
        log_miss(page, "off the pictures");
        return 1;
    } else {
        for (i = 0; i < L->n; i++)
            if (s_tx >= L->x[i] - 4.0f && s_tx < L->x[i] + 95.0f) hit = i;
    }
    ot_phone_haptic(OT_HAPTIC_TICK);
    if (hit < 0)
        start(J_STEP, page, L, 0, s_tx < L->x[0] ? XINPUT_GAMEPAD_DPAD_LEFT : XINPUT_GAMEPAD_DPAD_RIGHT, now);
    else if (hit == L->cur_i)
        start(J_PRESS, page, L, 0, XINPUT_GAMEPAD_A, now);
    else
        start(J_MOVE, page, L, L->item[hit], 0, now);
    printf("[tapmenu] pictures (%d, at %d): %d\n", L->n, L->cur_i, hit);
    return 1;
}

static void resolve(uint32_t now)
{
    uint32_t page = top_page();
    List L;
    uint16_t b;
    int i, hit = -1;
    float best = 1e9f;
    if (resolve_race(now) || resolve_points(now) || resolve_pause(now) || resolve_lesson(now) ||
        resolve_card(now)) return;
    if (!page || !tested(page)) return;
    if ((b = legend_button(page, s_tx, s_ty)) != 0) {
        start(J_PRESS, page, NULL, 0, b, now);
        ot_phone_haptic(OT_HAPTIC_TICK);
        printf("[tapmenu] legend: button %04x\n", b);
        return;
    }
    {
        uint32_t kb = page_keyboard(page);
        if (kb) {                           /* before the lists: the page has a one-item list too */
            int k = key_at(kb, s_tx, s_ty), cur = (int)rd(kb + 0xF0u);
            if (k < 0 || cur < 0 || cur >= KB_ROWS * KB_COLS) return;
            ot_phone_haptic(OT_HAPTIC_TICK);
            if (k == cur) {
                start(J_PRESS, page, NULL, 0, XINPUT_GAMEPAD_A, now);
                J.key = 1;
            } else {
                start(J_KEY, page, NULL, (uint32_t)k, 0, now);
                J.list = kb;
                J.last_cur = (uint32_t)cur;
            }
            printf("[tapmenu] keyboard: key %d (at %d)\n", k, cur);
            return;
        }
    }
    if (!page_list(page, &L)) { log_miss(page, "no list with a current item"); return; }
    if (is_columns(&L)) { resolve_columns(page, &L, now); return; }   /* the jukebox */
    if (resolve_pictures(page, &L, now)) return;
    if (L.across) {
        /* a carousel: its sides step, its middle chooses (the legend's
         * rows at the bottom are left alone) */
        /* On the name row (the arrows' row) its sides step; below it, the
         * big picture chooses, except its far edges, where the neighbouring
         * riders stand. A tap on the picture must never step (taps on the
         * Single Event photo once stepped right). */
        float row = L.y[0], lo = 250.0f, hi = 390.0f;
        if (s_ty > 380.0f) return;
        if (s_ty > row + 45.0f) {           /* the picture */
            if (rd(page) == 0x1985D0u) {
                /* Character Select: the riders either side of the one in the
                 * middle stand at about x 20-150 and 420-560 (measured on the
                 * emulator); a tap on one steps to it. The
                 * stage is in perspective, so the middle rider's zone is
                 * narrower at the top than at the feet: its edges
                 * slant from 205/435 at the top to 160/480 at the bottom. */
                float t = (s_ty - (row + 45.0f)) / (380.0f - (row + 45.0f));
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
                lo = 205.0f - 45.0f * t;
                hi = 435.0f + 45.0f * t;
            } else {
                lo = 90.0f; hi = 550.0f;    /* a photo: only its far edges step */
            }
        }
        if (s_tx < lo)      start(J_STEP, page, &L, 0, XINPUT_GAMEPAD_DPAD_LEFT, now);
        else if (s_tx > hi) start(J_STEP, page, &L, 0, XINPUT_GAMEPAD_DPAD_RIGHT, now);
        else                start(J_PRESS, page, &L, 0, XINPUT_GAMEPAD_A, now);
        ot_phone_haptic(OT_HAPTIC_TICK);
        printf("[tapmenu] carousel (%d items, at %d): %s, tap (%.0f,%.0f) zone %.0f-%.0f, row y %.0f\n", L.n, L.cur_i,
               J.kind == J_PRESS ? "choose" : J.dir == XINPUT_GAMEPAD_DPAD_LEFT ? "left" : "right", s_tx, s_ty, lo, hi, row);
        return;
    }
    /* a list down the screen: the row whose band holds the tap. A row runs
     * from its y (the text's top) to the next row's, the last one as tall
     * as the one above it (or 30) */
    if (s_tx < rows_left(page, &L)) { log_miss(page, "left of the list"); return; }
    for (i = 0; i < L.n; i++) {
        float y0 = L.y[i] - 6.0f, h = 30.0f, d;
        int k;
        for (k = 0; k < L.n; k++)           /* the next row below this one */
            if (L.y[k] > L.y[i] && L.y[k] - L.y[i] < h + 30.0f && (h == 30.0f || L.y[k] - L.y[i] < h))
                h = L.y[k] - L.y[i];
        if (s_ty < y0 || s_ty > y0 + h) continue;
        d = s_ty - L.y[i];
        if (d < 0) d = -d;
        if (d < best) { best = d; hit = i; }
    }
    if (hit < 0) { log_miss(page, "between or past the rows"); return; }
    if (hit == L.cur_i && resolve_value(page, L.item[hit], now)) return;
    ot_phone_haptic(OT_HAPTIC_TICK);
    if (hit == L.cur_i) {
        start(J_PRESS, page, &L, 0, XINPUT_GAMEPAD_A, now);
        printf("[tapmenu] list (%d items): row %d chosen\n", L.n, hit);
    } else {
        start(J_MOVE, page, &L, L.item[hit], 0, now);
        printf("[tapmenu] list (%d items): row %d -> %d\n", L.n, L.cur_i, hit);
    }
}

/* A pointer's event: matched as a tap at that place would be, then only what
 * the event may do is kept. A hover marks (list rows, keys) and never
 * presses, steps or changes a value. A drag moves a bar, on the screen the
 * trigger was pulled on. A click on an item that is not marked yet marks it
 * and then chooses it, except a row with a value, which is marked only. */
static uint32_t place(void)
{
    uint32_t p = pause_panel();
    if (!p) p = lesson_panel();
    if (!p) p = card_panel();
    return p ? p : top_page();
}
static void resolve_point(int kind, float x, float y, uint32_t now)
{
    int was_held = J.kind != J_NONE && J.held;
    J.kind = J_NONE;
    if (kind == OT_TMP_DRAG && place() != s_click_place) return;
    if (kind == OT_TMP_CLICK) s_click_place = place();
    s_mode = kind;
    s_tx = x;
    s_ty = y;
    resolve(now);
    s_mode = 0;
    if (kind == OT_TMP_HOVER) {
        if (J.kind == J_ROW) J.dir = 0;
        else if (J.kind == J_KEY) J.mark_only = 1;
        else if (J.kind == J_STEP && J.then_list) { }   /* the jukebox: across, then mark the track */
        else if (J.kind != J_MOVE) J.kind = J_NONE;
    } else if (kind == OT_TMP_DRAG) {
        if (J.kind != J_SLIDE) J.kind = J_NONE;
    } else if (J.kind == J_MOVE) {
        J.then_press = !(rd(J.target) == 0x00197F18u && ptr(J.target + 0xF4u));
    } else if (J.kind == J_STEP && J.then_list) {
        J.then_press = 1;                   /* the jukebox: across, then the track */
    }
    /* a D-pad press was down for the job this replaces: let go first */
    if (was_held && (J.kind == J_MOVE || J.kind == J_KEY || J.kind == J_ROW)) J.held = 0;
}

/* Presses are held at least 3 polls, 2 shown frames and 80 ms, and released
 * as long, so the game sees each edge even at a few frames a second. */
#define HOLD_MS 80u
#define HOLD_POLLS 3
#define HOLD_FRAMES 2u
/* a button (Cross, Circle...) is held longer: on the emulator, at a few
 * frames a second, a 250 ms press was sometimes missed; 4 frames is not */
#define PRESS_MS 250u
#define PRESS_POLLS 6
#define PRESS_FRAMES 4u
/* Letters by the pointer (the headset runs at full speed, the emulator these
 * numbers were found on did not): shorter, still two shown frames each way,
 * so a word can be typed as fast as one can aim. */
#ifdef OT_PHONE
#define KEY_HOLD_MS    HOLD_MS
#define KEY_HOLD_POLLS HOLD_POLLS
#define KEY_PRESS_MS     PRESS_MS
#define KEY_PRESS_POLLS  PRESS_POLLS
#define KEY_PRESS_FRAMES PRESS_FRAMES
#else
#define KEY_HOLD_MS    30u
#define KEY_HOLD_POLLS 2
#define KEY_PRESS_MS     60u
#define KEY_PRESS_POLLS  3
#define KEY_PRESS_FRAMES 3u
#endif
/* Where only a frame or two is shown a second, a job's time can run out
 * before the game has seen the press at all: while fewer than SLOW_FRAMES
 * were shown and the same page is up, it goes on, for SLOW_MS at most. */
#define SLOW_FRAMES 8u
#define SLOW_MS 15000u
/* A move whose press the game has not taken after this long is let go and
 * pressed again: a press can fall where the game is not looking (seen once
 * in the Trick Book, whose row of pictures then stopped after one step). */
#define RETRY_MS 500u
#define RETRY_FRAMES 6u

static uint32_t s_tap_gen;                  /* s_les_gen the last time the pad was asked */

/* Is the job's own screen still up? */
static int same_place(void)
{
    if (J.race == 1) return race_keyboard() == J.list;
    if (J.race == 2) return points_panel() == J.list;
    if (J.race == 8) return card_panel() == J.list;
    if (J.race >= 6 && (J.gen != s_les_gen || lesson_panel() != J.list || pause_panel())) return 0;
    if (J.race == 6) return lesson_sig() == J.sig && !rd(J.list + 0x320u);
    if (J.race == 7) return rd(J.list + 0x320u) != 0;
    if (J.race == 5) return pause_panel() == J.list && rd(J.list + 0x320u);
    if (J.race >= 3) return pause_panel() == J.list && !rd(J.list + 0x320u) &&
                            pause_page(J.list) == J.race - 3;
    return J.page && top_page() == J.page;
}

/* Frames shown, counted by ot_touch_screen (every frame, before the swap). */
static volatile uint32_t s_frames;
static uint32_t frames(void) { return __atomic_load_n(&s_frames, __ATOMIC_RELAXED); }

/* A page slides in from above when it opens: for a while its rows' y are far
 * up the screen (seen at -355 and -190), then they stop. A tap on a carousel's
 * arrow in that time was measured from the moving name row, counted as below
 * it, on the picture, and pressed Cross. So a tap on a carousel waits until
 * the row has stood still for STILL_FRAMES. If that takes more than
 * STILL_WAIT_MS, or the page changes, the tap is dropped: nothing is pressed
 * that was not meant. */
#define STILL_FRAMES 2u
#define STILL_WAIT_MS 1500u
static uint32_t s_still_page, s_still;      /* the carousel's page; frames its row has stood still */
static float s_still_y;

/* the name row's y if the page is a carousel that takes taps */
static int carousel_y(uint32_t page, float *y)
{
    List L;
    if (!page || !tested_quiet(page) || !page_list(page, &L) || !L.across || is_columns(&L)) return 0;
    *y = L.y[0];
    return 1;
}
static void still_frame(uint32_t page)      /* every shown frame */
{
    float y;
    if (!carousel_y(page, &y)) { s_still_page = 0; s_still = 0; return; }
    if (page == s_still_page && y == s_still_y && y >= 0.0f) { if (s_still < 1000u) s_still++; }
    else s_still = 0;
    s_still_page = page;
    s_still_y = y;
}
/* Must the waiting tap or click, at height ty, wait longer? Drops it if it
 * has waited too long. */
static int wait_still(float ty, uint32_t now)
{
    uint32_t page;
    float y;
    if (race_keyboard() || points_panel() || pause_panel() || lesson_panel() || card_panel()) return 0;
    page = top_page();
    if (s_wait && page != s_wait_page) {
        printf("[tapmenu] the page changed while a tap waited: dropped\n");
        s_wait = s_tap = s_click = 0;
        return 1;
    }
    /* the legend at the bottom does not depend on the row */
    if (ty > 380.0f || !carousel_y(page, &y) ||
        (page == s_still_page && y == s_still_y && s_still >= STILL_FRAMES)) {
        if (s_wait) printf("[tapmenu] carousel still after %u ms\n", now - s_wait_t);
        s_wait = 0;
        return 0;
    }
    if (!s_wait) {
        s_wait = 1;
        s_wait_t = now;
        s_wait_page = page;
    } else if (now - s_wait_t > STILL_WAIT_MS) {
        printf("[tapmenu] carousel still moving (row y %.0f): tap dropped\n", y);
        s_wait = s_tap = s_click = 0;
    }
    return 1;
}

/* Is the screen on now one that taps fully handle: in k_tested (the probe's
 * tapmenu_all and OT_TAPMENU=all do not count) with a list of at least one
 * item? Worked out every 8th frame, read by ot_touch.c every frame. */
static volatile int s_ready, s_has_back, s_race_up;
static int phone(void)
{
#ifdef OT_PHONE
    return 1;
#else
    return 0;
#endif
}
static int screen_ready_now(void)
{
    uint32_t page, vt;
    size_t i;
    List L;
    if (!enabled()) return 0;
    page = top_page();
    if (!page) return 0;
    vt = rd(page);
    (void)i;
    /* the jukebox is on DVD Content's page (in k_tested), but its tracks take
     * taps only where every screen is open: keep the buttons there, or
     * OT_TOUCH_MENU_BUTTONS=auto would leave no way to pick a track. The
     * headset's pointer picks tracks */
    return known(vt, page) && (page_keyboard(page) || (page_list(page, &L) && L.n > 0 && (!is_columns(&L) || !phone())));
}
/* Where a tap would reach a menu item now, for ot_touch.c: a menu item under
 * a finger wins over an on-screen button near it. Boxes in
 * the 640 x 480 space, worked out every 8th frame on this thread, so the
 * touch thread reads no guest memory. A torn read between two refreshes only
 * gives one stale answer. */
#define MAXBOX 56
typedef struct { float x0, y0, x1, y1; } Box;
static Box s_box[2][MAXBOX];
static volatile int s_box_n[2], s_box_cur;

static int add_box(Box *b, int n, float x0, float y0, float x1, float y1)
{
    if (n >= MAXBOX) return n;
    b[n].x0 = x0; b[n].y0 = y0; b[n].x1 = x1; b[n].y1 = y1;
    return n + 1;
}

static void boxes_now(uint32_t page, int race_up, uint32_t card)
{
    int w = !s_box_cur, n = 0, i;
    Box *b = s_box[w];
    List L;
    if (race_up) {
        /* the pause menu, the points rows and their arrows, the record keyboard */
        uint32_t V = pause_panel(), P = V || race_keyboard() || points_panel() ? 0 : lesson_panel();
        if (P && !rd(P + 0x320u)) {                     /* the trick tutorial's menu */
            uint32_t sig = lesson_sig();
            float top = 0.0f, p = 0.0f;
            int k = lesson_rows(P, &top, &p);
            if (k) n = add_box(b, n, LES_LIST_X0, top - 10.0f, LES_LIST_X1, top + (float)k * p + 12.0f);
            if (LES_STEP(sig) == 4u) {
                n = add_box(b, n, 0.0f, LES_PIC_Y0, 640.0f, LES_PIC_Y1);
                n = add_box(b, n, LES_CH_X0, LES_CH_Y0, LES_CH_X1, LES_CH_Y1);
                if (LES_LEVEL(sig)) n = add_box(b, n, 0.0f, LES_BACK_Y0, LES_BACK_X1, LES_BACK_Y1);
            }
        } else if (!phone() && race_keyboard()) {              /* the pointer's dot: keys only */
            n = add_box(b, n, 143.0f, 309.4f, 488.0f, 360.0f);
            n = add_box(b, n, 143.0f, 360.0f, 511.0f, 386.4f);
        } else
        n = add_box(b, n, 140.0f, 150.0f, 530.0f, 430.0f);
        /* the Options page's "back", right of that: on a tablet with a
         * navigation bar a tap there was dropped as too near Square */
        if (V && pause_page(V) == 1) n = add_box(b, n, 515.0f, 300.0f, 640.0f, 345.0f);
    } else if (card) {                                  /* a card before the race: "continue" */
        float x0, y0, x1, y1;
        if (card_box(card, &x0, &y0, &x1, &y1)) n = add_box(b, n, x0, y0, x1, y1);
    } else if (page && tested_quiet(page)) {
        uint32_t o;
        for (o = 0x28u; o <= 0x44u; o += 4u) {          /* the legend's words and buttons */
            uint32_t lg = ptr(page + o), p, end;
            int k = 0;
            if (!is_legend(page, lg)) continue;
            end = lg + 0x10Cu;
            for (p = ptr(lg + 0x108u); p && p != end && k < 8; p = ptr(p + 0x0Cu), k++) {
                float x = rdf(p + 0x70u), y = rdf(p + 0x74u);
                n = add_box(b, n, x - 110.0f, y - 4.0f, x + 30.0f, y + 20.0f);
            }
        }
        uint32_t kb = page_keyboard(page);
        if (kb && !phone()) {                           /* the pointer's dot: keys only */
            float x = rdf(kb + 0x70u), y = rdf(kb + 0x74u), sc = rdf(kb + 0xF8u);
            if (!(sc > 0.1f && sc < 10.0f)) sc = 1.0f;
            n = add_box(b, n, x - 15.0f * sc, y - 7.5f * sc, x + 435.0f * sc, y + 50.0f * sc);
            n = add_box(b, n, x - 15.0f * sc, y + 50.0f * sc, x + 480.0f * sc, y + 80.0f * sc);
        } else if (kb) {
            n = add_box(b, n, 60.0f, 100.0f, 580.0f, 400.0f);   /* the name keyboard */
        } else if (page_list(page, &L)) {
            if (is_columns(&L)) {                        /* the jukebox: each column's rows */
                List C;
                int c;
                for (c = 0; c < L.n; c++) {
                    float mx;
                    if (!read_list(page, L.item[c], &C)) continue;
                    mx = min_x(&C);
                    for (i = 0; i < C.n; i++)
                        n = add_box(b, n, mx - 30.0f, C.y[i] - 6.0f, mx + 250.0f, C.y[i] + 18.0f);
                }
            } else if (L.across) {
                n = add_box(b, n, 0.0f, 0.0f, 640.0f, 380.0f);  /* a carousel: all of it */
            } else {
                float left = rows_left(page, &L);
                for (i = 0; i < L.n; i++) {              /* each row's band, as resolve */
                    float h = 30.0f;
                    int k;
                    for (k = 0; k < L.n; k++)
                        if (L.y[k] > L.y[i] && L.y[k] - L.y[i] < h + 30.0f &&
                            (h == 30.0f || L.y[k] - L.y[i] < h))
                            h = L.y[k] - L.y[i];
                    n = add_box(b, n, left, L.y[i] - 6.0f, 640.0f, L.y[i] - 6.0f + h);
                }
            }
        }
    }
    s_box_n[w] = n;
    __atomic_store_n(&s_box_cur, w, __ATOMIC_RELEASE);
}

int ot_tapmenu_on_item(float x, float y, int sw, int sh)
{
    float mx, my;
    return enabled() && to_menu(x, y, sw, sh, &mx, &my) && ot_tapmenu_on_item_at(mx, my);
}

int ot_tapmenu_can_point(void) { return s_ready || s_race_up; }

int ot_tapmenu_on_item_at(float mx, float my)
{
    int c, n, i;
    if (!enabled()) return 0;
    c = __atomic_load_n(&s_box_cur, __ATOMIC_ACQUIRE);
    n = s_box_n[c];
    for (i = 0; i < n; i++) {
        const Box *b = &s_box[c][i];
        if (mx >= b->x0 && mx <= b->x1 && my >= b->y0 && my <= b->y1) return 1;
    }
    return 0;
}

void ot_tapmenu_frame(void)
{
    uint32_t f = __atomic_add_fetch(&s_frames, 1u, __ATOMIC_RELAXED);
    static int les;
    uint32_t card_now = enabled() ? card_panel() : 0u;
    int les_now = enabled() && pause_open() && lesson_panel() != 0;
    int turn = les_now != les || card_now != s_card;  /* the tutorial's menu or a card came or went: at once */
    if (turn) __atomic_add_fetch(&s_les_gen, 1u, __ATOMIC_RELAXED);
    les = les_now;
    s_card = card_now;
    if (enabled()) still_frame(top_page());
    if (turn || (f & 7u) == 0u) {
        uint32_t page = enabled() ? top_page() : 0u;
        s_ready = screen_ready_now();
        s_has_back = page ? legend_has(page, 8u) : 0;
        /* the pause menu; the record keyboard where more_open; the points
         * screen is untested: only where every screen is open (as its taps) */
        s_race_up = enabled() && ((pause_open() && pause_panel() != 0) || les_now ||
                    (more_open() && race_keyboard() != 0) ||
                    ((s_on == 2 || s_probe_all) && points_panel() != 0));
        boxes_now(page, s_race_up, card_now);
    }
}
int ot_tapmenu_screen_ready(void) { return s_ready; }
int ot_tapmenu_screen_has_back(void) { return s_has_back; }

/* 1 while an in-race menu that takes taps is up, so ot_phone.c can switch the
 * overlay to the menu layout (D-pad, Cross, Circle): the pause menu; the
 * after-race record-name keyboard and the points screen only where every
 * screen is open (OT_TAPMENU=all, or the probe's tapmenu_all). */
int ot_tapmenu_race_menu_up(void) { return s_race_up; }

uint16_t ot_tapmenu_pad(uint32_t now)
{
    uint16_t out = 0;
    if (!enabled()) return 0;
    if (s_tap_gen != s_les_gen) {           /* the tutorial's menu or a card came or went: an older tap was not for this */
        s_tap_gen = s_les_gen;
        s_tap = s_swipe = s_click = s_soft = 0;
    }
#ifndef OT_PHONE
    if (s_ckn && !keyboard_up()) s_ckn = 0;     /* END closed it: the rest is not for what came up */
    if (s_ckn && (J.kind == J_NONE || J.mark_only)) {
        float x = s_ck[0].x, y = s_ck[0].y;
        /* the game must see the last letter's button let go */
        if (J.kind == J_NONE && (now - s_let_t < KEY_HOLD_MS || frames() - s_let_f < HOLD_FRAMES)) return 0;
        s_ckn--;
        memmove(&s_ck[0], &s_ck[1], (size_t)s_ckn * sizeof s_ck[0]);
        resolve_point(OT_TMP_CLICK, x, y, now);
    } else
#endif
    if ((s_tap || s_click) && wait_still(s_tap ? s_ty : s_cy, now)) {
        /* not yet: the carousel still slides in */
    } else if (s_tap) {
        s_tap = 0;
        J.kind = J_NONE;                    /* a new tap replaces a burst under way */
        resolve(now);
    } else if (s_swipe) {
        int d = s_swipe;
        s_swipe = 0;
        J.kind = J_NONE;
        resolve_swipe(d, now);
    } else if (s_click) {
        s_click = 0;
        resolve_point(OT_TMP_CLICK, s_cx, s_cy, now);
    } else if (s_soft && J.kind == J_NONE) {
        int k = s_soft;
        s_soft = 0;
        resolve_point(k, s_sx, s_sy, now);
    }
    if (J.kind == J_NONE) return 0;
    J.polls++;
    if ((int32_t)(now - J.deadline) > 0 &&
        !(same_place() && now - J.step_t < SLOW_MS &&
          frames() - J.step_f < (J.kind == J_MOVE || J.kind == J_ROW ? 2u : 1u) * SLOW_FRAMES)) {
        printf("[tapmenu] job %d given up after %u ms, %u frames\n", J.kind,
               now - J.step_t, frames() - J.step_f);
        J.kind = J_NONE;
        return 0;
    }
    /* the page on top changed: the game took it. A press still runs its
     * full length (the page can change while the game is taking it). */
    if ((J.race || J.kind != J_PRESS) && !same_place()) {
        J.kind = J_NONE;                    /* in the pause menu: never carry a press into a prompt */
        return 0;
    }

    if (J.kind == J_PRESS) {
        if (J.polls <= (J.key ? KEY_PRESS_POLLS : PRESS_POLLS) || now - J.phase_t < (J.key ? KEY_PRESS_MS : PRESS_MS) ||
            frames() - J.phase_f < (J.key ? KEY_PRESS_FRAMES : PRESS_FRAMES)) return J.press;
        s_let_t = now;
        s_let_f = frames();
        printf("[tapmenu] button %04x held %u ms, %u frames\n", J.press, now - J.phase_t,
               frames() - J.phase_f);
        J.kind = J_NONE;
        return 0;
    }
    if (J.race == 4 && J.kind != J_ROW) {
        /* a value of the pause menu's Options page. A bar: held (the game
         * repeats it) until it is there or past. Words: let go at the first
         * change, or the repeat would step again. */
        uint32_t cur = rd(V_OPT_CUR(J.list)), v = cur < 10u ? rd(POPT_ROW(J.list, cur) + 8u) : 0u;
        if (cur >= 10u ||
            (J.kind == J_STEP ? v != J.last_cur :
             J.dir == XINPUT_GAMEPAD_DPAD_RIGHT ? v >= J.target : v <= J.target)) {
            J.kind = J_NONE;
            return 0;
        }
        if (v != J.last_cur) {
            J.last_cur = v;
            J.deadline = now + 2500u;
            J.step_t = now; J.step_f = frames();
        }
        return J.dir;
    }
    if (J.kind == J_SLIDE) {
        /* until the slider is within half a step of the tapped place */
        uint32_t raw = rd(J.list + 0x140u);
        float t, v = rdf(J.list + 0x140u), half = rdf(J.list + 0x144u) * 0.5f;
        memcpy(&t, &J.target, 4);
        if (rd(J.list) != VT_SLIDER || !(half > 0.0f) ||
            (J.dir == XINPUT_GAMEPAD_DPAD_RIGHT ? v >= t - half : v <= t + half)) {
            printf("[tapmenu] slider: at %.2f\n", v);
            J.kind = J_NONE;
            return 0;
        }
        /* one press a step: let go as soon as the game has taken it (or after
         * half a second and two frames without a change), press again two
         * frames later */
        if (J.held ? raw != J.last_cur ||
                     (now - J.phase_t >= 500u && frames() - J.phase_f >= 2u)
                   : J.polls >= 2 && frames() - J.phase_f >= 2u) {
            if (raw != J.last_cur) {
                J.deadline = now + 2500u;
                J.step_t = now; J.step_f = frames();
            }
            J.last_cur = raw;
            J.held = !J.held;
            J.polls = 0; J.phase_t = now; J.phase_f = frames();
        }
        return J.held ? J.dir : 0;
    }
    {
        uint32_t cur = J.race == 6 ? lesson_cur(J.sig) :
                       J.race == 4 ? rd(V_OPT_CUR(J.list)) :
                       J.race == 3 ? rd(J.list - 0x12ECu + 0xE9Cu) :
                       J.race == 2 ? rd(J.list - 0x10u) :
                       J.race ? (uint32_t)race_key_cur(J.list) :
                       J.kind == J_KEY ? rd(J.list + 0xF0u) : ptr(J.list + 0x120u);
        int long_enough = J.polls >= (J.kind == J_KEY ? KEY_HOLD_POLLS : HOLD_POLLS) &&
                          now - J.phase_t >= (J.kind == J_KEY ? KEY_HOLD_MS : HOLD_MS) &&
                          frames() - J.phase_f >= HOLD_FRAMES;
        if (J.held) {
            /* pressing, until the game takes the step (its current item changes) */
            if (cur != J.last_cur && long_enough) {
                J.last_cur = cur;
                J.held = 0; J.polls = 0; J.phase_t = now; J.phase_f = frames();
                J.step_t = now; J.step_f = frames();
                /* a step was taken: the deadline counts from here, so a long
                 * trip (DVD Content's row 0 to JUKEBOX, 7 rows of a slow
                 * list) is given up only when it stops moving */
                J.deadline = now + (J.kind == J_KEY ? 6000u : 4000u);
                if (J.kind == J_STEP) {
                    J.kind = J_NONE;
                    if (J.then_list) {      /* across to the column: now its row (jukebox) */
                        uint32_t pg = J.page, tl = J.then_list, tt = J.then_target;
                        int tp = J.then_press;
                        List C;
                        if (read_list(pg, tl, &C) && C.cur_i >= 0 && C.cur != tt) {
                            start(J_MOVE, pg, &C, tt, 0, now);
                            J.held = 0;     /* released first, as after any step */
                            J.then_press = tp;
                        } else if (tp && C.cur == tt) {
                            start(J_PRESS, pg, &C, 0, XINPUT_GAMEPAD_A, now);
                        }
                    }
                }
                return 0;
            }
            if (J.kind == J_STEP) return J.dir;
            if ((J.kind == J_MOVE || J.kind == J_ROW) && now - J.phase_t >= RETRY_MS &&
                frames() - J.phase_f >= RETRY_FRAMES) {
                J.held = 0; J.polls = 0; J.phase_t = now; J.phase_f = frames();
                return 0;
            }
            if (J.race == 6) {              /* no way round: a list, or a row of pictures */
                int across = LES_STEP(J.sig) == 4u && LES_LEVEL(J.sig) == 1u;
                if (cur > 6u) { J.kind = J_NONE; return 0; }
                if (cur == J.target) return 0;
                if (across) return J.target > cur ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT;
                return J.target > cur ? XINPUT_GAMEPAD_DPAD_DOWN : XINPUT_GAMEPAD_DPAD_UP;
            }
            if (J.kind == J_ROW) {         /* the short way round the rows */
                int d, n = J.race == 4 ? (int)rd(J.list - 0x12ECu + 0x1000u) : J.race == 3 ? 5 : 4;
                if (cur >= (uint32_t)n) { J.kind = J_NONE; return 0; }
                if (cur == J.target) return 0;
                d = ((int)J.target - (int)cur + n) % n;
                return d <= n / 2 ? XINPUT_GAMEPAD_DPAD_DOWN : XINPUT_GAMEPAD_DPAD_UP;
            }
            if (J.kind == J_KEY) {
                if (cur >= (uint32_t)(KB_ROWS * KB_COLS)) { J.kind = J_NONE; return 0; }
                if (cur == J.target) return 0;   /* there: released below, then Cross */
                return key_step((int)cur, (int)J.target);
            }
            {
                List L;
                int ti = -1, i;
                if (cur == J.target && J.then_press) {  /* there: let go, then Cross */
                    J.last_cur = cur;
                    J.held = 0; J.polls = 0; J.phase_t = now; J.phase_f = frames();
                    return 0;
                }
                if (cur == J.target || !read_list(J.page, J.list, &L)) { J.kind = J_NONE; return 0; }
                for (i = 0; i < L.n; i++) if (L.item[i] == J.target) ti = i;
                if (ti < 0 || L.cur_i < 0) { J.kind = J_NONE; return 0; }
                if (L.across) out = ti > L.cur_i ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT;
                else          out = ti > L.cur_i ? XINPUT_GAMEPAD_DPAD_DOWN : XINPUT_GAMEPAD_DPAD_UP;
            }
        } else if (long_enough) {           /* released long enough */
            if (cur == J.target) {
                if (J.kind == J_ROW && J.dir) { /* on the row: spend or refund */
                    uint16_t d = J.dir;
                    start(J_PRESS, 0, NULL, 0, d, now);
                    return d;
                }
                if ((J.kind == J_KEY && !J.mark_only) || (J.kind == J_MOVE && J.then_press)) {
                    /* on the key: type it; on the clicked item: choose it */
                    uint32_t pg = J.page;
                    int key = J.kind == J_KEY;
                    start(J_PRESS, pg, NULL, 0, XINPUT_GAMEPAD_A, now);
                    J.key = key;
                    return XINPUT_GAMEPAD_A;
                }
                J.kind = J_NONE;
                return 0;
            }
            J.last_cur = cur;
            J.held = 1; J.polls = 0; J.phase_t = now; J.phase_f = frames();
        }
    }
    return out;
}

#ifdef OT_PHONE
/* ── The research probe ─────────────────────────────────────────────── */
static void *probe_thread(void *arg)
{
    char req[512], all[512], word[64], out[600];
    (void)arg;
    snprintf(req, sizeof req, "%s/tapmenu_dump", ot_android_base());
    snprintf(all, sizeof all, "%s/tapmenu_all", ot_android_base());
    for (;;) {
        FILE *f;
        /* testing: a file tapmenu_all opens every screen to taps, live */
        int a = access(all, F_OK) == 0;
        if (a != s_probe_all) {
            s_probe_all = a;
            printf("[tapmenu] probe: every screen %s\n", a ? "open (tapmenu_all)" : "back to tested only");
        }
        f = fopen(req, "rb");
        if (!f) { usleep(250000); continue; }
        word[0] = 0;
        if (!fgets(word, sizeof word, f)) word[0] = 0;
        fclose(f);
        word[strcspn(word, "\r\n /\\.")] = 0;
        if (!word[0]) strcpy(word, "x");
        snprintf(out, sizeof out, "%s/tapmenu_%s.bin", ot_android_base(), word);
        f = fopen(out, "wb");
        if (f) {
            fwrite((const void *)(uintptr_t)g_xbox_mem_offset, 1, GUEST_RAM, f);
            fclose(f);
            printf("[tapmenu] probe: guest memory written to tapmenu_%s.bin\n", word);
        }
        remove(req);
    }
    return NULL;
}

/* env.txt is read after the library loads: the starter waits for it. */
static void *probe_starter(void *arg)
{
    const char *e;
    pthread_t t;
    (void)arg;
    sleep(15);
    e = getenv("OT_TAPMENU_PROBE");
    if (!e || *e != '1') return NULL;
    if (pthread_create(&t, NULL, probe_thread, NULL) == 0) {
        pthread_detach(t);
        printf("[tapmenu] probe on: write a word to tapmenu_dump to dump guest memory\n");
    }
    return NULL;
}

__attribute__((constructor)) static void tapmenu_probe_start(void)
{
    pthread_t t;
    if (pthread_create(&t, NULL, probe_starter, NULL) == 0) pthread_detach(t);
}

#endif /* OT_PHONE: the probe */

#endif /* __ANDROID__ && (OT_PHONE || OT_XR) */
