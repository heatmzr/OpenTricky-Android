/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * patchslots -- courses past 10,000 terrain patches (XBOX_PATCH_SLOTS=1, off
 * by default).
 *
 * The terrain draw keeps each patch's tessellation-cache slot in a table of
 * 10,000 entries inside the renderer (r+0x64); a bigger course writes past
 * it and crashes. The pass port/tools/fork/fix_patchslots.py sends the four
 * places that use it here, to a table of 65,536 on the host, while this is
 * on (docs/re/notes/engine-limits.md, "Past 10,000 patches"). Off, the
 * title's own table is used exactly as before.
 *
 * A course with more than 10,000 patches turns it on by itself at load
 * (0x13A7F0, cCourseResolve_Common::ResolveData_, patch count at data+8):
 * without it the table overruns the renderer's own fields and the terrain
 * draw copies indices from a wild pointer. Courses at or under 10,000 keep
 * the title's table, as before. XBOX_PATCH_SLOTS=never: no turning on
 * (tests only: such a course then crashes as it did).
 *
 * Next limits (not changed here): about 1,550 B of the 53 MB arena per
 * patch, 16 MB per packed file, 2,560 patch nodes drawn per frame.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "patchslots.h"
#include "../../xboxrecomp/src/kernel/xbox_logstats.h"
#include "recomp/recomp_types.h"
void sub_0013A7F0(void);             /* cCourseResolve_Common::ResolveData_ */

#define SLOTS 65536u

int g_fix_patchslots;               /* read by the generated code (fix_patchslots.py) */
static uint32_t s_slot[SLOTS];
static uint32_t s_max_index, s_over;
static int s_never, s_hooked;

uint32_t ot_patch_slot_get(uint32_t i)
{
    if (i < SLOTS) {
        if (i > s_max_index) s_max_index = i;
        return s_slot[i];
    }
    if (!s_over++) {
        fprintf(stderr, "[PATCHSLOTS] patch %u is past %u: drawn without its cache\n", i, SLOTS);
        xbox_log_flush();
    }
    return 0;
}

void ot_patch_slot_set(uint32_t i, uint32_t slot)
{
    if (i < SLOTS) s_slot[i] = slot;
}

void ot_patch_slots_clear(void)
{
    memset(s_slot, 0, sizeof s_slot);
}

static void at_exit(void)
{
    fprintf(stderr, "[PATCHSLOTS] exit: highest patch drawn %u, %u lookups past %u\n", s_max_index, s_over, SLOTS);
    xbox_log_flush();
}

/* cCourseResolve_Common::ResolveData_ (thiscall: tgroups, data; ret 8):
 * the course's patch count is in its data header at +0x08. */
static void hook_patchslots_0013A7F0(void)
{
    uint32_t data = MEM32(g_esp + 8u), n = data ? MEM32(data + 8u) : 0;
    if (n > 10000u && !g_fix_patchslots && !s_never) {
        g_fix_patchslots = 1;
        memset(s_slot, 0, sizeof s_slot);
        if (!s_hooked++) atexit(at_exit);
        fprintf(stderr, "[PATCHSLOTS] course has %u patches (> 10000): host slot table turned on\n", n);
        xbox_log_flush();
    }
    sub_0013A7F0();
}

void (*patchslots_lookup(unsigned int xbox_va))(void)
{
    return xbox_va == 0x0013A7F0u && !g_fix_patchslots && !s_never ? hook_patchslots_0013A7F0 : 0;
}

void patchslots_init(void)
{
    const char *e = getenv("XBOX_PATCH_SLOTS");
    s_never = e && !_stricmp(e, "never");
    if (!e || !e[0] || !strcmp(e, "0") || !_stricmp(e, "off") || s_never) return;
    g_fix_patchslots = 1;
    s_hooked = 1;
    atexit(at_exit);
    fprintf(stderr, "[PATCHSLOTS] on: %u patch slots on the host (the title's table holds 10000)\n", SLOTS);
    xbox_log_flush();
}
