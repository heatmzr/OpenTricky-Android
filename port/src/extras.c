/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * extras.c -- "Extras" in the game's Options (extras.h).
 *
 * Options gets a 6th item after the game's own five. It opens a native list
 * with this project's additions a player may want to change while playing:
 *
 *     Controls guide   phone, tablet (Off, Once, Every start, Hints only), Quest (Off, On)
 *     Santa hats       In December, Always, Never
 *     Custom look      opens the list of looks (customlook.c), when there is one
 *     Tilt steering    phone, tablet: Off, On
 *     Sharper picture  phone, tablet: 100, 125 percent (RenderScale; 150 not until 125 is measured on a phone)
 *     Music in menus   phone, tablet: Pauses, Plays on (your music app)
 *     Frame rate on screen   phone, tablet, TV: Off, On
 *     Mountain packs   while a track pack is on: opens a second page with
 *                      Far mountains, More objects, Races on the pack, Moving lift chairs
 *
 * Only what works on the device is listed; with nothing to list (a TV without
 * looks or a pack) there is no Extras item. Select changes a row's value, back
 * leaves. A choice is saved in settings.ini at once, one line, and holds from
 * then on: right away, or from the next start (the help line says so). Tilt
 * steering is kept in touch_layout.txt, as the touch editor's own button does. A variable set in the env file wins, as
 * always: its row says where to change it. The defaults are unchanged.
 * XBOX_EXTRAS=0: no item, the game's own Options. =all: every row, on any
 * device (tests of the page; a row for another device changes only its text).
 *
 * The page is one of fe_list.h, its vtable at +0x54. The rows are the game's
 * plain text rows, the value part of the text. Every hook here hands any other
 * object to `next` or to the game's own function.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>                /* elsewhere the port's shim: _putenv_s */
#include "customlook.h"
#include "extras.h"
#include "fe_list.h"
#include "launcher.h"
#include "settings.h"
#include "xmashats.h"

#if defined(__ANDROID__)
const char *ot_android_base(void);
#endif
#if defined(OT_PHONE)
void ot_guide_restart(const char *base_dir);            /* android/ot_guide.c */
int  ot_touch_tilt_on(void);                            /* android/ot_touch.c */
int  ot_touch_tilt_set(int on);
int  ot_audio_mix_menus_play(void);                      /* android/ot_audio_mix.c */
void ot_audio_mix_set_menus_play(int play);                     /* android/ot_audio_mix.c */
void d3d8_SetShowFps(int on);
int  d3d8_GetShowFps(void);
#endif

void sub_000A3260(void);            /* Options_Build, thiscall */
void sub_0009EB80(void);            /* Options_OnItemSelected(item), thiscall, ret 4 */
void sub_0009E9D0(void);            /* Options_CreateNext, thiscall -> state */
void sub_000A1E90(void);            /* Options_OnFocus(old, new), thiscall, ret 8 */
void sub_00097F90(void);            /* NumPlayers_Build, thiscall */
void sub_00097F50(void);            /* NumPlayers_CreateNext, thiscall -> state */
void sub_00098120(void);            /* cFEState_OnItemSelected(item), thiscall, ret 4 */
void sub_00085510(void);            /* cFEState_OnFocus(old, new), thiscall, ret 8 */
void sub_000BDDB0(void);            /* text block: clear, thiscall */
void sub_000BE450(void);            /* text block: font, thiscall (font), ret 4 */
void sub_000BDDD0(void);            /* text block: box, thiscall (x, y, w, h), ret 16 */
void sub_000BE480(void);            /* text block: append UTF-16 text, thiscall (wstr), ret 4 */

/* ── what can be changed ── */
enum { X_GUIDE, X_HATS, X_LOOK, X_TILT, X_SHARP, X_MUSIC, X_FPS, X_PACKS,        /* the page */
       X_FAR, X_POOL, X_RACES, X_CHAIRS, X_COUNT };                             /* the second, "Mountain packs" */
