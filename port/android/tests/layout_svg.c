/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * layout_svg.c -- draws the touch controls' default layouts (ot_touch.c) as
 * SVG pictures for docs/android/: a 2340x1080 screen (Galaxy S26), the game's
 * HUD columns shaded where hud_anchor.c puts them.
 *
 *   gcc -I port/src/android port/android/tests/layout_svg.c port/src/android/ot_touch.c -lm
 *   ./a.out race > race.svg ; ./a.out menu > menu.svg
 */
#include <stdio.h>
#include <string.h>
#include "ot_touch.h"

void ot_phone_haptic(int kind) { (void)kind; }

int main(int argc, char **argv)
{
    static const char *const sym[TC_COUNT] = {
        "", "", "&#x2715;", "&#x25CB;", "&#x25A1;", "&#x25B3;", "L1", "R1", "L2", "R2", "", "", "EDIT" };
    static const char *const col[TC_COUNT] = {
        "", "", "#7da8ff", "#ff6173", "#ff8fd1", "#33d99e", "#fff", "#fff", "#fff", "#fff", "#fff", "#fff", "#fff" };
    int race = !(argc > 1 && !strcmp(argv[1], "menu")), c;
    const int W = 2340, H = 1080;
    OtTouchView v;
    ot_touch_init(NULL);
    ot_touch_screen(W, H, 0, 0, 0, 0);
    ot_touch_set_context(race, 0);
    ot_touch_view(&v);
    printf("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 %d %d' width='1170' height='540' font-family='sans-serif'>\n", W, H);
    printf("<rect width='%d' height='%d' fill='#5d7896'/>\n", W, H);
    printf("<rect width='%d' height='%d' fill='#e8f0f8' y='%d'/>\n", W, H / 2, H / 2);   /* snow */
    if (race) {
        /* the HUD's places (hud_anchor.h): left column (place, progress, speed, time),
         * right column (score, Tricky gauge), the middle (countdown, combos) */
        printf("<rect x='0' y='0' width='%d' height='%d' fill='#000' fill-opacity='0.18'/>\n", (int)(0.30 * H), H);
        printf("<rect x='%d' y='0' width='%d' height='%d' fill='#000' fill-opacity='0.18'/>\n", W - (int)(0.30 * H), (int)(0.30 * H), H);
        printf("<rect x='%d' y='%d' width='%d' height='%d' fill='#000' fill-opacity='0.12'/>\n", W / 2 - 300, (int)(0.15 * H), 600, (int)(0.35 * H));
        printf("<text x='20' y='60' font-size='40' fill='#fff'>HUD: place, time</text>\n");
        printf("<text x='%d' y='60' font-size='40' fill='#fff' text-anchor='end'>HUD: score, gauge</text>\n", W - 20);
        printf("<text x='%d' y='%d' font-size='36' fill='#fff' text-anchor='middle'>HUD: countdown, combos</text>\n", W / 2, (int)(0.32 * H));
    }
    if (v.on[TC_STICK]) {
        printf("<circle cx='%.0f' cy='%.0f' r='%.0f' fill='#111' fill-opacity='0.3' stroke='#fff' stroke-width='4' stroke-opacity='0.6'/>\n", v.cx[TC_STICK], v.cy[TC_STICK], v.r[TC_STICK]);
        printf("<circle cx='%.0f' cy='%.0f' r='%.0f' fill='#dde' fill-opacity='0.5'/>\n", v.cx[TC_STICK], v.cy[TC_STICK], 0.42f * v.r[TC_STICK]);
        printf("<text x='%.0f' y='%.0f' font-size='34' fill='#fff' text-anchor='middle'>floating stick (left 42%%)</text>\n", v.cx[TC_STICK], v.cy[TC_STICK] + v.r[TC_STICK] + 45);
    }
    if (v.on[TC_DPAD]) {
        float x = v.cx[TC_DPAD], y = v.cy[TC_DPAD], r = v.r[TC_DPAD];
        printf("<circle cx='%.0f' cy='%.0f' r='%.0f' fill='#111' fill-opacity='0.4' stroke='#fff' stroke-width='4' stroke-opacity='0.5'/>\n", x, y, r);
        printf("<text x='%.0f' y='%.0f' font-size='%.0f' fill='#fff' text-anchor='middle' dominant-baseline='middle'>&#x271A;</text>\n", x, y, r * 1.4f);
    }
    for (c = TC_CROSS; c < TC_COUNT; c++) {
        float x = v.cx[c], y = v.cy[c], r = v.r[c];
        if (!v.on[c]) continue;
        if (c == TC_START || c == TC_SELECT || c == TC_EDIT) {
            float bw = (c == TC_EDIT ? 2.4f : 3.0f) * r, bh = 1.3f * r;
            const char *s = c == TC_START ? (race ? "PAUSE" : "START") : c == TC_SELECT ? (race ? "RESET" : "SELECT") : "EDIT";
            printf("<rect x='%.0f' y='%.0f' width='%.0f' height='%.0f' rx='%.0f' fill='#111' fill-opacity='0.5'/>\n", x - bw / 2, y - bh / 2, bw, bh, bh / 2);
            printf("<text x='%.0f' y='%.0f' font-size='%.0f' fill='#fff' text-anchor='middle' dominant-baseline='middle'>%s</text>\n", x, y, 0.55f * r, s);
            continue;
        }
        printf("<circle cx='%.0f' cy='%.0f' r='%.0f' fill='#111' fill-opacity='0.45' stroke='#fff' stroke-width='4' stroke-opacity='0.6'/>\n", x, y, r);
        printf("<text x='%.0f' y='%.0f' font-size='%.0f' fill='%s' text-anchor='middle' dominant-baseline='central'>%s</text>\n",
               x, y, (c >= TC_L1 ? 0.6f : 1.0f) * r, col[c], sym[c]);
        if (race && (c == TC_CROSS || c == TC_SQUARE || c == TC_TRIANGLE))
            printf("<text x='%.0f' y='%.0f' font-size='30' fill='#fff' text-anchor='middle'>%s</text>\n", x, y + r + 38,
                   c == TC_CROSS ? "JUMP (hold, release)" : c == TC_SQUARE ? "BOOST / tweak" : "LOOK BACK");
    }
    if (race)
        printf("<text x='%.0f' y='%.0f' font-size='30' fill='#fff' text-anchor='middle'>grabs: between = both, middle = all 4, slide = add</text>\n",
               (v.cx[TC_L1] + v.cx[TC_R1]) / 2, v.cy[TC_L1] - v.r[TC_L1] - 20);
    printf("</svg>\n");
    return 0;
}
