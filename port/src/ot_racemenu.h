/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_racemenu.h -- the in-race menus (race overlay panels), read from guest
 * memory: which one is open. Header only, read only, every pointer checked.
 * Used by the Quest's input (ot_xr.c: Touch B is cancel while one is open)
 * and the phone's menu taps (android/ot_tapmenu.c).
 *
 * From decomp (docs/re/notes/keyboard.md section 2, stats-screen.md,
 * pause-menu.md), read from the code:
 *   om = [[[0x1E3C7C] + 0x72C] + 0x38], vtable 0x19CB24 (the overlay manager)
 *   record-name keyboard  P = [om+0x18], vtable 0x19C4E0, 0x19C528 at P-0x110
 *   points (stats)        P = [om+0x4C], vtable 0x19C738
 *   pause menu            V = [om+0x28], vtable 0x19CD78, 0x19CDC0 at V-0x12EC
 * each open while its +0x10 is set.
 */
#ifndef OT_RACEMENU_H
#define OT_RACEMENU_H

#include <stdint.h>
#include <stddef.h>
/* Guest memory: MEM32 where recomp/recomp_types.h is in (it has no include
 * guard, so it is not included here); else the same mapping, host side. */
#ifdef MEM32
#define OTRM_MEM32(a) MEM32(a)
#else
extern ptrdiff_t g_xbox_mem_offset;
#define OTRM_MEM32(a) (*(volatile uint32_t *)((uintptr_t)(uint32_t)(a) + g_xbox_mem_offset))
#endif

static inline int otrm_ok(uint32_t p)
{
    p &= 0x7FFFFFFFu;                       /* the uncached alias 0x8xxxxxxx */
    return p >= 0x10000u && p < 0x04000000u - 0x200u && !(p & 3u);   /* 64 MB guest RAM */
}
static inline uint32_t otrm_rd(uint32_t p) { return otrm_ok(p) ? OTRM_MEM32(p & 0x7FFFFFFFu) : 0u; }
static inline uint32_t otrm_ptr(uint32_t p)
{
    uint32_t v = otrm_rd(p);
    return otrm_ok(v) ? (v & 0x7FFFFFFFu) : 0u;
}

/* the overlay manager, or 0 (no race loaded) */
static inline uint32_t otrm_om(void)
{
    uint32_t app = otrm_ptr(0x1E3C7Cu), om;
    if (!app) return 0;
    om = otrm_ptr(otrm_ptr(app + 0x72Cu) + 0x38u);
    return om && otrm_rd(om) == 0x19CB24u ? om : 0;
}
/* the after-race record-name keyboard's panel while it is open, else 0 */
static inline uint32_t otrm_keyboard(void)
{
    uint32_t om = otrm_om(), P = om ? otrm_ptr(om + 0x18u) : 0;
    if (!P || otrm_rd(P) != 0x19C4E0u || otrm_rd(P - 0x110u) != 0x19C528u) return 0;
    return otrm_rd(P + 0x10u) ? P : 0;
}
/* the points (stats) panel while it is open, else 0 */
static inline uint32_t otrm_points(void)
{
    uint32_t om = otrm_om(), P = om ? otrm_ptr(om + 0x4Cu) : 0;
    if (!P || otrm_rd(P) != 0x19C738u) return 0;
    return otrm_rd(P + 0x10u) ? P : 0;
}
/* the pause menu's panel V while it is open, else 0 */
static inline uint32_t otrm_pause(void)
{
    uint32_t om = otrm_om(), V = om ? otrm_ptr(om + 0x28u) : 0;
    if (!V || otrm_rd(V) != 0x19CD78u || otrm_rd(V - 0x12ECu) != 0x19CDC0u) return 0;
    return otrm_rd(V + 0x10u) ? V : 0;
}
/* overlay panel k (at om+0x10+4k) while it is shown, if its vtable is vt;
 * else 0 (docs/re/notes/hud-prompts-fe-layout.md, part A) */
static inline uint32_t otrm_panel(int k, uint32_t vt)
{
    uint32_t om = otrm_om(), P = om ? otrm_ptr(om + 0x10u + 4u * (uint32_t)k) : 0;
    if (!P || otrm_rd(P) != vt) return 0;
    return otrm_rd(P + 0x10u) ? P : 0;
}
/* any in-race menu or card that waits for a button is shown: the pause menu,
 * the record keyboard, the points panel, and (hud-prompts-fe-layout.md) the
 * results (1) and its sub-page (0xB, B = back), the pre-race info card (3),
 * the replay's pause menu (9), the trick lessons (0xA), the unlocks (0xD),
 * next venue / event (0x10 / 0x11) and the Uber card (0x12). Not the race
 * HUD, GO!, the replay overlay, the finish banner, loading or the fades. */
static inline int otrm_any_open(void)
{
    return otrm_pause() != 0 || otrm_keyboard() != 0 || otrm_points() != 0 ||
           otrm_panel(0x1, 0x19CCA0u) != 0 || otrm_panel(0x3, 0x19C388u) != 0 ||
           otrm_panel(0x9, 0x19D4D8u) != 0 || otrm_panel(0xA, 0x19C6A8u) != 0 ||
           otrm_panel(0xB, 0x19C328u) != 0 || otrm_panel(0xD, 0x19C460u) != 0 ||
           otrm_panel(0x10, 0x19C888u) != 0 || otrm_panel(0x11, 0x19C9D8u) != 0 ||
           otrm_panel(0x12, 0x19C538u) != 0;
}

#endif
