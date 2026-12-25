/*
 * vr_stereo -- Meta Quest: the game drawn once per eye. See vr_stereo.h.
 *
 * What the game gives (measured, see fps_cap.c and aspect.c):
 *   InGameState +0xB0 + 0x80 i, view i < [+0x298], built by the tick
 *   (0xABD30) and only read by the render:
 *     [0..3]   the camera's eye (world)
 *     [4..19]  the view matrix, row-vector: rows 0-2 the rotation (columns =
 *              the camera's right, up and forward axes in the world), row 3
 *              = -eye * R. Determinant -1: the world is mirrored, the camera
 *              space is D3D's (x right, y up, z forward).
 *   rider +0x48B0: 21 bone matrices in the world: 0 the root, then the
 *   model's bones (matrix k = bone k-1): 1 hips, 3 upper back, 5 head,
 *   14 a thigh (docs/re/STRUCTS.md).
 *   1 unit = 1 cm (100 per metre): the speed readout (0xC6D94) shows
 *   |rider +0x180| (units a second) times 0.036 as km/h = 3.6 / 100.
 *   Matrix_BuildPerspectiveProjection (0x17770D, hooked in aspect.c) builds
 *   each view's projection in the render: rewritten here after the title.
 *
 * Settings (environment, "SSX Tricky env.txt"):
 *   OT_XR_MODE           screen | screen3d | chase (default) | pov (ot_xr.c)
 *   OT_XR_WORLD_SCALE=1  1 = life size; 2 = you are twice as big (the world
 *                        looks half its size, the 3D weaker)
 *   OT_XR_LEVEL=1        keep the horizon level (the game's camera turns
 *                        left and right only; you look up and down yourself)
 *   OT_XR_POV_HEAD=0.55  pov: metres from the rider's hips up to the eyes
 *   OT_XR_POV_FORWARD=0.1  pov: metres forward of that
 *   OT_XR_POV_HEAD_BONE=5  pov: the head (the model file); -1 = learn it
 *   OT_XR_VIGNETTE=0.6   comfort: how dark the edges go while the game turns the
 *                        view fast (the camera, or the body in OT_XR_POV_BODY):
 *                        from 30 deg a second, all of it at 180; 0 = never
 *   OT_XR_POV_BODY=0     pov: what carries your view (your head turns on top
 *                        of it): 0 level, facing where the game camera faces;
 *                        1 the rider's upper body's turns and spins, horizon
 *                        level; 2 exact: its spins, flips and rolls too
 *   OT_XR_POV_NEAR=0.15  pov: nothing nearer the eyes than this is drawn (the
 *                        inside of the rider's own head); 0 = the game's
 *   OT_XR_CONVERGE=3     3D screen: the depth (metres in the game) that sits on
 *                        the screen; nearer comes out of it
 *   OT_XR_DEPTH=0.03     3D screen: the separation of far things, as a part of
 *                        the screen's width (0 = flat)
 *   OT_XR_SKY_FAR=1      3D screen: the sky dome drawn at infinity (behind
 *                        every hill) instead of at its model's size; 0 = off
 *   OT_XR_CINE_DEPTH=1   chase / pov: the race's staged shots and replays go on
 *                        the screen with the 3D screen's depth; 0 = the same
 *                        picture to both eyes (not checked in a headset yet)
 *   OT_XR_HUD_SCALE=0.5  chase / pov: the race HUD's size, a part of the eye's view
 *   OT_XR_HUD_DIST=2     chase / pov: metres the HUD sits at
 *   OT_XR_HUD_SPREAD=0.6 chase / pov: the side HUD elements moved outward, a
 *                        part of the room left to the view's edge (0 = off)
 *   OT_XR_CHASE_SHOT=game  chase: the game's own shot (default); near = lower
 *                        and closer; eyes = an experiment; _DIST _ELEV _NEAR
 *                        _SPEED: see chase_shot below
 *   OT_XR_LOG=1          what the stereo does, a few lines a second
 */
#include "vr_stereo.h"

#if defined(OT_XR)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "recomp/recomp_types.h"
#include "quest/ot_xr.h"
#include "aspect.h"
#define VRS_TV_CAMERA_SHOWN 0x001E26C6u     /* a replay on screen (aspect.c TV_CAMERA_SHOWN) */

#define APP_GLOBAL   0x001E3C7Cu

int vrs_in_race(void)
{
    uint32_t app = MEM32(APP_GLOBAL), lvl;
    if (app < 0x1000u) return 0;
    lvl = MEM32(app + 0x72Cu);
    if (lvl < 0x1000u) return 0;
    return MEM32(lvl + 0x1Cu) >= 0x1000u;
}
#define VIEW_OFF     0xB0u
#define VIEW_FLOATS  22u
#define POSE_OFF     0x48B0u
/* The pose (rider +0x48B0, 21 matrices): 0 the rider's root, 1-19 the
 * skeleton of data/char/<rider>_body.mxf in its order (hips, lower_back,
 * upper_back, neck, head, l_clav, l_bicep, l_forearm, l_hand, r_clav,
 * r_bicep, r_forearm, r_hand, l_thigh, l_calf, l_foot, r_thigh, r_calf,
 * r_foot), 20 the board. Fits fps_cap.c's feet 16 / 19 and board 20; its
 * "hips 14" is the left thigh, next to them. Bone lengths in that file are
 * centimetres (thigh 38.6, shin 45.7, upper arm 30.6). */
#define BONE_HIPS    1u
#define BONE_HEAD    5u             /* its joint: the skull's base, 8 cm over the neck's */
#define BONE_UPPER   14u            /* bones 0-13: the root, the spine, the head and the arms */
#define BONE_BOARD   20u
#define BONE_TORSO   3u             /* upper_back: carries the view in OT_XR_POV_BODY 1 / 2 */
#define BODY_FOLLOW  0.03f          /* per pair: the stance angle follows in about half a second */
#define BODY_MIN_N   30u            /* pairs riding before the body carries the view */
#define BONES        21u
#define UNITS_PER_M  100.0f         /* 0.036 km/h per unit a second: centimetres */
#define GPU_CTX_VA   0x001776C0u    /* D3D push-buffer context (pumplag.c) */
#define EYE_MARK     0x5E000000u
#define TAG_N        64u
#if defined(_MSC_VER)
#include <intrin.h>
#define VRS_BARRIER() _ReadWriteBarrier()
#else
#define VRS_BARRIER() __sync_synchronize()
#endif


