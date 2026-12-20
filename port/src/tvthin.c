/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * TV-only game-logic savings for the Chromecast race tick (docs/re/proposals/tv-thin/
 * README.md, and docs/re/notes/tv-hot-functions.md for the evidence behind every
 * address). In every build; the switches are set only by the TV's own env.txt.
 *
 * Two independent parts, both off by default:
 *
 * 1. OT_TV_CRT: the game's CRT math routines replaced by the host libm calls the
 *    translated code already ends in. In the port, the translated fsin/fcos are
 *    `sin()`/`cos()` on the double x87 stack, and CRT floor sets the rounding
 *    field to "down" (cw 0x173F through _ctrlfp 0x15EDED), then frndint →
 *    x87_rint → `floor()`, then restores the control word. So for finite input the
 *    native result is bit-for-bit what the translation produces. What it skips is
 *    the fragment chain, the control-word save/restore, the error checks and the
 *    thread-local stack traffic of each step. NaN/Inf inputs go to the original
 *    code (its error path). Mode 2 proves the equality at run time before anyone
 *    relies on it.
 *
 * 2. OT_TV_THIN: work the race result does not read.
 *    - AI rider pose: Rider_UpdateAnim 0x30D60 (thiscall, ecx = rider R) advances
 *      the animation clocks (0x685C0, kept) and then evaluates the local pose
 *      (AnimPlayer_Evaluate 0x670B0, ecx = R+0x4514, plain ret). The evaluation
 *      holds the cost: layer blend 0x107C30, curve sampling 0x60B40/0x5F980, and
 *      Euler wrap 0x1076A0. For computer riders (R+0x44C == 0) it runs on every
 *      Nth tick only. In between, the previous local pose stays. The skeleton is
 *      still rebuilt each tick from it and the new root (Rider_BuildRootMatrix
 *      0x3C7E0), so the body does not lag the board.
 *    - AI rider lighting: Rider_UpdateLighting 0x43D10 (thiscall, ecx = R, plain
 *      ret) samples the course light grid (0x13E650) into R+0x410..0x44C. For
 *      computer riders it runs every Nth tick, and the old colours stay in between.
 *    The local rider, and every rider while netplay is on, are never thinned.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>
#include "recomp/recomp_types.h"
#include "tvthin.h"

void sub_0015C9B8(void);    /* CRT sin(double)  cdecl, result in ST0 */
void sub_0015C908(void);    /* CRT cos(double)  cdecl, result in ST0 */
void sub_0015C826(void);    /* CRT floor(double) cdecl, result in ST0 */
void sub_0015CA54(void);    /* CRT atan2(double y, double x) cdecl, result in ST0 */
void sub_0015CAF4(void);    /* CRT asin(double) cdecl, result in ST0 */
void sub_00030D60(void);    /* Rider_UpdateAnim       thiscall ecx = rider, ret */
void sub_000670B0(void);    /* AnimPlayer_Evaluate    thiscall ecx = player, ret */
void sub_00043D10(void);    /* Rider_UpdateLighting   thiscall ecx = rider, ret */

extern int g_np_net_on;

#define R_HUMAN   0x44Cu    /* non-zero: a player's rider; 0: computer (RaceMan 0x2F800) */
#define R_PLAYER  0x4514u   /* the rider's AnimPlayer (Rider_UpdateAnim: ecx + 0x4514) */

static int s_crt;           /* OT_TV_CRT */
static int s_thin;          /* OT_TV_THIN */
static int s_pose_n = 2;    /* OT_TV_POSE_N: evaluate AI pose every n ticks */
static int s_light_n = 4;   /* OT_TV_LIGHT_N: sample AI lighting every n ticks */

/* ---- 1. CRT math ------------------------------------------------------------ */

static unsigned long long s_crt_calls, s_crt_diffs;
/* mode 2: differences per routine (sin cos floor atan2 asin), so each can be judged alone */
static unsigned long long s_site_calls[5], s_site_diffs[5];
static int site_ix(uint32_t site)
{
    switch (site) {
    case 0x0015C9B8u: return 0;
    case 0x0015C908u: return 1;
    case 0x0015C826u: return 2;
    case 0x0015CA54u: return 3;
    default:          return 4;
    }
}