#define X_SECOND X_FAR

typedef struct {
    const char *name;               /* the row: "<name>: <value>", 28 characters at most */
    int         setting;            /* settings.h; -1: not in settings.ini */
    const char *env;
    int         restart;            /* 1: read once at start */
    int         n;
    struct { const char *value, *token, *env, *help; } v[4];    /* shown, in settings.ini, the variable, the help line (50 at most) */
} Extra;

#define FAR_HELP  "Land out to the horizon on packs that have it."
#define POOL_HELP "Room for twice as many trees and signs."
#define TILT_HELP "Turn the phone like a wheel to steer."
#define TILT_HELP_TABLET "Turn the tablet like a wheel to steer."
#define SHARP_HELP "More detail. May warm the phone and use battery."
#define SHARP_HELP_TABLET "More detail. May warm the tablet and use battery."
#define FPS_HELP "Shows the frames per second on screen."
#define PACKS_HELP "Settings for the mountain pack you added."
#define RACES_HELP "Race and Showoff on the pack as well as Freeride."
#define CHAIRS_HELP "Lift chairs move on packs that have lifts."
#define LOOK_HELP "Rider looks you made from your own disc."
#define RESTART_HELP "Takes effect the next time you start the game."
#define FIXED_HELP   "Set in SSX Tricky env.txt. Change it there."
#define UNSAVED_HELP "Could not be saved."
#define PICKED_HELP  "New pictures next race. Models after a restart."

static const Extra k_extra[X_COUNT] = {
#if defined(OT_PHONE)
    [X_GUIDE] = { "Controls guide", S_CONTROLS_GUIDE, "OT_TOUCH_GUIDE", 0, 4, {
        { "Off",         "off",   "0",     "Shows how the touch controls work." },
        { "Once",        "once",  "1",     "Shows the guide once on Select Mode." },
        { "Every start", "every", "again", "Shows the guide each time you start the game." },
        { "Hints only",  "hints", "hints", "Only a line at the top where a button is needed." } } },
#else
    [X_GUIDE] = { "Controls guide", S_CONTROLS_GUIDE, "OT_VR_GUIDE", 1, 2, {
        { "Off", "off",  "0", "Shows what the controller buttons do." },
        { "On",  "once", "1", "Shows what the controller buttons do." } } },
#endif
    [X_HATS] = { "Santa hats", S_XMAS_HATS, "XBOX_XMAS_HATS", 0, 3, {
        { "In December", "auto", "auto", "A Santa hat on every rider all December." },
        { "Always",      "on",   "on",   "A Santa hat on every rider all year." },
        { "Never",       "off",  "off",  "No Santa hats." } } },
    [X_LOOK] = { "Custom look", S_CUSTOM_LOOK, "XBOX_CUSTOM_LOOK", 0, 0, { { 0, 0, 0, 0 } } },
    [X_TILT] = { "Tilt steering", -1, "OT_TOUCH_TILT", 0, 2, {
        { "Off", "0", "0", TILT_HELP }, { "On", "1", "1", TILT_HELP } } },
    [X_SHARP] = { "Sharper picture", S_RENDER_SCALE, "XBOX_RENDER_SCALE", 1, 2, {
        { "100 percent", "100", "100", "The picture at its normal size." },
        { "125 percent", "125", "125", SHARP_HELP } } },
    [X_MUSIC] = { "Music in menus", S_MUSIC_MENUS, "OT_MUSIC_MENUS", 0, 2, {
        { "Pauses",   "pause", "pause", "Your music pauses in menus and plays in races." },
        { "Plays on", "play",  "play",  "Your music app keeps playing in the menus." } } },
    [X_FPS] = { "Frame rate on screen", S_SHOW_FPS, "XBOX_SHOW_FPS", 0, 2, {
        { "Off", "0", "0", FPS_HELP }, { "On", "1", "1", FPS_HELP } } },
    [X_PACKS] = { "Mountain packs", -1, "", 0, 0, { { 0, 0, 0, 0 } } },
    [X_RACES] = { "Races on the pack", S_PACK_RACES, "XBOX_ALTTRACKS_RACE", 1, 2, {
        { "Off", "0", "0", RACES_HELP }, { "On", "1", "1", RACES_HELP } } },
    [X_CHAIRS] = { "Moving lift chairs", S_PACK_CHAIRS, "XBOX_ALTTRACKS_CHAIRS", 1, 2, {
        { "Off", "0", "0", CHAIRS_HELP }, { "On", "1", "1", CHAIRS_HELP } } },
    [X_FAR] = { "Far mountains", S_FAR_LAND, "XBOX_FAR_LAND", 1, 2, {
        { "Off", "0", "0", FAR_HELP }, { "On", "1", "1", FAR_HELP } } },
    [X_POOL] = { "More objects", S_DRAW_POOL, "XBOX_DRAW_POOL", 1, 2, {
        { "Off", "0", "0", POOL_HELP }, { "On", "1", "1", POOL_HELP } } },
};

