/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_touch.c -- on-screen touch controls for the phone build (OT_PHONE).
 * The design and its reasons: docs/android/TOUCH-CONTROLS.md.
 *
 * Two layouts, chosen by what the game is doing (ot_phone.c reads it):
 *   race   a floating stick (left), Jump, Boost/tweak and a 2x2 grab pad
 *          (right), Look back and Circle small, Pause and Reset at the
 *          bottom centre;
 *   menus  a D-pad, the four face buttons as a diamond, the four shoulders,
 *          Start and Select.
 * The stick also presses the D-pad when pushed past half way, so the moves
 * the game reads from the D-pad only (prewind, late and rail spins) work.
 *
 * Grabs (four buttons, any combination is a grab: 15): a thumb that lands
 * between two grab buttons presses both, on the pad's middle all four;
 * a thumb that slides keeps every grab button (and Boost) it passes over
 * until it lifts. Grab + Boost (slide from a grab down onto Boost) is the
 * tweak and, with the meter full, the Uber.
 * Jump: hold to crouch, release to jump; drag the thumb well away from Jump
 * and release there to cancel the jump (the game's L3).
 * Shove: a quick swipe on the right half, away from the buttons.
 * Back (the system gesture or key): Pause in a race, Circle in menus.
 *
 * The editor (the small gear at the top): drag a control to move it, the
 * buttons at the top resize it (or all, none chosen), fade the overlay,
 * switch the stick between floating and fixed, reset, done. Saved per
 * layout in touch_layout.txt beside the game's files.
 *
 *   OT_TOUCH=auto|on|off      auto (default): hidden while a controller is
 *                             connected; touching the screen brings it back
 *                             until the controller is used again
 *   OT_TOUCH_OPACITY=0.5      0.1 .. 1 (the editor changes it)
 *   OT_TOUCH_HAPTICS=1        0: no taps
 *   OT_TOUCH_RUMBLE=0.6       the game's rumble on the phone, 0 .. 1
 *   OT_TOUCH_DEADZONE=0.12    the stick's dead zone (radial, scaled)
 *   OT_TOUCH_STICK_DPAD=1     0: the stick does not press the D-pad
 *   OT_TOUCH_TILT=0           1: tilt steering on at start (the editor's
 *                             TILT button switches it; the choice is saved)
 *   OT_TOUCH_EASY=0           1: easy mode on at start (the editor's EASY
 *                             button switches it; the choice is saved)
 *
 * Easy mode (off by default, for players new to touch games):
 * the race controls (not the grab pad) are 15% bigger; any grab button (or the pad's middle)
 * gives a grab, a different one each press, so mashing the pad does tricks;
 * in a jump's air, flips need about half the push (stick Y is lifted past
 * the game's dead zone like X). Boost stays manual: it spends the meter the
 * Uber needs.
 *
 * Tilt steering (off by default): turn the phone like a steering wheel to
 * steer left and right, in a race. It centres on however you hold the phone
 * when a race starts (and when it is switched on); a thumb on the stick
 * always wins over it. Up/down (tuck, brake) and the tricks stay on the
 * stick. ot_phone.c reads the phone's accelerometer.
 */
#if defined(__ANDROID__) && defined(OT_PHONE)
#include <windows.h>
#include <xinput.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#ifdef __ANDROID__
#include <unistd.h>          /* fsync (layout_save) */
#endif
#include "ot_touch.h"
#include "ot_tablet.h"
#include "ot_tapmenu.h"     /* menus by tapping (ot_tapmenu.c) */
#include "ot_guide.h"       /* the controls guide (ot_guide.c), off unless OT_TOUCH_GUIDE */
#else
/* also compiled on the PC by port/android/tests (no SDL there) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "ot_touch.h"
#include "ot_tablet.h"
#endif

#ifndef XINPUT_GAMEPAD_DPAD_UP
#define XINPUT_GAMEPAD_DPAD_UP        0x0001
#define XINPUT_GAMEPAD_DPAD_DOWN      0x0002
#define XINPUT_GAMEPAD_DPAD_LEFT      0x0004
#define XINPUT_GAMEPAD_DPAD_RIGHT     0x0008
#define XINPUT_GAMEPAD_START          0x0010
#define XINPUT_GAMEPAD_BACK           0x0020
#define XINPUT_GAMEPAD_LEFT_THUMB     0x0040
#define XINPUT_GAMEPAD_RIGHT_THUMB    0x0080
#define XINPUT_GAMEPAD_LEFT_SHOULDER  0x0100
#define XINPUT_GAMEPAD_RIGHT_SHOULDER 0x0200
#define XINPUT_GAMEPAD_A              0x1000
#define XINPUT_GAMEPAD_B              0x2000
#define XINPUT_GAMEPAD_X              0x4000
#define XINPUT_GAMEPAD_Y              0x8000
#endif

/* ── Platform bits (a lock, a clock) ─────────────────────────────────── */
#if defined(__ANDROID__) && defined(OT_PHONE)
static SDL_SpinLock s_lk;
#define LOCK()   SDL_AtomicLock(&s_lk)
#define UNLOCK() SDL_AtomicUnlock(&s_lk)
static uint32_t now_ms(void) { return SDL_GetTicks(); }
#else
#define LOCK()   ((void)0)
#define UNLOCK() ((void)0)
uint32_t ot_touch_test_now;                     /* the tests' clock */
int ot_touch_test_ready;                        /* the tests' ot_tapmenu_screen_ready */
int ot_touch_test_on_item;                      /* the tests' ot_tapmenu_on_item */
int ot_touch_test_taps, ot_touch_test_dropped;  /* menu taps passed on / dropped near a control */
static uint32_t now_ms(void) { return ot_touch_test_now; }
void ot_phone_haptic(int kind);
#endif

static const char *const k_name[TC_COUNT] = {
    "STICK", "DPAD", "CROSS", "CIRCLE", "SQUARE", "TRIANGLE",
    "L1", "R1", "L2", "R2", "START", "SELECT", "BACK", "EDIT",
};
static const char *const k_lname[TL_COUNT] = { "race", "menu" };

/* ── Default layouts (units: the screen's height; y up from the bottom) ──
 * Race: thumbs rest low in the corners; the grab pad sits above Jump and
 * Boost in the right thumb's arc; nothing in the top quarter, where the
 * game's HUD is (place and time top left, score and Tricky gauge right),
 * nor at the very edges (the HUD's columns, the camera hole, the system's
 * edge swipes). See TOUCH-CONTROLS.md for the measurements. */
static const OtPlace k_def[TL_COUNT][TC_COUNT] = {
    [TL_RACE] = {
        [TC_STICK]    = { 1, TA_LEFT,   0.34f, 0.32f, 0.150f },
        [TC_DPAD]     = { 0, TA_LEFT,   0.34f, 0.32f, 0.150f },
        [TC_CROSS]    = { 1, TA_RIGHT,  0.30f, 0.17f, 0.105f },
        [TC_SQUARE]   = { 1, TA_RIGHT,  0.52f, 0.12f, 0.080f },
        [TC_CIRCLE]   = { 1, TA_RIGHT,  0.08f, 0.08f, 0.055f },
        [TC_TRIANGLE] = { 1, TA_RIGHT,  0.66f, 0.27f, 0.055f },
        [TC_L1]       = { 1, TA_RIGHT,  0.46f, 0.57f, 0.072f },
        [TC_R1]       = { 1, TA_RIGHT,  0.30f, 0.57f, 0.072f },
        [TC_L2]       = { 1, TA_RIGHT,  0.46f, 0.41f, 0.072f },
        [TC_R2]       = { 1, TA_RIGHT,  0.30f, 0.41f, 0.072f },
        [TC_START]    = { 1, TA_CENTRE, 0.10f, 0.07f, 0.045f },
        [TC_SELECT]   = { 1, TA_CENTRE,-0.10f, 0.07f, 0.045f },
        [TC_BACK]     = { 0, TA_LEFT,   0.10f, 0.92f, 0.045f },
        [TC_EDIT]     = { 1, TA_CENTRE, 0.00f, 0.91f, 0.035f },
    },
    [TL_MENU] = {
        [TC_STICK]    = { 0, TA_LEFT,   0.30f, 0.32f, 0.150f },
        [TC_DPAD]     = { 1, TA_LEFT,   0.30f, 0.32f, 0.160f },
        [TC_CROSS]    = { 1, TA_RIGHT,  0.27f, 0.18f, 0.070f },
        [TC_CIRCLE]   = { 1, TA_RIGHT,  0.13f, 0.32f, 0.070f },
        [TC_SQUARE]   = { 1, TA_RIGHT,  0.41f, 0.32f, 0.070f },
        [TC_TRIANGLE] = { 1, TA_RIGHT,  0.27f, 0.46f, 0.070f },
        [TC_L1]       = { 1, TA_LEFT,   0.12f, 0.68f, 0.060f },
        [TC_L2]       = { 1, TA_LEFT,   0.12f, 0.84f, 0.060f },
        [TC_R1]       = { 1, TA_RIGHT,  0.12f, 0.68f, 0.060f },
        [TC_R2]       = { 1, TA_RIGHT,  0.12f, 0.84f, 0.060f },
        [TC_START]    = { 1, TA_RIGHT,  0.12f, 0.53f, 0.045f },
        [TC_SELECT]   = { 1, TA_LEFT,   0.12f, 0.53f, 0.045f },
        [TC_BACK]     = { 1, TA_LEFT,   0.10f, 0.92f, 0.045f },
        [TC_EDIT]     = { 1, TA_LEFT,   0.32f, 0.93f, 0.035f },
    },
};

/* ── State ──────────────────────────────────────────────────────────── */
enum { F_NONE, F_CTL, F_CHORD, F_STICK, F_DPAD, F_SHOVE, F_EDIT, F_EDBTN, F_REVEAL,
       F_STALE };   /* down on the screen before this one: nothing until lifted */
#define MAXF 10
#define CHORD_MASK ((1u << TC_SQUARE) | (1u << TC_L1) | (1u << TC_R1) | (1u << TC_L2) | (1u << TC_R2))
#define IS_GRAB(c) ((c) >= TC_L1 && (c) <= TC_R2)
#define GRAB_MASK ((1u << TC_L1) | (1u << TC_R1) | (1u << TC_L2) | (1u << TC_R2))

typedef struct {
    int used;
    long long id;
    int kind, ctl;
    unsigned chord;             /* F_CHORD: the controls held */
    float x, y, x0, y0;         /* pixels */
    uint32_t t0;
    int cancel;                 /* Cross: dragged away */
    int fired;                  /* shove sent */
    float tx, ty;               /* F_CHORD: the highest point since it landed (flick-down Uber) */
    int seen;                   /* it was in a pad the game read */
    uint32_t seen_t, seen_f, seen_r;    /* the first read that had it: time, frame, read number */
    uint16_t rd_buttons;        /* what of it the reads had: buttons, triggers */
    uint8_t rd_lt, rd_rt;
} Finger;

static OtPlace s_place[TL_COUNT][TC_COUNT];
static Finger  s_f[MAXF];
static int     s_w = 1280, s_h = 720, s_il, s_it, s_ir, s_ib;
static int     s_mode = 1;      /* OT_TOUCH: 0 off, 1 auto, 2 on */
static int     s_hidden, s_reveal;
static int     s_layout = TL_MENU;
static int     s_ground;
static int     s_editing, s_sel = -1;
static float   s_opacity = 0.5f, s_dead = 0.12f, s_rumble = 0.6f;
/* The game reads |axis| < 0.3805 as 0 (Input_ReadAnalogMask 0x0A8550,
 * docs/re/notes/crouch-steer.md). A touch stick has no spring and a short
 * ring: with that dead zone after its own, the thumb had to cross about 46%
 * of the ring before the rider turned, then the turn jumped in. X (steering)
 * now starts just past the game's dead zone (OT_TOUCH_GAME_DEADZONE, 0 = as
 * before), with its own small dead zone. Y stays as it was, so the game's
 * 0.38 still filters a light forward lean: thumbs rest forward while riding,
 * and a lifted Y flipped riders tossed up by a bump into a crash. Flips take a firm push, as on a pad. */
static float   s_game_dead = 0.3805f, s_axis_dead = 0.15f;
/* The bump latch (docs/re/notes/liftoff-crash.md). In the air
 * the game flips at 360°/s as soon as stick Y passes 0.5, with no airtime
 * threshold, and a flip past 40° does not unwind. A thumb resting forward
 * when a bump throws the rider up therefore lands a half flip: a crash.
 * When an air begins without a jump (event 13, or 16 straight from riding
 * or landing), stick Y is ignored until the thumb comes back near the
 * centre once, or for 500 ms (30 ticks) at most, so a real drop can still
 * flip. Spins and the grabs stay live. OT_TOUCH_AIR_LATCH=0 turns it off. */
static int      s_latch_on = 1, s_latch, s_latch_used, s_ev_prev = -1;
static uint32_t s_latch_until;
static int     s_haptics = 1, s_stick_dpad = 1, s_stick_float = 1;
static int     s_easy;                   /* easy mode (OT_TOUCH_EASY, the editor's EASY) */
static unsigned s_easy_n;                /* easy mode: the next grab in k_easy_grab */
#define EASY_SCALE 1.15f
static float   s_sbx, s_sby;    /* the floating stick's base while held */
static uint32_t s_l3_cross;
/* Presses the port makes itself for a set time (Back: Start or Circle; a tap
 * on a video: Start; the stick's click: L3; a quick swipe: the shove). Timed
 * from the first read that has them, not from the touch, so a slow frame
 * (an emulator at 3 fps reads every 300 ms) can't let one start and end
 * between two reads; at 60 fps that is one frame later at most, the same
 * length. Dropped if nobody reads it within PULSE_DROP_MS. */
typedef struct { uint32_t armed, first, len; } Pulse;
#define PULSE_DROP_MS 1000u
static Pulse s_l3_p, s_start_p, s_shove_p;
static void pulse_arm(Pulse *p, uint32_t now, uint32_t len)
{
    p->armed = now ? now : 1;
    p->first = 0;
    p->len = len;
}
static int pulse_on(Pulse *p, uint32_t t)
{
    if (!p->armed) return 0;
    if (!p->first) {
        if (t - p->armed > PULSE_DROP_MS) { p->armed = 0; return 0; }   /* nobody read it */
        p->first = t ? t : 1;
    }
    if (t - p->first < p->len) return 1;
    p->armed = 0;
    return 0;
}
/* The menus' BACK button: one press of Circle when the finger lifts, held
 * for at least 6 pad reads, 250 ms and 4 shown frames (the same minimums as
 * a menu tap's press in ot_tapmenu.c), so the game sees it at any frame rate.
 * Holding Circle only while the finger was down was missed by menu screens. */
static uint32_t s_back_t, s_back_f, s_back_polls, s_back_on, s_frames;
static int16_t s_shove_x, s_shove_y;
/* A press the game never read (a finger down and up between two reads, or
 * a chord that gained a button after the last read, the flick of an Uber):
 * kept from the first read after the lift for QUICK_MS, so it still reaches
 * the game, a chord's buttons all at once. Dropped if nobody reads it within
 * QUICK_DROP_MS. Presses the game did read end at the lift, as before.
 * Two of them whose fingers were down together are one press; one that began
 * after the other's lift waits its turn, so L1 then R1 is never both. */
#define QUICK_MS 50
#define QUICK_DROP_MS 500
#define QUICK_MAX 4
/* In a menu a press lasts at least MENU_READS reads, MENU_MS and MENU_FRAMES
 * shown frames from the first read that had it (the BACK button's minimums,
 * and a menu tap's in ot_tapmenu.c): menu screens miss a press shorter than
 * that, also at full speed. A press held longer ends at the lift as before.
 * Menus only: in a race a quick press stays QUICK_MS. */
#define MENU_READS  6u
#define MENU_MS     250u
#define MENU_FRAMES 4u
static uint32_t s_reads;                 /* pad reads so far */
/* One press the port makes, held until the game must have taken it: pause in a
 * race (the PAUSE button, the phone's Back: Start) and the phone's Back in a
 * menu (Circle). The game keeps its last 8 pad reads (0.13 s) and drops the
 * older ones when a frame takes longer, so a press that ended during a slow
 * frame did nothing. Held for HOLD_READS reads, `ms` and HOLD_FRAMES shown
 * frames from the first read that had it. It is one press without a gap, and
 * the game acts on a new press only. */
#define HOLD_READS    3u
#define HOLD_FRAMES   4u
#define HOLD_MAX_MS   8000u              /* never longer than this */
#define PAUSE_MS      100u
#define PAUSE_WAIT_MS 3000u              /* nobody read it for this long: dropped */
#define BACK_MS       120u
#define BACK_WAIT_MS  1000u
typedef struct { int on, seen; uint32_t t, f, r; } Hold;
static Hold s_pause_h, s_circle_h;
static int  s_paused;                    /* the race's pause menu or a replay's is up */
static int hold_now(Hold *h, uint32_t t, uint32_t ms, uint32_t wait)
{
    if (!h->on) return 0;
    if (!h->seen) {
        if (t - h->t > wait) { h->on = 0; return 0; }
        h->seen = 1; h->t = t; h->f = s_frames; h->r = s_reads;
        return 1;
    }
    if (t - h->t < HOLD_MAX_MS &&
        (s_reads - h->r < HOLD_READS || t - h->t < ms || s_frames - h->f < HOLD_FRAMES)) return 1;
    h->on = 0;
    return 0;
}
/* f: the finger whose press goes on, or NULL (Back) */
static void hold_arm(Hold *h, uint32_t now, const Finger *f)
{
    if (h->on) { if (!h->seen) h->t = now; return; }    /* still the same press */
    h->on = 1;
    h->seen = f && f->seen;
    h->t = h->seen ? f->seen_t : now;
    h->f = h->seen ? f->seen_f : 0;
    h->r = h->seen ? f->seen_r : 0;
}
/* Start in a race: over at once when a menu is up (Start there is "yes"). */
static int pause_now(uint32_t t)
{
    if (s_paused) s_pause_h.on = 0;
    return hold_now(&s_pause_h, t, PAUSE_MS, PAUSE_WAIT_MS);
}
static int circle_now(uint32_t t) { return hold_now(&s_circle_h, t, BACK_MS, BACK_WAIT_MS); }
typedef struct {
    uint32_t lift;                       /* when it was stored, or its turn came */
    uint32_t up;                         /* the last lift of its fingers */
    uint32_t first;                      /* the first read that had it, 0 none yet */
    uint16_t buttons;
    uint8_t  lt, rt;
    int      layout;                     /* the screen it was for: dropped on another */
    int      menu;                       /* a menu's: the menu minimums, not QUICK_MS */
    uint32_t first_f, first_r;           /* the frame and read number of `first` */
} Quick;
static Quick s_quick[QUICK_MAX];         /* oldest first */
static int   s_quick_n;
static void quick_pop(void)
{
    memmove(&s_quick[0], &s_quick[1], sizeof s_quick[0] * (QUICK_MAX - 1));
    s_quick_n--;
}
/* f: the finger, already read (its first read starts the menu minimums), or NULL */
static void quick_add(const OtTouchPad *q, uint32_t down, uint32_t now, int layout, const Finger *f)
{
    Quick *k = s_quick_n ? &s_quick[s_quick_n - 1] : NULL;
    if (!k || k->layout != layout || ((int32_t)(down - k->up) >= 0 && s_quick_n < QUICK_MAX)) {
        if (s_quick_n == QUICK_MAX) quick_pop();
        k = &s_quick[s_quick_n++];
        memset(k, 0, sizeof *k);
        k->layout = layout;
    }
    k->buttons |= q->buttons;
    if (q->lt > k->lt) k->lt = q->lt;
    if (q->rt > k->rt) k->rt = q->rt;
    k->first = 0;
    k->lift = k->up = now;
    k->menu = layout == TL_MENU;
    if (f && f->seen) { k->first = f->seen_t ? f->seen_t : 1; k->first_f = f->seen_f; k->first_r = f->seen_r; }
}
/* Still within its time, once read. */
static int quick_still(const Quick *k, uint32_t t)
{
    if (k->menu) return s_reads - k->first_r < MENU_READS || t - k->first < MENU_MS || s_frames - k->first_f < MENU_FRAMES;
    return t - k->first < QUICK_MS;
}
/* A finger in a menu that the game read, but not yet for the menu minimums. */
static int menu_short(const Finger *f, uint32_t t)
{
    return f->seen && (s_reads - f->seen_r < MENU_READS || t - f->seen_t < MENU_MS || s_frames - f->seen_f < MENU_FRAMES);
}
/* The press whose turn it is at this read, or NULL. */
static const Quick *quick_now(uint32_t t, int layout)
{
    while (s_quick_n) {
        Quick *k = &s_quick[0];
        int read = k->first != 0;
        if (k->layout == layout && (read ? quick_still(k, t) : t - k->lift <= QUICK_DROP_MS)) {
            if (!read) { k->first = t ? t : 1; k->first_f = s_frames; k->first_r = s_reads; }
            return k;
        }
        {
            Quick was = *k;
            quick_pop();
            if (read && s_quick_n) {
                k = &s_quick[0];
                k->lift = t;                    /* it waited for this one: its time starts now */
                if (k->layout == layout && ((k->buttons & was.buttons) || (k->lt && was.lt) || (k->rt && was.rt)))
                    return NULL;                /* the same button again: one read with it up */
            }
        }
    }
    return NULL;
}
static char    s_file[1100];
static char    s_msg[64];
static int     s_tilt_on, s_tilt_have, s_tilt_recenter = 1;
static float   s_tilt_neutral, s_tilt_val;
static int     s_labels;                 /* the buttons' names: 0 PlayStation, 1 Xbox, 2 GameCube */
static const char *const k_labels[3] = { "ps", "xbox", "gc" };
static int labels_parse(const char *s, int fallback)
{
    if (!s || !*s) return fallback;
    if (!strcmp(s, "ps") || !strcmp(s, "playstation")) return 0;
    if (!strcmp(s, "xbox")) return 1;
    if (!strcmp(s, "gc") || !strcmp(s, "gamecube")) return 2;
    return fallback;
}
static uint32_t s_video_last;            /* a movie frame was shown at this time */
#define VIDEO_ON(t) (s_video_last && (uint32_t)((t) - s_video_last) < 500u)
static uint32_t s_msg_until;

/* ── Geometry ───────────────────────────────────────────────────────── */
static float U(void) { return (float)s_h; }

static void ctl_px(int lay, int c, float *x, float *y, float *r)
{
    const OtPlace *p = &s_place[lay][c];
    float u = U(), x0 = (float)s_il, x1 = (float)(s_w - s_ir);
    if (p->ax == TA_LEFT) *x = x0 + p->ox * u;
    else if (p->ax == TA_RIGHT) *x = x1 - p->ox * u;
    else *x = 0.5f * (float)s_w + p->ox * u;
    *y = (float)(s_h - s_ib) - p->oy * u;
    /* easy: bigger, but the grab pad keeps its size (its buttons sit close;
     * in easy mode any of them gives a grab anyway) */
    *r = p->r * u * (s_easy && lay == TL_RACE && !IS_GRAB(c) ? EASY_SCALE : 1.0f);
}

static float dist(float ax, float ay, float bx, float by)
{
    return sqrtf((ax - bx) * (ax - bx) + (ay - by) * (ay - by));
}

/* OT_TOUCH_MENU_BUTTONS=auto: on a menu screen that taps fully handle
 * (ot_tapmenu_screen_ready), only BACK and EDIT are shown; elsewhere all
 * the buttons, and no BACK. "on" (the default): the buttons always. */
static int s_menu_auto;
static int menu_bare(void)
{
#if defined(__ANDROID__) && defined(OT_PHONE)
    return s_menu_auto && s_layout == TL_MENU && !s_editing && ot_tapmenu_screen_ready();
#else
    return s_menu_auto && s_layout == TL_MENU && !s_editing && ot_touch_test_ready;
#endif
}
static int shown(int c)
{
    if (c == TC_BACK) return menu_bare() && s_place[s_layout][c].on
#if defined(__ANDROID__) && defined(OT_PHONE)
                             && ot_tapmenu_screen_has_back()
#endif
                             ;
    if (menu_bare()) return c == TC_EDIT;
    return s_place[s_layout][c].on;
}

static int visible_locked(void)
{
    if (s_mode == 0) return 0;
    if (s_mode == 2) return 1;
    return !s_hidden || s_reveal;
}

/* ── Settings and the layout file ───────────────────────────────────── */
static float envf(const char *k, float d, float lo, float hi)
{
    const char *e = getenv(k);
    float v = e && *e ? (float)atof(e) : d;
    return v < lo ? lo : v > hi ? hi : v;
}

static void layout_reset(int lay)
{
    /* a tablet's own defaults (ot_tablet.c, OT_FORM=tablet); NULL on a phone */
    const OtPlace *t = ot_tablet_layout(lay);
    memcpy(s_place[lay], t ? t : k_def[lay], sizeof s_place[lay]);
}

static void layout_save(void)
{
    FILE *f;
    int l, c;
    char tmp[sizeof s_file + 8];
    if (!s_file[0]) return;
    /* Written beside the old file and renamed over it: killed or out of battery while
     * writing leaves the old layout or the new one, never an empty file. */
    snprintf(tmp, sizeof tmp, "%s.new", s_file);
    if (!(f = fopen(tmp, "w"))) return;
    fprintf(f, "# OpenTricky touch layout (the in-game editor writes it; delete it for the defaults)\n");
    fprintf(f, "opacity %.2f\nstick %s\ntilt %s\nbuttons %s\neasy %s\n", s_opacity, s_stick_float ? "float" : "fixed",
            s_tilt_on ? "on" : "off", k_labels[s_labels], s_easy ? "on" : "off");
    for (l = 0; l < TL_COUNT; l++)
        for (c = 0; c < TC_COUNT; c++) {
            const OtPlace *p = &s_place[l][c];
            fprintf(f, "%s %s %d %d %.4f %.4f %.4f\n", k_lname[l], k_name[c], p->on, p->ax, p->ox, p->oy, p->r);
        }
    if (fflush(f) != 0 || ferror(f)) { fclose(f); remove(tmp); return; }
#ifdef __ANDROID__
    fsync(fileno(f));                       /* on the disk before it replaces the old one */
#endif
    if (fclose(f) != 0) { remove(tmp); return; }
#ifdef _WIN32
    remove(s_file);                         /* host tests: rename does not replace there */
#endif
    if (rename(tmp, s_file) != 0) remove(tmp);
}

static void layout_load(void)
{
    FILE *f;
    char line[256], a[32], b[32];
    int on, ax, l, c;
    float ox, oy, r, v;
    if (!s_file[0] || !(f = fopen(s_file, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "opacity %f", &v) == 1) { s_opacity = v < 0.1f ? 0.1f : v > 1.0f ? 1.0f : v; continue; }
        if (sscanf(line, "stick %31s", a) == 1) { s_stick_float = strcmp(a, "fixed") != 0; continue; }
        if (sscanf(line, "tilt %31s", a) == 1) { s_tilt_on = !strcmp(a, "on"); continue; }
        if (sscanf(line, "buttons %31s", a) == 1) { s_labels = labels_parse(a, s_labels); continue; }
        if (sscanf(line, "easy %31s", a) == 1) { s_easy = !strcmp(a, "on"); continue; }
        if (sscanf(line, "%31s %31s %d %d %f %f %f", a, b, &on, &ax, &ox, &oy, &r) != 7) continue;
        for (l = 0; l < TL_COUNT && strcmp(a, k_lname[l]); l++) {}
        for (c = 0; c < TC_COUNT && strcmp(b, k_name[c]); c++) {}
        if (l == TL_COUNT || c == TC_COUNT || ax < 0 || ax > 2 || r < 0.02f || r > 0.4f) continue;
        if (c == TC_EDIT) on = 1;                       /* the way back into the editor stays */
        s_place[l][c].on = (uint8_t)(on != 0);
        s_place[l][c].ax = (uint8_t)ax;
        s_place[l][c].ox = ox;
        s_place[l][c].oy = oy;
        s_place[l][c].r = r;
    }
    fclose(f);
}

void ot_touch_init(const char *base_dir)
{
    const char *e = getenv("OT_TOUCH");
    int l;
    for (l = 0; l < TL_COUNT; l++) layout_reset(l);
    s_mode = !e || !*e || !strcmp(e, "auto") ? 1 : (!strcmp(e, "off") || !strcmp(e, "0")) ? 0 : 2;
    s_opacity = envf("OT_TOUCH_OPACITY", 0.5f, 0.1f, 1.0f);
    s_haptics = envf("OT_TOUCH_HAPTICS", 1.0f, 0.0f, 1.0f) != 0.0f;
    s_rumble = envf("OT_TOUCH_RUMBLE", 0.6f, 0.0f, 1.0f);
    s_dead = envf("OT_TOUCH_DEADZONE", 0.12f, 0.0f, 0.6f);
    s_game_dead = envf("OT_TOUCH_GAME_DEADZONE", 0.3805f, 0.0f, 0.9f);
    s_stick_dpad = envf("OT_TOUCH_STICK_DPAD", 1.0f, 0.0f, 1.0f) != 0.0f;
    s_latch_on = envf("OT_TOUCH_AIR_LATCH", 1.0f, 0.0f, 1.0f) != 0.0f;
    s_tilt_on = envf("OT_TOUCH_TILT", 0.0f, 0.0f, 1.0f) != 0.0f;
    s_easy = envf("OT_TOUCH_EASY", 0.0f, 0.0f, 1.0f) != 0.0f;
    s_labels = labels_parse(getenv("OT_TOUCH_BUTTONS"), 0);
    e = getenv("OT_TOUCH_MENU_BUTTONS");
    s_menu_auto = e && !strcmp(e, "auto");
    if (base_dir) snprintf(s_file, sizeof s_file, "%s/touch_layout.txt", base_dir);
    layout_load();
    printf("[touch] mode %s, opacity %.2f, haptics %d, rumble %.2f, stick %s, tilt %s, easy %s, layout file %s\n",
           s_mode == 0 ? "off" : s_mode == 1 ? "auto" : "on", s_opacity, s_haptics, s_rumble,
           s_stick_float ? "floating" : "fixed", s_tilt_on ? "on" : "off", s_easy ? "on" : "off", s_file);
}

void ot_touch_screen(int w, int h, int il, int it, int ir, int ib)
{
    if (w <= 0 || h <= 0) return;
#if defined(__ANDROID__) && defined(OT_PHONE)
    ot_tapmenu_frame();                 /* menu taps count frames (ot_tapmenu.c) */
#endif
    LOCK();
    s_frames++;
    s_w = w; s_h = h;
    s_il = il < 0 ? 0 : il; s_it = it < 0 ? 0 : it;
    s_ir = ir < 0 ? 0 : ir; s_ib = ib < 0 ? 0 : ib;
    UNLOCK();
}

float ot_touch_rumble_scale(void) { return s_rumble; }

/* ── The editor's own buttons (top centre) ──────────────────────────── */
enum { ED_SMALLER, ED_BIGGER, ED_FADER, ED_BOLDER, ED_STICK, ED_TILT, ED_EASY, ED_LABELS, ED_HIDE, ED_RESET, ED_DONE, ED_COUNT };
static const char *ed_label(int i)
{
    switch (i) {
    case ED_SMALLER: return "SIZE -";
    case ED_BIGGER:  return "SIZE +";
    case ED_FADER:   return "FADE -";
    case ED_BOLDER:  return "FADE +";
    case ED_STICK:   return s_stick_float ? "STICK FLOAT" : "STICK FIXED";
    case ED_TILT:    return s_tilt_on ? "TILT ON" : "TILT OFF";
    case ED_EASY:    return s_easy ? "EASY ON" : "EASY OFF";
    case ED_LABELS:  return s_labels == 1 ? "XBOX NAMES" : s_labels == 2 ? "GC NAMES" : "PS NAMES";
    case ED_HIDE:    return "HIDE/SHOW";
    case ED_RESET:   return "RESET";
    default:         return "DONE";
    }
}

/* The editor's buttons in rows, so every label has room: 6 a row on a
 * screen held sideways (two rows), 4 on one held upright (three rows). The
 * last row is centred. */
static void ed_rect(int i, float *x, float *y, float *w, float *h)
{
    float u = U(), bw = 0.30f * u, gap = 0.02f * u, total;
    float pw = (float)(s_w - s_il - s_ir);
    int cols = s_w >= s_h ? 6 : 4;
    int row = i / cols, col = i % cols, rows = (ED_COUNT + cols - 1) / cols;
    int n = row == rows - 1 ? ED_COUNT - row * cols : cols;
    total = cols * bw + (cols - 1) * gap;
    if (total > pw * 0.96f) bw = (pw * 0.96f - (cols - 1) * gap) / cols;
    *w = bw;
    *h = 0.10f * u;
    if (*h > 0.6f * bw) *h = 0.6f * bw;             /* upright: no tall square buttons */
    *x = (float)s_il + 0.5f * (pw - (n * bw + (n - 1) * gap)) + (float)col * (bw + gap);
    *y = (float)s_it + 0.16f * u + (float)row * (*h + gap);
}

/* A label's cap height in a box w x h: 0.32 h, smaller where the text
 * (6 px cells of h/7, ot_touch_draw.c) would be wider than 0.92 w. */
float ot_touch_label_h(float w, float h, const char *s)
{
    float th = 0.32f * h, n = s ? (float)strlen(s) : 0.0f;
    if (n > 0.0f && 0.92f * w * 7.0f / (6.0f * n) < th) th = 0.92f * w * 7.0f / (6.0f * n);
    return th;
}

static void say(const char *m) { snprintf(s_msg, sizeof s_msg, "%s", m); s_msg_until = now_ms() + 2500; }

/* returns a haptic to play, -1 none */
static int ed_press(int i)
{
    int c, from = s_sel >= 0 ? s_sel : 0, to = s_sel >= 0 ? s_sel + 1 : TC_COUNT;
    switch (i) {
    case ED_SMALLER: case ED_BIGGER:
        for (c = from; c < to; c++) {
            float r = s_place[s_layout][c].r * (i == ED_BIGGER ? 1.1f : 1.0f / 1.1f);
            /* never under ~48 dp's worth (0.045 of the height), nor huge */
            s_place[s_layout][c].r = r < 0.035f ? 0.035f : r > 0.30f ? 0.30f : r;
        }
        say(s_sel >= 0 ? "size: this control" : "size: every control");
        break;
    case ED_FADER:  s_opacity = s_opacity - 0.1f < 0.1f ? 0.1f : s_opacity - 0.1f; say("fainter"); break;
    case ED_BOLDER: s_opacity = s_opacity + 0.1f > 1.0f ? 1.0f : s_opacity + 0.1f; say("bolder"); break;
    case ED_STICK:  s_stick_float = !s_stick_float;
        say(s_stick_float ? "stick: appears under your thumb" : "stick: stays where it is drawn");
        break;
    case ED_LABELS:
        s_labels = (s_labels + 1) % 3;
        say(s_labels == 1 ? "xbox names: A B X Y LB RB LT RT" : s_labels == 2 ? "gamecube names: A jump B boost" : "playstation names");
        break;
    case ED_TILT:
        s_tilt_on = !s_tilt_on;
        s_tilt_recenter = 1;
        say(s_tilt_on ? "tilt steers: it centres at each race start" : "tilt steering off");
        break;
    case ED_EASY:
        s_easy = !s_easy;
        say(s_easy ? "easy: big buttons, any grab tricks" : "easy mode off");
        break;
    case ED_HIDE:
        if (s_sel >= 0 && s_sel != TC_EDIT) {
            s_place[s_layout][s_sel].on = !s_place[s_layout][s_sel].on;
            say(s_place[s_layout][s_sel].on ? "shown" : "hidden (still here while editing)");
        } else say("choose a control first");
        break;
    case ED_RESET:  layout_reset(s_layout); s_sel = -1; say("this layout: back to the defaults"); break;
    default:
        s_editing = 0; s_sel = -1;
        layout_save();
        say("layout saved");
        return OT_HAPTIC_CLICK;
    }
    return OT_HAPTIC_TICK;
}

/* ── Fingers ────────────────────────────────────────────────────────── */
static Finger *finger(long long id, int make)
{
    int i;
    for (i = 0; i < MAXF; i++) if (s_f[i].used && s_f[i].id == id) return &s_f[i];
    if (!make) return NULL;
    for (i = 0; i < MAXF; i++) if (!s_f[i].used) { memset(&s_f[i], 0, sizeof s_f[i]); s_f[i].used = 1; s_f[i].id = id; return &s_f[i]; }
    return NULL;
}

/* The grab pad's middle: the mean of the four grab buttons. */
static void grab_centre(float *x, float *y, float *r)
{
    float sx = 0, sy = 0, sr = 0, cx, cy, cr;
    int c;
    for (c = TC_L1; c <= TC_R2; c++) { ctl_px(s_layout, c, &cx, &cy, &cr); sx += cx; sy += cy; sr += cr; }
    *x = sx / 4; *y = sy / 4; *r = sr / 4;
}

static int grabs_on(void)
{
    int c;
    for (c = TC_L1; c <= TC_R2; c++) if (!shown(c)) return 0;
    return 1;
}

/* Easy mode: each press on the grab pad is the next of these grabs, so a
 * player who just taps the pad sees different tricks. */
static const unsigned k_easy_grab[] = {
    1u << TC_L1, 1u << TC_R2, 1u << TC_R1, 1u << TC_L2,
    (1u << TC_L1) | (1u << TC_R1), (1u << TC_L2) | (1u << TC_R2),
    (1u << TC_L1) | (1u << TC_R2), (1u << TC_R1) | (1u << TC_L2),
};
static unsigned easy_grab(void)
{
    return k_easy_grab[s_easy_n++ % (sizeof k_easy_grab / sizeof k_easy_grab[0])];
}

static int on_item(float x, float y);
static void finger_pad(Finger *f, OtTouchPad *p);

/* What a finger landing at (x, y) takes; returns the haptic to play. */
static int finger_down(Finger *f, float x, float y)
{
    int c, best = -1;
    float bestd = 1e9f, cx, cy, r, menu_miss;
    f->x = f->x0 = x; f->y = f->y0 = y;
    f->t0 = now_ms();
    f->kind = F_NONE;
    f->seen = 0;
    f->rd_buttons = 0; f->rd_lt = f->rd_rt = 0;

    if (!visible_locked()) {                /* hidden (a controller): this touch shows them */
        if (s_mode == 1 && s_hidden) { s_reveal = 1; f->kind = F_REVEAL; say("touch controls back"); }
        return -1;
    }
    if (s_editing) {
        for (c = 0; c < ED_COUNT; c++) {
            float ex, ey, ew, eh;
            ed_rect(c, &ex, &ey, &ew, &eh);
            if (x >= ex && x <= ex + ew && y >= ey && y <= ey + eh) { f->kind = F_EDBTN; f->ctl = c; return -1; }
        }
        for (c = 0; c < TC_COUNT; c++) {
            float d;
            ctl_px(s_layout, c, &cx, &cy, &r);
            if (c == TC_STICK && !shown(c)) continue;
            if (c == TC_DPAD && !shown(c)) continue;
            if (c == TC_BACK && s_layout != TL_MENU) continue;
            d = dist(x, y, cx, cy) / (r > 1 ? r : 1);
            if (d < 1.2f && d < bestd) { bestd = d; best = c; }
        }
        s_sel = best;
        if (best >= 0) { f->kind = F_EDIT; f->ctl = best; say(k_name[best]); return OT_HAPTIC_TICK; }
        return -1;
    }
    /* the nearest button within a little more than its drawing; in the
     * menus a near miss is the button only where no menu item is under the
     * finger (on an item, only the button itself: near_control) */
    menu_miss = s_layout == TL_MENU ? (on_item(x, y) ? 1.0f : 1.45f) : 0.0f;
    for (c = TC_CROSS; c < TC_COUNT; c++) {
        float d;
        if (!shown(c)) continue;
        ctl_px(s_layout, c, &cx, &cy, &r);
        d = dist(x, y, cx, cy) / (r > 1 ? r : 1);
        /* In the menus a near miss is still the button: wide menus reach
         * under the controls, and a control matters more than the menu
         * item behind it (tested on a phone, 2026-12-19). */
        if (d < (s_layout == TL_MENU ? menu_miss : ((CHORD_MASK >> c) & 1u) ? 1.3f : 1.15f) && d < bestd) { bestd = d; best = c; }
    }
    /* the grab pad's middle and its seams */
    if (s_layout == TL_RACE && grabs_on()) {
        float gx, gy, gr;
        grab_centre(&gx, &gy, &gr);
        if (dist(x, y, gx, gy) < 0.45f * gr) {
            f->kind = F_CHORD;
            f->chord = s_easy ? easy_grab() : (1u << TC_L1) | (1u << TC_R1) | (1u << TC_L2) | (1u << TC_R2);
            f->tx = x; f->ty = y;
            return OT_HAPTIC_TICK;
        }
    }
    if (best >= 0) {
        if (best == TC_EDIT) { s_editing = 1; s_sel = -1; say("drag to move, buttons above to change"); return OT_HAPTIC_CLICK; }
        if ((CHORD_MASK >> best) & 1u) {
            f->kind = F_CHORD;
            f->chord = 1u << best;
            f->tx = x; f->ty = y;
            for (c = TC_SQUARE; c <= TC_R2; c++) {
                if (!((CHORD_MASK >> c) & 1u) || c == best || !shown(c)) continue;
                ctl_px(s_layout, c, &cx, &cy, &r);
                if (IS_GRAB(c) == IS_GRAB(best) && dist(x, y, cx, cy) < 1.35f * r) f->chord |= 1u << c;
            }
            if (s_easy && s_layout == TL_RACE && IS_GRAB(best)) f->chord = easy_grab();
            return OT_HAPTIC_TICK;
        }
        f->kind = F_CTL;
        f->ctl = best;
        return OT_HAPTIC_TICK;
    }
    /* the stick: anywhere in the left part (floating), or on it (fixed) */
    if (shown(TC_STICK)) {
        ctl_px(s_layout, TC_STICK, &cx, &cy, &r);
        if (s_stick_float ? (x < 0.42f * (float)s_w && y > (float)s_it + 0.22f * U())
                          : dist(x, y, cx, cy) < 1.5f * r) {
            /* One finger owns the stick. A second touch there (a palm on the
             * glass) is ignored once the first has steered; if the first
             * never moved, it was the palm, and this one takes over. */
            for (c = 0; c < MAXF; c++) {
                Finger *o = &s_f[c];
                if (o == f || !o->used || o->kind != F_STICK) continue;
                if (o->fired) return -1;
                o->kind = F_NONE;
            }
            f->kind = F_STICK;
            s_sbx = s_stick_float ? x : cx;
            s_sby = s_stick_float ? y : cy;
            /* not too near the edges: the whole ring stays on screen */
            if (s_sbx < (float)s_il + r) s_sbx = (float)s_il + r;
            if (s_sby > (float)(s_h - s_ib) - r) s_sby = (float)(s_h - s_ib) - r;
            return -1;
        }
    }
    if (shown(TC_DPAD)) {
        ctl_px(s_layout, TC_DPAD, &cx, &cy, &r);
        if (dist(x, y, cx, cy) < 1.35f * r) { f->kind = F_DPAD; return OT_HAPTIC_TICK; }
    }
    if (s_layout == TL_RACE && x > 0.5f * (float)s_w) { f->kind = F_SHOVE; return -1; }
    return -1;
}

static int finger_move(Finger *f, float x, float y)
{
    int c, hap = -1;
    float cx, cy, r;
    float dx = x - f->x, dy = y - f->y;
    f->x = x; f->y = y;
    switch (f->kind) {
    case F_EDIT: {
        OtPlace *p = &s_place[s_layout][f->ctl];
        float u = U();
        p->ox += (p->ax == TA_RIGHT ? -dx : dx) / u;
        p->oy -= dy / u;
        if (p->oy < 0.02f) p->oy = 0.02f;
        if (p->oy > 0.98f) p->oy = 0.98f;
        break;
    }
    case F_CTL:
        if (f->ctl == TC_CROSS) {
            int was = f->cancel;
            ctl_px(s_layout, TC_CROSS, &cx, &cy, &r);
            f->cancel = dist(x, y, cx, cy) > 2.2f * r;
            if (f->cancel && !was) hap = OT_HAPTIC_HEAVY;
        }
        break;
    case F_CHORD:
        for (c = TC_SQUARE; c <= TC_R2; c++) {
            if (!((CHORD_MASK >> c) & 1u) || (f->chord >> c) & 1u || !shown(c)) continue;
            ctl_px(s_layout, c, &cx, &cy, &r);
            if (dist(x, y, cx, cy) < r) { f->chord |= 1u << c; hap = OT_HAPTIC_TICK; }
        }
        /* Flick down for the Uber and the tweak: with grab(s) held, a short
         * stroke downward anywhere adds Boost, the way swipe typing reads a
         * stroke's shape rather than an exact landing. Boost sits apart from
         * the grab pad, and a thumb on the grabs could not reach it reliably
         * (found in play, 2026-12-19). */
        if (y < f->ty) { f->ty = y; f->tx = x; }
        if ((f->chord & GRAB_MASK) && !((f->chord >> TC_SQUARE) & 1u) && shown(TC_SQUARE) &&
            y - f->ty > 0.10f * U() && y - f->ty > 1.5f * fabsf(x - f->tx)) {
            f->chord |= 1u << TC_SQUARE;
            hap = OT_HAPTIC_CLICK;
        }
        break;
    case F_STICK:
        ctl_px(s_layout, TC_STICK, &cx, &cy, &r);
        if (dist(x, y, s_sbx, s_sby) > 0.25f * r) f->fired = 1;    /* it steers: see finger_down */
        if (s_stick_float) {                /* the base follows a thumb that goes too far */
            float d, k;
            ctl_px(s_layout, TC_STICK, &cx, &cy, &r);
            d = dist(x, y, s_sbx, s_sby);
            if (d > 1.25f * r) {
                k = (d - 1.25f * r) / d;
                s_sbx += (x - s_sbx) * k;
                s_sby += (y - s_sby) * k;
            }
        }
        break;
    case F_SHOVE:
        if (!f->fired && now_ms() - f->t0 < 300 && dist(x, y, f->x0, f->y0) > 0.07f * U()) {
            float ddx = x - f->x0, ddy = y - f->y0, l = sqrtf(ddx * ddx + ddy * ddy);
            f->fired = 1;
            s_shove_x = (int16_t)(32767.0f * ddx / l);
            s_shove_y = (int16_t)(-32767.0f * ddy / l);
            pulse_arm(&s_shove_p, now_ms(), 200);
            hap = OT_HAPTIC_TICK;
        }
        break;
    default:
        break;
    }
    return hap;
}

/* A menu item under (x, y) on the screen now (ot_tapmenu.c); the tests set it. */
static int on_item(float x, float y)
{
#if defined(__ANDROID__) && defined(OT_PHONE)
    return ot_tapmenu_on_item(x, y, s_w, s_h);
#else
    (void)x; (void)y;
    return ot_touch_test_on_item;
#endif
}

/* Near a control in the menus: a tap here is not passed to the menu item
 * behind it. Returns the control (TC_COUNT for the face diamond's middle),
 * or -1: the tap goes to the menu. On a control itself (1x its size) the
 * control always wins. Around it (a ring of 2x, 1.6x for the d-pad and the
 * stick, and the face diamond's middle) a menu item under the finger wins:
 * the jukebox list and wide menus reach under the controls, and the ring
 * dropped most of their taps (2026-12-19). */
static int near_control(float x, float y)
{
    int c, item;
    float cx, cy, r, fx = 0.0f, fy = 0.0f, fr = 0.0f;
    int faces = 0;
    for (c = 0; c < TC_COUNT; c++) {
        if (c == TC_EDIT || !shown(c)) continue;
        ctl_px(s_layout, c, &cx, &cy, &r);
        if (dist(x, y, cx, cy) < r) return c;
    }
    item = on_item(x, y);
    if (item) return -1;
    for (c = 0; c < TC_COUNT; c++) {
        if (c == TC_EDIT || !shown(c)) continue;
        ctl_px(s_layout, c, &cx, &cy, &r);
        if (dist(x, y, cx, cy) < ((c == TC_STICK || c == TC_DPAD) ? 1.6f : 2.0f) * r) return c;
        if (c >= TC_CROSS && c <= TC_TRIANGLE) { fx += cx; fy += cy; fr = r; faces++; }
    }
    if (faces == 4 && dist(x, y, fx / 4.0f, fy / 4.0f) < 2.6f * fr) return TC_COUNT;
    return -1;
}

static int finger_up(Finger *f, float x, float y)
{
    int hap = -1;
    if (f->kind == F_CTL && f->ctl == TC_CROSS && !s_editing) {
        /* where the thumb lifted decides, not its last move before that */
        float cx, cy, r;
        ctl_px(s_layout, TC_CROSS, &cx, &cy, &r);
        f->cancel = dist(x, y, cx, cy) > 2.2f * r;
    }
    if (f->kind == F_CTL && f->ctl == TC_START && s_layout == TL_RACE && !s_paused && !s_editing) {
        hold_arm(&s_pause_h, (uint32_t)now_ms(), f);
    } else if (!s_editing) {
        /* down and up between two reads, or a chord that gained a button
         * since the last read: keep it (a chord: all of it) for the next read.
         * A d-pad or button the game read is not sent again (a rolling lift
         * adds no direction). */
        OtTouchPad q;
        int keep;
        memset(&q, 0, sizeof q);
        finger_pad(f, &q);
        keep = !f->seen || (f->kind == F_CHORD && ((q.buttons & ~f->rd_buttons) || (q.lt && !f->rd_lt) ||
                                                   (q.rt && !f->rd_rt)));
        if (!keep && s_layout == TL_MENU && menu_short(f, (uint32_t)now_ms())) {
            /* a menu press the game read too briefly: the rest of it, only
             * what the reads had (a d-pad rolling as it lifts adds nothing) */
            OtTouchPad rd;
            memset(&rd, 0, sizeof rd);
            rd.buttons = (uint16_t)(q.buttons & f->rd_buttons);
            rd.lt = q.lt && f->rd_lt ? f->rd_lt : 0;
            rd.rt = q.rt && f->rd_rt ? f->rd_rt : 0;
            if (rd.buttons || rd.lt || rd.rt) quick_add(&rd, f->t0, now_ms(), s_layout, f);
        } else if (keep && (q.buttons || q.lt || q.rt)) quick_add(&q, f->t0, now_ms(), s_layout, NULL);
    }
    if (f->kind == F_EDBTN) {
        float ex, ey, ew, eh;
        ed_rect(f->ctl, &ex, &ey, &ew, &eh);
        if (f->x >= ex && f->x <= ex + ew && f->y >= ey && f->y <= ey + eh) hap = ed_press(f->ctl);
    } else if (f->kind == F_CTL && f->ctl == TC_CROSS) {
        if (f->cancel) {                    /* L3 while still crouched, then let go */
            pulse_arm(&s_l3_p, now_ms(), 150);
            s_l3_cross = 1;
            hap = OT_HAPTIC_HEAVY;
        } else if (now_ms() - f->t0 > 120) hap = OT_HAPTIC_CLICK;
    } else if (f->kind == F_CTL && f->ctl == TC_BACK && s_layout == TL_MENU && !s_editing) {
        s_back_on = 1; s_back_polls = 0; s_back_t = (uint32_t)now_ms(); s_back_f = s_frames;
    }
    /* a short tap on no control in the menus: the menu item under it; a
     * quick sideways swipe: a carousel step (ot_tapmenu.c,
     * docs/android/TAP-MENUS.md) */
    if (f->kind == F_NONE && s_layout == TL_MENU && !s_editing) {
        float dx = f->x - f->x0, dy = f->y - f->y0;
        long long held = now_ms() - f->t0;
        int tap = held < 600 && dist(f->x, f->y, f->x0, f->y0) < 0.05f * U();
        int nc = visible_locked() ? near_control(f->x0, f->y0) : -1;
        if (nc >= 0) {
            if (tap) printf("[touch] menu tap at %.0f,%.0f (%dx%d) dropped: near %s\n", f->x0, f->y0, s_w, s_h,
                            nc < TC_COUNT ? k_name[nc] : "the face buttons");
#if !(defined(__ANDROID__) && defined(OT_PHONE))
            if (tap) ot_touch_test_dropped++;
#endif
        } else if (tap) {
#if defined(__ANDROID__) && defined(OT_PHONE)
            ot_tapmenu_tap(f->x, f->y, s_w, s_h);
#else
            ot_touch_test_taps++;
#endif
        }
        /* a swipe is quick and long: a tap whose finger rolls a little on
         * the big Select Mode picture is not one (found in play, 2026-12-19) */
        else if (held < 500 && fabsf(dx) > 0.12f * U() && fabsf(dx) > 2.0f * fabsf(dy)) {
#if defined(__ANDROID__) && defined(OT_PHONE)
            ot_tapmenu_swipe(dx < 0.0f ? -1 : 1);   /* sideways: a carousel step */
#endif
        }
    }
    f->used = 0;
    return hap;
}

void ot_touch_finger(int down, int up, long long id, float nx, float ny)
{
    Finger *f;
    int hap = -1;
    float x, y;
#if defined(__ANDROID__) && defined(OT_PHONE)
    if (ot_guide_finger(down, up, id, nx, ny)) return;
#endif
    LOCK();
    if (id == -1) {                         /* everything up (the app left the screen) */
        memset(s_f, 0, sizeof s_f);
        s_quick_n = 0;
        s_l3_p.armed = s_start_p.armed = s_shove_p.armed = 0;
        s_back_on = 0; s_pause_h.on = s_circle_h.on = 0;     /* the menus' BACK, a race's PAUSE, Back */
        s_l3_cross = 0;
        UNLOCK();
        return;
    }
    if (VIDEO_ON(now_ms()) && s_mode != 0 && !s_editing) {
        /* a video: no controls on screen; a tap skips it (Start) */
        if (down) pulse_arm(&s_start_p, now_ms(), 150);
        UNLOCK();
        return;
    }
    x = nx * (float)s_w;
    y = ny * (float)s_h;
    f = finger(id, down);
    if (f) {
        if (down) hap = finger_down(f, x, y);
        else if (up) hap = finger_up(f, x, y);
        else hap = finger_move(f, x, y);
    }
    UNLOCK();
    if (hap >= 0 && s_haptics) ot_phone_haptic(hap);
}

/* In the pause menu the game takes Start as Cross, so also as "yes" to "Are
 * you sure?": Back must not send it there. */
void ot_touch_set_paused(int paused)
{
    LOCK();
    s_paused = paused;
    if (paused) s_pause_h.on = 0;
    UNLOCK();
}

void ot_touch_back(void)
{
#if defined(__ANDROID__) && defined(OT_PHONE)
    if (ot_guide_back()) return;
#endif
    LOCK();
    if (s_editing) { s_editing = 0; s_sel = -1; layout_save(); say("layout saved"); }
    else if (s_layout == TL_RACE && !s_paused) hold_arm(&s_pause_h, (uint32_t)now_ms(), NULL);    /* pause */
    else hold_arm(&s_circle_h, (uint32_t)now_ms(), NULL);     /* back out of a menu */
    UNLOCK();
}

void ot_touch_set_hidden(int hidden)
{
    LOCK();
    if (hidden && !s_hidden) s_reveal = 0;
    s_hidden = hidden;
    if (!visible_locked()) s_quick_n = 0;   /* called again and again: a press on shown controls stays */
    UNLOCK();
}

void ot_touch_set_context(int race, int on_ground)
{
    int lay = race ? TL_RACE : TL_MENU, i;
    LOCK();
    if (lay != s_layout && !s_editing) {
        s_layout = lay;
        s_quick_n = 0;                      /* a press for the screen before this one */
        s_pause_h.on = 0;
        if (lay == TL_RACE && s_circle_h.seen) s_circle_h.on = 0;   /* taken: not into the ride */
        s_l3_p.armed = s_start_p.armed = s_shove_p.armed = 0;   /* so are these; Back's Circle may be the change */
        s_l3_cross = 0;
        if (lay == TL_RACE) s_tilt_recenter = 1;    /* tilt: centred as you hold the phone now */
        for (i = 0; i < MAXF; i++)          /* what the fingers held belongs to the other layout */
            if (s_f[i].used && s_f[i].kind != F_REVEAL) s_f[i].kind = F_STALE;
    }
    s_ground = on_ground;
    UNLOCK();
}

void ot_touch_set_rider_event(int ev)
{
    int air = ev == 13 || ev == 16;
    LOCK();
    if (!air) s_latch = s_latch_used = 0;
    else if (s_latch_on && !s_latch_used &&
             (ev == 13 || s_ev_prev == 3 || s_ev_prev == 11 || s_ev_prev == 12)) {
        s_latch = s_latch_used = 1;       /* once per air: after the thumb centres, flips are yours */
        s_latch_until = now_ms() + 500;
    }
    s_ev_prev = ev;
    UNLOCK();
}

/* The phone's roll in degrees (turning it like a steering wheel, + to the
 * right), valid = 0 when there is no reading. */
void ot_touch_tilt(float deg, int valid)
{
    float d;
    LOCK();
    if (!valid) { s_tilt_have = 0; UNLOCK(); return; }
    if (s_tilt_recenter) { s_tilt_neutral = deg; s_tilt_recenter = 0; }
    d = deg - s_tilt_neutral;
    if (d > 180.0f) d -= 360.0f;
    if (d < -180.0f) d += 360.0f;
    /* 2.5 degrees of nothing, full lock at 25 degrees */
    if (fabsf(d) <= 2.5f) s_tilt_val = 0.0f;
    else s_tilt_val = (d > 0 ? d - 2.5f : d + 2.5f) / 22.5f;
    if (s_tilt_val > 1.0f) s_tilt_val = 1.0f;
    if (s_tilt_val < -1.0f) s_tilt_val = -1.0f;
    s_tilt_have = 1;
    UNLOCK();
}

int ot_touch_tilt_on(void) { return s_tilt_on; }

/* From the game's Options (extras.c): the same switch as the editor's TILT, kept in the same
 * layout file; 0 = not kept. Only the layout file's "tilt" line changes: with no file yet, one line is
 * written, so everything else keeps following the defaults and OT_TOUCH_*. */
int ot_touch_tilt_set(int on)
{
    char tmp[sizeof s_file + 8], line[256], a[32];
    FILE *in, *out;
    int done = 0, ok;
    LOCK();
    s_tilt_on = on != 0;
    s_tilt_recenter = 1;
    snprintf(tmp, sizeof tmp, "%s.new", s_file);
    if (!s_file[0] || !(out = fopen(tmp, "w"))) { UNLOCK(); return 0; }
    if ((in = fopen(s_file, "r")) != NULL) {
        while (fgets(line, sizeof line, in)) {
            if (sscanf(line, "tilt %31s", a) != 1) { fputs(line, out); continue; }
            if (!done) fprintf(out, "tilt %s\n", on ? "on" : "off");
            done = 1;
        }
        fclose(in);
    }
    if (!done) fprintf(out, "tilt %s\n", on ? "on" : "off");
    ok = fflush(out) == 0 && !ferror(out);
#ifdef __ANDROID__
    if (ok) fsync(fileno(out));
#endif
    if (fclose(out) != 0) ok = 0;
#ifdef _WIN32
    if (ok) remove(s_file);                 /* host tests: rename does not replace there */
#endif
    if (ok) ok = rename(tmp, s_file) == 0;
    if (!ok) remove(tmp);
    UNLOCK();
    return ok;
}

/* The title is playing a movie (ot_phone.c, once per shown movie frame). */
void ot_touch_video_frame(void)
{
    LOCK();
    if (!VIDEO_ON(now_ms())) {              /* fingers down before it start over */
        memset(s_f, 0, sizeof s_f);
        s_quick_n = 0;
    }
    s_video_last = now_ms();
    if (!s_video_last) s_video_last = 1;
    UNLOCK();
}

int ot_touch_active(void)
{
    int a;
    LOCK();
    a = visible_locked();
    UNLOCK();
    return a;
}

/* A controller was used: the touch controls hide again (OT_TOUCH=auto). */
void ot_touch_pad_used(void)
{
    LOCK();
    if (s_reveal && !s_editing) { s_reveal = 0; memset(s_f, 0, sizeof s_f); s_quick_n = 0; }
    UNLOCK();
}

/* ── The pad ────────────────────────────────────────────────────────── */
/* One axis past the game's dead zone: 0 inside s_axis_dead, then from just
 * past s_game_dead up to 1. */
static float lift(float a)
{
    float u = fabsf(a), v;
    v = u < s_axis_dead ? 0.0f
      : s_game_dead + 0.005f + (1.0f - s_game_dead - 0.005f) * (u - s_axis_dead) / (1.0f - s_axis_dead);
    if (v > 1.0f) v = 1.0f;
    return a < 0 ? -v : v;
}

/* lift_y: Y lifted too (easy mode, a jump's air: lighter flips) */
static void stick_value(float dx, float dy, float r, int16_t *ox, int16_t *oy, float *mag, int lift_y)
{
    float l = sqrtf(dx * dx + dy * dy), m = r > 1 ? l / r : 0, k;
    if (m > 1) m = 1;
    *mag = m;
    if (m <= s_dead || l < 1e-3f) { *ox = *oy = 0; return; }
    k = (m - s_dead) / (1 - s_dead);        /* radial, rescaled: no jump at the edge */
    if (s_game_dead > 0.0f) {
        *ox = (int16_t)(32767.0f * lift(k * dx / l));
        /* Y: the game's own dead zone guards flips */
        *oy = (int16_t)(-32767.0f * (lift_y ? lift(k * dy / l) : k * dy / l));
        return;
    }
    *ox = (int16_t)(32767.0f * k * dx / l);
    *oy = (int16_t)(-32767.0f * k * dy / l);
}

/* 8 directions from an angle: bits 1 up 2 down 4 left 8 right */
static int dir8(float dx, float dy)
{
    float a = atan2f(-dy, dx) * 57.29578f;   /* degrees, 0 right, 90 up */
    int s = (int)floorf((a + 22.5f + 360.0f) / 45.0f) % 8;
    static const int k[8] = { 8, 8 | 1, 1, 1 | 4, 4, 4 | 2, 2, 2 | 8 };
    return k[s];
}

static uint16_t dir_bits(int d)
{
    return (uint16_t)(((d & 1) ? XINPUT_GAMEPAD_DPAD_UP : 0) | ((d & 2) ? XINPUT_GAMEPAD_DPAD_DOWN : 0) |
                      ((d & 4) ? XINPUT_GAMEPAD_DPAD_LEFT : 0) | ((d & 8) ? XINPUT_GAMEPAD_DPAD_RIGHT : 0));
}

static uint16_t ctl_bit(int c, OtTouchPad *p)
{
    switch (c) {
    case TC_CROSS:    return XINPUT_GAMEPAD_A;
    case TC_CIRCLE:   return XINPUT_GAMEPAD_B;
    case TC_BACK:     return XINPUT_GAMEPAD_B;
    case TC_SQUARE:   return XINPUT_GAMEPAD_X;
    case TC_TRIANGLE: return XINPUT_GAMEPAD_Y;
    case TC_L1:       return XINPUT_GAMEPAD_LEFT_SHOULDER;  /* L1 = White (ctlscheme.h) */
    case TC_R1:       return XINPUT_GAMEPAD_RIGHT_SHOULDER; /* R1 = Black */
    case TC_L2:       p->lt = 255; return 0;
    case TC_R2:       p->rt = 255; return 0;
    case TC_START:    return XINPUT_GAMEPAD_START;
    case TC_SELECT:   return XINPUT_GAMEPAD_BACK;
    default:          return 0;
    }
}

static int dpad_of(Finger *f)
{
    float cx, cy, r;
    ctl_px(s_layout, TC_DPAD, &cx, &cy, &r);
    if (dist(f->x, f->y, cx, cy) < 0.22f * r) return 0;
    return dir8(f->x - cx, f->y - cy);
}

/* What finger f holds now, into p (buttons, triggers); not the stick. */
static void finger_pad(Finger *f, OtTouchPad *p)
{
    int c;
    switch (f->kind) {
    case F_CTL:
        if (f->ctl == TC_BACK && s_layout == TL_MENU) break;   /* pressed on lift-off */
        if (!(f->ctl == TC_CROSS && f->cancel)) p->buttons |= ctl_bit(f->ctl, p);
        else p->buttons |= XINPUT_GAMEPAD_A;    /* still crouched until released */
        break;
    case F_CHORD:
        for (c = TC_SQUARE; c <= TC_R2; c++) if ((f->chord >> c) & 1u) p->buttons |= ctl_bit(c, p);
        break;
    case F_DPAD:
        p->buttons |= dir_bits(dpad_of(f));
        break;
    default:
        break;
    }
}

int ot_touch_get_pad(OtTouchPad *p)
{
    int i;
    uint32_t t = now_ms();
    memset(p, 0, sizeof *p);
    LOCK();
    s_reads++;
    if (VIDEO_ON(t) && s_mode != 0) {
        int on = pulse_on(&s_start_p, t);
        if (on) p->buttons = XINPUT_GAMEPAD_START;
        UNLOCK();
        return on;
    }
    if (!visible_locked()) {
        /* hidden (a controller plays): the phone's Back still pauses or backs
         * out; only that, and it does not bring the controls back */
        if (pulse_on(&s_start_p, t) | pause_now(t)) p->buttons |= XINPUT_GAMEPAD_START;
        if (circle_now(t)) p->buttons |= XINPUT_GAMEPAD_B;
        UNLOCK();
        return p->buttons != 0;
    }
    if (!s_editing) {
        for (i = 0; i < MAXF; i++) {
            Finger *f = &s_f[i];
            if (!f->used) continue;
            {
                OtTouchPad q;
                memset(&q, 0, sizeof q);
                finger_pad(f, &q);
                p->buttons |= q.buttons;
                if (q.lt > p->lt) p->lt = q.lt;
                if (q.rt > p->rt) p->rt = q.rt;
                f->rd_buttons |= q.buttons;
                if (q.lt) f->rd_lt = q.lt;
                if (q.rt) f->rd_rt = q.rt;
                if (!f->seen) { f->seen_t = t ? t : 1; f->seen_f = s_frames; f->seen_r = s_reads; }
                f->seen = 1;
            }
            switch (f->kind) {
            case F_STICK: {
                float cx, cy, r, m;
                ctl_px(s_layout, TC_STICK, &cx, &cy, &r);
                stick_value(f->x - s_sbx, f->y - s_sby, r, &p->lx, &p->ly, &m,
                            s_easy && s_layout == TL_RACE && s_ev_prev == 16 && !s_latch);
                if (s_latch && (t >= s_latch_until || abs(p->ly) < (int)(0.3f * 32767))) s_latch = 0;
                if (s_stick_dpad && m > 0.55f) {
                    uint16_t b = dir_bits(dir8(f->x - s_sbx, f->y - s_sby));
                    p->buttons |= s_latch ? (uint16_t)(b & ~(XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN)) : b;
                }
                if (s_latch) p->ly = 0;           /* a bump: no flip from a resting thumb */
                break;
            }
            default:
                break;
            }
        }
        {
            const Quick *k = quick_now(t, s_layout);           /* a quick press the game has not read */
            if (k) {
                p->buttons |= k->buttons;
                if (k->lt > p->lt) p->lt = k->lt;
                if (k->rt > p->rt) p->rt = k->rt;
            }
        }
    }
#if defined(__ANDROID__) && defined(OT_PHONE)
    if (s_layout == TL_MENU && !s_editing) p->buttons |= ot_tapmenu_pad(t);    /* a tap's burst */
#endif
    if (s_tilt_on && s_tilt_have && s_layout == TL_RACE && !s_editing) {
        /* a thumb really steering on the stick wins, whichever way: mostly
         * sideways, or past half the ring sideways. A thumb pushed mainly up
         * or down (speed, a tuck) or resting leaves steering to the tilt. */
        int steer = 0;
        for (i = 0; i < MAXF; i++) {
            float cx, cy, r, dx, dy;
            if (!s_f[i].used || s_f[i].kind != F_STICK || !p->lx) continue;
            ctl_px(s_layout, TC_STICK, &cx, &cy, &r);
            dx = fabsf(s_f[i].x - s_sbx); dy = fabsf(s_f[i].y - s_sby);
            if (dx >= dy || dx > 0.5f * r) steer = 1;
        }
        if (!steer) p->lx = (int16_t)(32767.0f * s_tilt_val);
    }
    if (pulse_on(&s_l3_p, t)) {
        p->buttons |= XINPUT_GAMEPAD_LEFT_THUMB;
        if (s_l3_cross) p->buttons |= XINPUT_GAMEPAD_A;
    } else s_l3_cross = 0;
    if (pulse_on(&s_start_p, t) | pause_now(t)) p->buttons |= XINPUT_GAMEPAD_START;
    if (circle_now(t)) p->buttons |= XINPUT_GAMEPAD_B;
    if (s_back_on) {
        if (++s_back_polls <= 6u || (uint32_t)t - s_back_t < 250u || s_frames - s_back_f < 4u)
            p->buttons |= XINPUT_GAMEPAD_B;
        else s_back_on = 0;
    }
    if (pulse_on(&s_shove_p, t))  { p->rx = s_shove_x; p->ry = s_shove_y; }
    UNLOCK();
    return 1;
}

/* ── For the drawing ────────────────────────────────────────────────── */
void ot_touch_view(OtTouchView *v)
{
    int i, c;
    uint32_t t = now_ms();
    memset(v, 0, sizeof *v);
    LOCK();
    v->visible = visible_locked() && !VIDEO_ON(t);
    v->layout = s_layout;
    v->editing = s_editing;
    v->edit_sel = s_sel;
    v->opacity = s_opacity;
    v->stick_float = s_stick_float;
    v->labels = s_labels;
    v->tilt_on = s_tilt_on && s_layout == TL_RACE && !s_editing;
    v->tilt = s_tilt_have ? s_tilt_val : 0.0f;
    v->grab_dim = (s_layout == TL_RACE && s_ground && !s_editing) ? 0.55f : 1.0f;
    for (c = 0; c < TC_COUNT; c++) {
        ctl_px(s_layout, c, &v->cx[c], &v->cy[c], &v->r[c]);
        v->on[c] = shown(c) || s_editing;
    }
    if (!s_editing) v->on[TC_STICK] = shown(TC_STICK);
    if (!s_editing) v->on[TC_DPAD] = shown(TC_DPAD);
    if (s_editing) v->on[TC_BACK] = s_layout == TL_MENU;
    v->stick_bx = v->stick_kx = v->cx[TC_STICK];
    v->stick_by = v->stick_ky = v->cy[TC_STICK];
    for (i = 0; i < MAXF; i++) {
        Finger *f = &s_f[i];
        if (!f->used || s_editing) continue;
        switch (f->kind) {
        case F_CTL:
            v->held[f->ctl] = 1;
            if (f->ctl == TC_CROSS) {
                float k = (float)(t - f->t0) / 800.0f;
                v->jump_charge = k > 1 ? 1 : k;
                v->cancel_armed = f->cancel;
            }
            break;
        case F_CHORD:
            for (c = TC_SQUARE; c <= TC_R2; c++) if ((f->chord >> c) & 1u) v->held[c] = 1;
            break;
        case F_STICK: {
            float dx = f->x - s_sbx, dy = f->y - s_sby, l = sqrtf(dx * dx + dy * dy), r = v->r[TC_STICK];
            v->held[TC_STICK] = 1;
            v->stick_bx = s_sbx; v->stick_by = s_sby;
            if (l > r) { dx *= r / l; dy *= r / l; }
            v->stick_kx = s_sbx + dx; v->stick_ky = s_sby + dy;
            break;
        }
        case F_DPAD:
            v->held[TC_DPAD] = 1;
            v->dpad_dir = dpad_of(f);
            break;
        default:
            break;
        }
    }
    if (s_editing) {
        v->ed_n = ED_COUNT;
        for (i = 0; i < ED_COUNT; i++) {
            ed_rect(i, &v->ed[i].x, &v->ed[i].y, &v->ed[i].w, &v->ed[i].h);
            v->ed[i].label = ed_label(i);
        }
    }
    if (t < s_msg_until) snprintf(v->ed_msg, sizeof v->ed_msg, "%s", s_msg);
    else if (s_editing) snprintf(v->ed_msg, sizeof v->ed_msg, "EDITING %s LAYOUT", s_layout == TL_RACE ? "RACE" : "MENU");
    UNLOCK();
}