/* asin: the CRT computes fpatan(x, sqrt((1 + x)(1 - x))) on the stack, which the port
 * translates to atan2(). |x| >= 1 takes the original's error path. asin and atan2
 * need mode 2 (check) or 3: unproven until the check log is clean. */
static double crt_asin(double x) { return atan2(x, sqrt((1.0 + x) * (1.0 - x))); }

static inline void push_st0(double v)
{
    g_fp_stack[--g_fp_top & 7] = g_x87_st0 = v;
}

static int finite_arg(uint32_t va)      /* exponent not all ones: not NaN/Inf */
{
    return (MEM32(va + 4u) & 0x7FF00000u) != 0x7FF00000u;
}

/* Mode 2: run the original (it pops its fake return slot and leaves ST0), then
 * compare its result, stack depth, control word and esp with the native value. */
static void check_against(void (*orig)(void), double nat, uint32_t site)
{
    uint32_t esp0 = g_esp;
    int top0 = g_fp_top;
    uint16_t cw0 = g_x87_cw;
    double ref;
    orig();
    ref = g_fp_stack[g_fp_top & 7];
    s_crt_calls++;
    s_site_calls[site_ix(site)]++;
    if (memcmp(&ref, &nat, sizeof ref) != 0 || g_fp_top != top0 - 1 ||
        g_x87_cw != cw0 || g_esp != esp0 + 4u) {
        s_site_diffs[site_ix(site)]++;
        if (s_crt_diffs++ < 64)
            fprintf(stderr, "[TVCRT] %08X differs: orig %.17g native %.17g depth %d cw %04X->%04X esp %+d\n",
                    site, ref, nat, top0 - g_fp_top, cw0, g_x87_cw, (int)(g_esp - esp0));
    }
    if ((s_crt_calls & 0xFFFFFu) == 0)
        fprintf(stderr, "[TVCRT] %llu calls checked, %llu differences; per routine (calls/diffs):"
                " sin %llu/%llu cos %llu/%llu floor %llu/%llu atan2 %llu/%llu asin %llu/%llu\n",
                s_crt_calls, s_crt_diffs,
                s_site_calls[0], s_site_diffs[0], s_site_calls[1], s_site_diffs[1],
                s_site_calls[2], s_site_diffs[2], s_site_calls[3], s_site_diffs[3],
                s_site_calls[4], s_site_diffs[4]);
}

/* One-argument routine: the native value when the switch allows it and the
 * argument is finite, otherwise the original code. */
static void crt1(void (*orig)(void), uint32_t site, int min_mode, double (*fn)(double))
{
    double x, v;
    if (s_crt < min_mode || !finite_arg(g_esp + 4u)) { orig(); return; }
    x = MEMD(g_esp + 4u);
    if (fn == crt_asin && !(fabs(x) < 1.0)) { orig(); return; }   /* error path */
    v = fn(x);
    if (s_crt == 2) { check_against(orig, v, site); return; }
    push_st0(v);
    g_esp += 4u;                        /* ret (cdecl: the caller pops the argument) */
}

void hook_tvthin_0015C9B8(void);
void hook_tvthin_0015C9B8(void) { crt1(sub_0015C9B8, 0x0015C9B8u, 1, sin); }
void hook_tvthin_0015C908(void);
void hook_tvthin_0015C908(void) { crt1(sub_0015C908, 0x0015C908u, 1, cos); }
void hook_tvthin_0015C826(void);
void hook_tvthin_0015C826(void) { crt1(sub_0015C826, 0x0015C826u, 1, floor); }
void hook_tvthin_0015CAF4(void);
void hook_tvthin_0015CAF4(void) { crt1(sub_0015CAF4, 0x0015CAF4u, 2, crt_asin); }

void hook_tvthin_0015CA54(void);
void hook_tvthin_0015CA54(void)
{
    double y, x, v;
    if (s_crt < 2 || !finite_arg(g_esp + 4u) || !finite_arg(g_esp + 12u)) { sub_0015CA54(); return; }
    y = MEMD(g_esp + 4u);
    x = MEMD(g_esp + 12u);
    v = atan2(y, x);
    if (s_crt == 2) { check_against(sub_0015CA54, v, 0x0015CA54u); return; }
    push_st0(v);
    g_esp += 4u;
}

