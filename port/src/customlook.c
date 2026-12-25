/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * customlook.c -- "Custom Look" in the game's Options (customlook.h).
 *
 * How to make a look: docs/custom-riders.md. Off by default: with
 * XBOX_CUSTOM_LOOK unset no hook is handed out and Options is the game's
 * own five items. With XBOX_CUSTOM_LOOK=1 (looks in <game folder>/looks) or
 * =<folder>, Options (opened from the rider select, or anywhere it opens)
 * gets a 6th item, "Custom Look". It opens a native list: "Original" and one
 * row per look folder,
 *
 *     <looks>/<Name>/data/char/...     rider files (riderfiles.c), e.g. mdlxbx.big
 *     <looks>/<Name>/designs/<key>_<w>x<h>.png  textures by key (nv2a_designs.c)
 *
 * Picking a row makes that look the active one (rider files and pictures),
 * remembered in <looks>/active.txt, and goes back to Options. Its pictures
 * show from the next time the game loads the rider (the race). Its models
 * need a restart: the game opens mdlxbx.big once, at start. One look at a
 * time, for every rider whose files or pictures it holds.
 * Looks are made on the player's own machine from their own disc
 * (port/tools: mxf.py, rider_designs.py); nothing of the game is shipped.
 *
 * The list is a clone of 'f3stnumply' as in alttracks.c's mountain picker,
 * told apart by its vtable copy at +0x50 (MEM32(s) == s + 0x50; the picker's
 * is at +0x4C, a real numply object has neither). Every hook here hands any
 * other object to `next` (the hook alttracks would have given, if any) or to
 * the game's own function.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>                /* elsewhere the port's shim: GetModuleFileNameA */
#include <dirent.h>
#include "recomp/recomp_types.h"
#include "customlook.h"
#include "riderfiles.h"

void designs_set_look(const char *dir);     /* xboxrecomp nv2a_designs.c */

void sub_000A3260(void);            /* Options_Build, thiscall */
void sub_0009EB80(void);            /* Options_OnItemSelected(item), thiscall, ret 4 */
void sub_0009E9D0(void);            /* Options_CreateNext, thiscall -> state */
void sub_00097F90(void);            /* NumPlayers_Build, thiscall */
void sub_00097F50(void);            /* NumPlayers_CreateNext, thiscall -> state */
void sub_00098120(void);            /* cFEState_OnItemSelected(item), thiscall, ret 4 */
void sub_00150D70(void);            /* Arena_Alloc(name, size, flags) cdecl -> eax */
void sub_00150DB0(void);            /* Mem_Fill(ptr, val, size) cdecl */
void sub_00085BE0(void);            /* cFEState_ctor */
void sub_00087300(void);            /* cFEState_BuildFramedList(textId, y, legend), ret 12 */
void sub_000A6840(void);            /* cFE3DWText_ctor(state, list, font), ret 12 */
void sub_00087350(void);            /* cFEState_LayoutList */
void sub_000A1E90(void);            /* Options_OnFocus(old, new), thiscall, ret 8 */
void sub_000BDDB0(void);            /* text block: clear, thiscall */
void sub_000BE450(void);            /* text block: font, thiscall (font), ret 4 */
void sub_000BDDD0(void);            /* text block: box, thiscall (x, y, w, h), ret 16 */
void sub_000BE480(void);            /* text block: append UTF-16 text, thiscall (wstr), ret 4 */

#define APP_GLOBAL   0x001E3C7Cu
#define NUMPLY_VT    0x00196578u
#define TAG_NUMPLY   0x00196ADCu    /* "f3stnumply" */
#define TAG_SNGLTXT  0x00198670u    /* "f3wsngltxt" */
#define TEXT_VT      0x00199BB0u    /* cFE3DWText */
#define NUMPLY_TITLE 0xDABu         /* SELECT NUMBER OF PLAYERS, relabelled */
#define TAG_OPTNAME  0x00199A9Cu    /* "f3stopname": Options' top items */
#define OPT_ROW_ID   5u             /* ids 0..4 are the game's categories */

