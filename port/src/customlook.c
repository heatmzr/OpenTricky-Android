/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * customlook.c -- "Custom Look" (customlook.h): the player's own rider looks.
 *
 * How to make a look: docs/custom-riders.md. The looks are folders in
 * <game folder>/looks, or in XBOX_CUSTOM_LOOK=<folder>:
 *
 *     <looks>/<Name>/data/char/...     rider files (riderfiles.c), e.g. mdlxbx.big
 *     <looks>/<Name>/designs/<key>_<w>x<h>.png  textures by key (nv2a_designs.c)
 *
 * With at least one there, Options > Extras (extras.c) has a "Custom look" row,
 * which opens a native list: "Original" and one row per folder. Picking a row
 * makes that look the active one (rider files and pictures), remembered in
 * <looks>/active.txt, and goes back to Extras. Its pictures show from the next
 * time the game loads the rider (the race). Its models need a restart: the
 * game opens mdlxbx.big once, at start. One look at a time, for every rider
 * whose files or pictures it holds.
 * XBOX_CUSTOM_LOOK unset (the default): the remembered look is not put on at
 * start; the first look picked switches that on (CustomLook in settings.ini).
 * =0: no looks at all. With no look folder no hook is handed out.
 * Looks are made on the player's own machine from their own disc
 * (port/tools: mxf.py, rider_designs.py); nothing of the game is shipped.
 *
 * The list is a page of fe_list.h, its vtable at +0x50. Every hook here hands
 * any other object to `next` (the hook alttracks would have given, if any) or
 * to the game's own function.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>                /* elsewhere the port's shim: GetModuleFileNameA */
#include <dirent.h>
#include "customlook.h"
#include "extras.h"
#include "fe_list.h"
#include "riderfiles.h"

void designs_set_look(const char *dir);     /* xboxrecomp nv2a_designs.c */

void sub_00097F90(void);            /* NumPlayers_Build, thiscall */
void sub_00097F50(void);            /* NumPlayers_CreateNext, thiscall -> state */
void sub_00098120(void);            /* cFEState_OnItemSelected(item), thiscall, ret 4 */

#define LOOK_MAX  15                /* rows: Original + 15 looks */
#define CL_VT     0x50u             /* our list: state 0x4C, pad, vtable 0x70, then: */
#define CL_LABEL  0xC0u             /* (1 + LOOK_MAX) labels of 32 */
#define CL_TITLE  (CL_LABEL + 32u * (1u + LOOK_MAX))
#define CL_ONES   (CL_TITLE + 32u)  /* vec4 {1,1,1,1} */
#define CL_GOLD   (CL_ONES + 16u)   /* vec4, the highlight colour the game's lists use */
#define CL_SIZE   (CL_GOLD + 16u)

static int  s_state = -1;           /* -1 not read, 0 off, 1 on */
static char s_dir[1024];            /* the looks folder */
static char s_names[LOOK_MAX][32];
static int  s_n, s_active;          /* s_active: 0 Original, k = s_names[k-1] */
static int  s_saved_on;             /* XBOX_CUSTOM_LOOK was set (CustomLook in settings.ini, or the environment) */
static void (*s_next[3])(void);     /* numply build, numply next, item selected */

/* ── looks on disk ── */
static void look_path(char *out, size_t cap, int k, const char *sub)
{
    snprintf(out, cap, "%s/%s%s%s", s_dir, s_names[k - 1], sub[0] ? "/" : "", sub);
}

/* 1; 0 when the choice could not be written to active.txt */
static int apply(int k, int save)
{
    int ok = 1;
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
            if (fclose(f) != 0) ok = 0;
        } else ok = 0;
    }
    return ok;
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
    s_saved_on = e && e[0];
    if (s_saved_on && (!strcmp(e, "0") || !strcmp(e, "off") || !strcmp(e, "OFF"))) return 0;
    if (!s_saved_on || !strcmp(e, "1")) {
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
    if (!s_n) {
        if (s_saved_on) { printf("CustomLook: no look in %s\n", s_dir); fflush(stdout); }
        return 0;
    }
    s_state = 1;
    printf("CustomLook: %s, %d look(s) in %s\n", s_saved_on ? "on" : "off until one is picked", s_n, s_dir);
    snprintf(p, sizeof p, "%s/active.txt", s_dir);
    if (s_saved_on && (f = fopen(p, "r")) != NULL) {
        if (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            for (i = 0; i < s_n; i++) if (!strcmp(line, s_names[i])) apply(i + 1, 0);
        }
        fclose(f);
    }
    fflush(stdout);
    return 1;
}

int customlook_count(void) { return on() ? s_n : 0; }
const char *customlook_active(void) { return on() && s_active ? s_names[s_active - 1] : "Original"; }

/* ── the list of looks ── */
uint32_t customlook_page(void)
{
    uint32_t s;
    int i;
    if (!on() || !(s = page_new(CL_VT, CL_SIZE, 0x085510u))) return 0;
    put_str(s + CL_LABEL, "Original", 32);
    for (i = 0; i < s_n; i++) put_str(s + CL_LABEL + 32u * (uint32_t)(i + 1), s_names[i], 32);
    put_str(s + CL_TITLE, "CUSTOM LOOK", 32);
    put_colours(s + CL_ONES, s + CL_GOLD);
    printf("CustomLook: list opened (%d look(s))\n", s_n);
    fflush(stdout);
    return s;
}

static void hook_numply_build(void)
{
    uint32_t s = g_ecx, list, it;
    int i;
    if (!page_is(s, CL_VT)) { (s_next[0] ? s_next[0] : sub_00097F90)(); return; }
    list = page_frame(s);
    for (i = 0; i <= s_n; i++)
        if ((it = row_new(FE_TAG_ROW, s, list, FE_ROW_SIZE)) != 0)
            row_add(list, it, s + CL_LABEL + 32u * (uint32_t)i, s + CL_ONES, s + CL_GOLD, (uint32_t)i);
    page_finish(s, s + CL_TITLE, (uint32_t)s_active);            /* the cursor on the active look */
    g_esp += 4;                                     /* ret */
}

static void hook_numply_next(void)                  /* not reached (a pick goes back); never SetPlayerCount */
{
    if (!page_is(g_ecx, CL_VT)) { (s_next[1] ? s_next[1] : sub_00097F50)(); return; }
    g_esp += 4;
    g_eax = 0;
}

/* a pick: the look becomes active, and back to Extras */
static void hook_item_selected(void)
{
    uint32_t s = g_ecx, a[1];
    int k, ok;
    if (!page_is(s, CL_VT)) { (s_next[2] ? s_next[2] : sub_00098120)(); return; }
    k = (int)focused_id(s, 0);
    ok = apply(k, 1);
    extras_look_picked(k > 0 && !s_saved_on, ok);
    if (k > 0) s_saved_on = 1;
    a[0] = 0;
    vcall(s, 0x10u, 1, a);                          /* LeaveBack, as OnBack 0x085500 calls it */
    g_esp += 8;                                     /* ret 4 */
}

void (*customlook_lookup(unsigned int xbox_va, void (*next)(void)))(void)
{
    static const uint32_t k_va[3] = { 0x00097F90u, 0x00097F50u, 0x00098120u };
    static void (*const k_fn[3])(void) = { hook_numply_build, hook_numply_next, hook_item_selected };
    int i;
    for (i = 0; i < 3; i++)
        if (xbox_va == k_va[i]) {
            if (!on()) return 0;
            s_next[i] = next;
            return k_fn[i];
        }
    return 0;
}
