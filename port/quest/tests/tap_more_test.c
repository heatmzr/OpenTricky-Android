/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * tap_more_test.c -- host test of pointing in the jukebox and on the two name
 * keyboards: the real port/src/android/ot_tapmenu.c on made-up guest memory,
 * with a small stand-in for how the game takes the presses (new presses only,
 * one step each, wrapping; docs/re/notes/keyboard.md).
 *
 *   mkdir -p stub/recomp
 *   echo '#define MEM32(a) (*(volatile uint32_t *)(t_mem + (uint32_t)(a)))' > stub/recomp/recomp_types.h
 *   : > stub/ot_posix.h
 *   cc -std=gnu11 -D__ANDROID__ -DOT_XR=1 -I stub -I port/src \
 *      port/quest/tests/tap_more_test.c -o tap_more_test && ./tap_more_test
 * With a guest memory dump of the jukebox as the argument, that is used too.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOUSER               /* its TOUCH_ names */
#define NOGDI
#endif
static uint8_t *t_mem;
#include "../../src/android/ot_tapmenu.c"

#ifdef _WIN32
#define setenv_(n, v) _putenv_s(n, v)
#else
#define setenv_(n, v) setenv(n, v, 1)
#endif

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL line %d: ", __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static void w32(uint32_t a, uint32_t v) { MEM32(a) = v; }
static void wf(uint32_t a, float f) { uint32_t u; memcpy(&u, &f, 4); w32(a, u); }

#define APP 0x100000u
#define UI  0x101000u
#define END_ 0x102000u
#define PAGE 0x110000u
#define KB   0x111000u
#define IGS  0x120000u
#define OM   0x121000u
#define RP   0x122200u          /* the race keyboard's panel */
#define L0   0x130000u          /* the jukebox: outer list, columns, tracks */
#define COL(c)    (0x131000u + 0x1000u * (uint32_t)(c))
#define TRK(c, i) (0x140000u + 0x10000u * (uint32_t)(c) + 0x200u * (uint32_t)(i))

enum { NONE, NAME, RECORD, JUKE } scene;
static const char k_keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890 !()de";
static char  typed[64];
static int   n_typed, ended, polls = 1, frame_ms = 16;
static uint32_t t_now = 1000, played;
static uint16_t before;
static int   moves;

static void base(void)
{
    memset(t_mem, 0, 0x04000000u);
    w32(0x1E3C7Cu, APP); w32(APP + 4u, UI); w32(UI + 0xC0u, END_);
    typed[0] = 0; n_typed = ended = 0; played = 0; before = 0; moves = 0;
    ot_tapmenu_cancel();
}
static void list_of(uint32_t l, uint32_t page, uint32_t vt)
{
    w32(l, vt); w32(l + 0xD4u, page); w32(l + 0x108u, l + 0x10Cu);
}
static void add(uint32_t l, uint32_t it, float x, float y)
{
    uint32_t p = l + 0x108u;
    while (MEM32(p) != l + 0x10Cu) p = MEM32(p) + 0x0Cu;
    w32(p, it); w32(it + 0x0Cu, l + 0x10Cu); wf(it + 0x70u, x); wf(it + 0x74u, y);
    if (!MEM32(l + 0x120u)) w32(l + 0x120u, it);
}
static void name_page(void)
{
    base(); scene = NAME;
    w32(END_ + 8u, PAGE); w32(PAGE, 0x1984A8u);
    w32(PAGE + 0x28u, KB); w32(KB, 0x199630u); w32(KB + 0xD4u, PAGE);
    wf(KB + 0x70u, 117.5f); wf(KB + 0x74u, 152.0f); wf(KB + 0xF8u, 1.0f); w32(KB + 0xF4u, 14);
    w32(KB + 0xF0u, 41);
}
static void record_panel(void)
{
    base(); scene = RECORD;
    w32(APP + 0x72Cu, IGS); w32(IGS + 0x38u, OM); w32(OM, 0x19CB24u); w32(OM + 0x18u, RP);
    w32(RP, 0x19C4E0u); w32(RP - 0x110u, 0x19C528u); w32(RP + 0x10u, 1);
    w32(RP - 0xC4u, 2); w32(RP - 0xC0u, 13);
}
static void jukebox(void)
{
    int c, i;
    base(); scene = JUKE;
    w32(END_ + 8u, PAGE); w32(PAGE, 0x199348u); w32(PAGE + 0x28u, L0);
    list_of(L0, PAGE, VT_LIST);
    for (c = 0; c < 2; c++) {
        list_of(COL(c), PAGE, VT_LIST);
        for (i = 0; i < 11 - c; i++) { w32(TRK(c, i), 0x199BB0u); add(COL(c), TRK(c, i), c ? 380.0f : 40.0f, 160.0f + 22.0f * i); }
        add(L0, COL(c), c ? 1020.0f : -600.0f, 160.0f);
        w32(COL(c) + 0xD4u, PAGE);
    }
}