static struct {
    int      read;
    float    upm;                   /* game units per metre of the headset */
    int      level;
    float    pov_head, pov_fwd;
    float    converge, depth;
    int      log;
    /* during a render */
    int      eye;                   /* -1: no stereo in this render */
    int      world;
    uint32_t view_va;               /* the view moved, 0 = none */
    float    saved[VIEW_FLOATS];
    OtXrEyeView v[2];
    int      have_v;
    unsigned pair;
    unsigned proj_n;                /* projections rewritten in this render */
    /* world up, found from the camera's up axis */
    double   up_acc[3];
    unsigned up_n;
    int      up_axis;               /* -1 not yet */
    float    up_sign;
    unsigned n_render, n_world, n_screen, n_noproj, n_height;
    double   head_acc[BONE_UPPER];      /* height of bones 0-13 above the board, summed */
    unsigned head_n;
    int      head_bone;                 /* OT_XR_POV_HEAD_BONE (5); -1 learn it (the hips stand in) */
    int      head_checked;              /* the highest bone while riding was logged */
    int      have_home;
    unsigned recenter_seen, home_wait;  /* a recentre: home again after a few pairs */
    int      hide_head;                 /* OT_XR_POV_HIDE_HEAD (1) */
    float    pov_near;                  /* OT_XR_POV_NEAR, metres */
    int      near_logged;
    uint32_t head_va;                   /* the head bone shrunk for this render, 0 none */
    float    head_saved[16];
    float    home[3];                   /* between the eyes at the first views (DolphinXR, Vice City VR) */
    int      pov_body;                  /* OT_XR_POV_BODY: 0 level, 1 yaw, 2 exact, 3 lean (default) */
    float    body_o[3][3];              /* the view's axes in the upper body's (the stance), riding */
    unsigned body_n;
    int      body_logged;
    /* OT_XR_POV_BODY 3, lean: the board's normal (slope and edge) tips the level view */
    int      board_ax;                  /* the board bone's axis that is its up, -1 not learned */
    float    board_acc[3];
    unsigned board_n;
    float    lean_p, lean_r;            /* smoothed pitch (+ looks down the slope) and roll, radians */
    double   lean_t;
    float    lean_max;                  /* OT_XR_POV_LEAN_MAX (20 degrees) */
    float    lean_gain;                 /* OT_XR_POV_LEAN_GAIN (0.5): this much of the board's tilt */
    float    lean_rate;                 /* OT_XR_POV_LEAN_RATE (45 degrees a second at most) */
    float    lean_tau, lean_air_tau;    /* OT_XR_POV_LEAN_MS (150), back to level in the air (100: ~0.3 s) */
    /* steadiness of the view (OT_XR_LOG or OT_XR_TEST_HEAD): eye 0, per pair */
    float    st_prev_p, st_prev_r, st_sum_dp, st_sum_dr, st_max_dr, st_lo_r, st_hi_r, st_lo_p, st_hi_p;
    unsigned st_n;
    float    vig_max, vig;              /* OT_XR_VIGNETTE; now */
    float    prev_up[3], prev_fwd[3];
    int      cine;                      /* this pair: a staged shot or a replay, shown flat */
    int      flat, cine_depth;          /* chase / pov: no depth in it either (OT_XR_CINE_DEPTH=0) */
    float    sky_h[2];                  /* 3D screen: each eye's sideways shift (game units), for the sky */
    int      sky_far;                   /* OT_XR_SKY_FAR (1): the sky dome at infinity on the 3D screen */
    unsigned sky_n;
    double   prev_t;
    int      have_prev;
} V = { 0 };

/* The eye of each render travels in the push buffer: the title's draws are
 * translated and presented later, on the pump thread. Ring entry n is written
 * here before NOP 0x5E000000 | n is put in the stream; the pump reads it when
 * it reaches the NOP (nv2a_pgraph_d3d11.c), ahead of that frame's present. */
typedef void (*pgraph_eye_fn)(uint32_t n);
void pgraph_d3d11_set_eye_note(pgraph_eye_fn fn);
static struct { int eye, world; unsigned pair; OtXrEyeView v[2]; } s_ring[TAG_N];
static uint32_t s_ring_n;
static unsigned long long s_mark_refused;

static void eye_note(uint32_t n)        /* pump thread */
{
    const uint32_t i = n % TAG_N;
    ot_xr_tag(s_ring[i].eye, s_ring[i].world, s_ring[i].pair, s_ring[i].v);
}

#ifdef VRS_TEST
static int emit_marker(uint32_t tag) { eye_note(tag & 0xFFFFFFu); return 1; }
#else
void sub_0016B920(void);    /* pushbuffer: guarantees wp < limit (stdcall, ret 4) */
static int emit_marker(uint32_t tag)    /* as pumplag.c */
{
    uint32_t ctx = MEM32(GPU_CTX_VA), wp, esp0, sv_eax = g_eax, sv_ecx = g_ecx, sv_edx = g_edx;
    if (!ctx || (MEM32(ctx + 0x0Cu) & 4u)) return 0;
    esp0 = g_esp;
    PUSH32(g_esp, ctx);
    PUSH32(g_esp, 0);
    sub_0016B920();
    g_esp = esp0;
    wp = g_eax;
    MEM32(wp) = 0x00040100u;            /* NV097_NO_OPERATION, 1 parameter */
    MEM32(wp + 4u) = tag;
    MEM32(ctx) = wp + 8u;
    g_eax = sv_eax; g_ecx = sv_ecx; g_edx = sv_edx;
    return 1;
}
#endif

/* The HUD in an eye drawn in the scene (pump thread, each HUD draw): the
 * whole full-screen HUD shrunk to OT_XR_HUD_SCALE of the eye's view and
 * centred where "straight ahead of your head" falls in this eye at
 * OT_XR_HUD_DIST metres -- so the two eyes see it at that distance, in front
 * of you wherever you look, instead of spread to the edges at infinity.
 * Each element keeps that size; the side ones (left, right) move outward by
 * OT_XR_HUD_SPREAD (0.6; 0 = as one block) of the room left to the view's
 * edge, out of the middle of your view. */
typedef int (*pgraph_vr_hud_fn)(float sw, float sh, float ex, float *k, float *ax, float *ay);
void pgraph_d3d11_set_vr_hud(pgraph_vr_hud_fn fn);
static float s_hud_k = -1.0f, s_hud_d, s_hud_spread;
static int vr_hud(float sw, float sh, float ex, float *k, float *ax, float *ay)
{
    int eye, world;
    OtXrEyeView v;
    float l, r, u, d, e, tx, nx, ny, cx, cy;
    if (!ot_xr_current_tag(&eye, &world, &v) || !world) return 0;
    if (s_hud_k < 0.0f) {
        const char *x = getenv("OT_XR_HUD_SCALE"), *y = getenv("OT_XR_HUD_DIST");
        s_hud_k = x && *x ? (float)atof(x) : 0.5f;
        s_hud_d = y && *y ? (float)atof(y) : 2.0f;
        if (!(s_hud_k > 0.05f && s_hud_k < 0.99f)) s_hud_k = 0.5f;
        if (!(s_hud_d > 0.3f)) s_hud_d = 2.0f;
        s_hud_spread = getenv("OT_XR_HUD_SPREAD") && *getenv("OT_XR_HUD_SPREAD") ? (float)atof(getenv("OT_XR_HUD_SPREAD")) : 0.6f;
        if (!(s_hud_spread >= 0.0f)) s_hud_spread = 0.0f;
        if (s_hud_spread > 1.0f) s_hud_spread = 1.0f;
    }
    l = tanf(v.fov[0]); r = tanf(v.fov[1]); u = tanf(v.fov[2]); d = tanf(v.fov[3]);
    if (!(r > l) || !(u > d)) return 0;
    e = eye ? 0.032f : -0.032f;                 /* half the eyes' distance (m) */
    tx = -e / s_hud_d;                          /* ahead of the head, seen from this eye */
    nx = (2.0f * tx - (r + l)) / (r - l);
    ny = -(u + d) / (u - d);
    cx = 0.5f * (nx + 1.0f) * sw;
    cy = 0.5f * (1.0f - ny) * sh;               /* pixels go down */
    if (ex >= 0.0f && s_hud_spread > 0.0f) {
        /* a side element: moved outward at its own size, by OT_XR_HUD_SPREAD
         * of the room the shrunk HUD leaves to the view's edge; its side
         * from its anchor (left edge, centre, right edge, or between on the
         * sliding ramps), so the centre stays and each side moves as one */
        float side = (ex - 320.0f) / 160.0f;
        if (side < -1.0f) side = -1.0f;
        if (side > 1.0f) side = 1.0f;
        cx += side * s_hud_spread * (1.0f - s_hud_k) * 0.5f * sw;
    }
    *k = s_hud_k;
    *ax = (cx - s_hud_k * 0.5f * sw) / (1.0f - s_hud_k);
    *ay = (cy - s_hud_k * 0.5f * sh) / (1.0f - s_hud_k);
    return 1;
}

