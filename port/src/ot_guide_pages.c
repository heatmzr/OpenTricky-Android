/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_guide_pages.c -- see ot_guide_pages.h. No platform code.
 */
#include <stdio.h>
#include <string.h>

#include "ot_guide_pages.h"
#include "ot_racemenu.h"

#define VT_OPTIONS 0x199918u

/* ── The pages ──────────────────────────────────────────────────────── */
#define NPAGE 4
#define NLINE 5
typedef struct { const char *title, *line[NLINE]; } Page;

static const Page k_touch[NPAGE] = {
    { "HOLD IT", {
        "PHONE SIDEWAYS",
        "BOTH THUMBS LOW ON THE SCREEN",
        "IN MENUS TAP AN ITEM TO MARK IT",
        "TAP IT AGAIN TO CHOOSE IT" } },
    { "STEER", {
        "PUT YOUR LEFT THUMB DOWN ON THE LEFT",     /* OTG_TOUCH_FIXED: k_fixed */
        "PUSH THE WAY YOU WANT TO GO",
        "UP TO TUCK - DOWN TO BRAKE",
        "IN THE AIR IT SPINS AND FLIPS" } },
    { "JUMP AND GRAB", {
        "HOLD JUMP TO CROUCH - LET GO TO JUMP",
        "BOOST MAKES YOU FASTER",
        "IN THE AIR HOLD L1 R1 L2 OR R2 TO GRAB",
        "SLIDE ACROSS THEM FOR MORE GRABS",
        "FLICK DOWN WHILE GRABBING TO TWEAK" } },
    { "GOOD TO KNOW", {
        "SLIDE OFF JUMP TO CANCEL IT",
        "SWIPE ON THE RIGHT TO SHOVE",
        "RESET PUTS YOU BACK ON THE COURSE",
        "EDIT MOVES THE BUTTONS" } },
};
static const char k_fixed[] = "USE THE STICK ON THE LEFT";

/* The buttons as ot_vr_input.h maps them by default. The left stick spins and
 * flips too; the right one is taught, as the Quest's Basic Controls card does. */
static const Page k_quest[NPAGE] = {
    { "HOLD THEM", {
        "ONE CONTROLLER IN EACH HAND",
        "THUMBS ON THE STICKS",
        "IN MENUS A CHOOSES - B GOES BACK" } },
    { "STEER", {
        "LEFT STICK TURNS",
        "UP TO TUCK - DOWN TO BRAKE",
        "RIGHT STICK SPINS AND FLIPS",
        "PUSH IT AS YOU JUMP" } },
    { "JUMP AND GRAB", {
        "HOLD A - LET GO TO JUMP",
        "B TO BOOST",
        "IN THE AIR GRIPS AND TRIGGERS GRAB",
        "HOLD TWO FOR OTHER GRABS",
        "ADD B TO TWEAK" } },
    { "GOOD TO KNOW", {
        "X - CANCEL A JUMP",
        "RIGHT STICK ON THE SNOW - SHOVE",
        "HOLD Y - RESET",
        "MENU - PAUSE / HOLD - VIEWS",
        "HOLD META - RECENTRE" } },
};

/* SKIP, top right (touch) */
#define SKIP_X0 0.84f
#define SKIP_Y1 0.16f

int ot_guide_page_count(void) { return NPAGE; }
int ot_guide_in_skip(float x, float y) { return x >= SKIP_X0 && y <= SKIP_Y1; }

static float width(const char *s, float th) { return (float)strlen(s) * th * 6.0f / 7.0f; }

