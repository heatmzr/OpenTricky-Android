/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * fe_list.h -- the pieces of a native list page of the game's menus, shared by
 * extras.c ("Extras" in Options) and customlook.c (the list of looks).
 *
 * A page of ours is a clone of 'f3stnumply' (SELECT NUMBER OF PLAYERS) with its
 * own vtable copy inside the object at `vt`, which is also how ours are told
 * apart: MEM32(s) == s + vt. A real numply object (0x4C bytes) never passes.
 * Used so far: 0x4C the mountain picker (alttracks.c), 0x50 the looks, 0x54
 * Extras. ot_tapmenu.c knows them by the same test.
 */
#ifndef FE_LIST_H
#define FE_LIST_H
#include <stdint.h>
#include <string.h>
#include "recomp/recomp_types.h"

void sub_00150D70(void);            /* Arena_Alloc(name, size, flags) cdecl -> eax */
void sub_00150DB0(void);            /* Mem_Fill(ptr, val, size) cdecl */
void sub_00085BE0(void);            /* cFEState_ctor */
void sub_00087300(void);            /* cFEState_BuildFramedList(textId, y, legend), ret 12 */
void sub_000A6840(void);            /* cFE3DWText_ctor(state, list, font), ret 12 */
void sub_00087350(void);            /* cFEState_LayoutList */

#define FE_APP       0x001E3C7Cu
#define FE_NUMPLY_VT 0x00196578u
#define FE_TAG_PAGE  0x00196ADCu    /* "f3stnumply" */
#define FE_TAG_ROW   0x00198670u    /* "f3wsngltxt" */
#define FE_TEXT_VT   0x00199BB0u    /* cFE3DWText */
#define FE_TITLE_ID  0xDABu         /* SELECT NUMBER OF PLAYERS, relabelled */
#define FE_ROW_SIZE  0x110u
#define FE_VT_SIZE   0x70u
#define FE_UNUSED    __attribute__((unused))

/* ── calls into the game: registers and stack as they were afterwards ── */
FE_UNUSED static uint32_t gcall(void (*fn)(void), uint32_t ecx, int n, const uint32_t *args)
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

FE_UNUSED static uint32_t vcall(uint32_t obj, uint32_t slot, int n, const uint32_t *args)
{
    void (*fn)(void) = recomp_resolve_icall(MEM32(MEM32(obj) + slot));
    return fn ? gcall(fn, obj, n, args) : 0;
}

/* ── strings and colours in the game's memory ── */
FE_UNUSED static void put_str(uint32_t at, const char *t, size_t cap)
{
    size_t k;
    for (k = 0; k + 1 < cap && t[k]; k++) MEM8(at + k) = (uint8_t)t[k];
    MEM8(at + k) = 0;
}

FE_UNUSED static void put_wstr(uint32_t at, const char *t, size_t cap)     /* UTF-16, cap in characters */
{
    size_t k;
    for (k = 0; k + 1 < cap && t[k]; k++) MEM16(at + 2u * k) = (uint16_t)(uint8_t)t[k];
    MEM16(at + 2u * k) = 0;
}

FE_UNUSED static void put_colours(uint32_t ones, uint32_t gold)
{
    int i;
    for (i = 0; i < 4; i++) MEMF(ones + 4u * (uint32_t)i) = 1.0f;
    MEMF(gold) = 1.0f; MEMF(gold + 4u) = 0.953f; MEMF(gold + 8u) = 0.729f; MEMF(gold + 12u) = 0.106f;
}

/* ── rows ── */
/* An 'f3wsngltxt' row like the game's (0x088140's loop, 0x097FD0), not in the list yet. */
FE_UNUSED static uint32_t row_new(uint32_t tag, uint32_t state, uint32_t list, uint32_t size)
{
    uint32_t a[3], it;
    a[0] = tag; a[1] = size; a[2] = 0;
    if (!(it = gcall(sub_00150D70, 0, 3, a))) return 0;
    a[0] = it; a[1] = 0xDEADC0DEu; a[2] = size;
    gcall(sub_00150DB0, 0, 3, a);
    a[0] = state; a[1] = list; a[2] = MEM32(MEM32(FE_APP) + 0x5Cu);
    gcall(sub_000A6840, it, 3, a);
    return it;
}