static int s_val[X_COUNT], s_start[X_COUNT];    /* the value chosen, the one the game started with */
static int s_unsaved[X_COUNT];                  /* the last change did not get into settings.ini */
static int s_read, s_look_new;
static int s_sharp_other;                       /* a RenderScale from the .ini that is not one of the row's (value -1), in percent */

static int env_is(const char *e, const char *a) { return e && !strcmp(e, a); }

static void values_read(void)
{
    int i, k;
#if defined(OT_PHONE)
    s_val[X_TILT] = ot_touch_tilt_on();                 /* the touch editor changes it too */
    s_val[X_FPS] = d3d8_GetShowFps() != 0;
    s_val[X_MUSIC] = ot_audio_mix_menus_play();
#endif
    if (s_read) return;
    s_read = 1;
    for (i = 0; i < X_COUNT; i++) {
        const char *e = getenv(k_extra[i].env);
        for (k = 1; k < k_extra[i].n; k++) if (env_is(e, k_extra[i].v[k].env)) s_val[i] = k;
        /* the other spellings the code reads */
        if (i == X_HATS && env_is(e, "1")) s_val[i] = 1;
        if (i == X_HATS && env_is(e, "0")) s_val[i] = 2;
        if (i == X_SHARP && !s_val[i] && e && atoi(e) > 0 && atoi(e) != 100) {
            s_val[i] = -1;                              /* shown as it is until the player presses */
            s_sharp_other = atoi(e);
        }
        if (i == X_FAR && e && e[0] && strcmp(e, "0") && strcmp(e, "off") && strcmp(e, "OFF")) s_val[i] = 1;    /* also a file */
#if defined(OT_PHONE)
        if (i == X_GUIDE && !s_val[i] && e && e[0] && strcmp(e, "0")) s_val[i] = 1;
#else
        if (i == X_GUIDE && e && atof(e) != 0.0) s_val[i] = 1;
#endif
        s_start[i] = s_val[i];
    }
}

static int fixed(int i)
{
    if (i == X_LOOK || i == X_TILT || i == X_PACKS) return 0;
    if (i == X_FPS) return env_is(getenv("XBOX_SHOW_FPS"), "1");       /* 0 is in every first-run env file (main.c) */
    return launcher_env_was_set(k_extra[i].env);
}

