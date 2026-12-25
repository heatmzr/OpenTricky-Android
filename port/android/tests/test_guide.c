/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * test_guide.c -- the touch guide's logic (port/src/android/ot_guide.c) on the
 * PC: a made-up game memory in, the page or hint and the taken fingers out.
 *
 *   gcc -O1 -I port/src/android port/android/tests/test_guide.c \
 *       port/src/android/ot_guide.c port/src/ot_guide_pages.c -lpthread -o build/test_guide && build/test_guide
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ot_guide.h"

static uint32_t s_ram[0x04000000u / 4u];
ptrdiff_t g_xbox_mem_offset;
#define M(a) s_ram[(a) / 4u]
static int fails;
#define CHECK(c, m) do { if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, m); } } while (0)

static char s_said[2048];
static float s_edge;                        /* the widest line's left edge */
static void box(float x, float y, float w, float h, float c, float r, float g, float b, float a)
{ (void)x; (void)y; (void)w; (void)h; (void)c; (void)r; (void)g; (void)b; (void)a; }
static void text(float x, float y, float th, const char *s, float r, float g, float b, float a)
{
    float l = x - (float)strlen(s) * th * 3.0f / 7.0f;
    (void)y; (void)r; (void)g; (void)b; (void)a;
    if (l < s_edge) s_edge = l;
    CHECK(strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+/ ") == strlen(s), s);   /* the font */
    strcat(s_said, s); strcat(s_said, "|");
}
static const OtGuideDraw k_d = { box, text };
static OtTouchView v;
static int W = 2340, H = 1080;
static const char *frames(int n)
{
    while (n--) ot_guide_frame(&v, W, H);
    s_said[0] = 0; s_edge = 1e9f;
    ot_guide_draw(&k_d);
    return s_said;
}
static int says(const char *s) { return strstr(frames(1), s) != NULL; }
static int tap(float x, float y) { int a = ot_guide_finger(1, 0, 7, x, y); return a + ot_guide_finger(0, 1, 7, x, y); }
static void setting(const char *e)
{
    static char buf[64];
    snprintf(buf, sizeof buf, "OT_TOUCH_GUIDE=%s", e);
    putenv(buf);
    ot_guide_init(".");
}

enum { APP = 0x100000, UI = 0x101000, END = 0x102000, PG = 0x103000, LVL = 0x104000, RACE = 0x105000,
       ST = 0x106000, OMH = 0x107000, P3 = 0x108000, V = 0x10C000, OM = 0x110000 };
static void front(uint32_t vt) { M(APP + 0x72C) = 0; M(PG) = vt; }
static void race(uint32_t state, uint32_t sub)
{
    M(PG) = 0x196568; M(APP + 0x72C) = LVL; M(LVL + 0x1C) = RACE; M(LVL + 0x38) = OM;
    M(OM) = 0x19CB24; M(RACE + 0x1C) = state; M(RACE + 0x64) = ST; M(ST + 4) = sub;
}

int main(void)
{
    int i;
    (void)OMH;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)s_ram;
    M(0x1E3C7C) = APP; M(APP + 4) = UI; M(UI + 0xC0) = END; M(END + 8) = PG;
    v.visible = 1; v.layout = TL_MENU; v.stick_float = 1;
    remove("touch_guide_seen");

    /* off: draws nothing, takes nothing */
    setting("0"); front(0x1993B8);
    CHECK(!*frames(60) && !tap(0.5f, 0.5f), "off by default");

    /* the pages: only on Select Mode, once it has settled */
    setting("1"); front(0x199498);
    CHECK(!*frames(60), "not on the title");
    front(0x1993B8);
    CHECK(!*frames(5), "not while it slides in");
    CHECK(ot_guide_finger(1, 0, 3, 0.2f, 0.5f) == 0, "a finger before the pages is the game's");
    CHECK(strstr(frames(30), "HOLD IT") != NULL, "page 1");
    CHECK(ot_guide_finger(0, 1, 3, 0.2f, 0.5f) == 0, "and so is its release");
    CHECK(says("HOLD IT"), "that release turns no page");
    CHECK(tap(0.5f, 0.5f) == 2 && says("LEFT THUMB"), "page 2");
    v.stick_float = 0; CHECK(says("USE THE STICK"), "a fixed stick"); v.stick_float = 1;
    v.visible = 0; CHECK(!*frames(1) && !tap(0.5f, 0.5f), "a controller in use: gone, and takes nothing");
    v.visible = 1; CHECK(says("STEER"), "back where it was");
    v.editing = 1; CHECK(!*frames(1), "not over the editor"); v.editing = 0;
    frames(1);
    CHECK(tap(0.5f, 0.5f) == 2 && says("JUMP AND GRAB"), "page 3");
    CHECK(tap(0.5f, 0.5f) == 2 && says("TAP TO START"), "page 4");
    CHECK(ot_guide_finger(1, 0, 9, 0.5f, 0.5f) == 1, "the last tap goes down");
    CHECK(tap(0.5f, 0.5f) == 2 && !*frames(30), "closed");
    CHECK(ot_guide_finger(0, 1, 9, 0.5f, 0.5f) == 1, "a finger the guide took stays its own");
    CHECK(tap(0.5f, 0.5f) == 0, "then taps are the game's");
    setting("1"); CHECK(!*frames(60), "seen: not on the next start");
    ot_guide_restart("."); CHECK(strstr(frames(60), "HOLD IT") != NULL, "chosen again in Options: they come back");
    CHECK(tap(0.95f, 0.05f) == 2 && !*frames(30), "and close");
    setting("1"); CHECK(!*frames(60), "and are remembered again");
    setting("again"); CHECK(strstr(frames(60), "HOLD IT") != NULL, "again");
    CHECK(tap(0.95f, 0.05f) == 2 && !*frames(30), "SKIP");
    setting("again"); frames(60);
    CHECK(ot_guide_back() == 1 && ot_guide_back() == 0, "Back closes it once");

    /* every page fits a 4:3 tablet */
    setting("again"); W = 1440; H = 1080; frames(60);
    for (i = 0; i < 4; i++) { frames(1); CHECK(s_edge >= 0.0f, "a line runs off a 4:3 screen"); tap(0.5f, 0.5f); }
    W = 2340;

    /* the Quest's pages: every line in the font, and on a 4:3 surface */
    for (i = 0; i < ot_guide_page_count(); i++) {
        s_said[0] = 0; s_edge = 1e9f;
        ot_guide_page_draw(&k_d, OTG_QUEST, i, 800, 600);
        CHECK(s_edge >= 0.0f && strstr(s_said, "PRESS A") && !strstr(s_said, "TAP FOR") && !strstr(s_said, "SKIP|SKIP"), "Quest page");
    }
    s_said[0] = 0; ot_guide_page_draw(&k_d, OTG_QUEST, 4, 800, 600);
    CHECK(!s_said[0], "no page 5");

    /* the hints */
    setting("hints"); front(0x1993B8);
    CHECK(!*frames(60), "hints only: no pages");
    front(0x199918); CHECK(says("OF A VALUE TO CHANGE IT"), "Options");
    race(1, 5); CHECK(says("PRESS X TO SKIP"), "fly-over");
    v.labels = 1; CHECK(says("PRESS A TO SKIP"), "fly-over, Xbox names"); v.labels = 0;
    race(1, 0xE); CHECK(!*frames(1), "between shots");
    M(OM + 0x1C) = P3; M(P3) = 0x19C388; M(P3 + 0x10) = 1;
    race(1, 0x11); CHECK(says("TO CONTINUE"), "the info page");
    race(4, 0); M(P3 + 0x10) = 0; CHECK(!*frames(1), "riding: nothing");
    M(OM + 0x28) = V; M(V) = 0x19CD78; M(V - 0x12EC) = 0x19CDC0; M(V + 0x10) = 1;
    CHECK(says("CHOOSE CONTINUE"), "paused");
    M(V + 0x320) = 1; CHECK(!*frames(1), "not over a question"); M(V + 0x320) = 0;
    M(V - 0x12EC + 0x12B0) = 1; CHECK(!*frames(1), "not on its options page"); M(V - 0x12EC + 0x12B0) = 0;
    M(V - 0x12EC + 0x12B4) = 0x100; CHECK(!*frames(1), "not in the trick book"); M(V - 0x12EC + 0x12B4) = 0;
    M(0x1E3C7C) = 0; CHECK(!*frames(1), "no game yet");
    remove("touch_guide_seen");
    printf("%d failures\n", fails);
    return fails != 0;
}