/* Its label (the pointer is kept, not copied), colours and id; into the list. */
FE_UNUSED static void row_add(uint32_t list, uint32_t it, uint32_t label, uint32_t ones, uint32_t gold, uint32_t id)
{
    uint32_t a[1];
    MEM32(it + 0xF8u) = MEM32(0x00197BB8u);         /* item scale */
    a[0] = label;
    vcall(it, 0xA8u, 1, a);                          /* SetTextLiteral */
    a[0] = gold;
    vcall(it, 0x80u, 1, a);                          /* highlighted */
    a[0] = ones;
    vcall(it, 0x84u, 1, a);                          /* not highlighted */
    vcall(it, 0x24u, 1, a);
    MEM32(it + 4u) = id;
    a[0] = it;
    vcall(list, 0xA0u, 1, a);                        /* AddItem */
}

FE_UNUSED static uint32_t focused_id(uint32_t state, uint32_t none)
{
    uint32_t list = MEM32(state + 0x34u), item;
    if (list < 0x1000u || (item = MEM32(list + 0x120u)) < 0x1000u) return none;
    return MEM32(item + 4u);
}

/* ── the page ── */
FE_UNUSED static int page_is(uint32_t s, uint32_t vt) { return s >= 0x1000u && MEM32(s) == s + vt; }

/* A new page of `size` bytes, not built yet. onfocus: the game's address for
 * the OnFocus slot (0x085510 = the base's). */
FE_UNUSED static uint32_t page_new(uint32_t vt, uint32_t size, uint32_t onfocus)
{
    const struct { uint32_t slot, fn; } k_slots[] = {
        { 0x34, 0x085CA0 },     /* type 0xF, a page over Options */
        { 0x38, 0x085420 },     /* OnResume: base */
        { 0x44, 0x085D50 },     /* Update: base (numply's disables item 1 with one pad) */
        { 0x4C, 0x0B5C10 },     /* on shown: stub */
        { 0x50, 0x0B5C10 },     /* on left forward: stub (numply's moves the camera) */
        { 0x58, onfocus },
    };
    uint32_t a[3], s, i;
    a[0] = FE_TAG_PAGE; a[1] = size; a[2] = 0;
    if (!(s = gcall(sub_00150D70, 0, 3, a))) return 0;
    a[0] = s; a[1] = 0xDEADC0DEu; a[2] = size;
    gcall(sub_00150DB0, 0, 3, a);
    gcall(sub_00085BE0, s, 0, 0);
    for (i = 0; i < FE_VT_SIZE; i += 4) MEM32(s + vt + i) = MEM32(FE_NUMPLY_VT + i);
    for (i = 0; i < sizeof k_slots / sizeof k_slots[0]; i++) MEM32(s + vt + k_slots[i].slot) = k_slots[i].fn;
    MEM32(s) = s + vt;
    return s;
}

/* Build, first half: the frame and an empty list (returned). */
FE_UNUSED static uint32_t page_frame(uint32_t s)
{
    uint32_t a[3];
    a[0] = FE_TITLE_ID; a[1] = 0x43420000u; a[2] = 0x000Au;     /* 194.0f; legend: select, back */
    MEM8(s + 0x18u) = 0;                                         /* no Options here */
    gcall(sub_00087300, s, 3, a);
    return MEM32(s + 0x34u);
}

/* Build, second half: laid out, the cursor on row `cursor`, the title set. */
FE_UNUSED static void page_finish(uint32_t s, uint32_t title, uint32_t cursor)
{
    uint32_t a[1], g, p;
    int n;
    gcall(sub_00087350, s, 0, 0);
    MEM32(s + 0x1Cu) = 0;
    MEM8(s + 0x24u) = 1;
    a[0] = cursor;
    vcall(MEM32(s + 0x34u), 0xACu, 1, a);
    g = MEM32(s + 0x38u);                                        /* the title widget showing FE_TITLE_ID */
    for (n = 0, p = g >= 0x1000u ? MEM32(g + 0x100u) : 0; p >= 0x1000u && p != g + 0x104u && n < 32;
         n++, p = MEM32(p + 0x0Cu))
        if (MEM32(p) == FE_TEXT_VT && MEM32(p + 0x100u) == FE_TITLE_ID) {
            a[0] = title;
            vcall(p, 0xA8u, 1, a);
            break;
        }
}
#endif