/* does this row do anything on this device, as it was started? */
static int applies(int i)
{
    const char *tv = getenv("OT_FORM"), *pack = getenv("XBOX_ALTTRACKS");
    const char *music = getenv("OT_MUSIC_MODE");
    int is_tv = env_is(tv, "tv");
    (void)music;
    switch (i) {
#if defined(__ANDROID__)
    case X_GUIDE: return !is_tv;
#endif
    case X_HATS:  return !is_tv;            /* not measured on a TV yet: the app keeps them off */
    case X_LOOK:  return customlook_count() > 0;
#if defined(OT_PHONE)
    case X_TILT:
    case X_SHARP: return !is_tv;
    case X_MUSIC: return !is_tv && (!music || !music[0] || !strcmp(music, "auto"));    /* the other modes don't look at it */
    case X_FPS:   return 1;
#endif
    case X_PACKS:
    case X_FAR:
    case X_POOL:
    case X_RACES:
    case X_CHAIRS: return pack && pack[0] && strcmp(pack, "0") && strcmp(pack, "off") && strcmp(pack, "OFF");
    default:      return 0;
    }
}

static int shown(int i) { return applies(i) || env_is(getenv("XBOX_EXTRAS"), "all"); }

static int any_shown(void)
{
    static int s = -1;
    if (s < 0) {
        const char *e = getenv("XBOX_EXTRAS");
        int i;
        for (s = 0, i = 0; i < X_COUNT; i++) s |= shown(i);
        if (env_is(e, "0")) s = 0;
    }
    return s;
}

static void change(int i)
{
    const Extra *x = &k_extra[i];
    s_val[i] = (s_val[i] + 1) % x->n;
    if (applies(i)) s_unsaved[i] = x->setting >= 0 && launcher_save_setting(x->setting, x->v[s_val[i]].token) < 0;
#if defined(OT_PHONE)
    if (i == X_TILT) s_unsaved[i] = !ot_touch_tilt_set(s_val[i]);
    if (i == X_MUSIC) ot_audio_mix_set_menus_play(s_val[i]);
    if (i == X_FPS) d3d8_SetShowFps(s_val[i]);
#endif
    if (i == X_HATS) {
        _putenv_s(x->env, x->v[s_val[i]].env);
        xmashats_reread();
    }
    if (i == X_GUIDE) {
#if defined(OT_PHONE)
        _putenv_s(x->env, x->v[s_val[i]].env);
        ot_guide_restart(ot_android_base());
#elif defined(__ANDROID__)
        char p[1100];                       /* On also shows pages that were seen before */
        snprintf(p, sizeof p, "%s/vr_guide_seen", ot_android_base());
        if (s_val[i]) remove(p);
#endif
    }
    printf("Extras: %s: %s%s\n", x->name, x->v[s_val[i]].value, x->restart && s_val[i] != s_start[i] ? " (from the next start)" : "");
    fflush(stdout);
}

/* ── the page ── */
#define EX_VT    0x54u              /* state 0x4C, pad, vtable 0x70, then: */
#define EX_LABEL 0xD0u              /* X_COUNT labels of 32 */
#define EX_ITEM  (EX_LABEL + 32u * X_COUNT)     /* X_COUNT row widgets, 0 = not listed */
#define EX_TITLE (EX_ITEM + 4u * 16u)
#define EX_ONES  (EX_TITLE + 16u)   /* vec4 {1,1,1,1} */
#define EX_GOLD  (EX_ONES + 16u)    /* vec4, the highlight colour the game's lists use */
#define EX_HELP  (EX_GOLD + 16u)    /* UTF-16 help line, 64 characters */
#define EX_FIRST (EX_HELP + 128u)   /* the page's rows: from this one to EX_END */
#define EX_END   (EX_FIRST + 4u)
#define EX_SIZE  (EX_FIRST + 16u)

/* our Options item: the row (0x110), then its label, ones, gold, help */
#define OPT_ID    5u                /* ids 0..4 are the game's categories */
#define OPT_TAG   0x00199A9Cu       /* "f3stopname": Options' top items */
#define OPT_LABEL 0x110u
#define OPT_ONES  0x130u
#define OPT_GOLD  0x140u
#define OPT_HELP  0x150u            /* UTF-16, 64 characters */
#define OPT_VEC   0x1D0u            /* a 16-aligned vec4 scratch from here (MoveBy argument) */
#define OPT_SIZE  0x1F0u