void ot_guide_page_draw(const OtGuideDraw *d, int device, int page, float w, float h)
{
    int quest = device == OTG_QUEST, last = page == NPAGE - 1, i;
    const Page *p;
    const char *next;
    float u = h * 0.022f;
    if (page < 0 || page >= NPAGE) return;
    p = quest ? &k_quest[page] : &k_touch[page];
    d->box(0, 0, w, h, 0, 0.02f, 0.04f, 0.09f, 0.90f);
    d->text(w * 0.5f, h * 0.20f, h * 0.065f, p->title, 1.0f, 0.85f, 0.30f, 1.0f);
    for (i = 0; i < NLINE && p->line[i]; i++) {
        const char *s = device == OTG_TOUCH_FIXED && page == 1 && i == 0 ? k_fixed : p->line[i];
        float th = h * 0.036f;
        if (width(s, th) > w * 0.94f) th *= w * 0.94f / width(s, th);   /* a narrow surface */
        d->text(w * 0.5f, h * (0.36f + 0.095f * (float)i), th, s, 1, 1, 1, 0.95f);
    }
    for (i = 0; i < NPAGE; i++)                 /* where you are: one dot a page */
        d->box(w * 0.5f + ((float)i - (NPAGE - 1) * 0.5f) * 2.4f * u - u * 0.5f, h * 0.885f - u * 0.5f, u, u,
               u * 0.5f, 1, 1, 1, i == page ? 0.95f : 0.30f);
    next = quest ? last ? "PRESS A TO START - B TO SKIP" : "PRESS A FOR THE NEXT PAGE - B TO SKIP"
                 : last ? "TAP TO START" : "TAP FOR THE NEXT PAGE";
    d->text(w * 0.5f, h * 0.945f, h * 0.026f, next, 1, 1, 1, 0.70f);
    if (!quest) d->text(w * (SKIP_X0 + 1.0f) * 0.5f, h * SKIP_Y1 * 0.5f, h * 0.030f, "SKIP", 1, 1, 1, 0.80f);
}

/* ── The hints ──────────────────────────────────────────────────────── */
uint32_t ot_guide_fe_page(void)
{
    uint32_t end = otrm_ptr(otrm_ptr(otrm_ptr(0x1E3C7Cu) + 4u) + 0xC0u);
    return end ? otrm_rd(otrm_ptr(end + 8u)) : 0u;
}

static const char *press(const char *name, const char *what)
{
    static char s[40];
    snprintf(s, sizeof s, "PRESS %s TO %s", name, what);
    return s;
}

/* What each screen waits for: docs/re/notes, hud-prompts-fe-layout.md A.2,
 * pause-menu.md, fe-screens.md. */
const char *ot_guide_hint(const char *jump_name)
{
    uint32_t race = otrm_ptr(otrm_ptr(otrm_ptr(0x1E3C7Cu) + 0x72Cu) + 0x1Cu), V;
    if (race) {
        if (otrm_rd(race + 0x1Cu) == 1u) {              /* before the race */
            uint32_t st = otrm_ptr(race + 0x64u), sub = st ? otrm_rd(st + 4u) : 0u;
            if (sub == 5u || sub == 9u || sub == 0xDu)  /* a fly-over shot */
                return press(jump_name, "SKIP");
            if (otrm_panel(0x3, 0x19C388u) || otrm_panel(0x12, 0x19C538u))
                return press(jump_name, "CONTINUE");
            return NULL;
        }
        V = otrm_pause();
        if (V) {
            uint32_t D = V - 0x12ECu;
            /* the first page only: no question up, not saving, no trick book */
            if (!otrm_rd(V + 0x320u) && otrm_rd(D + 0xE7Cu) != 2u && otrm_rd(D + 0x12B0u) == 0u &&
                !((otrm_rd(D + 0x12B4u) >> 8) & 0xFFu))
                return "CHOOSE CONTINUE TO GO BACK TO THE RACE";
            return NULL;
        }
    }
    if (ot_guide_fe_page() == VT_OPTIONS) return "LEFT / RIGHT CHANGES A SETTING";
    return NULL;
}

void ot_guide_hint_draw(const OtGuideDraw *d, const char *hint, float w, float h)
{
    float u = h * 0.022f, y = h * 0.026f;
    if (!hint) return;
    d->box(w * 0.5f - width(hint, u) * 0.5f - u, y - u, width(hint, u) + 2 * u, 2 * u, u, 0, 0, 0, 0.60f);
    d->text(w * 0.5f, y, u, hint, 1.0f, 0.92f, 0.55f, 0.95f);
}