/* This render's eye, for the picture it ends in. */
static void tag(int eye, int world, const OtXrEyeView *v)
{
    static int hooked;
    const uint32_t n = (++s_ring_n) & 0xFFFFFFu, i = n % TAG_N;
    if (!hooked) { hooked = 1; pgraph_d3d11_set_eye_note(eye_note); pgraph_d3d11_set_vr_hud(vr_hud); }
    s_ring[i].eye = eye;
    s_ring[i].world = world;
    s_ring[i].pair = V.pair;
    if (v) memcpy(s_ring[i].v, v, sizeof s_ring[i].v); else memset(s_ring[i].v, 0, sizeof s_ring[i].v);
    VRS_BARRIER();                      /* the entry before the NOP that names it */
    if (!emit_marker(EYE_MARK | n) && ++s_mark_refused <= 3u)
        fprintf(stderr, "[VRSTEREO] push buffer refused the eye marker: this picture goes flat\n");
}

static void v_init(void)
{
    static int done;
    if (done) return;
    done = 1;
    V.eye = -1;
    V.up_axis = -1;
    V.up_sign = 1.0f;
    V.head_bone = -1;
}

static float env_f(const char *n, float def)
{
    const char *e = getenv(n);
    return (e && *e) ? (float)atof(e) : def;
}

/* Tests only: OT_XR_TEST_HEAD="yaw,pitch,roll" (degrees) turns the head
 * that much more, in the headset's own frame (after its rotation), so the PC
 * bench can check that pitch and roll reach the picture without moving the
 * simulator by hand. Yaw turns left, pitch up, roll tips the head left
 * (OpenXR: about +y, +x, +z). Off unless set. */
static int   s_th_on;
static float s_th_q[4];                 /* x, y, z, w */
static unsigned s_th_logged;