static void type_key(char ch)
{
    if (ch == 'e') { ended = 1; if (scene == RECORD) w32(RP + 0x10u, 0); else w32(END_ + 8u, 0); }
    else if (n_typed < 63) { typed[n_typed++] = ch; typed[n_typed] = 0; }
}
static uint32_t step_item(uint32_t l, int d)
{
    List L;
    uint32_t page = top_page();
    if (!read_list(page, l, &L)) return 0;
    return L.item[(L.cur_i + d + L.n) % L.n];
}
/* the game's own turn, once a frame, on what the pad said */
static void game(uint16_t pad)
{
    uint16_t e = (uint16_t)(pad & ~before);
    int up = !!(e & XINPUT_GAMEPAD_DPAD_UP), dn = !!(e & XINPUT_GAMEPAD_DPAD_DOWN);
    int lf = !!(e & XINPUT_GAMEPAD_DPAD_LEFT), rt = !!(e & XINPUT_GAMEPAD_DPAD_RIGHT), a = !!(e & XINPUT_GAMEPAD_A);
    before = pad;
    moves += up + dn + lf + rt;
    if (scene == NAME && top_page()) {
        int k = (int)MEM32(KB + 0xF0u), r = k / 14, c = k % 14;
        if (a) type_key(k_keys[k]);
        else w32(KB + 0xF0u, (uint32_t)(((r + dn - up + 3) % 3) * 14 + (c + rt - lf + 14) % 14));
    } else if (scene == RECORD && MEM32(RP + 0x10u)) {
        int r = (int)MEM32(RP - 0xC4u), c = (int)MEM32(RP - 0xC0u);
        r = (r + dn - up + 3) % 3; c = (c + rt - lf + 14) % 14;
        w32(RP - 0xC4u, (uint32_t)r); w32(RP - 0xC0u, (uint32_t)c);
        if (a) type_key(k_keys[r * 14 + c]);
    } else if (scene == JUKE) {
        uint32_t page = top_page(), out = ptr(page + 0x28u), col = ptr(out + 0x120u);
        if (lf || rt) { uint32_t n = step_item(out, rt ? 1 : -1); if (n) w32(out + 0x120u, n); }
        else if (up || dn) { uint32_t n = step_item(col, dn ? 1 : -1); if (n) w32(col + 0x120u, n); }
        if (a) played = ptr(col + 0x120u);
    }
}
static void frame(void)
{
    uint16_t p = 0;
    int i;
    for (i = 0; i < polls; i++) { t_now += (uint32_t)(frame_ms / polls); p = ot_tapmenu_pad(t_now); }
    game(p);
    ot_tapmenu_frame();
}
static void frames_(int n) { while (n-- > 0) frame(); }

static void key_place(char ch, float *x, float *y)
{
    int k = (int)(strchr(k_keys, ch) - k_keys);
    if (scene == NAME) { *x = 117.5f + 30.0f * (k % 14) + (k & 1 ? -11.0f : 9.0f); *y = 152.0f + 25.0f * (k / 14) + 10.0f; }
    else { *x = 166.0f + 23.0f * (k % 14); *y = 325.0f + 22.0f * (k / 14); }
}
static void write_word(const char *w, int gap, int hover)
{
    float x, y;
    for (; *w; w++) {
        key_place(*w, &x, &y);
        if (hover) { ot_tapmenu_point(x, y, OT_TMP_HOVER); frames_(2); }
        ot_tapmenu_point(x, y, OT_TMP_CLICK);
        frames_(gap);
    }
}

