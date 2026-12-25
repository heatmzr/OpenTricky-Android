/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * vr_pads_test.c -- host test of the controllers shown in the menus
 * (port/src/quest/ot_vr_pads.c): where the shapes go, and when.
 *
 *   cc -std=c11 -Wall -I port/src/quest port/quest/tests/vr_pads_test.c port/src/quest/ot_vr_pads.c \
 *      port/src/quest/ot_vr_pads_art.c port/src/quest/ot_vr_aim.c port/src/quest/ot_dome_warp.c -DOT_DOME_WARP_NO_GL -lm -o vr_pads_test
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ot_vr_pads.h"
#include "ot_vr_pads_art.h"

static int fails, checks;
#define CHECK(c, msg) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); fails++; } } while (0)

static void rot(const float q[4], float x, float y, float z, float o[3])
{
    float tx = 2 * (q[1] * z - q[2] * y), ty = 2 * (q[2] * x - q[0] * z), tz = 2 * (q[0] * y - q[1] * x);
    o[0] = x + q[3] * tx + q[1] * tz - q[2] * ty;
    o[1] = y + q[3] * ty + q[2] * tx - q[0] * tz;
    o[2] = z + q[3] * tz + q[0] * ty - q[1] * tx;
}
static void axis(float x, float y, float z, float deg, float q[4])
{
    float s = sinf(deg * 0.00872665f);
    q[0] = x * s; q[1] = y * s; q[2] = z * s; q[3] = cosf(deg * 0.00872665f);
}
static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