#define LOOK_MAX  15                /* rows: Original + 15 looks */
#define CL_VT     0x50u             /* our list: state 0x4C, pad, vtable 0x70, then: */
#define CL_LABEL  0xC0u             /* (1 + LOOK_MAX) labels of 32 */
#define CL_TITLE  (CL_LABEL + 32u * (1u + LOOK_MAX))
#define CL_ONES   (CL_TITLE + 32u)  /* vec4 {1,1,1,1} */
#define CL_GOLD   (CL_ONES + 16u)   /* vec4, the highlight colour the game's lists use */
#define CL_SIZE   (CL_GOLD + 16u)
/* our Options item: the item (0x110), then its label, ones, gold */
#define ROW_LABEL 0x110u
#define ROW_ONES  0x130u
#define ROW_GOLD  0x140u
#define ROW_HELP  0x150u            /* UTF-16 help line, 64 chars */
#define ROW_VEC   0x1D0u            /* a 16-aligned vec4 scratch from here (MoveBy argument) */
#define ROW_SIZE  0x1F0u
#define ROW_HELP_TEXT "Pick a custom look for the riders."

static int  s_state = -1;           /* -1 not read, 0 off, 1 on */
static char s_dir[1024];            /* the looks folder */
static char s_names[LOOK_MAX][32];
static int  s_n, s_active;          /* s_active: 0 Original, k = s_names[k-1] */
static void (*s_next[7])(void);     /* options build, options selected, options next, numply build, numply next, item selected, options focus */
static uint32_t s_optitem;          /* our Options item, for its help line */
static int  s_open;                 /* Options' "Custom Look" was picked: its CreateNext opens our list */

/* ── guest calls (as alttracks.c) ── */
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

static void put_str(uint32_t at, const char *t, size_t cap)
{
    size_t k;
    for (k = 0; k + 1 < cap && t[k]; k++) MEM8(at + k) = (uint8_t)t[k];
    MEM8(at + k) = 0;
}

static void put_colours(uint32_t ones, uint32_t gold)
{
    int i;
    for (i = 0; i < 4; i++) MEMF(ones + 4u * (uint32_t)i) = 1.0f;
    MEMF(gold) = 1.0f; MEMF(gold + 4u) = 0.953f; MEMF(gold + 8u) = 0.729f; MEMF(gold + 12u) = 0.106f;
}

/* an 'f3wsngltxt' row like the game's (0x088140's loop, 0x097FD0) */
static uint32_t add_row(uint32_t tag, uint32_t state, uint32_t list, uint32_t size, uint32_t label, uint32_t ones, uint32_t gold, uint32_t id)
{
    uint32_t a[3], it;
    a[0] = tag; a[1] = size; a[2] = 0;
    if (!(it = gcall(sub_00150D70, 0, 3, a))) return 0;
    a[0] = it; a[1] = 0xDEADC0DEu; a[2] = size;
    gcall(sub_00150DB0, 0, 3, a);
    a[0] = state; a[1] = list; a[2] = MEM32(MEM32(APP_GLOBAL) + 0x5Cu);
    gcall(sub_000A6840, it, 3, a);
    if (!label) {                                   /* the Options item: its strings live in its tail */
        label = it + ROW_LABEL; ones = it + ROW_ONES; gold = it + ROW_GOLD;
        put_str(label, "Custom Look", 32);
        put_colours(ones, gold);
        {
            const char *h = ROW_HELP_TEXT;
            uint32_t k;
            for (k = 0; k < 63u && h[k]; k++) MEM16(it + ROW_HELP + 2u * k) = (uint16_t)(uint8_t)h[k];
            MEM16(it + ROW_HELP + 2u * k) = 0;
        }
    }
    MEM32(it + 0xF8u) = MEM32(0x00197BB8u);         /* item scale */
    a[0] = label;
    vcall(it, 0xA8u, 1, a);                          /* SetTextLiteral (keeps the pointer) */
    a[0] = gold;
    vcall(it, 0x80u, 1, a);                          /* highlighted */
    a[0] = ones;
    vcall(it, 0x84u, 1, a);                          /* not highlighted */
    vcall(it, 0x24u, 1, a);
    MEM32(it + 4u) = id;
    a[0] = it;
    vcall(list, 0xA0u, 1, a);                        /* AddItem */
    return it;
}

