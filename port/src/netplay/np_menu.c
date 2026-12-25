/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * np_menu -- the title screen's MULTIPLAYER item: a third entry under
 * START GAME and DVD CONTENT. Selecting it (pad A / Touch trigger / remote
 * OK / a tap) cycles OFF -> HOST -> JOIN -> OFF in place; the title stays.
 * HOST waits for others on the same Wi-Fi, JOIN takes the first host found.
 * Then everyone uses START GAME as usual: guests follow the host's track
 * and wait at the start gate (docs/netplay/PLAN.md).
 *
 * Off by default: the item is shown only with XBOX_NET_MENU=1.
 *
 * Hooks (both reached through the title state's vtable 0x199498, so
 * recomp_lookup_manual sees them):
 *   0x099690  Title Build (thiscall, no args): after the original, one more
 *             item like the title's own (tag 'f3wtxtTitle', 0x110 bytes,
 *             ctor 0x0A6840(state, 0, font)), id 2, text as a literal
 *             (vt+0xA8), added to the list [state+0x34] (vt+0xA0).
 *   0x0971D0  Title OnItemSelected (thiscall, item, ret 4): id 2 is ours
 *             (switch the mode, new text, `ret 4`); ids 0 / 1 go to the
 *             original.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp/recomp_types.h"
#include "netplay/np_net.h"
#include "netplay/np_menu.h"

void sub_00099690(void);            /* Title Build */
void sub_000971D0(void);            /* Title OnItemSelected */
void sub_00150D70(void);            /* Arena_Alloc(tag, size, flags) cdecl */
void sub_00150DB0(void);            /* fill(p, 0xDEADC0DE, size) cdecl */
void sub_000A6840(void);            /* cFE3DWText ctor, thiscall (state, 0, font) */

#define APP_GLOBAL  0x001E3C7Cu
#define TAG_TITLE   0x001996DCu     /* the title items' own arena tag */
#define ITEM_SIZE   0x110u
#define ITEM_ID     2u
#define TEXT_CAP    48u

static int s_on = -1;               /* XBOX_NET_MENU, read once */
static uint32_t s_item, s_text;     /* our item and its text (guest memory), this title */

static uint32_t gcall(void (*fn)(void), uint32_t ecx, int n, const uint32_t *args)
{
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp }, esp0 = g_esp, r;
    int i;
    g_esp = (g_esp - 0x80u) & ~0xFu;
    for (i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;               /* return address */
    g_ecx = ecx;
    fn();
    r = g_eax;
    g_esp = esp0;
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
    return r;
}

static uint32_t vcall(uint32_t obj, uint32_t slot, int n, const uint32_t *args)
{
    void (*fn)(void) = recomp_resolve_icall(MEM32(MEM32(obj) + slot));
    return fn ? gcall(fn, obj, n, args) : 0;
}

/* The mode the menu last chose (0 off, 1 host, 2 join). Pressing cycles
 * this, not the mode that came on, so JOIN is reachable after a HOST that
 * failed (the port taken by another copy on the same computer). */
static int s_pick;
static int s_told;                  /* the player has seen that a join was refused */

static void set_text(void)
{
    static const char *const k_mode[] = { "Multiplayer: Off", "Multiplayer: Host", "Multiplayer: Join" };
    char t[TEXT_CAP];
    int on = np_net_mode();
    uint32_t k, a[1];
    if (s_item < 0x1000u || s_text < 0x1000u) return;
    if (on) s_pick = on;
    snprintf(t, sizeof t, "%s%s", k_mode[s_pick], s_pick && on != s_pick ? " (failed)" : "");
    if (np_net_refused()) snprintf(t, sizeof t, "Multiplayer: settings differ");
    for (k = 0; k + 1 < TEXT_CAP && t[k]; k++) MEM8(s_text + k) = (uint8_t)t[k];
    MEM8(s_text + k) = 0;
    a[0] = s_text;
    vcall(s_item, 0xA8u, 1, a);                 /* SetTextLiteral */
}

/* Moves an item by (dx, dy) in the menus' 640 x 480 space (vt+0x34, as
 * the title's Build moves its legend). */
static void item_move(uint32_t it, float dx, float dy)
{
    uint32_t a[1], v = (g_esp - 0x200u) & ~0xFu;
    MEMF(v) = dx; MEMF(v + 4u) = dy; MEMF(v + 8u) = 0.0f; MEMF(v + 12u) = 1.0f;
    a[0] = v;
    g_esp -= 0x210u;                            /* keep the vector below the call's stack */
    vcall(it, 0x34u, 1, a);
    g_esp += 0x210u;
}