int main(void)
{
    const float eye[3] = { 0, 1.2f, 0 }, hand[3] = { 0.2f, 0.9f, -0.35f };
    float grip[4], aim[4], v[3], a[3], e[3];
    OtVrPadPlace o;
    int yaw, i;
    for (yaw = -80; yaw <= 80; yaw += 20) {
        float qy[4], qx[4];
        axis(0, 1, 0, (float)yaw, qy);
        memcpy(aim, qy, sizeof aim);            /* aiming level */
        axis(1, 0, 0, 40.0f, qx);               /* the handle's thumb end up by 40 degrees */
        grip[0] = qy[3] * qx[0]; grip[1] = qy[1] * qx[3]; grip[2] = -qy[1] * qx[0]; grip[3] = qy[3] * qx[3];
        ot_vr_pads_place(hand, grip, aim, eye, &o);
        rot(grip, 0, 0, -1, a);
        for (i = 0; i < 3; i++) v[i] = o.plate[i] - hand[i];
        CHECK(fabsf(dot(v, a) - 0.045f) < 1e-4f && v[1] > 0.02f, "plate at the thumb's end, above the palm");
        CHECK(o.front, "seen from above: the buttons");
        rot(o.plate_q, 0, 0, 1, v); CHECK(v[1] > 0.999f, "plate faces up out of the buttons");
        rot(o.plate_q, 0, 1, 0, v); rot(aim, 0, 0, -1, e); CHECK(dot(v, e) > 0.999f, "its top edge points ahead");
        rot(o.plate_q, 1, 0, 0, v); rot(aim, 1, 0, 0, e); CHECK(dot(v, e) > 0.999f, "not mirrored");
        rot(o.handle_q, 0, 1, 0, v); CHECK(dot(v, a) > 0.999f, "handle along the grip");
        rot(o.handle_q, 0, 0, 1, v); for (i = 0; i < 3; i++) e[i] = eye[i] - o.handle[i];
        CHECK(dot(v, e) > 0.0f, "handle faces you");
        /* the hand's own place lies inside the handle */
        for (i = 0; i < 3; i++) v[i] = hand[i] - o.handle[i];
        CHECK(sqrtf(dot(v, v)) < 0.5f * o.handle_len, "the palm is on the handle");
    }
    {   /* held over the head: the back, facing you */
        const float up[3] = { 0, 1.8f, -0.3f };
        axis(0, 1, 0, 0, aim); axis(1, 0, 0, 40, grip);
        ot_vr_pads_place(up, grip, aim, eye, &o);
        rot(o.plate_q, 0, 0, 1, v);
        CHECK(!o.front && v[1] < -0.999f, "from below: the back");
    }
    CHECK(ot_vr_pads_visible(1, 0, 1, 0), "menu: shown");
    CHECK(!ot_vr_pads_visible(0, 0, 1, 0), "riding: hidden");
    CHECK(!ot_vr_pads_visible(1, 1, 1, 0), "Bluetooth pad: hidden");
    CHECK(!ot_vr_pads_visible(1, 0, 0, 0), "no focus: hidden");
    CHECK(!ot_vr_pads_visible(1, 0, 1, 1), "view picker: hidden");
    CHECK(!ot_vr_pads_on(), "off by default");
    /* looking at it brings the card; the edge has some slack */
    {
        float up[3] = { 0, 0, -0.4f }, q[4], no[3] = { 0, 0, 0 };
        memset(&o, 0, sizeof o); memcpy(o.plate, up, sizeof up); o.front = 1; o.plate_q[3] = 1;
        axis(0, 1, 0, 5, q);  CHECK(ot_vr_pads_looked(0, no, q, &o), "looked at");
        axis(0, 1, 0, 25, q); CHECK(!ot_vr_pads_looked(0, no, q, &o) && ot_vr_pads_looked(1, no, q, &o), "the edge: stays as it was");
        axis(0, 1, 0, 40, q); CHECK(!ot_vr_pads_looked(1, no, q, &o), "looked away");
        o.front = 0; axis(0, 1, 0, 0, q); CHECK(!ot_vr_pads_looked(1, no, q, &o), "its back: no card");
        axis(0, 1, 0, 90, o.plate_q);
        ot_vr_pads_on_plate(&o, 1, 0, v);
        CHECK(fabsf(v[0] - 0.001f) < 1e-5f && fabsf(v[2] + 0.4f + 0.033f) < 1e-5f, "a place on a turned plate");
    }
    /* the pictures */
    {
        uint8_t *px = malloc(OT_VPA_W * OT_VPA_H * 4);
        int hand, srgb, what, c, x, w, j;
        for (hand = 0; hand < 2; hand++) for (srgb = 0; srgb < 2; srgb++) {
            ot_vpa_draw(px, hand, srgb, 1);
            for (i = 0, j = 0; i < OT_VPA_W * OT_VPA_H; i++) for (c = 0; c < 3; c++) if (!px[4 * i + 3] && px[4 * i + c]) j++;
            CHECK(!j, "nothing where it is clear");
            for (what = OT_VPA_PLAIN; what <= OT_VPA_GLOW; what++) {
                int edge = 0, any = 0;
                ot_vpa_cell(what, &x, &w);
                CHECK(x >= 0 && x + w <= OT_VPA_W, "inside the sheet");
                for (j = 0; j < OT_VPA_H; j++) {
                    edge += px[4 * (j * OT_VPA_W + x) + 3] || px[4 * (j * OT_VPA_W + x + w - 1) + 3];
                    any += px[4 * (j * OT_VPA_W + x + w / 2) + 3] != 0;
                }
                CHECK(!edge, "nothing cut off at its sides");
                CHECK(any, "something is drawn");
            }
        }
        free(px);
        for (hand = 0; hand < 2; hand++) for (c = 0; c < OT_VPA_SYS; c++) for (j = c + 1; j <= OT_VPA_SYS; j++) {
            float ax, ay, ar, bx, by, br;
            ot_vpa_control(c, hand, &ax, &ay, &ar); ot_vpa_control(j, hand, &bx, &by, &br);
            CHECK(hypotf(ax - bx, ay - by) > ar + br + 0.02f, "controls apart");
            CHECK(hypotf(ax, ay) + ar < 0.97f, "on the plate");
        }
        {
            float sx, sy, r, bx, by, ax, ay;
            ot_vpa_control(OT_VPA_STICK, 0, &sx, &sy, &r); ot_vpa_control(OT_VPA_HI, 0, &bx, &by, &r); ot_vpa_control(OT_VPA_LO, 0, &ax, &ay, &r);
            CHECK(sx < ax && sx < bx && by > ay, "left: the stick outside, Y ahead of X");
            ot_vpa_control(OT_VPA_STICK, 1, &sx, &sy, &r); ot_vpa_control(OT_VPA_HI, 1, &bx, &by, &r);
            CHECK(sx > bx, "right: mirrored");
        }
    }
    printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