static uint32_t focused_id(uint32_t state, uint32_t none)
{
    uint32_t list = MEM32(state + 0x34u), item;
    if (list < 0x1000u || (item = MEM32(list + 0x120u)) < 0x1000u) return none;
    return MEM32(item + 4u);
}

/* ── looks on disk ── */
static void look_path(char *out, size_t cap, int k, const char *sub)
{
    snprintf(out, cap, "%s/%s%s%s", s_dir, s_names[k - 1], sub[0] ? "/" : "", sub);
}

static void apply(int k, int save)
{
    char p[1200];
    const char *env = getenv("XBOX_RIDER_FILES");
    s_active = k >= 0 && k <= s_n ? k : 0;
    if (s_active) {
        look_path(p, sizeof p, s_active, "");
        riderfiles_set_root(p);
        look_path(p, sizeof p, s_active, "designs");
        designs_set_look(p);
    } else {                                        /* Original: rider files as XBOX_RIDER_FILES says */
        if (env && env[0] && strcmp(env, "0") && strcmp(env, "1")) riderfiles_set_root(env);
        else riderfiles_set_root("");               /* (=1 keeps its <game folder>/riders off here) */
        designs_set_look(NULL);
    }
    printf("CustomLook: %s\n", s_active ? s_names[s_active - 1] : "Original");
    fflush(stdout);
    if (save) {
        FILE *f;
        snprintf(p, sizeof p, "%s/active.txt", s_dir);
        if ((f = fopen(p, "w")) != NULL) {
            fprintf(f, "%s\n", s_active ? s_names[s_active - 1] : "Original");
            fclose(f);
        }
    }
}

static int on(void)
{
    const char *e;
    DIR *d;
    struct dirent *de;
    char p[1200], line[64];
    FILE *f;
    int i;
    if (s_state >= 0) return s_state;
    s_state = 0;
    e = getenv("XBOX_CUSTOM_LOOK");
    if (!e || !e[0] || !strcmp(e, "0") || !strcmp(e, "off") || !strcmp(e, "OFF")) return 0;
    if (!strcmp(e, "1")) {
        char exe[MAX_PATH], *slash;
        DWORD n = GetModuleFileNameA(NULL, exe, (DWORD)sizeof exe);
        if (!n || n >= sizeof exe) return 0;
        for (slash = exe; *slash; slash++) if (*slash == '\\') *slash = '/';     /* '/' already on Android */
        if ((slash = strrchr(exe, '/')) != NULL) *slash = 0;
        snprintf(s_dir, sizeof s_dir, "%s/looks", exe);
    } else {
        snprintf(s_dir, sizeof s_dir, "%s", e);
    }
    for (i = 0; s_dir[i]; i++) if (s_dir[i] == '\\') s_dir[i] = '/';
    if ((d = opendir(s_dir)) != NULL) {
        while ((de = readdir(d)) != NULL && s_n < LOOK_MAX) {
            DIR *sub;
            if (de->d_name[0] == '.' || strlen(de->d_name) >= sizeof s_names[0]) continue;
            snprintf(p, sizeof p, "%s/%s", s_dir, de->d_name);
            if (!(sub = opendir(p))) continue;          /* folders only */
            closedir(sub);
            snprintf(s_names[s_n++], sizeof s_names[0], "%s", de->d_name);
        }
        closedir(d);
    }
    s_state = 1;
    printf("CustomLook: on, %d look(s) in %s\n", s_n, s_dir);
    snprintf(p, sizeof p, "%s/active.txt", s_dir);
    if ((f = fopen(p, "r")) != NULL) {
        if (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            for (i = 0; i < s_n; i++) if (!strcmp(line, s_names[i])) apply(i + 1, 0);
        }
        fclose(f);
    }
    fflush(stdout);
    return 1;
}

