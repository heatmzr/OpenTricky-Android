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
    return 0;
}
