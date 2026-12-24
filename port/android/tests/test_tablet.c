/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * test_tablet.c -- PC checks of the tablet's touch layouts (ot_tablet.c),
 * and their pictures for docs/android/TABLET.md.
 *
 *   gcc -std=c99 -O1 -Wall -I../../src/android test_tablet.c ../../src/android/ot_tablet.c -lm -o test_tablet
 *   ./test_tablet [svg folder]
 *
 * The screen is a Galaxy Tab S6 (SM-T860): 2560x1600, 10.5", 288 ppi
 * (11.34 px a mm), Android density 2.0 (1 dp = 2 px), no cutout. The
 * layouts are checked without an inset, and stay on screen with the bottom
 * insets seen: 108 px (a real Tab S6), 120 px (a tablet emulator). Checks:
 * OT_FORM unset gives the phone's layouts (NULL); every control on screen;
 * no two shown controls overlap;
 * none under 48 dp across; the thumbs' race controls within reach of the
 * side edge held; the right cluster clear of the Tricky gauge's band.
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200112L        /* setenv, unsetenv with -std=c99 */
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ot_tablet.h"

#ifdef _WIN32      /* no setenv there; an empty value removes the variable */
static int setenv(const char *k, const char *v, int over) { (void)over; return _putenv_s(k, v); }
static int unsetenv(const char *k) { return _putenv_s(k, ""); }
#endif

#define W 2560.0f
#define H 1600.0f
#define PXMM (288.0f / 25.4f)
#define DP 2.0f

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static const char *const nm[TC_COUNT] = { "STICK", "DPAD", "CROSS", "CIRCLE", "SQUARE", "TRIANGLE",
                                          "L1", "R1", "L2", "R2", "START", "SELECT", "BACK", "EDIT" };
static const char *const lab[TC_COUNT] = { "stick", "D-pad", "X jump", "O", "[] boost", "/\\",
                                           "L1", "R1", "L2", "R2", "pause", "reset", "back", "edit" };

static void px(const OtPlace *p, float *x, float *y, float *r)
{
    if (p->ax == TA_LEFT) *x = p->ox * H;
    else if (p->ax == TA_RIGHT) *x = W - p->ox * H;
    else *x = 0.5f * W + p->ox * H;
    *y = H - p->oy * H;
    *r = p->r * H;
}

static void svg(const char *dir, const char *name, int lay, const OtPlace *t)
{
    char path[1024];
    FILE *f;
    int c;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!(f = fopen(path, "w"))) { printf("cannot write %s\n", path); return; }
    fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 2560 1600\" width=\"1280\" height=\"800\" "
               "font-family=\"sans-serif\">\n<rect width=\"2560\" height=\"1600\" fill=\"#28323c\"/>\n");
    if (lay == TL_MENU)   /* the menus' 4:3 frame */
        fprintf(f, "<rect x=\"%.0f\" y=\"0\" width=\"%.0f\" height=\"1600\" fill=\"#3a4654\"/>\n"
                   "<text x=\"1280\" y=\"800\" fill=\"#8a96a4\" font-size=\"60\" text-anchor=\"middle\">menus' 4:3 frame</text>\n",
                (W - H * 4 / 3) / 2, H * 4 / 3);
    else {                /* where the HUD sits at RaceHud=70 (estimated from the phone's measurements) */
        fprintf(f, "<rect x=\"0\" y=\"0\" width=\"2560\" height=\"%.0f\" fill=\"#3a4654\"/>\n", 0.25f * H);
        fprintf(f, "<rect x=\"%.0f\" y=\"%.0f\" width=\"%.0f\" height=\"%.0f\" fill=\"#46525f\"/>\n",
                W - 0.17f * H, 0.25f * H, 0.07f * H, 0.45f * H);
        fprintf(f, "<text x=\"%.0f\" y=\"%.0f\" fill=\"#8a96a4\" font-size=\"44\" text-anchor=\"end\">Tricky gauge</text>\n",
                W - 0.18f * H, 0.40f * H);
        fprintf(f, "<text x=\"1280\" y=\"120\" fill=\"#8a96a4\" font-size=\"60\" text-anchor=\"middle\">HUD band</text>\n");
    }
    /* the thumbs' comfortable reach: 60 mm from the middle of each side's lower half */
    fprintf(f, "<circle cx=\"0\" cy=\"%.0f\" r=\"%.0f\" fill=\"#ffffff\" fill-opacity=\"0.06\"/>\n", 0.70f * H, 60 * PXMM);
    fprintf(f, "<circle cx=\"2560\" cy=\"%.0f\" r=\"%.0f\" fill=\"#ffffff\" fill-opacity=\"0.06\"/>\n", 0.70f * H, 60 * PXMM);
    for (c = 0; c < TC_COUNT; c++) {
        float x, y, r;
        if (!t[c].on) continue;
        px(&t[c], &x, &y, &r);
        fprintf(f, "<circle cx=\"%.0f\" cy=\"%.0f\" r=\"%.0f\" fill=\"#000\" fill-opacity=\"0.45\" stroke=\"#fff\" stroke-width=\"5\"/>\n",
                x, y, r);
        fprintf(f, "<text x=\"%.0f\" y=\"%.0f\" fill=\"#fff\" font-size=\"%.0f\" text-anchor=\"middle\">%s</text>\n",
                x, y + 14, r < 70 ? 30.0f : 44.0f, lab[c]);
    }
    fprintf(f, "<text x=\"20\" y=\"1580\" fill=\"#8a96a4\" font-size=\"36\">Galaxy Tab S6, 2560x1600; shaded arcs: 60 mm from the sides</text>\n</svg>\n");
    fclose(f);
    printf("wrote %s\n", path);
}