/* The title's rows sit just above "Press START button": a third row would
 * run into it. So START GAME and DVD CONTENT move up one row, and ours
 * takes DVD CONTENT's old place. The chain: list +0x108 first, item +0x0C
 * next, ends at list +0x10C; item +0x70 / +0x74 = x, y. */
static void layout(uint32_t list, uint32_t ours)
{
    uint32_t p, row[2] = { 0, 0 }, end = list + 0x10Cu;
    int n;
    float dx, dy;
    for (p = MEM32(list + 0x108u), n = 0; p >= 0x1000u && p != end && n < 8; p = MEM32(p + 0x0Cu), n++)
        if (p != ours && MEM32(p + 4u) < 2u) row[MEM32(p + 4u)] = p;
    if (!row[0] || !row[1]) { fprintf(stderr, "[NET] menu: title rows not found; item left where the list put it\n"); return; }
    dx = MEMF(row[1] + 0x70u) - MEMF(row[0] + 0x70u);
    dy = MEMF(row[1] + 0x74u) - MEMF(row[0] + 0x74u);
    if (dy < 8.0f || dy > 80.0f) { fprintf(stderr, "[NET] menu: title row step %.1f unexpected; not moved\n", dy); return; }
    item_move(ours, MEMF(row[1] + 0x70u) - MEMF(ours + 0x70u), MEMF(row[1] + 0x74u) - MEMF(ours + 0x74u));
    item_move(row[0], -dx, -dy);
    item_move(row[1], -dx, -dy);
    fprintf(stderr, "[NET] menu: MULTIPLAYER at %.0f,%.0f (row step %.0f)\n",
            MEMF(ours + 0x70u), MEMF(ours + 0x74u), dy);
}

static void hook_title_build(void)
{
    uint32_t state = g_ecx, list, it, txt, a[3];
    sub_00099690();
    s_item = s_text = 0;
    if (state < 0x1000u || (list = MEM32(state + 0x34u)) < 0x1000u) return;
    a[0] = TAG_TITLE; a[1] = TEXT_CAP; a[2] = 0;
    if (!(txt = gcall(sub_00150D70, 0, 3, a))) return;
    a[0] = TAG_TITLE; a[1] = ITEM_SIZE; a[2] = 0;
    if (!(it = gcall(sub_00150D70, 0, 3, a))) return;
    a[0] = it; a[1] = 0xDEADC0DEu; a[2] = ITEM_SIZE;
    gcall(sub_00150DB0, 0, 3, a);
    a[0] = state; a[1] = 0; a[2] = MEM32(MEM32(APP_GLOBAL) + 0x5Cu);
    gcall(sub_000A6840, it, 3, a);
    MEM32(it + 4u) = ITEM_ID;
    s_item = it; s_text = txt;
    set_text();
    a[0] = it;
    vcall(list, 0xA0u, 1, a);                   /* AddItem */
    layout(list, it);
}

static void hook_title_selected(void)
{
    uint32_t item = MEM32(g_esp + 4u);
    int want;
    if (item < 0x1000u || item != s_item || MEM32(item + 4u) != ITEM_ID) {
        /* START GAME after a refused join: say so once on our row instead of
         * starting; the next press starts the game, alone. */
        if (!np_net_refused()) s_told = 0;
        else if (!s_told && s_item >= 0x1000u && item >= 0x1000u && MEM32(item + 4u) == 0u) {
            s_told = 1;
            set_text();
            fprintf(stderr, "[NET] menu: a join was refused (see above): told the player\n");
            g_esp += 8u;                        /* `ret 4`, as below */
            return;
        }
        sub_000971D0();
        return;
    }
    s_told = 0;
    want = s_pick = (s_pick + 1) % 3;
    if (np_net_set_mode(want) != want)
        fprintf(stderr, "[NET] menu: %s did not start (see above); off\n", want == 1 ? "host" : "join");
    set_text();
    g_esp += 8u;                                /* `ret 4`: return address + the item */
}

void (*np_menu_lookup(uint32_t xbox_va))(void)
{
    if (s_on < 0) {
        const char *e = getenv("XBOX_NET_MENU");
        s_on = e && *e && *e != '0';
    }
    if (!s_on) return 0;
    if (xbox_va == 0x00099690u) return hook_title_build;
    if (xbox_va == 0x000971D0u) return hook_title_selected;
    return 0;
}