/* ── Options: a 6th item ── */
static void hook_options_build(void)
{
    uint32_t s = g_ecx, list;
    (s_next[0] ? s_next[0] : sub_000A3260)();
    if (s < 0x1000u || (list = MEM32(s + 0x34u)) < 0x1000u) return;
    s_optitem = add_row(TAG_OPTNAME, s, list, ROW_SIZE, 0, 0, 0, OPT_ROW_ID);
    if (s_optitem) {
        /* LayoutList moves the list by -0.5 x its size with MoveBy (vt+0x34 adds to +0x70), so a
         * second layout moves it twice: give back the first move (+0.5 x the old size) afterwards */
        uint32_t v = (s_optitem + ROW_VEC + 15u) & ~15u, a[1];
        float old[4];
        int k;
        for (k = 0; k < 4; k++) old[k] = MEMF(list + 0x150u + 4u * (uint32_t)k);
        gcall(sub_00087350, s, 0, 0);               /* lay the list out again with our row (fe-screens.md) */
        for (k = 0; k < 3; k++) MEMF(v + 4u * (uint32_t)k) = 0.5f * old[k];
        MEMF(v + 12u) = 0.0f;
        a[0] = v;
        vcall(list, 0x34u, 1, a);
        MEM32(s + 0x1Cu) = 0;                       /* as the build's own end */
    }
}

/* Options' help line reads a 5-entry table by item id; for our row write our own line,
 * as cFEHelpText_SetTextId 0x0A67E0 / 0x0A5110 do with a .loc string */
static void hook_options_focus(void)
{
    uint32_t s = g_ecx, nw = MEM32(g_esp + 8u), hb, t, a[4];
    (s_next[6] ? s_next[6] : sub_000A1E90)();
    if (!s_optitem || nw != s_optitem || (int32_t)MEM32(s + 0x70u) != -1) return;
    if ((hb = MEM32(s + 0x44u)) < 0x1000u) return;
    t = hb + 0x108u;
    gcall(sub_000BDDB0, t, 0, 0);
    a[0] = MEM32(hb + 0xF0u);
    gcall(sub_000BE450, t, 1, a);
    a[0] = MEM32(hb + 0x70u); a[1] = MEM32(hb + 0x74u); a[2] = MEM32(hb + 0xE0u); a[3] = MEM32(hb + 0xE4u);
    gcall(sub_000BDDD0, t, 4, a);
    a[0] = s_optitem + ROW_HELP;
    gcall(sub_000BE480, t, 1, a);
    MEM8(hb + 0xFDu) = 1;
    vcall(hb, 0x9Cu, 0, a);
}

/* a pick in Options: ours leaves forward to our list (Options' own code would
 * index its 5-entry category array with id 5) */
static void hook_options_selected(void)
{
    uint32_t s = g_ecx, item = MEM32(g_esp + 4u), a[1];
    if (item < 0x1000u || MEM32(item + 4u) != OPT_ROW_ID || (int32_t)MEM32(s + 0x70u) != -1) {
        (s_next[1] ? s_next[1] : sub_0009EB80)();
        return;
    }
    s_open = 1;
    a[0] = 0;
    vcall(s, 0x14u, 1, a);                          /* LeaveForward, as 0x098120 calls it */
    g_esp += 8;                                     /* ret 4 */
}

static uint32_t list_new(void);
static void hook_options_next(void)
{
    uint32_t l;
    if (!s_open || !(l = list_new())) { s_open = 0; (s_next[2] ? s_next[2] : sub_0009E9D0)(); return; }
    s_open = 0;
    printf("CustomLook: list opened (%d look(s))\n", s_n);
    fflush(stdout);
    g_esp += 4;                                     /* ret */
    g_eax = l;
}

static int ours(uint32_t s) { return s >= 0x1000u && MEM32(s) == s + CL_VT; }

