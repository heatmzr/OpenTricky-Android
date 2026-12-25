/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * vr_aim_test.c -- host test of the menu pointer's maths (port/src/quest/ot_vr_aim.c).
 *
 *   cc -std=c11 -DOT_DOME_WARP_NO_GL -I port/src/quest port/quest/tests/vr_aim_test.c \
 *      port/src/quest/ot_vr_aim.c port/src/quest/ot_dome_warp.c -lm -o vr_aim_test
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ot_vr_aim.h"
#include "ot_dome_warp.h"

static int fails, checks;
#define CHECK(c, msg) do { checks++; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, msg); fails++; } } while (0)
#define NEAR(a, b, e) (fabsf((a) - (b)) <= (e))

static void rot(const float q[4], const float v[3], float o[3])
{
    float t[3] = { 2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0]) };
    o[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
    o[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
    o[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}
static void toward(const float o[3], const float p[3], float d[3])
{
    float n; int i;
    for (i = 0; i < 3; i++) d[i] = p[i] - o[i];
    n = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    for (i = 0; i < 3; i++) d[i] /= n;
}

int main(void)
{
    const float org[2][3] = { { 0.25f, -0.4f, -0.2f }, { -0.3f, -0.5f, 0.1f } };
    float p[3], d[3], u, v, mx, my, q[4], o[3];
    int i, j, k;

    /* flat: aim at known places of the picture, from both hands */
    for (k = 0; k < 2; k++)
        for (i = 1; i < 10; i++)
            for (j = 1; j < 10; j++) {
                OtAimScreen s = { 0, { 0, 0.1f, -2.5f }, 2.8f, 1.575f, 0, 0, 0, 1, 0 };
                float a = i / 10.0f, b = j / 10.0f;
                float at[3] = { (a - 0.5f) * 2.8f, 0.1f + (0.5f - b) * 1.575f, -2.5f };
                toward(org[k], at, d);
                CHECK(ot_vr_aim_hit(&s, org[k], d, p, &u, &v) && NEAR(u, a, 1e-4f) && NEAR(v, b, 1e-4f), "flat");
                CHECK(NEAR(p[0], at[0], 1e-3f) && NEAR(p[1], at[1], 1e-3f) && NEAR(p[2], at[2], 1e-3f), "flat place");
            }
    /* curved with the warp: the place where the warp puts (u, v) gives (u, v) back */
    for (k = 0; k < 2; k++)
        for (i = 1; i < 10; i++)
            for (j = 1; j < 10; j++) {
                const float H = 115.0f * 3.14159265f / 180.0f, h = 3.2f;
                OtAimScreen s = { 1, { 0, 0, 0 }, 0, 3.2f, 2.5f, 3.14159265f, 0, 1, 0 };
                float a = i / 10.0f, b = j / 10.0f, sa, st, th;
                float at[3];
                s.warp_h = H;
                ot_dome_warp_unmap(a, b, H, &sa, &st);
                th = (sa - 0.5f) * s.angle;
                at[0] = 2.5f * sinf(th); at[1] = (0.5f - st) * h; at[2] = -2.5f * cosf(th);
                toward(org[k], at, d);
                CHECK(ot_vr_aim_hit(&s, org[k], d, p, &u, &v) && NEAR(u, a, 2e-3f) && NEAR(v, b, 2e-3f), "curved, warped");
                CHECK(NEAR(p[0], at[0], 2e-3f) && NEAR(p[2], at[2], 2e-3f), "curved place");
            }
    {   /* misses: away, past the edge, from behind, outside the cylinder */
        OtAimScreen s = { 0, { 0, 0, -2.5f }, 2.8f, 1.575f, 0, 0, 0, 1, 0 };
        OtAimScreen c = { 1, { 0, 0, 0 }, 0, 3.0f, 2.5f, 3.14159265f, 0, 1, 0 };
        float back[3] = { 0, 0, 1 }, side[3] = { 1, 0, 0 }, ahead[3] = { 0, 0, -1 }, up[3] = { 0, 1, 0 };
        float z[3] = { 0, 0, 0 }, beyond[3] = { 0, 0, -3 }, wide[3] = { 1.5f, 0, 0 };
        CHECK(!ot_vr_aim_hit(&s, z, back, p, &u, &v), "aimed away");
        CHECK(!ot_vr_aim_hit(&s, z, side, p, &u, &v), "along it");
        CHECK(!ot_vr_aim_hit(&s, wide, ahead, p, &u, &v), "past the edge");
        CHECK(!ot_vr_aim_hit(&s, beyond, back, p, &u, &v), "from behind");
        CHECK(!ot_vr_aim_hit(&c, z, back, p, &u, &v), "behind you on a half circle");
        CHECK(!ot_vr_aim_hit(&c, z, up, p, &u, &v), "straight up");
        CHECK(!ot_vr_aim_hit(&c, beyond, ahead, p, &u, &v), "outside the cylinder");
        s.u0 = 0.25f; s.u1 = 0.75f;
        CHECK(ot_vr_aim_hit(&s, z, ahead, p, &u, &v) && NEAR(u, 0.5f, 1e-5f), "a crop's middle");
    }
    /* the menus' space: the same as a tap on the phone (ot_tapmenu.c to_menu) */
    CHECK(ot_vr_aim_menu(0.5f, 0.5f, 0.75f, 1, &mx, &my) && NEAR(mx, 320, 0.01f) && NEAR(my, 240, 0.01f), "middle");
    CHECK(ot_vr_aim_menu(0.10f, 0.5f, 0.75f, 1, &mx, &my) && NEAR(mx, 0, 0.01f) && NEAR(my, 240, 0.01f), "left of the 4:3 frame: its edge");
    CHECK(ot_vr_aim_menu(0.95f, 0.5f, 0.75f, 1, &mx, &my) && NEAR(mx, 640, 0.01f), "right of it");
    CHECK(!ot_vr_aim_menu(0.5f, 0.05f, 0.75f, 0.8f, &mx, &my), "above a shrunk menu");
    CHECK(ot_vr_aim_menu(0.125f + 0.75f * 0.046875f, 0.046875f, 0.75f, 1, &mx, &my) &&
          NEAR(mx, 0, 0.1f) && NEAR(my, 0, 0.1f), "the safe area's corner");
    CHECK(ot_vr_aim_menu(0.5f + 0.75f * 0.8f * 0.453125f, 0.5f, 0.75f, 0.8f, &mx, &my) && NEAR(mx, 640, 0.1f), "MenuSize 80");

    /* the aim's direction, the face, the smoothing */
    { float id[4] = { 0, 0, 0, 1 }, yaw[4] = { 0, 0.70710678f, 0, 0.70710678f }, pit[4] = { 0.70710678f, 0, 0, 0.70710678f };
      ot_vr_aim_dir(id, d);  CHECK(NEAR(d[2], -1, 1e-5f), "ahead");
      ot_vr_aim_dir(yaw, d); CHECK(NEAR(d[0], -1, 1e-5f), "turned left");
      ot_vr_aim_dir(pit, d); CHECK(NEAR(d[1], 1, 1e-5f), "turned up"); }
    for (i = 0; i < 200; i++) {
        float P[3] = { sinf(i * 1.3f), cosf(i * 0.7f), -1.5f + sinf(i * 0.4f) }, e[3] = { 0.1f, 0.2f, 0.3f }, y[3], ax[3], w[3];
        const float Y[3] = { 0, 1, 0 }, Z[3] = { 0, 0, 1 }, Xx[3] = { 1, 0, 0 };
        float tgt[3] = { cosf(i * 2.1f), sinf(i * 0.9f), -2.0f };
        toward(P, tgt, y);
        ot_vr_aim_face(P, y, e, q);
        rot(q, Y, o);  CHECK(NEAR(o[0], y[0], 1e-3f) && NEAR(o[1], y[1], 1e-3f) && NEAR(o[2], y[2], 1e-3f), "+y along the beam");
        rot(q, Z, ax); toward(P, e, w);
        CHECK(ax[0] * w[0] + ax[1] * w[1] + ax[2] * w[2] > 0.0f, "its face to the eye");
        rot(q, Xx, ax);
        CHECK(fabsf(ax[0] * w[0] + ax[1] * w[1] + ax[2] * w[2]) < 1e-3f, "square to the eye");
    }
    { float s[3], a[3] = { 0, 0, -1 }, b[3], far_[3] = { 1, 0, 0 }; int have = 0;
      ot_vr_aim_smooth(s, &have, a); CHECK(have && s[2] == -1, "starts at once");
      b[0] = sinf(0.002f); b[1] = 0; b[2] = -cosf(0.002f);
      ot_vr_aim_smooth(s, &have, b); CHECK(s[0] < 0.0008f && s[0] > 0.0003f, "a tremble is held back");
      ot_vr_aim_smooth(s, &have, far_); CHECK(NEAR(s[0], 1, 1e-4f), "a real move is followed at once"); }

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
