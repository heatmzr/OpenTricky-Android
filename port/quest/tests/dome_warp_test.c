/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * dome_warp_test.c -- host test of the dome warp's map (port/src/quest/ot_dome_warp.c).
 *
 *   cc -std=c11 -DOT_DOME_WARP_NO_GL -I port/src/quest port/quest/tests/dome_warp_test.c port/src/quest/ot_dome_warp.c -lm -o dome_warp_test
 *   ./dome_warp_test
 */
#include <stdio.h>
#include <math.h>
#include "ot_dome_warp.h"

static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); fails++; } } while (0)
#define NEAR(a, b, e) (fabsf((a) - (b)) <= (e))

static const float DEG = 3.14159265f / 180.0f;

int main(void)
{
    float H = 115.0f * DEG, u, v, s, t, k;
    int i, j, in;

    /* centre to centre, edges to edges, rows at the centre column unchanged */
    in = ot_dome_warp_map(0.5f, 0.5f, H, &u, &v);
    CHECK(in && NEAR(u, 0.5f, 1e-6f) && NEAR(v, 0.5f, 1e-6f), "centre");
    in = ot_dome_warp_map(0.0f, 0.5f, H, &u, &v);
    CHECK(in && NEAR(u, 0.0f, 1e-5f), "left edge");
    in = ot_dome_warp_map(1.0f, 0.5f, H, &u, &v);
    CHECK(in && NEAR(u, 1.0f, 1e-5f), "right edge");
    in = ot_dome_warp_map(0.5f, 0.1f, H, &u, &v);
    CHECK(in && NEAR(v, 0.1f, 1e-6f), "centre column rows");

    /* the game's angle spread evenly: a quarter of the way = a quarter of H */
    ot_dome_warp_map(0.75f, 0.5f, H, &u, &v);
    CHECK(NEAR(atanf((2.0f * u - 1.0f) * tanf(0.5f * H)), 0.25f * H, 1e-5f), "even angle");

    /* symmetric left/right and up/down */
    {
        float u1, v1, u2, v2;
        ot_dome_warp_map(0.2f, 0.3f, H, &u1, &v1);
        ot_dome_warp_map(0.8f, 0.7f, H, &u2, &v2);
        CHECK(NEAR(u1 + u2, 1.0f, 1e-5f) && NEAR(v1 + v2, 1.0f, 1e-5f), "symmetry");
    }

    /* off the centre column a row reaches further out in the source (1/cos),
     * so the corners of the dome image fall outside it: black */
    ot_dome_warp_map(0.95f, 0.5f + 0.45f, H, &u, &v);
    CHECK(v > 0.95f, "rows spread at the sides");
    CHECK(!ot_dome_warp_map(1.0f, 1.0f, H, &u, &v), "corner outside");

    /* the horizontal stretch it removes: the plain linear layout's local
     * scale at the edge vs the centre is 1 + tan^2(H/2) (x3.47 at 115) */
    k = 1.0f + tanf(0.5f * H) * tanf(0.5f * H);
    CHECK(NEAR(k, 3.47f, 0.01f), "edge stretch of the plain layout");

    /* map then unmap is the identity, over the whole image */
    for (i = 0; i <= 20; i++)
        for (j = 0; j <= 20; j++) {
            float s0 = i / 20.0f, t0 = j / 20.0f;
            if (ot_dome_warp_map(s0, t0, H, &u, &v)) {
                in = ot_dome_warp_unmap(u, v, H, &s, &t);
                CHECK(in && NEAR(s, s0, 1e-4f) && NEAR(t, t0, 1e-4f), "round trip");
            }
        }

    /* height factor: 2 tan(H/2) / H, 1.565 at 115, -> 1 for small H, no A */
    CHECK(NEAR(ot_dome_warp_height_scale(H, 180.0f * DEG), 1.565f, 0.002f), "height 115");
    CHECK(NEAR(ot_dome_warp_height_scale(H, 115.0f * DEG), 1.565f, 0.002f), "height independent of A");
    CHECK(NEAR(ot_dome_warp_height_scale(2.0f * DEG, 180.0f * DEG), 1.0f, 0.001f), "height small H");

    /* local proportions at the centre with the height factor: the warped
     * image's width per degree equals its height per degree */
    {
        /* dome of arc A, radius 1: width per output unit = A; the cylinder's
         * height (arc / aspect) times the factor, per output unit; the game
         * image aspect a = tan(H/2) / tan(V/2) */
        float A = 180.0f * DEG, a = 2880.0f / 1200.0f;
        float tanV2 = tanf(0.5f * H) / a;
        float h = A / a * ot_dome_warp_height_scale(H, A);
        float dphi_ds = A, dtheta_ds = H;           /* dome / game angle per s */
        float dpsi_dt = h, dpsig_dt = 2.0f * tanV2; /* dome / game height (tan) per t */
        CHECK(NEAR(dphi_ds / dtheta_ds, dpsi_dt / dpsig_dt, 1e-3f), "true proportions at the centre");
    }

    /* out-of-range H is clamped, never NaN */
    ot_dome_warp_map(0.9f, 0.5f, 0.0f, &u, &v);
    CHECK(u == u && v == v, "H 0");
    ot_dome_warp_map(0.9f, 0.5f, 4.0f, &u, &v);
    CHECK(u == u && v == v, "H too wide");

    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("dome_warp_test: all passed\n");
    return 0;
}
