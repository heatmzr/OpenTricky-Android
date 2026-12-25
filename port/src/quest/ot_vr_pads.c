/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_pads.c -- see ot_vr_pads.h. The sizes are starting points, to be
 * compared with the real controllers in a headset.
 */
#include "ot_vr_pads.h"
#include "ot_vr_aim.h"

#include <math.h>
#include <stdlib.h>

#define THUMB_UP  0.045f        /* from the palm's middle up to the plate, along the handle */
#define HAND_DOWN 0.055f        /* and down to the handle's end */

int ot_vr_pads_on(void)
{
    static volatile int on = -1;
    if (on < 0) {
        const char *e = getenv("OT_VR_SHOW_PADS");
        on = e && *e && !(e[0] == '0' && !e[1]);
    }
    return on;
}

int ot_vr_pads_visible(int menu_up, int pad_in_charge, int focused, int picker)
{
    return menu_up && !pad_in_charge && focused && !picker;
}

/* The unit direction +y of an orientation. */
static void up_of(const float q[4], float d[3])
{
    d[0] = 2.0f * (q[0] * q[1] - q[3] * q[2]);
    d[1] = 1.0f - 2.0f * (q[0] * q[0] + q[2] * q[2]);
    d[2] = 2.0f * (q[1] * q[2] + q[3] * q[0]);
}

void ot_vr_pads_place(const float grip_p[3], const float grip_q[4], const float aim_q[4],
                      const float eye[3], OtVrPadPlace *o)
{
    float thumb[3], ahead[3], out[3], look[3], side = 0.0f;
    int i;
    ot_vr_aim_dir(grip_q, thumb);
    ot_vr_aim_dir(aim_q, ahead);
    up_of(aim_q, out);
    for (i = 0; i < 3; i++) {
        o->plate[i] = grip_p[i] + THUMB_UP * thumb[i];
        o->handle[i] = grip_p[i] + 0.5f * (THUMB_UP - HAND_DOWN) * thumb[i];
        side += (eye[i] - o->plate[i]) * out[i];
    }
    /* a layer is seen from its front only: turned over, its back is shown */
    o->front = side >= 0.0f;
    for (i = 0; i < 3; i++) look[i] = o->plate[i] + (o->front ? out[i] : -out[i]);
    ot_vr_aim_face(o->plate, ahead, look, o->plate_q);
    ot_vr_aim_face(o->handle, thumb, eye, o->handle_q);
    o->handle_len = THUMB_UP + HAND_DOWN;
}

int ot_vr_pads_looked(int was, const float eye[3], const float head_q[4], const OtVrPadPlace *p)
{
    float a[3], d = 0.0f, l = 0.0f;
    int i;
    if (!p->front) return 0;
    ot_vr_aim_dir(head_q, a);
    for (i = 0; i < 3; i++) { float v = p->plate[i] - eye[i]; d += a[i] * v; l += v * v; }
    return d > (was ? 0.883f : 0.927f) * sqrtf(l);      /* 28 degrees to leave, 22 to come */
}

void ot_vr_pads_on_plate(const OtVrPadPlace *p, float x, float y, float o[3])
{
    const float *q = p->plate_q, v[3] = { x * OT_VR_PAD_PLATE_R, y * OT_VR_PAD_PLATE_R, 0.001f };
    float t[3];
    t[0] = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    t[1] = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    t[2] = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    o[0] = p->plate[0] + v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
    o[1] = p->plate[1] + v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
    o[2] = p->plate[2] + v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}
