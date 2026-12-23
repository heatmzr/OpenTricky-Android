/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * riderarena -- more model memory per rider, for custom rider models
 * (test option, off by default).
 *
 * Each rider copies its model data into its own memory, made by 0x031F70
 * through 0x108CA0(size) (thiscall, ecx = the memory record, size on the
 * stack): 0x71098 (463,000 bytes) on the select screen and 0xD8108
 * (885,000) in a race, each with a small second block (0x3840 / 0xABE0).
 * The game checks nothing while filling it, and the stock riders nearly fill
 * the select screen one. 0x108CA0 has no other caller.
 *
 * XBOX_RIDER_ARENA_EXTRA=<KB> (default 0 = off): the two large blocks get
 * that much more. Every rider gets it, from the game's own memory; that
 * memory is short at the peak of a six-rider race load (see shadowvb.h), so
 * keep it small and test the select screen first.
 * XBOX_RIDER_ARENA_EXTRA_RACE=0 leaves the race block as it is.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include "recomp/recomp_types.h"
#include "riderarena.h"

void sub_00108CA0(void);   /* rider model memory: thiscall (size), ret 4 */

#define SIZE_SELECT 0x71098u
#define SIZE_RACE   0xD8108u

static int s_ready;
static uint32_t s_extra;   /* bytes */
static int s_race = 1;

static void riderarena_init(void)
{
    const char *x = getenv("XBOX_RIDER_ARENA_EXTRA");
    long kb = x ? strtol(x, NULL, 10) : 0;
    if (kb < 0) kb = 0;
    if (kb > 4096) kb = 4096;
    s_extra = (uint32_t)kb * 1024u;
    x = getenv("XBOX_RIDER_ARENA_EXTRA_RACE");
    s_race = !(x && x[0] == '0');
    s_ready = 1;
    if (s_extra)
        fprintf(stderr, "[RIDERARENA] XBOX_RIDER_ARENA_EXTRA=%ld KB (race %s)\n", kb, s_race ? "too" : "not");
}

void hook_riderarena_00108CA0(void);   /* called by the generated code (fix_manual_hook_calls) */
void hook_riderarena_00108CA0(void)
{
    uint32_t size;
    if (!s_ready) riderarena_init();
    size = MEM32(g_esp + 4);           /* [esp] return address, [esp + 4] size */
    if (s_extra && (size == SIZE_SELECT || (s_race && size == SIZE_RACE))) {
        MEM32(g_esp + 4) = size + s_extra;
        fprintf(stderr, "[RIDERARENA] rider memory %u -> %u bytes\n", size, size + s_extra);
    }
    sub_00108CA0();
}

void (*riderarena_lookup(unsigned int xbox_va))(void)
{
    if (xbox_va == 0x00108CA0u) return hook_riderarena_00108CA0;   /* direct calls: always routed */
    return 0;
}