static uint32_t list_new(void)
{
    static const struct { uint32_t slot, fn; } k_slots[] = {
        { 0x34, 0x085CA0 },     /* type 0xF, a page over Options */
        { 0x38, 0x085420 },     /* OnResume: base */
        { 0x44, 0x085D50 },     /* Update: base (numply's disables item 1 with one pad) */
        { 0x4C, 0x0B5C10 },     /* on shown: stub */
        { 0x50, 0x0B5C10 },     /* on left forward: stub (numply's moves the camera) */
        { 0x58, 0x085510 },     /* OnFocus: base */
    };
    uint32_t a[3], s, i;
    a[0] = TAG_NUMPLY; a[1] = CL_SIZE; a[2] = 0;
    if (!(s = gcall(sub_00150D70, 0, 3, a))) return 0;
    a[0] = s; a[1] = 0xDEADC0DEu; a[2] = CL_SIZE;
    gcall(sub_00150DB0, 0, 3, a);
    gcall(sub_00085BE0, s, 0, 0);
    for (i = 0; i < 0x70u; i += 4) MEM32(s + CL_VT + i) = MEM32(NUMPLY_VT + i);
    for (i = 0; i < sizeof k_slots / sizeof k_slots[0]; i++) MEM32(s + CL_VT + k_slots[i].slot) = k_slots[i].fn;
    MEM32(s) = s + CL_VT;
    put_str(s + CL_LABEL, "Original", 32);
    for (i = 0; i < (uint32_t)s_n; i++) put_str(s + CL_LABEL + 32u * (i + 1u), s_names[i], 32);
    put_str(s + CL_TITLE, "CUSTOM LOOK", 32);
    put_colours(s + CL_ONES, s + CL_GOLD);
    return s;
}

/* ── our list ── */
static void list_build(uint32_t s)
{
    uint32_t a[3], list, g, p;
    int i, n;
    a[0] = NUMPLY_TITLE; a[1] = 0x43420000u; a[2] = 0x000Au;    /* 194.0f; legend: select, back */
    MEM8(s + 0x18u) = 0;                                         /* no Options here */
    gcall(sub_00087300, s, 3, a);
    list = MEM32(s + 0x34u);
    for (i = 0; i <= s_n; i++)
        add_row(TAG_SNGLTXT, s, list, 0x110u, s + CL_LABEL + 32u * (uint32_t)i, s + CL_ONES, s + CL_GOLD, (uint32_t)i);
    gcall(sub_00087350, s, 0, 0);
    MEM32(s + 0x1Cu) = 0;
    MEM8(s + 0x24u) = 1;
    a[0] = (uint32_t)s_active;
    vcall(list, 0xACu, 1, a);                                    /* the cursor on the active look */
    g = MEM32(s + 0x38u);                                        /* the title widget showing NUMPLY_TITLE */
    for (n = 0, p = g >= 0x1000u ? MEM32(g + 0x100u) : 0; p >= 0x1000u && p != g + 0x104u && n < 32;
         n++, p = MEM32(p + 0x0Cu))
        if (MEM32(p) == TEXT_VT && MEM32(p + 0x100u) == NUMPLY_TITLE) {
            a[0] = s + CL_TITLE;
            vcall(p, 0xA8u, 1, a);
            break;
        }
}

static void hook_numply_build(void)
{
    uint32_t s = g_ecx;
    if (!ours(s)) { (s_next[3] ? s_next[3] : sub_00097F90)(); return; }
    list_build(s);
    g_esp += 4;                                     /* ret */
}

static void hook_numply_next(void)                  /* not reached (a pick goes back); never SetPlayerCount */
{
    if (!ours(g_ecx)) { (s_next[4] ? s_next[4] : sub_00097F50)(); return; }
    g_esp += 4;
    g_eax = 0;
}

/* a pick: the look becomes active, and back to Options */
static void hook_item_selected(void)
{
    uint32_t s = g_ecx, a[1];
    if (!ours(s)) { (s_next[5] ? s_next[5] : sub_00098120)(); return; }
    apply((int)focused_id(s, 0), 1);
    a[0] = 0;
    vcall(s, 0x10u, 1, a);                          /* LeaveBack, as OnBack 0x085500 calls it */
    g_esp += 8;                                     /* ret 4 */
}

void (*customlook_lookup(unsigned int xbox_va, void (*next)(void)))(void)
{
    static const uint32_t k_va[7] = { 0x000A3260u, 0x0009EB80u, 0x0009E9D0u, 0x00097F90u, 0x00097F50u, 0x00098120u,
                                      0x000A1E90u };
    static void (*const k_fn[7])(void) = { hook_options_build, hook_options_selected, hook_options_next,
                                           hook_numply_build, hook_numply_next, hook_item_selected,
                                           hook_options_focus };
    int i;
    for (i = 0; i < 7; i++)
        if (xbox_va == k_va[i]) {
            if (!on()) return 0;
            s_next[i] = next;
            return k_fn[i];
        }
    return 0;
}