/* ---- 2. Thinning -------------------------------------------------------------- */

static uint32_t s_skip_player;          /* the AnimPlayer whose Evaluate is skipped now */
static unsigned long long s_pose_done, s_pose_skip, s_light_done, s_light_skip;

static struct { uint32_t r; uint32_t pose, light; } s_riders[16];

static int rider_slot(uint32_t r)
{
    int i;
    for (i = 0; i < 16; i++) {
        if (s_riders[i].r == r) return i;
        if (!s_riders[i].r) {
            s_riders[i].r = r;
            s_riders[i].pose = (uint32_t)i;     /* staggered: not all on one tick */
            s_riders[i].light = (uint32_t)i;
            return i;
        }
    }
    memset(s_riders, 0, sizeof s_riders);   /* full: a new race, the old riders are gone */
    s_riders[0].r = r;
    return 0;
}

static int thinnable(uint32_t r)
{
    return s_thin && !g_np_net_on && r >= 0x10000u && MEM32(r + R_HUMAN) == 0;
}

void hook_tvthin_00030D60(void);
void hook_tvthin_00030D60(void)
{
    uint32_t r = g_ecx;
    int i;
    if (thinnable(r) && (i = rider_slot(r)) >= 0 && (s_riders[i].pose++ % (uint32_t)s_pose_n) != 0) {
        s_skip_player = r + R_PLAYER;
        sub_00030D60();                 /* clocks advance; Evaluate is skipped below */
        s_skip_player = 0;
        return;
    }
    sub_00030D60();
}

void hook_tvthin_000670B0(void);
void hook_tvthin_000670B0(void)
{
    if (s_skip_player && g_ecx == s_skip_player) {
        s_pose_skip++;
        g_esp += 4u;                    /* ret: keep last tick's local pose */
        return;
    }
    s_pose_done++;
    sub_000670B0();
}

void hook_tvthin_00043D10(void);
void hook_tvthin_00043D10(void)
{
    uint32_t r = g_ecx;
    int i;
    if (thinnable(r) && (i = rider_slot(r)) >= 0 && (s_riders[i].light++ % (uint32_t)s_light_n) != 0) {
        s_light_skip++;
        g_esp += 4u;                    /* ret: keep the old light colours */
        return;
    }
    s_light_done++;
    sub_00043D10();
}

/* ---- set-up ------------------------------------------------------------------- */

static int env_int(const char *name, int def)
{
    const char *v = getenv(name);
    return v && *v ? atoi(v) : def;
}

void tvthin_init(void)
{
    s_crt = env_int("OT_TV_CRT", 0);
    s_thin = env_int("OT_TV_THIN", 0);
    s_pose_n = env_int("OT_TV_POSE_N", 2);
    s_light_n = env_int("OT_TV_LIGHT_N", 4);
    if (s_pose_n < 1) s_pose_n = 1;
    if (s_light_n < 1) s_light_n = 1;
    fprintf(stderr, "[TVTHIN] OT_TV_CRT=%d OT_TV_THIN=%d (pose every %d, light every %d)\n",
            s_crt, s_thin, s_pose_n, s_light_n);
}

/* Direct calls are routed here by fix_manual_hook_calls.py whatever the switches
 * say; each hook passes straight through to the original while its switch is off. */
void (*tvthin_lookup(unsigned int xbox_va))(void)
{
    if (!s_crt && !s_thin) return 0;    /* both off: the original routines, as in every build */
    if (xbox_va == 0x0015C9B8u) return hook_tvthin_0015C9B8;
    if (xbox_va == 0x0015C908u) return hook_tvthin_0015C908;
    if (xbox_va == 0x0015C826u) return hook_tvthin_0015C826;
    if (xbox_va == 0x0015CA54u) return hook_tvthin_0015CA54;
    if (xbox_va == 0x0015CAF4u) return hook_tvthin_0015CAF4;
    if (xbox_va == 0x00030D60u) return hook_tvthin_00030D60;
    if (xbox_va == 0x000670B0u) return hook_tvthin_000670B0;
    if (xbox_va == 0x00043D10u) return hook_tvthin_00043D10;
    return 0;
}
