/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_tablet.c -- the touch controls' default layouts on a tablet (OT_PHONE).
 * Design and reasons: docs/android/TABLET.md.
 *
 * One APK serves phones and tablets. PhoneActivity (DeviceSetup.java) sets
 * OT_FORM=tablet before the game's library loads when Android reports a
 * smallest screen width of 600 dp or more; "SSX Tricky env.txt" can say
 * OT_FORM=phone (or tablet) to choose. ot_touch.c asks here for its defaults
 * (layout_reset); NULL keeps the phone's (k_def in ot_touch.c).
 *
 * Why a second table: the layouts are in units of the screen's height. On a
 * Galaxy S26 (6.3", 2340x1080) one unit is about 67 mm; on a Galaxy Tab S6
 * (SM-T860, 10.5", 2560x1600) it is about 141 mm. The phone's table on the
 * tablet would make every control twice as big and put the clusters twice as
 * far from the edges the hands hold, out of the thumbs' reach. This table
 * keeps the controls about 1.1-1.5x their size on the phone and within about
 * 60 mm of the side edges, the reach of a thumb holding a 420 g tablet.
 * Also compiled on the PC by port/android/tests (no SDL here).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "ot_tablet.h"

/* Units: the screen's height (on the Tab S6, 0.01 = 1.41 mm). y up from the
 * bottom of the safe area; x from the side named. Millimetres in the comments
 * are the Tab S6's. */
static const OtPlace k_tablet[TL_COUNT][TC_COUNT] = {
    [TL_RACE] = {
        /* floating, so this is only where it rests: 37 mm in, 42 mm up. The
         * radius is the thumb's travel to full lock (the catch area is the left
         * 42% of the screen whatever it is): 11.4 mm, near the phone's 10 mm.
         * Steering starts 2.9 mm out (radial 0.12 + axis 0.15 dead zones). */
        [TC_STICK]    = { 1, TA_LEFT,   0.26f, 0.30f, 0.080f },
        [TC_DPAD]     = { 0, TA_LEFT,   0.26f, 0.30f, 0.106f },
        /* Jump under the resting right thumb (31 mm in, 19 mm up, 10.6 mm
         * radius), Boost and O beside it: all three below the Tricky gauge,
         * whose column (x > W - 0.19 H, as measured on the phone) runs down
         * the right side above them (TABLET.md, The HUD) */
        [TC_CROSS]    = { 1, TA_RIGHT,  0.22f, 0.135f, 0.075f },
        [TC_SQUARE]   = { 1, TA_RIGHT,  0.38f, 0.10f, 0.060f },
        [TC_CIRCLE]   = { 1, TA_RIGHT,  0.07f, 0.08f, 0.042f },
        [TC_TRIANGLE] = { 1, TA_RIGHT,  0.41f, 0.245f, 0.042f },
        /* the grab pad above Jump and Boost: 7.5 mm radius, 17 mm apart (the
         * phone's ratio of gap to size, so a thumb on a seam still presses
         * both); its right edge 0.197 H (28 mm) in, left of the gauge */
        [TC_L1]       = { 1, TA_RIGHT,  0.37f, 0.48f, 0.053f },
        [TC_R1]       = { 1, TA_RIGHT,  0.25f, 0.48f, 0.053f },
        [TC_L2]       = { 1, TA_RIGHT,  0.37f, 0.36f, 0.053f },
        [TC_R2]       = { 1, TA_RIGHT,  0.25f, 0.36f, 0.053f },
        /* Pause and Reset at the bottom centre as on the phone: a hand has to
         * leave its grip to reach them, so they are never hit by accident
         * (Back pauses too) */
        [TC_START]    = { 1, TA_CENTRE, 0.10f, 0.06f, 0.035f },
        [TC_SELECT]   = { 1, TA_CENTRE,-0.10f, 0.06f, 0.035f },
        /* EDIT is at 0.86, not at the very top: y counts from above the bottom
         * inset but in units of the whole height, so an inset lifts every
         * control. The Tab S6 has 108 px (0.07): at 0.93 EDIT was cut off. */
        [TC_BACK]     = { 0, TA_LEFT,   0.20f, 0.86f, 0.045f },
        [TC_EDIT]     = { 1, TA_CENTRE, 0.00f, 0.86f, 0.030f },
    },
    [TL_MENU] = {
        /* 16:10 leaves only 19 mm each side of the menus' 4:3 frame (the
         * phone has 60 mm): the controls are smaller and sit low in the
         * corners, the shoulders and Start / Select in the side margins */
        [TC_STICK]    = { 0, TA_LEFT,   0.17f, 0.26f, 0.106f },
        [TC_DPAD]     = { 1, TA_LEFT,   0.17f, 0.26f, 0.092f },
        [TC_CROSS]    = { 1, TA_RIGHT,  0.17f, 0.175f, 0.042f },
        [TC_CIRCLE]   = { 1, TA_RIGHT,  0.085f, 0.26f, 0.042f },
        [TC_SQUARE]   = { 1, TA_RIGHT,  0.255f, 0.26f, 0.042f },
        [TC_TRIANGLE] = { 1, TA_RIGHT,  0.17f, 0.345f, 0.042f },
        [TC_L1]       = { 1, TA_LEFT,   0.07f, 0.62f, 0.040f },
        [TC_L2]       = { 1, TA_LEFT,   0.07f, 0.76f, 0.040f },
        [TC_R1]       = { 1, TA_RIGHT,  0.07f, 0.62f, 0.040f },
        [TC_R2]       = { 1, TA_RIGHT,  0.07f, 0.76f, 0.040f },
        [TC_START]    = { 1, TA_RIGHT,  0.07f, 0.48f, 0.035f },
        [TC_SELECT]   = { 1, TA_LEFT,   0.07f, 0.48f, 0.035f },
        /* shown only with OT_TOUCH_MENU_BUTTONS=auto, and in the editor */
        [TC_BACK]     = { 1, TA_LEFT,   0.20f, 0.86f, 0.045f },
        [TC_EDIT]     = { 1, TA_LEFT,   0.07f, 0.86f, 0.030f },
    },
};

/* 1 tablet, 0 phone: OT_FORM, read once (PhoneActivity sets it before the
 * library loads; env.txt, read later, may change it before the first use). */
int ot_tablet_form(void)
{
    static int form = -1;
    if (form < 0) {
        const char *e = getenv("OT_FORM");
        form = e && !strcmp(e, "tablet");
        printf("[tablet] form factor %s (OT_FORM=%s): %s touch layouts\n",
               form ? "tablet" : "phone", e ? e : "-", form ? "the tablet's" : "the phone's");
    }
    return form;
}

const OtPlace *ot_tablet_layout(int layout)
{
    if (layout < 0 || layout >= TL_COUNT || !ot_tablet_form()) return NULL;
    return k_tablet[layout];
}