static void (*s_next[7])(void);     /* options build, selected, next, focus; numply build, next; item selected */
static uint32_t s_optitem;          /* our Options item */
static uint32_t s_page;             /* the Extras page last opened: alive while a list of looks is on top of it */
static int s_open, s_open_row;      /* picked: the next CreateNext opens our page, or this row's list */

static void label_text(int i, char *out, size_t cap)
{
    const Extra *x = &k_extra[i];
    if (i == X_LOOK) {
        const char *n = customlook_active();
        if (strlen(n) > 15) snprintf(out, cap, "%s: %.14s.", x->name, n);
        else snprintf(out, cap, "%s: %s", x->name, n);
    } else if (i == X_PACKS) snprintf(out, cap, "%s", x->name);
    else if (i == X_SHARP && s_val[i] < 0) snprintf(out, cap, "%s: %d percent", x->name, s_sharp_other);
    else snprintf(out, cap, "%s: %s", x->name, x->v[s_val[i]].value);
}

static const char *help_text(int i)
{
    const Extra *x = &k_extra[i];
    if (fixed(i)) return FIXED_HELP;
    if (s_unsaved[i]) return UNSAVED_HELP;
    if (i == X_LOOK) return s_look_new ? PICKED_HELP : LOOK_HELP;
    if (i == X_PACKS) return PACKS_HELP;
    if (i == X_TILT && env_is(getenv("OT_FORM"), "tablet")) return TILT_HELP_TABLET;
    if (i == X_SHARP && s_val[i] < 0) return s_sharp_other > 100 ? SHARP_HELP : k_extra[i].v[0].help;
    if (i == X_SHARP && s_val[i] > 0 && s_val[i] == s_start[i] && env_is(getenv("OT_FORM"), "tablet")) return SHARP_HELP_TABLET;
    if (x->restart && s_val[i] != s_start[i]) return RESTART_HELP;
    return x->v[s_val[i]].help;
}

/* The state's help line, as cFEHelpText_SetTextId 0x0A67E0 / 0x0A5110 write a .loc string */
static void help_write(uint32_t state, uint32_t wstr)
{
    uint32_t hb = MEM32(state + 0x44u), t, a[4];
    if (hb < 0x1000u) return;
    t = hb + 0x108u;
    gcall(sub_000BDDB0, t, 0, 0);
    a[0] = MEM32(hb + 0xF0u);
    gcall(sub_000BE450, t, 1, a);
    a[0] = MEM32(hb + 0x70u); a[1] = MEM32(hb + 0x74u); a[2] = MEM32(hb + 0xE0u); a[3] = MEM32(hb + 0xE4u);
    gcall(sub_000BDDD0, t, 4, a);
    a[0] = wstr;
    gcall(sub_000BE480, t, 1, a);
    MEM8(hb + 0xFDu) = 1;
    vcall(hb, 0x9Cu, 0, a);
}

static void page_help(uint32_t s, int i)
{
    if (i < 0 || i >= X_COUNT) return;
    put_wstr(s + EX_HELP, help_text(i), 64);
    help_write(s, s + EX_HELP);
}

/* row i's text again, after a change */
static void page_relabel(uint32_t s, int i)
{
    char t[64];
    uint32_t it = MEM32(s + EX_ITEM + 4u * (uint32_t)i), a[1];
    if (it < 0x1000u) return;
    label_text(i, t, sizeof t);
    put_str(s + EX_LABEL + 32u * (uint32_t)i, t, 32);
    a[0] = s + EX_LABEL + 32u * (uint32_t)i;
    vcall(it, 0xA8u, 1, a);
}

