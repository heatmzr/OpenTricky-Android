/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_aim.c -- see ot_vr_aim.h.
 */
#include "ot_vr_aim.h"
#include "ot_dome_warp.h"

#include <math.h>

/* The menus' 640 x 480 fills this much of their 4:3 frame, centred: the TV
 * safe area (SAFE_K in ../android/ot_tapmenu.c). */
#define AIM_SAFE 0.90625f

static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static int norm3(float a[3])
{
    float n = sqrtf(dot3(a, a));
    if (!(n > 1e-6f)) return 0;
    a[0] /= n; a[1] /= n; a[2] /= n;
    return 1;
}
static void cross3(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

int ot_vr_aim_hit(const OtAimScreen *s, const float org[3], const float dir[3],
                  float p[3], float *u, float *v)
{
    float o[3], t, a, b;            /* a, b: across and down the screen, 0..1 */
    int i;
    for (i = 0; i < 3; i++) o[i] = org[i] - s->pos[i];
    if (!(s->h > 1e-4f)) return 0;
    if (!s->curved) {
        if (!(s->w > 1e-4f) || dir[2] > -1e-4f || o[2] <= 0.0f) return 0;    /* from its front only */
        t = -o[2] / dir[2];
        a = 0.5f + (o[0] + t * dir[0]) / s->w;
    } else {
        /* from inside: the far crossing of x^2 + z^2 = r^2 */
        float A = dir[0] * dir[0] + dir[2] * dir[2];
        float B = o[0] * dir[0] + o[2] * dir[2];
        float C = o[0] * o[0] + o[2] * o[2] - s->radius * s->radius;
        if (!(s->angle > 1e-3f) || A < 1e-6f || C >= 0.0f) return 0;
        t = (-B + sqrtf(B * B - A * C)) / A;
        a = 0.5f + atan2f(o[0] + t * dir[0], -(o[2] + t * dir[2])) / s->angle;
    }
    b = 0.5f - (o[1] + t * dir[1]) / s->h;
    if (!(a >= 0.0f && a <= 1.0f && b >= 0.0f && b <= 1.0f)) return 0;
    for (i = 0; i < 3; i++) p[i] = org[i] + t * dir[i];
    a = s->u0 + a * (s->u1 - s->u0);
    if (s->warp_h > 0.0f) return ot_dome_warp_map(a, b, s->warp_h, u, v);
    *u = a;
    *v = b;
    return 1;
}

int ot_vr_aim_menu(float u, float v, float frame, float size, float *mx, float *my)
{
    if (!(frame > 0.01f) || !(size > 0.01f)) return 0;
    u = 0.5f + (u - 0.5f) / (frame * size);
    v = 0.5f + (v - 0.5f) / size;
    if (!(v >= 0.0f && v <= 1.0f)) return 0;
    *mx = u < 0.0f ? 0.0f : u > 1.0f ? 640.0f : (0.5f + (u - 0.5f) / AIM_SAFE) * 640.0f;
    *my = (0.5f + (v - 0.5f) / AIM_SAFE) * 480.0f;
    return 1;
}

void ot_vr_aim_dir(const float q[4], float d[3])
{
    d[0] = -2.0f * (q[0] * q[2] + q[3] * q[1]);
    d[1] = -2.0f * (q[1] * q[2] - q[3] * q[0]);
    d[2] = -(1.0f - 2.0f * (q[0] * q[0] + q[1] * q[1]));
    if (!norm3(d)) { d[0] = d[1] = 0.0f; d[2] = -1.0f; }
}

void ot_vr_aim_smooth(float s[3], int *have, const float dir[3])
{
    float e[3], d, k;
    int i;
    if (!*have) {
        for (i = 0; i < 3; i++) s[i] = dir[i];
        *have = 1;
        return;
    }
    for (i = 0; i < 3; i++) e[i] = dir[i] - s[i];
    d = sqrtf(dot3(e, e)) / 0.035f;             /* 1 at 2 degrees */
    k = 0.2f + 0.8f * (d > 1.0f ? 1.0f : d);
    for (i = 0; i < 3; i++) s[i] += e[i] * k;
    if (!norm3(s)) for (i = 0; i < 3; i++) s[i] = dir[i];
}

void ot_vr_aim_face(const float p[3], const float up[3], const float eye[3], float q[4])
{
    float x[3], y[3], z[3], k, tr;
    int i;
    for (i = 0; i < 3; i++) { y[i] = up[i]; z[i] = eye[i] - p[i]; }
    if (!norm3(y)) { y[0] = y[2] = 0.0f; y[1] = 1.0f; }
    k = dot3(z, y);
    for (i = 0; i < 3; i++) z[i] -= k * y[i];
    if (!norm3(z)) {                            /* seen end on: any face will do */
        z[0] = 0.0f; z[1] = fabsf(y[1]) < 0.9f ? 1.0f : 0.0f; z[2] = 1.0f - z[1];
        k = dot3(z, y);
        for (i = 0; i < 3; i++) z[i] -= k * y[i];
        norm3(z);
    }
    cross3(y, z, x);
    /* the rotation with columns x, y, z */
    tr = x[0] + y[1] + z[2];
    if (tr > 0.0f) {
        k = 2.0f * sqrtf(tr + 1.0f);
        q[3] = 0.25f * k; q[0] = (y[2] - z[1]) / k; q[1] = (z[0] - x[2]) / k; q[2] = (x[1] - y[0]) / k;
    } else if (x[0] > y[1] && x[0] > z[2]) {
        k = 2.0f * sqrtf(1.0f + x[0] - y[1] - z[2]);
        q[3] = (y[2] - z[1]) / k; q[0] = 0.25f * k; q[1] = (y[0] + x[1]) / k; q[2] = (z[0] + x[2]) / k;
    } else if (y[1] > z[2]) {
        k = 2.0f * sqrtf(1.0f + y[1] - x[0] - z[2]);
        q[3] = (z[0] - x[2]) / k; q[0] = (y[0] + x[1]) / k; q[1] = 0.25f * k; q[2] = (z[1] + y[2]) / k;
    } else {
        k = 2.0f * sqrtf(1.0f + z[2] - x[0] - y[1]);
        q[3] = (x[1] - y[0]) / k; q[0] = (z[0] + x[2]) / k; q[1] = (z[1] + y[2]) / k; q[2] = 0.25f * k;
    }
}
