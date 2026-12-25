/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * knockdown -- Knockdown races: the game's own knockdown rules in a
 * Single Event race (XBOX_KNOCKDOWN=1, off by default). See knockdown.h.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "recomp/recomp_types.h"
#include "knockdown.h"
#include "netplay/np_net.h"

#define GAME_MODE       0x001DEC94u     /* 0 knockdown, 2 Single Event race, 4 World Circuit race, ... */
#define MODE_KNOCKDOWN  0u
#define MODE_RACE       2u

void sub_0002F800(void);    /* RaceManager_UpdateRiderLists: places by knockdowns dealt - falls, targets */
void sub_0005A1C0(void);    /* PlayerInput_SpeedFactor: the player's catch-up to a target */
void sub_00038530(void);    /* Rider_Collide: harder hits */
void sub_00031B60(void);    /* Rider_OnBail: falls counted */
void sub_00037AD0(void);    /* Rider_HitResponse: lower knock-down limit */
void sub_00035450(void);    /* Rider_RequestReset: reset catches up to the others */
void sub_00047C40(void);    /* AI_IsRivalTarget: every rider is a rival */
void sub_00047C90(void);    /* AI_CheckStuck: wider off-path limit */
void sub_0006C9A0(void);    /* Progress_RecordRaceResult: no race record written */

int g_knockdown_on = 0;
static unsigned long long s_calls;

/* Run one of the game's rule functions as in its knockdown mode, while the
 * rest of the race (HUD, loading, results, summary) keeps the Single Event
 * race's mode, whose screens exist. Only an offline Single Event race is
 * changed (a network race keeps the same rules on every copy);
 * nested calls see the mode already swapped and leave it alone. The
 * registers and stack are untouched: the original runs as if called. */
#define KD_HOOK(addr, name)                                         \
    void hook_knockdown_##addr(void)                                \
    {                                                               \
        if (g_knockdown_on && MEM32(GAME_MODE) == MODE_RACE &&      \
            np_net_mode() == 0) {                                   \
            MEM32(GAME_MODE) = MODE_KNOCKDOWN;                      \
            s_calls++;                                              \
            sub_##addr();                                           \
            if (MEM32(GAME_MODE) == MODE_KNOCKDOWN)                 \
                MEM32(GAME_MODE) = MODE_RACE;                       \
            return;                                                 \
        }                                                           \
        sub_##addr();                                               \
    }

KD_HOOK(0002F800, UpdateRiderLists)
KD_HOOK(0005A1C0, SpeedFactor)
KD_HOOK(00038530, Collide)
KD_HOOK(00031B60, OnBail)
KD_HOOK(00037AD0, HitResponse)
KD_HOOK(00035450, RequestReset)
KD_HOOK(00047C40, IsRivalTarget)
KD_HOOK(00047C90, CheckStuck)
KD_HOOK(0006C9A0, RecordRaceResult)

unsigned long long knockdown_calls(void) { return s_calls; }

/* ---- What the cut knockdown screens would have shown ---------------------- */

#define APP             0x001E3C7Cu     /* app: +0x60 the HUD font, +0x72C the level */
#define APP_FONT        0x60u
#define APP_LEVEL       0x72Cu
#define LEVEL_RACE      0x1Cu
#define RACE_COUNT      0x88u           /* riders in the race */
#define RACE_RIDERS     0xC4u           /* rider pointers by slot */
#define R_PLACE         0x140u
#define R_DEALT         0x56DCu         /* knockdowns dealt */
#define R_FALLS         0x56E0u         /* falls */
#define RESULT_ORDER    0x001DF3F8u     /* final order: place -> rider slot */
#define TEXT_COLOUR     0x001BAF70u     /* 4 floats read by the text draw */
#define KD_TEXT_SCALE   0.8f

void sub_000C6730(void);    /* HUD_DrawRaceOverlay (thiscall HUD, (rider, y, x, w, h), ret 20) */
void sub_000C3110(void);    /* Text_DrawRight (thiscall font, (scale, x, y, str), ret 16) */
void sub_0002E2D0(void);    /* Race_BuildResults (thiscall race, (arg), ret 4) */

static int kd_active(void)
{
    return g_knockdown_on && MEM32(GAME_MODE) == MODE_RACE && np_net_mode() == 0;
}

static int ok_ptr(uint32_t p) { return p >= 0x10000u && p < 0x84000000u; }

static uint32_t kd_rider(uint32_t a0)
{
    uint32_t app = MEM32(APP), lvl;
    if (ok_ptr(a0) && a0 >= 0x80000u) return a0;        /* a rider pointer */
    if (a0 < 4u && ok_ptr(app) && ok_ptr(lvl = MEM32(app + APP_LEVEL)))
        return MEM32(lvl + (a0 << 7) + 0xA4u);          /* a player index */
    return 0;
}

static int kd_score(uint32_t rider)
{
    int d = (int)MEM32(rider + R_DEALT), f = (int)MEM32(rider + R_FALLS);
    if (d < 0 || d > 9999 || f < 0 || f > 9999) return 0;
    return d - f;
}