static void keyboards(void (*open)(void), const char *what)
{
    static const int gaps[] = { 1, 4, 9, 20, 60 };
    int g, h, p, k;
    float x, y;
    for (p = 1; p <= 3; p++) for (h = 0; h < 2; h++) for (g = 0; g < 5; g++) {
        polls = p;
        open(); frames_(16);
        CHECK(ot_tapmenu_can_point(), "%s: can be pointed at", what);
        write_word("ANNA 99", gaps[g], h);
        frames_(240);
        CHECK(!strcmp(typed, "ANNA 99"), "%s: polls %d hover %d gap %d typed \"%s\"", what, p, h, gaps[g], typed);
        write_word("e", 1, 0); frames_(60);
        CHECK(ended, "%s: END ends it", what);
    }
    polls = 2;
    /* every key, from wherever the last one was */
    open(); frames_(16);
    for (k = 0; k < 41; k++) { char s[2] = { k_keys[k], 0 }; write_word(s, 45, 0); }
    frames_(60);
    CHECK(!strncmp(typed, k_keys, 41) && n_typed == 41, "%s: all keys: %s", what, typed);
    /* resting marks, types nothing */
    open(); frames_(16);
    key_place('G', &x, &y); ot_tapmenu_point(x, y, OT_TMP_HOVER); frames_(60);
    CHECK(!n_typed && (scene == NAME ? MEM32(KB + 0xF0u) == 6 : (MEM32(RP - 0xC4u) == 0 && MEM32(RP - 0xC0u) == 6)),
          "%s: a hover marks G and types nothing", what);
    CHECK(ot_tapmenu_on_item_at(x, y), "%s: the dot turns yellow on a key", what);
    CHECK(!ot_tapmenu_on_item_at(x, 60.0f), "%s: not off the keys", what);
    ot_tapmenu_point(x, 60.0f, OT_TMP_CLICK); frames_(40);
    CHECK(!n_typed, "%s: a click off the keys does nothing", what);
    /* the stick drops what waits */
    write_word("QQQQ", 0, 0); ot_tapmenu_cancel(); frames_(60);
    CHECK(!n_typed, "%s: cancelled: nothing typed (%s)", what, typed);
    /* letters after END do not reach the next screen */
    open(); frames_(16);
    write_word("eAB", 0, 0); frames_(120);
    CHECK(ended && !n_typed && !s_ckn, "%s: nothing after END", what);
}

static uint32_t track(int c, int i)
{
    List O, C;
    uint32_t page = top_page();
    return page_list(page, &O) && read_list(page, O.item[c], &C) && i < C.n ? C.item[i] : 0;
}
static void juke(const char *what)
{
    static const int go[][2] = { {0,0},{0,1},{0,10},{1,0},{1,9},{0,5},{1,4},{1,4},{0,10},{0,0} };
    int i;
    scene = JUKE; frames_(16);
    CHECK(ot_tapmenu_can_point(), "%s: can be pointed at", what);
    for (i = 0; i < 10; i++) {
        int c = go[i][0], t = go[i][1];
        played = 0;
        ot_tapmenu_point(c ? 420.0f : 100.0f, 160.0f + 22.0f * t + 8.0f, OT_TMP_CLICK);
        frames_(260);
        CHECK(track(c, t) && played == track(c, t), "%s: click column %d track %d played %x want %x", what, c, t, played, track(c, t));
    }
    for (i = 0; i < 10; i++) {
        int c = go[9 - i][0], t = go[9 - i][1];
        List O, C;
        played = 0;
        ot_tapmenu_point(c ? 420.0f : 100.0f, 160.0f + 22.0f * t + 8.0f, OT_TMP_HOVER);
        frames_(260);
        page_list(top_page(), &O); read_list(top_page(), O.cur, &C);
        CHECK(!played && C.cur == track(c, t), "%s: hover column %d track %d marks it", what, c, t);
        CHECK(ot_tapmenu_on_item_at(c ? 420.0f : 100.0f, 160.0f + 22.0f * t + 8.0f), "%s: yellow", what);
    }
    played = 0; ot_tapmenu_point(100.0f, 440.0f, OT_TMP_CLICK); frames_(60);
    CHECK(!played, "%s: below the tracks: nothing", what);
}

int main(int argc, char **argv)
{
    t_mem = calloc(1, 0x04000000u);
    setenv_("OT_VR_POINT", "1");
    freopen("tap_more.log", "w", stdout);
    keyboards(name_page, "name keyboard");
    keyboards(record_panel, "record keyboard");
    jukebox(); juke("jukebox");
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        base();
        CHECK(f && fread(t_mem, 1, 0x04000000u, f) == 0x04000000u, "dump read");
        if (f) fclose(f);
        juke("jukebox (dump)");
    }
    base(); scene = NONE; frames_(16);
    CHECK(!ot_tapmenu_can_point(), "no menu: nothing to point at");
    fprintf(stderr, "%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