static uint32_t extras_page(int first, int end, const char *title)
{
    uint32_t s = page_new(EX_VT, EX_SIZE, 0x0A1E90u);       /* OnFocus: Options' own address, hooked below */
    char t[64];
    int i;
    if (!s) return 0;
    values_read();
    for (i = 0; i < X_COUNT; i++) {
        label_text(i, t, sizeof t);
        put_str(s + EX_LABEL + 32u * (uint32_t)i, t, 32);
        MEM32(s + EX_ITEM + 4u * (uint32_t)i) = 0;
    }
    put_str(s + EX_TITLE, title, 16);
    MEM32(s + EX_FIRST) = (uint32_t)first;
    MEM32(s + EX_END) = (uint32_t)end;
    put_colours(s + EX_ONES, s + EX_GOLD);
    put_wstr(s + EX_HELP, "", 64);
    if (!first) s_page = s;
    return s;
}

static void hook_numply_build(void)
{
    uint32_t s = g_ecx, list, it;
    int i, first = -1, end;
    if (!page_is(s, EX_VT)) { (s_next[4] ? s_next[4] : sub_00097F90)(); return; }
    list = page_frame(s);
    end = (int)MEM32(s + EX_END);
    for (i = (int)MEM32(s + EX_FIRST); i < end; i++) {
        if (!shown(i) || !(it = row_new(FE_TAG_ROW, s, list, FE_ROW_SIZE))) continue;
        row_add(list, it, s + EX_LABEL + 32u * (uint32_t)i, s + EX_ONES, s + EX_GOLD, (uint32_t)i);
        MEM32(s + EX_ITEM + 4u * (uint32_t)i) = it;
        if (first < 0) first = i;
    }
    page_finish(s, s + EX_TITLE, 0);
    page_help(s, first);
    g_esp += 4;                                     /* ret */
}

/* the page's CreateNext: only Custom look and Mountain packs leave forward */
static void hook_numply_next(void)
{
    uint32_t s = g_ecx, l;
    if (!page_is(s, EX_VT)) { (s_next[5] ? s_next[5] : sub_00097F50)(); return; }
    l = s_open_row == X_LOOK ? customlook_page() :
        s_open_row == X_PACKS ? extras_page(X_SECOND, X_COUNT, "MOUNTAIN PACKS") : 0;
    s_open_row = 0;
    g_esp += 4;                                     /* ret */
    g_eax = l;
}

/* select on a row: its next value, and the page stays */
static void hook_item_selected(void)
{
    uint32_t s = g_ecx, a[1];
    int i;
    if (!page_is(s, EX_VT)) { (s_next[6] ? s_next[6] : sub_00098120)(); return; }
    i = (int)focused_id(s, X_COUNT);
    if ((i == X_LOOK && customlook_count() > 0) || i == X_PACKS) {
        s_open_row = i;
        a[0] = 0;
        vcall(s, 0x14u, 1, a);                      /* LeaveForward, as 0x098120 calls it */
    } else if (i >= 0 && i < X_COUNT && k_extra[i].n) {
        if (!fixed(i)) { change(i); page_relabel(s, i); }
        page_help(s, i);
    }
    g_esp += 8;                                     /* ret 4 */
}

void extras_look_picked(int remember, int kept)
{
    s_look_new = 1;
    s_unsaved[X_LOOK] = !kept;
    if (remember && launcher_save_setting(S_CUSTOM_LOOK, "1") < 0) s_unsaved[X_LOOK] = 1;
    if (!page_is(s_page, EX_VT)) return;
    page_relabel(s_page, X_LOOK);
    page_help(s_page, X_LOOK);
}