static void qmul(const float *a, const float *b, float *o)     /* o = a * b */
{
    float r[4];
    r[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    r[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    r[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    r[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    memcpy(o, r, sizeof r);
}

static void test_head_read(void)
{
    const char *e = getenv("OT_XR_TEST_HEAD");
    float d[3] = { 0, 0, 0 }, qy[4], qx[4], qz[4], t[4];
    if (!e || !*e || sscanf(e, "%f,%f,%f", &d[0], &d[1], &d[2]) < 1) return;
    /* yaw about y, then pitch about x, then roll about z (all in the head's frame) */
    qy[0] = 0; qy[1] = sinf(d[0] * 0.00872665f); qy[2] = 0; qy[3] = cosf(d[0] * 0.00872665f);
    qx[0] = sinf(d[1] * 0.00872665f); qx[1] = 0; qx[2] = 0; qx[3] = cosf(d[1] * 0.00872665f);
    qz[0] = 0; qz[1] = 0; qz[2] = sinf(d[2] * 0.00872665f); qz[3] = cosf(d[2] * 0.00872665f);
    qmul(qy, qx, t);
    qmul(t, qz, s_th_q);
    s_th_on = 1;
    fprintf(stderr, "[VRSTEREO] TEST head offset: yaw %.1f, pitch %.1f, roll %.1f degrees (OT_XR_TEST_HEAD)\n",
            d[0], d[1], d[2]);
}

static void read_settings(void)
{
    v_init();
    if (V.read) return;
    V.read = 1;
    test_head_read();
    V.upm = UNITS_PER_M * env_f("OT_XR_WORLD_SCALE", 1.0f);
    if (!(V.upm > 1.0f)) V.upm = UNITS_PER_M;
    V.level = env_f("OT_XR_LEVEL", 1.0f) != 0.0f;
    V.pov_head = env_f("OT_XR_POV_HEAD", 0.55f);
    V.pov_fwd = env_f("OT_XR_POV_FORWARD", 0.1f);
    V.hide_head = env_f("OT_XR_POV_HIDE_HEAD", 1.0f) != 0.0f;
    V.head_bone = (int)env_f("OT_XR_POV_HEAD_BONE", (float)BONE_HEAD);
    if (V.head_bone >= (int)BONE_UPPER) V.head_bone = (int)BONE_HEAD;
    V.pov_near = env_f("OT_XR_POV_NEAR", 0.15f);
    V.pov_body = (int)env_f("OT_XR_POV_BODY", 3.0f);       /* 3 lean: bench 2026-12-20 */
    V.lean_max = env_f("OT_XR_POV_LEAN_MAX", 20.0f) * 0.01745329f;
    V.lean_gain = env_f("OT_XR_POV_LEAN_GAIN", 0.5f);
    V.lean_rate = env_f("OT_XR_POV_LEAN_RATE", 45.0f) * 0.01745329f;
    V.lean_tau = env_f("OT_XR_POV_LEAN_MS", 250.0f) * 0.001f;
    V.lean_air_tau = env_f("OT_XR_POV_LEAN_AIR_MS", 100.0f) * 0.001f;
    if (!(V.lean_tau > 0.005f)) V.lean_tau = 0.005f;
    if (!(V.lean_air_tau > 0.005f)) V.lean_air_tau = 0.005f;
    V.vig_max = env_f("OT_XR_VIGNETTE", 0.6f);
    V.converge = env_f("OT_XR_CONVERGE", 3.0f);
    if (!(V.converge > 0.1f)) V.converge = 3.0f;
    V.depth = env_f("OT_XR_DEPTH", 0.03f);
    V.cine_depth = env_f("OT_XR_CINE_DEPTH", 1.0f) >= 0.5f;
    V.sky_far = env_f("OT_XR_SKY_FAR", 1.0f) >= 0.5f;
    V.log = env_f("OT_XR_LOG", 0.0f) != 0.0f;
    fprintf(stderr, "[VRSTEREO] %.1f units per metre, horizon %s, pov head %.2f m, 3D screen converged at %.1f m, depth %.3f\n",
            V.upm, V.level ? "level" : "free", V.pov_head, V.converge, V.depth);
}

int vrs_stereo(void)
{
    return ot_xr_active() && ot_xr_mode() != OT_XR_MODE_SCREEN;
}

/* ── small vector helpers ─────────────────────────────────────────── */
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(const float *a, const float *b, float *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
static int norm3(float *a)
{
    float l = sqrtf(dot3(a, a));
    if (!(l > 1e-6f)) return 0;
    a[0] /= l; a[1] /= l; a[2] /= l;
    return 1;
}
/* v rotated by the quaternion q (x, y, z, w) */
static void qrot(const float *q, const float *v, float *o)
{
    float t[3], u[3];
    cross3(q, v, t);
    t[0] *= 2.0f; t[1] *= 2.0f; t[2] *= 2.0f;
    cross3(q, t, u);
    o[0] = v[0] + q[3] * t[0] + u[0];
    o[1] = v[1] + q[3] * t[1] + u[1];
    o[2] = v[2] + q[3] * t[2] + u[2];
}

static uint32_t race_ptr(void)
{
    uint32_t app = MEM32(APP_GLOBAL), lvl;
    if (app < 0x1000u) return 0;
    lvl = MEM32(app + 0x72Cu);
    if (lvl < 0x1000u) return 0;
    return MEM32(lvl + 0x1Cu);
}

static uint32_t player_rider(void)
{
    uint32_t race = race_ptr(), r;
    if (!race || MEM32(race + 0x88u) == 0u) return 0;
    r = MEM32(race + 0xC4u);
    return r >= 0x1000u ? r : 0;
}

/* The player's rider state for the controller adapter (ot_vr_input.h
 * OT_VR_RIDER_*): physics mode +0x454 (1 air, 2 ground, 4 reset / gate,
 * 5-6 falls) and event state +0x458 (3 riding, 14 crouch, 15 rail, 22 reset
 * fade), docs/re/notes/vr-motion-controls.md §2.2. 0 = unknown / no race. */
int vrs_rider_state(void)
{
    uint32_t r = player_rider(), ph, ev;
    if (!r) return 0;
    ph = MEM32(r + 0x454u);
    ev = MEM32(r + 0x458u);
    if (ph == 5u || ph == 6u) return 5;             /* crash */
    if (ph == 4u || ev == 22u) return 6;            /* reset, start gate */
    if (ev == 15u) return 4;                        /* rail */
    if (ev == 14u) return 2;                        /* crouch (the charge) */
    if (ev == 13u) return 7;                        /* thrown up without a jump: a bump (liftoff-crash.md) */
    if (ev == 10u) return 8;                        /* take-off: a jump */
    if (ev == 11u || ev == 12u) return 9;          /* landing */
    if (ph == 1u) return 3;                         /* air */
    if (ph == 2u && ev == 3u) return 1;             /* riding on the ground */
    return 6;
}

int vrs_rider_wind(float *spin, float *flip)
{
    uint32_t r = player_rider();
    float s, f;
    *spin = *flip = 0.0f;
    if (!r) return 0;
    s = MEMF(r + 0x24Cu);
    f = MEMF(r + 0x258u);
    if (!(s > -4.0f && s < 4.0f)) s = 0.0f;     /* not a spring value: ignore (also NaN) */
    if (!(f > -4.0f && f < 4.0f)) f = 0.0f;
    *spin = s;
    *flip = f;
    return 1;
}

/* World up: the axis the camera's up is closest to, on average. */
static void up_learn(const float *cam_up)
{
    int k, best = 0;
    if (V.up_axis >= 0) return;
    for (k = 0; k < 3; k++) V.up_acc[k] += cam_up[k];
    if (++V.up_n < 60u) return;
    for (k = 1; k < 3; k++) if (fabs(V.up_acc[k]) > fabs(V.up_acc[best])) best = k;
    if (fabs(V.up_acc[best]) < 0.7 * V.up_n) {          /* not clear: start again */
        V.up_acc[0] = V.up_acc[1] = V.up_acc[2] = 0.0;
        V.up_n = 0;
        return;
    }
    V.up_axis = best;
    V.up_sign = V.up_acc[best] > 0.0 ? 1.0f : -1.0f;
    fprintf(stderr, "[VRSTEREO] world up = %c%c (from %u camera frames)\n",
            V.up_sign > 0.0f ? '+' : '-', "XYZ"[best], V.up_n);
}

/* Once in a while: how tall the player's rider is at this scale (a check of
 * the 100 units per metre: about 1.2-1.8 m from the board up). */
static void height_note(uint32_t rider)
{
    float lo = 1e30f, hi = -1e30f;
    unsigned b;
    if (V.up_axis < 0 || !rider || V.n_height >= 8u || (V.n_world % 600u) != 1u) return;
    for (b = 0; b < BONES; b++) {
        float y = V.up_sign * MEMF(rider + POSE_OFF + b * 0x40u + 48u + 4u * (uint32_t)V.up_axis);
        if (y < lo) lo = y;
        if (y > hi) hi = y;
    }
    V.n_height++;
    fprintf(stderr, "[VRSTEREO] rider bones span %.1f units = %.2f m at this scale\n", hi - lo, (hi - lo) / V.upm);
}

static float bone_h(uint32_t rider, unsigned b)
{
    return V.up_sign * MEMF(rider + POSE_OFF + b * 0x40u + 48u + 4u * (uint32_t)V.up_axis);
}

/* The head is bone 5 (the model file). As a check, and to learn it when
 * OT_XR_POV_HEAD_BONE=-1: of bones 0-13, the one highest above the board on
 * average while riding (a hand is higher only during some grabs), over 240
 * renders. Logged once. */
static void head_learn(uint32_t rider)
{
    unsigned b, best = 0;
    float board;
    if (V.head_checked || V.up_axis < 0 || !rider) return;
    /* riding on the ground only (fps_cap.c's leg smoothing: +0x454 == 2 and
     * +0x458 == 3): in the air a grabbing hand can be the highest */
    if (MEM32(rider + 0x454u) != 2u || MEM32(rider + 0x458u) != 3u) return;
    board = bone_h(rider, BONE_BOARD);
    for (b = 0; b < BONE_UPPER; b++) V.head_acc[b] += bone_h(rider, b) - board;
    if (++V.head_n < 240u) return;
    for (b = 1; b < BONE_UPPER; b++) if (V.head_acc[b] > V.head_acc[best]) best = b;
    V.head_checked = 1;
    if (V.head_bone < 0) V.head_bone = (int)best;
    fprintf(stderr, "[VRSTEREO] highest bone while riding = %u (the head is %u): %.1f units above the board"
            " on average = %.2f m; the head bone %.2f m (a crouched rider: about 1.1-1.6 m)\n",
            best, (unsigned)BONE_HEAD, V.head_acc[best] / V.head_n, V.head_acc[best] / V.head_n / V.upm,
            V.head_acc[BONE_HEAD] / V.head_n / V.upm);
}

/* OT_XR_POV_BODY 1 / 2: the base the head turns on, carried by the rider's
 * upper body. A rider faces across the slope and looks down it over a
 * shoulder: while riding on the ground (+0x454 == 2, +0x458 == 3) the level
 * view's axes are kept in the upper body's frame, following in about half a
 * second (landing switch included). In the air, in a trick, in a fall that
 * stance is frozen, so the body's spins and flips turn the view. Needs no
 * knowledge of the bone's own axes. 0: the level view stays. */
static void body_basis(uint32_t rider, float *right, float *up, float *fwd, int calib)
{
    float B[3][3], C[3][3], O[3][3], E[3][3], f[3], u[3], r[3];
    int j, k;
    if (V.pov_body <= 0 || V.pov_body == 3 || !rider) return;     /* 3: lean_basis */
    for (j = 0; j < 3; j++) {
        for (k = 0; k < 3; k++) B[j][k] = MEMF(rider + POSE_OFF + BONE_TORSO * 0x40u + 16u * (uint32_t)j + 4u * (uint32_t)k);
        if (!norm3(B[j])) return;
    }
    if (calib && MEM32(rider + 0x454u) == 2u && MEM32(rider + 0x458u) == 3u) {
        memcpy(C[0], right, 12); memcpy(C[1], up, 12); memcpy(C[2], fwd, 12);
        for (j = 0; j < 3; j++)
            for (k = 0; k < 3; k++) O[j][k] = dot3(C[j], B[k]);
        for (j = 0; j < 3; j++)
            for (k = 0; k < 3; k++)
                V.body_o[j][k] = V.body_n ? V.body_o[j][k] + BODY_FOLLOW * (O[j][k] - V.body_o[j][k]) : O[j][k];
        V.body_n++;
    }
    if (V.body_n < BODY_MIN_N) return;
    if (!V.body_logged) {
        V.body_logged = 1;
        fprintf(stderr, "[VRSTEREO] the upper body carries the view (%s); looking ahead = body axes %.2f %.2f %.2f\n",
                V.pov_body >= 2 ? "exact: spins, flips, rolls" : "turns and spins, horizon level",
                V.body_o[2][0], V.body_o[2][1], V.body_o[2][2]);
    }
    for (j = 0; j < 3; j++)
        for (k = 0; k < 3; k++) E[j][k] = V.body_o[j][0] * B[0][k] + V.body_o[j][1] * B[1][k] + V.body_o[j][2] * B[2][k];
    memcpy(f, E[2], 12);
    if (V.pov_body >= 2) {
        if (!norm3(f)) return;
        memcpy(u, E[1], 12);
        for (k = 0; k < 3; k++) u[k] -= dot3(E[1], f) * f[k];
        if (!norm3(u)) return;
    } else {
        /* the facing from the shoulder line (the body's right axis made
         * level), not from the chest: in a flip the chest passes straight up
         * and over, the shoulders stay level. Spins turn them both. */
        float hand;
        if (V.up_axis < 0) return;
        memset(u, 0, sizeof u);
        u[V.up_axis] = V.up_sign;
        cross3(right, up, r);
        hand = dot3(r, fwd) < 0.0f ? -1.0f : 1.0f;     /* the view's handedness (the world is mirrored) */
        memcpy(r, E[0], 12);
        for (k = 0; k < 3; k++) r[k] -= dot3(E[0], u) * u[k];
        if (!norm3(r)) return;              /* shoulders straight up and down: keep the level view */
        cross3(r, u, f);
        for (k = 0; k < 3; k++) f[k] *= hand;
    }
    cross3(u, f, r);
    if (dot3(r, E[0]) < 0.0f) { r[0] = -r[0]; r[1] = -r[1]; r[2] = -r[2]; }
    memcpy(right, r, 12); memcpy(up, u, 12); memcpy(fwd, f, 12);
}

static double now_s(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

/* Comfort vignette: how fast the base of the view turns (the game's camera,
 * or the rider's body), not the head. Once a pair. A cut (more than 60 deg in
 * one pair) is not a turn. Comes in within a few pairs, fades over about a
 * second (0.3 s time constant). */
static void vignette_note(const float *up, const float *fwd)
{
    double t = now_s(), dt = t - V.prev_t;
    float target = 0.0f;
    if (V.vig_max <= 0.0f) return;
    if (V.have_prev && dt > 0.0005 && dt < 0.25) {
        float cf = dot3(fwd, V.prev_fwd), cu = dot3(up, V.prev_up), c = cf < cu ? cf : cu;
        float deg = acosf(c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c) * 57.29578f;
        if (deg < 60.0f) {
            float rate = (float)(deg / dt);
            target = (rate - 30.0f) / 150.0f;
            target = (target < 0.0f ? 0.0f : target > 1.0f ? 1.0f : target) * V.vig_max;
        }
        if (target > V.vig) V.vig += 0.5f * (target - V.vig);
        else {
            float k = (float)(dt / 0.3);
            V.vig += (k > 1.0f ? 1.0f : k) * (target - V.vig);
        }
    }
    memcpy(V.prev_up, up, 12);
    memcpy(V.prev_fwd, fwd, 12);
    V.prev_t = t;
    V.have_prev = 1;
    ot_xr_set_vignette(V.vig);
}

/* OT_XR_POV_BODY 3, lean (comfort first): on the ground the level view tips
 * with the board's normal -- the slope you ride down (pitch) and the edge you
 * carve on (roll) -- by half (OT_XR_POV_LEAN_GAIN, 0.5), smoothed
 * (OT_XR_POV_LEAN_MS, 250), at most 45 degrees a second (OT_XR_POV_LEAN_RATE)
 * and capped (OT_XR_POV_LEAN_MAX, 20 degrees). The full tilt, tried on the
 * bench, sat at the 35-degree cap on banked walls and stepped up to 7 degrees
 * a frame. In the air, on rails, in a fall it eases
 * back to level (OT_XR_POV_LEAN_AIR_MS, 100: level in about 0.3 s), so flips
 * never turn the view. The facing stays the chase camera's, so spins never
 * turn it either. The board's own up axis is learned while riding (the one
 * closest to the world's up on average, 60 pairs). Once per pair (eye 0). */
static void lean_basis(uint32_t rider, float *right, float *up, float *fwd, int eye0)
{
    float r0[3], u0[3], f0[3], ca, sa, cr, sr;
    int k;
    if (V.pov_body != 3 || !rider || V.up_axis < 0) return;
    if (eye0) {
        const uint32_t ph = MEM32(rider + 0x454u), ev = MEM32(rider + 0x458u);
        const int ground = ph == 2u && (ev == 3u || ev == 14u);   /* riding, or the charge */
        float B[3][3], tp = 0.0f, tr = 0.0f, tau, k1;
        float wu[3] = { 0, 0, 0 };
        double t = now_s(), dt = V.lean_t > 0.0 ? t - V.lean_t : 0.0;
        int ok = 1, j;
        V.lean_t = t;
        wu[V.up_axis] = V.up_sign;
        for (j = 0; j < 3 && ok; j++) {
            for (k = 0; k < 3; k++) B[j][k] = MEMF(rider + POSE_OFF + BONE_BOARD * 0x40u + 16u * (uint32_t)j + 4u * (uint32_t)k);
            ok = norm3(B[j]);
        }
        if (ok && ground && V.board_n < 60u) {
            for (j = 0; j < 3; j++) V.board_acc[j] += dot3(B[j], wu);
            if (++V.board_n == 60u) {
                for (j = 1; j < 3; j++) if (fabsf(V.board_acc[j]) > fabsf(V.board_acc[V.board_ax])) V.board_ax = j;
                fprintf(stderr, "[VRSTEREO] pov lean: the board's up is its axis %d (%c), %.2f with the world's up on average\n",
                        V.board_ax, V.board_acc[V.board_ax] < 0.0f ? '-' : '+', V.board_acc[V.board_ax] / 60.0f);
            }
        }
        if (ok && ground && V.board_n >= 60u) {
            float n[3];
            const float s = V.board_acc[V.board_ax] < 0.0f ? -1.0f : 1.0f;
            for (k = 0; k < 3; k++) n[k] = s * B[V.board_ax][k];
            tp = V.lean_gain * atan2f(dot3(n, fwd), dot3(n, up));      /* the normal tips forward: downhill, look down */
            tr = V.lean_gain * atan2f(dot3(n, right), dot3(n, up));    /* tips right: on the right edge, lean right */
            if (tp > V.lean_max) tp = V.lean_max;
            if (tp < -V.lean_max) tp = -V.lean_max;
            if (tr > V.lean_max) tr = V.lean_max;
            if (tr < -V.lean_max) tr = -V.lean_max;
        }
        tau = (ok && ground) ? V.lean_tau : V.lean_air_tau;
        if (dt > 0.25) dt = 0.25;                           /* a stall or a cut: not a jump */
        k1 = dt > 0.0 ? 1.0f - expf((float)(-dt / tau)) : 0.0f;
        {   /* smoothed, then the turn rate capped (OT_XR_POV_LEAN_RATE) */
            float dp = k1 * (tp - V.lean_p), dr = k1 * (tr - V.lean_r), lim = V.lean_rate * (float)dt * ((ok && ground) ? 1.0f : 2.0f);   /* back to level twice as fast */
            if (V.lean_rate > 0.0f) {
                if (dp > lim) dp = lim;
                if (dp < -lim) dp = -lim;
                if (dr > lim) dr = lim;
                if (dr < -lim) dr = -lim;
            }
            V.lean_p += dp;
            V.lean_r += dr;
        }
    }
    if (fabsf(V.lean_p) < 1e-4f && fabsf(V.lean_r) < 1e-4f) return;
    /* pitch about the view's right, then roll about its new forward */
    ca = cosf(V.lean_p); sa = sinf(V.lean_p);
    cr = cosf(V.lean_r); sr = sinf(V.lean_r);
    for (k = 0; k < 3; k++) {
        u0[k] = up[k] * ca + fwd[k] * sa;
        f0[k] = fwd[k] * ca - up[k] * sa;
    }
    for (k = 0; k < 3; k++) {
        r0[k] = right[k] * cr - u0[k] * sr;
        u0[k] = u0[k] * cr + right[k] * sr;
    }
    memcpy(right, r0, 12); memcpy(up, u0, 12); memcpy(fwd, f0, 12);
}

/* Tests and OT_XR_LOG: how steady the view is (eye 0, per pair). */
static void steady_note(float pitch_deg, float roll_deg, int pov)
{
    if (V.st_n > 0u) {
        float dp = fabsf(pitch_deg - V.st_prev_p), dr = fabsf(roll_deg - V.st_prev_r);
        if (dr > 180.0f) dr = 360.0f - dr;
        V.st_sum_dp += dp;
        V.st_sum_dr += dr;
        if (dr > V.st_max_dr) V.st_max_dr = dr;
        if (roll_deg < V.st_lo_r) V.st_lo_r = roll_deg;
        if (roll_deg > V.st_hi_r) V.st_hi_r = roll_deg;
        if (pitch_deg < V.st_lo_p) V.st_lo_p = pitch_deg;
        if (pitch_deg > V.st_hi_p) V.st_hi_p = pitch_deg;
    } else {
        V.st_lo_r = V.st_hi_r = roll_deg;
        V.st_lo_p = V.st_hi_p = pitch_deg;
    }
    V.st_prev_p = pitch_deg;
    V.st_prev_r = roll_deg;
    if (++V.st_n >= 300u) {
        { uint32_t rr = player_rider(); fprintf(stderr, "[VRSTEREO] rider now: phase %u, event %u, board learnt %u/60\n", rr ? MEM32(rr + 0x454u) : 0u, rr ? MEM32(rr + 0x458u) : 0u, V.board_n); }
        fprintf(stderr, "[VRSTEREO] steadiness (%s, body %d), %u pairs: roll %+.1f..%+.1f deg, mean step %.2f, max step %.1f;"
                " pitch %+.1f..%+.1f deg, mean step %.2f\n", pov ? "pov" : "chase", V.pov_body, V.st_n,
                V.st_lo_r, V.st_hi_r, V.st_sum_dr / (float)(V.st_n - 1u), V.st_max_dr,
                V.st_lo_p, V.st_hi_p, V.st_sum_dp / (float)(V.st_n - 1u));
        V.st_n = 0u;
        V.st_sum_dp = V.st_sum_dr = V.st_max_dr = 0.0f;
    }
}

/* The eye's view: the view of the tick moved to where the eye is. */
static int move_view(uint32_t va, const OtXrEyeView *e, int pov)
{
    float b[VIEW_FLOATS], *m = b + 4;
    float right[3], up[3], fwd[3], c[3], ax[3][3], p[3], nb[3][3];
    static const float vx[3] = { 1, 0, 0 }, vy[3] = { 0, 1, 0 }, vf[3] = { 0, 0, -1 };
    int i, j;
    memcpy(b, (const void *)XBOX_PTR(va), sizeof b);
    for (i = 0; i < 3; i++) {
        right[i] = m[4 * i + 0];
        up[i] = m[4 * i + 1];
        fwd[i] = m[4 * i + 2];
        c[i] = -(m[12] * m[4 * i] + m[13] * m[4 * i + 1] + m[14] * m[4 * i + 2]);
    }
    if (!(fabsf(dot3(fwd, fwd) - 1.0f) < 0.05f) || !(fabsf(dot3(up, up) - 1.0f) < 0.05f)) return 0;
    up_learn(up);

    /* the horizon level: forward flattened, up = the world's */
    if ((V.level || pov) && V.up_axis >= 0) {
        float u[3] = { 0, 0, 0 }, f[3], r[3];
        u[V.up_axis] = V.up_sign;
        f[0] = fwd[0] - dot3(fwd, u) * u[0];
        f[1] = fwd[1] - dot3(fwd, u) * u[1];
        f[2] = fwd[2] - dot3(fwd, u) * u[2];
        if (norm3(f)) {
            cross3(u, f, r);
            if (dot3(r, right) < 0.0f) { r[0] = -r[0]; r[1] = -r[1]; r[2] = -r[2]; }
            memcpy(right, r, sizeof r);
            memcpy(up, u, sizeof u);
            memcpy(fwd, f, sizeof f);
        }
    }

    /* pov: from the rider's head, facing where the chase camera faces. Until
     * the head bone is known, the hips and OT_XR_POV_HEAD stand in. */
    if (pov && V.up_axis >= 0) {
        uint32_t r = player_rider();
        if (r) {
            const int hb = V.head_bone;
            body_basis(r, right, up, fwd, e == &V.v[0]);
            lean_basis(r, right, up, fwd, e == &V.v[0]);
            const uint32_t at = r + POSE_OFF + (hb >= 0 ? (uint32_t)hb : BONE_HIPS) * 0x40u + 48u;
            const float rise = hb >= 0 ? 0.08f : V.pov_head;     /* head bone to the eyes */
            for (i = 0; i < 3; i++)
                c[i] = MEMF(at + 4u * (uint32_t)i) + up[i] * rise * V.upm + fwd[i] * V.pov_fwd * V.upm;
        }
    }

    if (e == &V.v[0]) vignette_note(up, fwd);

    /* the eye in the camera: the headset's local space (x right, y up, -z
     * forward) in the camera's (x right, y up, z forward) */
    {
        float q[4];
        memcpy(q, e->rot, sizeof q);
        if (s_th_on) qmul(e->rot, s_th_q, q);          /* tests: OT_XR_TEST_HEAD */
        qrot(q, vx, ax[0]);
        qrot(q, vy, ax[1]);
        qrot(q, vf, ax[2]);
    }
    for (j = 0; j < 3; j++) ax[j][2] = -ax[j][2];
    /* from home, not from the tracking space's origin (where the headset was
     * when the game started: maybe on a desk); head motion limited to 0.5 m */
    for (i = 0; i < 3; i++) {
        float d = e->pos[i] - V.home[i];
        p[i] = (d > 0.5f ? 0.5f : d < -0.5f ? -0.5f : d) * V.upm;
    }
    p[2] = -p[2];
    for (i = 0; i < 3; i++) {
        c[i] += p[0] * right[i] + p[1] * up[i] + p[2] * fwd[i];
        for (j = 0; j < 3; j++)                 /* axis j of the eye, in the world */
            nb[j][i] = ax[j][0] * right[i] + ax[j][1] * up[i] + ax[j][2] * fwd[i];
    }
    for (i = 0; i < 3; i++) {
        m[4 * i + 0] = nb[0][i];
        m[4 * i + 1] = nb[1][i];
        m[4 * i + 2] = nb[2][i];
        m[4 * i + 3] = 0.0f;
    }
    for (j = 0; j < 3; j++) m[12 + j] = -(c[0] * nb[j][0] + c[1] * nb[j][1] + c[2] * nb[j][2]);
    m[15] = 1.0f;
    if ((s_th_on || V.log) && V.up_axis >= 0) {
        /* what the eye's view does with the world's up: its pitch (+ = looking
         * up) and the horizon's roll in the picture (+ = the world's up leans
         * to the picture's right) */
        float u[3] = { 0, 0, 0 }, hand, vp, vr;
        u[V.up_axis] = V.up_sign;
        cross3(nb[0], nb[1], p);
        hand = dot3(p, nb[2]) < 0.0f ? -1.0f : 1.0f;     /* the view's handedness (the world is mirrored) */
        vp = asinf(fmaxf(-1.0f, fminf(1.0f, dot3(nb[2], u)))) * 57.29578f;
        vr = hand * atan2f(dot3(u, nb[0]), dot3(u, nb[1])) * 57.29578f;
        if (e == &V.v[0]) steady_note(vp, vr, pov);
        if (s_th_logged < 8u || (s_th_logged % 240u) == 0u)
            fprintf(stderr, "[VRSTEREO] eye %d view (%s, body %d): pitch %+.1f deg, horizon roll %+.1f deg, lean %+.1f/%+.1f\n",
                    e == &V.v[0] ? 0 : 1, pov ? "pov" : "chase", V.pov_body, vp, vr,
                    V.lean_p * 57.29578f, V.lean_r * 57.29578f);
        s_th_logged++;
    }
    b[0] = c[0]; b[1] = c[1]; b[2] = c[2];
    memcpy((void *)XBOX_PTR(va), b, sizeof b);
    return 1;
}

/* The chase camera for VR (OT_XR_CHASE_SHOT): the game's "chase
 * near" shot moved lower and closer, in the chase mode only. Its values are
 * plain data in data/camera/commonob.cml, loaded raw into a heap block at
 * [0x1E26DC] each race and read live every tick, so a write takes effect on
 * the next tick and eases in (docs/re/notes/loop-camera.md section 8).
 *   OT_XR_CHASE_SHOT=game (default: the game's own) | near | eyes (also the
 *                    unused 10 cm "eyes" shot in the held eyes-view slot: an
 *                    experiment, it may clip)
 *   OT_XR_CHASE_DIST=120  cm behind (the game's 180)
 *   OT_XR_CHASE_ELEV=-0.25 elevation (the game's -0.5; keep the sign)
 *   OT_XR_CHASE_NEAR=10   near plane (the game's 15)
 *   OT_XR_CHASE_SPEED=0   distance growth with speed (the game's 30; 0 steadier)
 * The game's values come back when the mode leaves chase; a new race reloads
 * the file anyway. The FOV is left alone: VR replaces the projection. */
#define COMMONOB      0x001E26DCu
#define CN_DIST       0x686Cu       /* chase near, offsets from the block */
#define CN_SPEED      0x6870u
#define CN_ELEV       0x68A0u
#define CN_NEAR       0x6908u
#define CE_DATA       0x6478u       /* "chase eyes" shot data (held eyes view) */
#define EYES_DATA     0x6DF0u       /* the unused "eyes" shot */
#define SHOT_BYTES    0x184u
static struct {
    uint32_t base;                  /* the block these originals belong to */
    int      applied, eyes, warned;
    float    orig[4];               /* dist, speed, elev, near */
    uint8_t  eyes_orig[SHOT_BYTES];
} CS;
static const uint32_t k_cn[4] = { CN_DIST, CN_SPEED, CN_ELEV, CN_NEAR };

static void chase_restore(void)
{
    int i;
    if (!CS.base) return;
    if (CS.applied) for (i = 0; i < 4; i++) MEMF(CS.base + k_cn[i]) = CS.orig[i];
    if (CS.eyes) memcpy((void *)XBOX_PTR(CS.base + CE_DATA), CS.eyes_orig, SHOT_BYTES);
    if (CS.applied || CS.eyes) fprintf(stderr, "[VRSTEREO] chase shot: the game's own again\n");
    CS.applied = CS.eyes = 0;
}

static void chase_shot(int race, int mode)
{
    const char *s = getenv("OT_XR_CHASE_SHOT");
    /* Default: the game's own shot. The user found it "surprisingly good" on
     * the headset (Dec 20), so near and eyes are opt-in. */
    const int want = mode == OT_XR_MODE_CHASE && s && (!strcasecmp(s, "near") || !strcasecmp(s, "eyes"));
    const int eyes = want && s && !strcasecmp(s, "eyes");
    uint32_t b = race && vrs_in_race() ? MEM32(COMMONOB) : 0u;
    int i;
    if (b < 0x1000u) b = 0;
    if (b != CS.base) {                         /* a new race (or none): a new block */
        CS.base = 0;
        CS.applied = CS.eyes = 0;
        if (!b) return;
        /* only a block that looks like commonob: the chase near distance */
        if (MEMF(b + CN_DIST) < 50.0f || MEMF(b + CN_DIST) > 2000.0f) {
            if (!CS.warned++) fprintf(stderr, "[VRSTEREO] chase shot: commonob at %08X not as expected (%.1f), left alone\n",
                                      b, (double)MEMF(b + CN_DIST));
            return;
        }
        CS.base = b;
        for (i = 0; i < 4; i++) CS.orig[i] = MEMF(b + k_cn[i]);
        memcpy(CS.eyes_orig, (const void *)XBOX_PTR(b + CE_DATA), SHOT_BYTES);
    }
    if (!CS.base) return;
    if (!want) { chase_restore(); return; }
    if (!CS.applied) {
        const float v[4] = { env_f("OT_XR_CHASE_DIST", 120.0f), env_f("OT_XR_CHASE_SPEED", 0.0f),
                             env_f("OT_XR_CHASE_ELEV", -0.25f), env_f("OT_XR_CHASE_NEAR", 10.0f) };
        for (i = 0; i < 4; i++) MEMF(CS.base + k_cn[i]) = v[i];
        CS.applied = 1;
        fprintf(stderr, "[VRSTEREO] chase shot: near %.0f cm (game %.0f), elevation %.2f (%.2f), near plane %.0f (%.0f), speed %.0f (%.0f)\n",
                (double)v[0], (double)CS.orig[0], (double)v[2], (double)CS.orig[2],
                (double)v[3], (double)CS.orig[3], (double)v[1], (double)CS.orig[1]);
    }
    if (eyes && !CS.eyes) {
        memcpy((void *)XBOX_PTR(CS.base + CE_DATA), (const void *)XBOX_PTR(CS.base + EYES_DATA), SHOT_BYTES);
        CS.eyes = 1;
        fprintf(stderr, "[VRSTEREO] chase shot: the unused \"eyes\" shot in the eyes-view slot (experiment)\n");
    } else if (!eyes && CS.eyes) {
        memcpy((void *)XBOX_PTR(CS.base + CE_DATA), CS.eyes_orig, SHOT_BYTES);
        CS.eyes = 0;
    }
}

void vrs_render_begin(int race, uint32_t st, int eye)
{
    int mode;
    v_init();
    V.eye = -1;
    V.world = 0;
    V.view_va = 0;
    V.head_va = 0;
    V.proj_n = 0;
    if (!ot_xr_active()) return;
    mode = ot_xr_mode();
    if (eye <= 0) chase_shot(race, mode);       /* once a pair (or a flat render) */
    if (mode == OT_XR_MODE_SCREEN || eye < 0 || eye > 1) return;
    read_settings();
    if (eye == 0) {
        V.have_v = ot_xr_views(V.v);
        V.pair++;
        if (ot_xr_recenter_count() != V.recenter_seen) {
            /* the LOCAL space moves at a time the runtime gives: a few
             * pairs later the views are in the new one */
            V.recenter_seen = ot_xr_recenter_count();
            V.have_home = 0;
            V.home_wait = 10u;
        }
        if (V.home_wait) {               /* meanwhile home follows the head: no jolt */
            int i;
            V.home_wait--;
            if (V.have_v) for (i = 0; i < 3; i++) V.home[i] = 0.5f * (V.v[0].pos[i] + V.v[1].pos[i]);
        }
        else if (V.have_v && !V.have_home) {
            int i;
            for (i = 0; i < 3; i++) V.home[i] = 0.5f * (V.v[0].pos[i] + V.v[1].pos[i]);
            V.have_home = 1;
            fprintf(stderr, "[VRSTEREO] home %.2f %.2f %.2f m; eyes %.1f mm apart\n", V.home[0], V.home[1], V.home[2],
                    1000.0f * sqrtf((V.v[1].pos[0] - V.v[0].pos[0]) * (V.v[1].pos[0] - V.v[0].pos[0]) +
                                    (V.v[1].pos[1] - V.v[0].pos[1]) * (V.v[1].pos[1] - V.v[0].pos[1]) +
                                    (V.v[1].pos[2] - V.v[0].pos[2]) * (V.v[1].pos[2] - V.v[0].pos[2])));
        }
    }
    if (!V.have_v) return;
    V.n_render++;
    /* the race's staged shots (intro and finish fly-bys) and replays: the
     * game's own cinematic camera, flown without you. Shown flat on the
     * screen, the same picture to both eyes: in the scene they swing the
     * world round your head (disorienting, headaches).
     * Decided once per pair, so both eyes of a pair always match. */
    if (eye == 0) {
        V.cine = MEM8(VRS_TV_CAMERA_SHOWN) != 0 || aspect_staged_shot();
        V.flat = race && V.cine && !V.cine_depth && (mode == OT_XR_MODE_CHASE || mode == OT_XR_MODE_POV);
    }
    if (race && st >= 0x1000u && (mode == OT_XR_MODE_CHASE || mode == OT_XR_MODE_POV) &&
        MEM32(st + 0x298u) == 1u && !V.cine) {
        uint32_t va = st + VIEW_OFF;
        memcpy(V.saved, (const void *)XBOX_PTR(va), sizeof V.saved);
        if (move_view(va, &V.v[eye], mode == OT_XR_MODE_POV)) {
            V.view_va = va;
            V.world = 1;
            V.n_world++;
            height_note(player_rider());
            head_learn(player_rider());
            /* first person: the rider's own head (face, hood, hair, goggles)
             * would fill the view: its bone shrunk to a thousandth around its
             * origin for this render, so everything skinned to it collapses
             * there, below and behind the eye (as the leg smoothing, fps_cap.c,
             * the render draws the rider from these matrices). Written back
             * bit exact after the render. */
            if (mode == OT_XR_MODE_POV && V.hide_head && V.head_bone >= 0 && player_rider()) {
                float *m;
                int i;
                V.head_va = player_rider() + POSE_OFF + (uint32_t)V.head_bone * 0x40u;
                m = (float *)XBOX_PTR(V.head_va);
                memcpy(V.head_saved, m, sizeof V.head_saved);
                for (i = 0; i < 12; i++) if ((i & 3) != 3) m[i] *= 0.001f;
            }
        }
    }
    if (!V.world) V.n_screen++;
    V.eye = eye;
    tag(eye, V.world, V.v);
}

void vrs_render_end(void)
{
    if (V.head_va) memcpy((void *)XBOX_PTR(V.head_va), V.head_saved, sizeof V.head_saved);
    V.head_va = 0;
    if (V.view_va) memcpy((void *)XBOX_PTR(V.view_va), V.saved, sizeof V.saved);   /* the tick's view, bit exact */
    if (V.eye >= 0 && V.proj_n == 0u && ++V.n_noproj <= 5u)
        fprintf(stderr, "[VRSTEREO] a %s render built no projection to make the eye's (%s)\n",
                V.world ? "scene" : "screen", V.world ? "the eyes see the same picture" : "flat");
    if (V.log && V.eye == 1 && (V.n_render % 240u) == 0u)
        fprintf(stderr, "[VRSTEREO] renders %u: in the scene %u, on the 3D screen %u, projections this render %u\n",
                V.n_render, V.n_world, V.n_screen, V.proj_n);
    V.eye = -1;
    V.view_va = 0;
}

void vrs_projection(uint32_t out, float aspect)
{
    float *P;
    float s;
    v_init();
    if (V.eye < 0 || out < 0x1000u) return;
    if (!(aspect > 1.2f && aspect < 4.0f)) return;           /* the screen's views only, not square maps */
    P = (float *)XBOX_PTR(out);
    if (!(fabsf(fabsf(P[11]) - 1.0f) < 1e-3f) || fabsf(P[15]) > 1e-3f || !(P[0] > 0.0f) || !(P[5] > 0.0f))
        return;                                              /* not a perspective one */
    s = P[11] > 0.0f ? 1.0f : -1.0f;                         /* w = z (D3D) or -z */
    if (V.world) {
        /* the eye's own frustum (off-centre): x/z from tan(left) to tan(right) */
        const float *f = V.v[V.eye].fov;
        float l = tanf(f[0]), r = tanf(f[1]), u = tanf(f[2]), d = tanf(f[3]);
        if (!(r > l) || !(u > d)) return;
        P[0] = 2.0f / (r - l);
        P[8] = -s * (r + l) / (r - l);
        P[5] = 2.0f / (u - d);
        P[9] = -s * (u + d) / (u - d);
        P[1] = P[2] = P[3] = P[4] = P[6] = P[7] = 0.0f;
        /* pov: the near plane pushed out to OT_XR_POV_NEAR (never pulled in):
         * z' = a z - a n (D3D, w = z) or its mirror; n = |P14 / P10|,
         * a = f / (f - n) */
        if (ot_xr_mode() == OT_XR_MODE_POV && V.pov_near > 0.0f && fabsf(P[10]) > 1.0f) {
            float a = fabsf(P[10]), n = fabsf(P[14] / P[10]);
            float f = a * n / (a - 1.0f), n2 = V.pov_near * V.upm;
            if (!V.near_logged) {
                V.near_logged = 1;
                fprintf(stderr, "[VRSTEREO] the game's near plane %.1f units (%.2f m), far %.0f; pov near %.2f m\n",
                        n, n / V.upm, f, V.pov_near);
            }
            if (n2 > n && f > 2.0f * n2) {
                float a2 = f / (f - n2);
                P[10] = (P[10] < 0.0f ? -a2 : a2);
                P[14] = (P[14] < 0.0f ? -1.0f : 1.0f) * n2 * a2;
            }
        }
    } else if (V.depth > 0.0f && !V.flat) {
        /* off-axis pair: eye shifted by h, converged at z0 */
        float z0 = V.converge * UNITS_PER_M;
        float h = V.depth * z0 / (2.0f * P[0]) * (V.eye ? 1.0f : -1.0f);
        P[12] += -h * P[0];
        P[8] += s * h * P[0] / z0;
        V.sky_h[V.eye & 1] = h;
    }
    V.proj_n++;
}

/* SkyNode_Draw 0x0DE390 (vt+8): the game puts its sky dome, a model of a
 * finite size, at the current view's eye (lvl+0xB0+0x80*[lvl+0x290]) every
 * frame. On the 3D screen each eye's render moves the camera sideways in the
 * projection (vrs_projection: P12), and the dome took that shift like a
 * nearby object, so the painted far mountains swam against the real terrain.
 * For the draw, the dome is centred on the shifted eye
 * instead: then it only keeps the convergence part of the shift, the
 * separation of something infinitely far, behind every hill. The view's eye
 * is written back bit exact. Chase and POV move the real eye per render
 * (move_view), so the dome already follows each eye there. OT_XR_SKY_FAR=0
 * turns this off. */
void sub_000DE390(void);
void vrs_hook_sky(void)
{
    float *f = 0, saved[3];
    v_init();
    if (V.sky_far && V.eye >= 0 && !V.world && !V.flat && V.depth > 0.0f && V.sky_h[V.eye & 1] != 0.0f) {
        uint32_t app = MEM32(APP_GLOBAL), lvl = app >= 0x1000u ? MEM32(app + 0x72Cu) : 0u;
        if (lvl >= 0x1000u && MEM32(lvl + 0x290u) < 8u) {
            float h = V.sky_h[V.eye & 1], r[3];
            int i;
            f = (float *)XBOX_PTR(lvl + VIEW_OFF + 0x80u * MEM32(lvl + 0x290u));
            r[0] = f[4]; r[1] = f[8]; r[2] = f[12];          /* the camera's right axis in the world */
            if (norm3(r)) {
                memcpy(saved, f, sizeof saved);
                for (i = 0; i < 3; i++) f[i] += h * r[i];
                if (V.log && (V.sky_n++ % 600u) == 0u)
                    fprintf(stderr, "[VRSTEREO] sky dome at infinity on the 3D screen (eye %d shift %.1f units)\n",
                            V.eye, h);
            } else {
                f = 0;
            }
        }
    }
    sub_000DE390();
    if (f) memcpy(f, saved, sizeof saved);
}

#if defined(VRS_TEST)
void vrs_test_set_body(int b) { V.pov_body = b; }
#endif

#else   /* no OpenXR: nothing */
int  vrs_stereo(void) { return 0; }
void vrs_render_begin(int race, uint32_t st, int eye) { (void)race; (void)st; (void)eye; }
void vrs_render_end(void) {}
void vrs_projection(uint32_t out, float aspect) { (void)out; (void)aspect; }
int vrs_rider_state(void) { return 0; }
int vrs_rider_wind(float *spin, float *flip) { *spin = *flip = 0.0f; return 0; }
#endif