/* One line of text at (x, y), right-aligned, with the game's HUD font. */
static void kd_text_right(float x, float y, const char *s)
{
    uint32_t app = MEM32(APP), font, esp0 = g_esp, str, u, col[4];
    uint32_t sv_eax = g_eax, sv_ecx = g_ecx, sv_edx = g_edx;
    float k = KD_TEXT_SCALE, white = 1.0f;
    size_t n = strlen(s), i;
    if (!ok_ptr(app) || !ok_ptr(font = MEM32(app + APP_FONT)) || n > 47u) return;
    for (i = 0; i < 4; i++) { col[i] = MEM32(TEXT_COLOUR + 4u * i); memcpy(&u, &white, 4); MEM32(TEXT_COLOUR + 4u * i) = u; }
    g_esp -= 64u;                                   /* the string, on the guest stack */
    str = g_esp;
    for (i = 0; i <= n; i++) MEM8_STK(str + i) = (uint8_t)s[i];
    PUSH32(g_esp, str);
    memcpy(&u, &y, 4); PUSH32(g_esp, u);
    memcpy(&u, &x, 4); PUSH32(g_esp, u);
    memcpy(&u, &k, 4); PUSH32(g_esp, u);
    PUSH32(g_esp, 0);                               /* return address */
    g_ecx = font;
    sub_000C3110();
    g_esp = esp0;
    for (i = 0; i < 4; i++) MEM32(TEXT_COLOUR + 4u * i) = col[i];
    g_eax = sv_eax; g_ecx = sv_ecx; g_edx = sv_edx;
}

/* The race HUD of one view (hud_anchor's wrapper calls this as its body):
 * the original, then "KO n  FALLS n" under the score. Off: the original only. */
void knockdown_hud_body(void)
{
    uint32_t a0, rider, u;
    float y, x, w;
    char buf[48];
    if (!kd_active()) { sub_000C6730(); return; }
    a0 = MEM32(g_esp + 4u);
    u = MEM32(g_esp + 8u);  memcpy(&y, &u, 4);
    u = MEM32(g_esp + 12u); memcpy(&x, &u, 4);
    u = MEM32(g_esp + 16u); memcpy(&w, &u, 4);
    sub_000C6730();
    rider = kd_rider(a0);
    if (!ok_ptr(rider) || !(w > 1.0f && w <= 2048.0f)) return;
    snprintf(buf, sizeof buf, "KO %d  FALLS %d",
             (int)MEM32(rider + R_DEALT), (int)MEM32(rider + R_FALLS));
    kd_text_right(x + w - 24.0f, y + 50.0f, buf);
}

/* The final order: the game sorts a race by its race key; a knockdown race
 * is won on knockdowns dealt minus falls, ties kept in the race order. */
void hook_knockdown_0002E2D0(void)
{
    uint32_t race = g_ecx, arg = MEM32(g_esp + 4u), n, i, j, slot[16];
    int key[16];
    if (!kd_active()) { sub_0002E2D0(); return; }
    sub_0002E2D0();
    if (!ok_ptr(race) || (n = MEM32(race + RACE_COUNT)) < 2u || n > 16u) return;
    for (i = 0; i < n; i++) {
        uint32_t r;
        slot[i] = MEM32(RESULT_ORDER + 4u * i);
        if (slot[i] >= n || !ok_ptr(r = MEM32(race + RACE_RIDERS + 4u * slot[i]))) return;
        key[i] = kd_score(r);
    }
    for (i = 1; i < n; i++)                         /* stable: insertion sort */
        for (j = i; j > 0 && key[j - 1] < key[j]; j--) {
            int k = key[j]; uint32_t s = slot[j];
            key[j] = key[j - 1]; slot[j] = slot[j - 1];
            key[j - 1] = k; slot[j - 1] = s;
        }
    for (i = 0; i < n; i++) {
        MEM32(RESULT_ORDER + 4u * i) = slot[i];
        if ((int32_t)arg >= 0) MEM32(MEM32(race + RACE_RIDERS + 4u * slot[i]) + R_PLACE) = i;
    }
    fprintf(stderr, "[KNOCKDOWN] results by knockdowns: winner slot %u (%d)\n", slot[0], key[0]);
}

void knockdown_init(void)
{
    const char *e = getenv("XBOX_KNOCKDOWN");
    g_knockdown_on = e && (e[0] == '1' || !_stricmp(e, "on"));
    fprintf(stderr, "[KNOCKDOWN] XBOX_KNOCKDOWN=%s\n",
            g_knockdown_on ? "1 (Single Event races use the knockdown rules)" : "0 (off)");
}

void (*knockdown_lookup(unsigned int xbox_va))(void)
{
    if (!g_knockdown_on) return 0;
    if (xbox_va == 0x0002F800u) return hook_knockdown_0002F800;
    if (xbox_va == 0x0005A1C0u) return hook_knockdown_0005A1C0;
    if (xbox_va == 0x00038530u) return hook_knockdown_00038530;
    if (xbox_va == 0x00031B60u) return hook_knockdown_00031B60;
    if (xbox_va == 0x00037AD0u) return hook_knockdown_00037AD0;
    if (xbox_va == 0x00035450u) return hook_knockdown_00035450;
    if (xbox_va == 0x00047C40u) return hook_knockdown_00047C40;
    if (xbox_va == 0x00047C90u) return hook_knockdown_00047C90;
    if (xbox_va == 0x0006C9A0u) return hook_knockdown_0006C9A0;
    if (xbox_va == 0x0002E2D0u) return hook_knockdown_0002E2D0;
    return 0;
}