/* ── Options: the 6th item ── */
static void hook_options_build(void)
{
    uint32_t s = g_ecx, list, it;
    (s_next[0] ? s_next[0] : sub_000A3260)();
    s_optitem = 0;
    if (s < 0x1000u || (list = MEM32(s + 0x34u)) < 0x1000u) return;
    if (!(it = row_new(OPT_TAG, s, list, OPT_SIZE))) return;
    s_optitem = it;
    put_str(it + OPT_LABEL, "Extras", 32);
    put_colours(it + OPT_ONES, it + OPT_GOLD);
    put_wstr(it + OPT_HELP, shown(X_GUIDE) ? "The controls guide and Santa hats are here." :
                            shown(X_HATS) ? "Santa hats and other additions are here." : "Additions to the game are here.", 64);
    row_add(list, it, it + OPT_LABEL, it + OPT_ONES, it + OPT_GOLD, OPT_ID);
    {
        /* LayoutList moves the list by -0.5 x its size with MoveBy (vt+0x34 adds to +0x70), so a
         * second layout moves it twice: give back the first move (+0.5 x the old size) afterwards */
        uint32_t v = (it + OPT_VEC + 15u) & ~15u, a[1];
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

/* XBOX_EXTRAS=all: where the rows are, for tests of the page and of the taps (ot_tapmenu.c) */
static void rows_print(uint32_t s)
{
    uint32_t i, it, list = MEM32(s + 0x34u);
    if (!env_is(getenv("XBOX_EXTRAS"), "all") || list < 0x1000u) return;
    printf("Extras: page %08X, list %.1f,%.1f\n", s, MEMF(list + 0x70u), MEMF(list + 0x74u));
    for (i = 0; i < X_COUNT; i++)
        if ((it = MEM32(s + EX_ITEM + 4u * i)) >= 0x1000u)
            printf("Extras: row %u %.1f,%.1f %s\n", i, MEMF(it + 0x70u), MEMF(it + 0x74u), k_extra[i].name);
    fflush(stdout);
}

/* OnFocus(old, new) of Options and of our page. Options' help line reads a
 * 5-entry table by item id; for our item we write our own line. */
static void hook_focus(void)
{
    uint32_t s = g_ecx, nw = MEM32(g_esp + 8u);
    if (page_is(s, EX_VT)) {
        sub_00085510();                             /* the base's */
        if (nw >= 0x1000u) page_help(s, (int)MEM32(nw + 4u));
        rows_print(s);
        return;
    }
    (s_next[3] ? s_next[3] : sub_000A1E90)();
    if (s_optitem && nw == s_optitem && (int32_t)MEM32(s + 0x70u) == -1) help_write(s, s_optitem + OPT_HELP);
}

/* a pick in Options: ours leaves forward to our page (Options' own code would
 * index its 5-entry category array with id 5) */
static void hook_options_selected(void)
{
    uint32_t s = g_ecx, item = MEM32(g_esp + 4u), a[1];
    if (item < 0x1000u || MEM32(item + 4u) != OPT_ID || (int32_t)MEM32(s + 0x70u) != -1) {
        (s_next[1] ? s_next[1] : sub_0009EB80)();
        return;
    }
    s_open = 1;
    a[0] = 0;
    vcall(s, 0x14u, 1, a);                          /* LeaveForward, as 0x098120 calls it */
    g_esp += 8;                                     /* ret 4 */
}

static void hook_options_next(void)
{
    uint32_t p;
    if (!s_open || !(p = extras_page(0, X_SECOND, "EXTRAS"))) { s_open = 0; (s_next[2] ? s_next[2] : sub_0009E9D0)(); return; }
    s_open = 0;
    printf("Extras: opened\n");
    fflush(stdout);
    g_esp += 4;                                     /* ret */
    g_eax = p;
}

void (*extras_lookup(unsigned int xbox_va, void (*next)(void)))(void)
{
    static const uint32_t k_va[7] = { 0x000A3260u, 0x0009EB80u, 0x0009E9D0u, 0x000A1E90u,
                                      0x00097F90u, 0x00097F50u, 0x00098120u };
    static void (*const k_fn[7])(void) = { hook_options_build, hook_options_selected, hook_options_next, hook_focus,
                                           hook_numply_build, hook_numply_next, hook_item_selected };
    int i;
    for (i = 0; i < 7; i++)
        if (xbox_va == k_va[i]) {
            if (!any_shown()) return 0;
            s_next[i] = next;
            return k_fn[i];
        }
    return 0;
}