int main(int argc, char **argv)
{
    int lay, a, b;
    /* OT_FORM is read once per process: the phone case (unset: NULL) runs
     * as a second process, "./test_tablet --phone" */
    if (argc > 1 && !strcmp(argv[1], "--phone")) {
        unsetenv("OT_FORM");
        CHECK(ot_tablet_layout(TL_RACE) == NULL && ot_tablet_layout(TL_MENU) == NULL,
              "a tablet layout without OT_FORM=tablet");
        printf(fails ? "phone: FAILED\n" : "phone: the phone's layouts (NULL), as it should\n");
        return fails != 0;
    }
    setenv("OT_FORM", "tablet", 1);
    for (lay = 0; lay < TL_COUNT; lay++) {
        const OtPlace *t = ot_tablet_layout(lay);
        CHECK(t != NULL, "no tablet layout %d", lay);
        if (!t) continue;
        printf("%s layout (mm from the side edge, mm up, mm radius):\n", lay == TL_RACE ? "race" : "menu");
        for (a = 0; a < TC_COUNT; a++) {
            float x, y, r, side;
            if (!t[a].on) continue;
            px(&t[a], &x, &y, &r);
            side = x < W / 2 ? x : W - x;
            printf("  %-8s %5.1f %5.1f %5.1f\n", nm[a], side / PXMM, (H - y) / PXMM, r / PXMM);
            CHECK(x - r >= 0 && x + r <= W && y - r >= 0 && y + r <= H, "%s off screen", nm[a]);
            /* a bottom inset lifts every control (ctl_px in ot_touch.c) */
            CHECK(y - r - 120.0f >= 0, "%s off the top with a 120 px bottom inset", nm[a]);
            CHECK(2 * r >= 48 * DP, "%s under 48 dp", nm[a]);
            for (b = a + 1; b < TC_COUNT; b++) {
                float x2, y2, r2;
                if (!t[b].on) continue;
                px(&t[b], &x2, &y2, &r2);
                CHECK(hypotf(x - x2, y - y2) >= r + r2, "%s overlaps %s", nm[a], nm[b]);
            }
            if (lay == TL_RACE && a != TC_START && a != TC_SELECT && a != TC_EDIT) {
                /* reach: from the side edge, at most 65 mm out (centre + radius) */
                CHECK((side + r) / PXMM <= 65.0f, "%s beyond the thumb's reach (%.0f mm)", nm[a], (side + r) / PXMM);
                /* nothing in the top quarter (the HUD's band) */
                CHECK(y - r >= 0.25f * H, "%s in the HUD band", nm[a]);
                /* the Tricky gauge: the column x > W - 0.19 H (the phone's
                 * measurement, the same relative to H on 16:10), from the
                 * top quarter down to 0.78 H (the phone's gauge ends there) */
                if (x > W / 2 && y - r < 0.78f * H && y + r > 0.25f * H)
                    CHECK(x + r <= W - 0.19f * H, "%s on the Tricky gauge", nm[a]);
            }
        }
        if (argc > 1) svg(argv[1], lay == TL_RACE ? "touch-layout-tablet-race.svg" : "touch-layout-tablet-menu.svg", lay, t);
    }
    CHECK(ot_tablet_layout(-1) == NULL && ot_tablet_layout(TL_COUNT) == NULL, "out-of-range layout");
    printf(fails ? "%d check(s) failed\n" : "all tablet checks passed\n", fails);
    return fails != 0;
}
