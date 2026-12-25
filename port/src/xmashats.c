/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/* xmashats -- a Santa hat on every rider. See xmashats.h. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "recomp/recomp_types.h"
#include "xmashats.h"
#include "fullfade.h"

void sub_001009D0(void);    /* world-quads node: draw (thiscall node, arg gfx, ret 4) */
void sub_000FBFB0(void);    /* object matrix (m), thiscall gfx, ret 4 */
void sub_000FC630(void);    /* the matrix to the vertex shader, thiscall gfx */
void sub_000FDF30(void);    /* Skin_BlendMatrices (bones, slot starts, combos, count, dst), thiscall gfx, ret 20 */

#define LOD_COMBOS   0x54u      /* a model's level: the combos argument points here */
#define REC_SIZE     0x58u      /* its mesh records; +0xC the mesh header */
#define MESH_VERTS   0x50u      /* mesh header: the vertices (0x40 each, position first) */
#define MESH_NVERTS  0x184u
#define MESH_SLOT    0x186u
#define SLOT_BODY    0u
#define SLOT_EYES    5u
#define SLOT_GOGGLES 6u
#define SLOT_GOGGLES2 9u
#define HEAD_BONE    4u         /* the body mesh's bones: hips, lower back, upper back, neck, head */
#define GFX_VIEW     0x224u      /* the view matrix (vt+0x7C, 0x0F9E90) */
#define GFX_TEX3     0x26u       /* the texture set for stage 3: HAT_MARK while a hat's strip is drawn */
#define GFX_MATSET   0x1A780u    /* byte: a rider part's matrix is set, not the world's */
#define GFX_PROJ_ZW  0x1A638u    /* the projection's constant part of z (-near plane, about) */
#define GFX_WROW     0x1A730u    /* the shader's matrix: w from a place in the world */
#define GFX_VB       0x1580Cu    /* textured strips' vertex buffers (+4 the data, 0x20 a vertex, place first) ... */
#define GFX_VB_CUR   0x196014u   /* ... and which is this frame's */
#define GFX_ZROW_W   0x1A72Cu    /* the shader's matrix: the constant part of its depth */
#define GFX_NEARER   0x1A528u    /* on a course riders are drawn this many units nearer than they are (-9) ... */
#define GFX_FOG_ON   0x22C928u   /* ... when this and [app+0x72C] are set (0x0FC730); in the menus not */
#define APP          0x1E3C7Cu
#define WORLD_MATRIX 0x1FADD0u
#define HAT_MARK     0xFFFEu     /* any texture below 0 is none; the title itself uses -1 */
#define GFX_STATE    0x156D0u   /* renderer: its current state block, 0x14 bytes */
#define GFX_VERTS    0x15804u   /* renderer: textured vertices queued this frame ... */
#define GFX_VERTS_N  0x157E4u   /* ... of this many (15,000); the title does not check it */
#define VERTS_SPARE  4000u      /* left for the title: with fewer free, no hat this time */
#define GFX_TEX_N    0x9B4Cu    /* renderer: the loaded textures, 0x28 each: width, height, ?, format, header, ?, data */
#define GFX_TEX      0x9B50u
#define FMT_ARGB     6u
#define FMT_DXT1     0xCu
#define FMT_DXT3     0xEu
#define VT_STRIP     0x110u     /* renderer: queue one coloured triangle strip (count, vertices, 0) */

#define SEG    12
#define NBRIM  5
#define NCONE  12
#define NPOM   6
#define NRING  (NBRIM + NCONE + NPOM)
#define CHUNK  4                /* ring pairs in one strip */
#define CHUNK_VERTS (CHUNK * (2 * (SEG + 1) + 2))

typedef struct { float p[3], n[3]; } HV;
typedef struct {
    uint32_t lod, verts, sum;   /* the model it was made for */
    unsigned used;
    int ok;
    float c0[3], rx, ry, top_r, len;    /* the crown's top, where the tip starts */
    struct { uint8_t slot, bone; float w; } fr[8];      /* the bones that move the hair under the hat */
    int nfr;
    float poke;                 /* how far hair sticks out of the hat */
    double t;                   /* the swinging tip: when last moved, its place against the crown, its speed, the crown's place */
    float q[3], qv[3], at[3];
    HV v[NRING][SEG + 1];
} Hat;
static Hat s_hat[16];
static unsigned s_tick, s_made, s_full;
static int s_on = -1;

static int hats_on(void)
{
    if (s_on < 0) {
        const char *e = getenv("XBOX_XMAS_HATS"), *m = getenv("XBOX_XMAS_HATS_MONTH");
        if (e && (!strcmp(e, "1") || !strcmp(e, "on"))) s_on = 1;
        else if (e && (!strcmp(e, "0") || !strcmp(e, "off"))) s_on = 0;
        else {
            /* a clock that is missing or was never set reads 1970 -- in the Americas 31 December
             * 1969 -- so a year before this code was written counts as no date: no hats */
            const char *c = getenv("XBOX_XMAS_HATS_CLOCK");     /* tests: seconds since 1970 */
            time_t t = c && *c ? (time_t)strtoll(c, NULL, 10) : time(NULL);
            struct tm *l = t == (time_t)-1 ? NULL : localtime(&t);
            int mon = m && *m ? atoi(m) : l && l->tm_year >= 126 ? l->tm_mon + 1 : 0;
            s_on = mon == 12;
        }
        if (s_on) fprintf(stderr, "[XMASHATS] on\n");
    }
    return s_on;
}

void recomp_icall_cache_flush(void);     /* recomp_manual.c */
void xmashats_reread(void)
{
    s_on = -1;
    recomp_icall_cache_flush();             /* the hooks are handed out, or not, again */
}

static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

static int is_hair_or_face(uint32_t slot)
{
    return slot != SLOT_BODY && slot != SLOT_EYES && slot != SLOT_GOGGLES && slot != SLOT_GOGGLES2;
}

/* one ring round c: the ellipse (rx, ry) leaned by `lean` towards (dx, dy) */
static void ring(HV *o, const float c[3], float rx, float ry, float lean, float dx, float dy)
{
    float cl = cosf(lean), sl = sinf(lean);
    int k;
    for (k = 0; k <= SEG; k++) {
        float a = 6.2831853f * (float)(k % SEG) / (float)SEG;
        float x = rx * cosf(a), y = ry * sinf(a), along = x * dx + y * dy, across = -x * dy + y * dx;   /* k is the same side in every ring */
        o[k].p[0] = c[0] + along * cl * dx - across * dy;
        o[k].p[1] = c[1] + along * cl * dy + across * dx;
        o[k].p[2] = c[2] - along * sl;
    }
}

/* outward normals of a tube of n rings */
static void normals(HV (*r)[SEG + 1], int n)
{
    int i, k, j;
    for (i = 0; i < n; i++) {
        const HV *a = r[i ? i - 1 : 0], *b = r[i + 1 < n ? i + 1 : n - 1];
        for (k = 0; k <= SEG; k++) {
            const HV *q = r[i];
            float u[3], w[3], m[3], l;
            for (j = 0; j < 3; j++) {
                u[j] = q[(k + 1) % SEG].p[j] - q[(k + SEG - 1) % SEG].p[j];
                w[j] = b[k].p[j] - a[k].p[j];
            }
            m[0] = u[1] * w[2] - u[2] * w[1]; m[1] = u[2] * w[0] - u[0] * w[2]; m[2] = u[0] * w[1] - u[1] * w[0];
            l = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            for (j = 0; j < 3; j++) r[i][k].n[j] = l > 1e-6f ? m[j] / l : (j == 2 ? 1.0f : 0.0f);
        }
    }
}

/* Hair has bones of its own that swing on the course: the hat goes with the
 * hair and head above `from`, by the mean of their weights. A vertex holds the
 * number of its weight combination, or its matrix once the title has set the
 * mesh up (0x104760). */
static void frame_of(Hat *h, uint32_t lod, uint32_t gfx, float from)
{
    uint32_t n = MEM32(lod), recs = MEM32(lod + 4u), combos = MEM32(lod + 0x50u), mats = MEM32(gfx + 0x1A784u), i, k, e;
    float sum = 0.0f;
    int f;
    h->nfr = 0;
    for (i = 0; i < n; i++) {
        uint32_t m = MEM32(recs + i * REC_SIZE + 0xCu), v = MEM32(m + MESH_VERTS), cnt = MEM16(m + MESH_NVERTS);
        if (!is_hair_or_face(MEM8(m + MESH_SLOT))) continue;
        for (k = 0; k < cnt; k++) {
            uint32_t w = MEM32(v + k * 0x40u + 0x3Cu), c, ne, at;
            if (MEMF(v + k * 0x40u + 8u) < from) continue;
            if (w >= mats && w < mats + combos * 0x40u) w = (w - mats) / 0x40u;
            if (w >= combos) continue;
            c = lod + LOD_COMBOS + w * 0xCu; ne = MEM32(c); at = MEM32(c + 4u);
            if (ne > 8u || at < 0x1000u) continue;
            for (e = 0; e < ne; e++) {
                float q = (float)(int16_t)MEM16(at + 4u * e);
                uint8_t b = (uint8_t)MEM8(at + 4u * e + 2u), s = (uint8_t)MEM8(at + 4u * e + 3u);
                for (f = 0; f < h->nfr && (h->fr[f].slot != s || h->fr[f].bone != b); f++) { }
                if (f == 8 || s >= 32u) continue;
                if (f == h->nfr) { h->fr[f].slot = s; h->fr[f].bone = b; h->fr[f].w = 0.0f; h->nfr++; }
                h->fr[f].w += q; sum += q;
            }
        }
    }
    if (sum <= 0.0f) { h->nfr = 1; h->fr[0].slot = SLOT_BODY; h->fr[0].bone = HEAD_BONE; h->fr[0].w = sum = 1.0f; }
    for (f = 0; f < h->nfr; f++) h->fr[f].w /= sum;
}

/* The tip hangs from the crown on a soft spring: it lags when the rider turns or
 * lands, swings back, and trails at speed. In real time and for the picture
 * only: nothing of the game reads it. at: the crown's top in the world, one: the
 * world length of one model unit; down: out, the way the tip points (world). */
#define SWING_K    110.0f       /* spring, 1/s2: about 1.7 swings a second */
#define SWING_C    4.2f         /* damping, 1/s */
#define SWING_WIND 0.55f        /* pull of the air, 1/s */
static void swing(Hat *h, const float *at, float one, float *down)
{
    struct timespec ts;
    double now;
    float dt, len = 30.0f, v[3], l;
    int j, k, n;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
    dt = (float)(now - h->t);
    /* the same instant drawn again (a headset's other eye): the same tip in both */
    if (h->t != 0.0 && dt >= 0.0f && dt < 0.03f && at[0] == h->at[0] && at[1] == h->at[1] && at[2] == h->at[2]) dt = 0.0f;
    l = 0.0f;
    for (j = 0; j < 3; j++) { v[j] = (at[j] - h->at[j]) / one; l += v[j] * v[j]; }
    if (h->t == 0.0 || dt < 0.0f || dt > 0.25f || l > 600.0f * 600.0f) {     /* new, away for a while, or put elsewhere */
        for (j = 0; j < 3; j++) { h->q[j] = j == 2 ? -len : 0.0f; h->qv[j] = 0.0f; h->at[j] = at[j]; }
        h->t = now;
    } else if (dt > 0.004f) {           /* the same picture can ask more than once */
        n = 1 + (int)(dt / 0.008f);
        for (j = 0; j < 3; j++) { v[j] /= dt; h->q[j] -= v[j] * dt * 0.10f; h->at[j] = at[j]; }     /* a tenth of each move is lag */
        for (k = 0; k < n; k++) for (j = 0; j < 3; j++) {
            float rest = j == 2 ? -len : 0.0f, wind = clampf(-SWING_WIND * v[j], -SWING_K * 0.8f * len, SWING_K * 0.8f * len);
            h->qv[j] += (SWING_K * (rest - h->q[j]) - SWING_C * h->qv[j] + wind) * dt / (float)n;
            h->q[j] += h->qv[j] * dt / (float)n;
        }
        l = sqrtf(h->q[0] * h->q[0] + h->q[1] * h->q[1] + h->q[2] * h->q[2]);
        if (l > 2.0f * len) for (j = 0; j < 3; j++) { h->q[j] *= 2.0f * len / l; h->qv[j] *= 0.5f; }
        h->t = now;
    }
    l = sqrtf(h->q[0] * h->q[0] + h->q[1] * h->q[1] + h->q[2] * h->q[2]);
    for (j = 0; j < 3; j++) down[j] = l > 1e-3f ? h->q[j] / l : j == 2 ? -1.0f : 0.0f;
}

/* The tip falls from the crown towards the ground, wherever the head points;
 * (gx, gy, gz): down, in the hat's space. */
static void tail(Hat *h, float gx, float gy, float gz)
{
    float c[3], dx, dy, l, total, lean = 0.0f, pr = 0.3f * h->rx;
    int j;
    gx += 0.14f; gy += 0.32f;           /* on an upright head: back and a little to the side */
    l = sqrtf(gx * gx + gy * gy + gz * gz);
    if (l < 1e-4f) { gx = 0.0f; gy = 1.0f; gz = 0.0f; l = 1.0f; }
    gx /= l; gy /= l; gz /= l;
    total = 0.87f * acosf(clampf(gz, -1.0f, 1.0f));
    l = sqrtf(gx * gx + gy * gy);
    dx = l > 1e-4f ? gx / l : 0.0f; dy = l > 1e-4f ? gy / l : 1.0f;
    for (j = 0; j < 3; j++) c[j] = h->c0[j];
    for (j = 0; j < NCONE - 5; j++) {
        float t = (float)(j + 1) / (float)(NCONE - 5), r = h->top_r * (1.0f - t) * (1.0f - 0.25f * t) + 0.13f * t;
        lean = total * t * (0.55f + 0.45f * t);
        c[0] += h->len * sinf(lean) * dx; c[1] += h->len * sinf(lean) * dy; c[2] += h->len * cosf(lean) * 0.8f;
        ring(h->v[NBRIM + 5 + j], c, h->rx * r, h->ry * r, lean, dx, dy);
    }
    for (j = 0; j < NPOM; j++) {        /* pompom */
        float a = 3.1415927f * (float)j / (float)(NPOM - 1), q[3];
        q[0] = c[0] + pr * 0.5f * sinf(lean) * dx; q[1] = c[1] + pr * 0.5f * sinf(lean) * dy; q[2] = c[2] + pr * 0.5f * cosf(lean) - pr * cosf(a);
        ring(h->v[NBRIM + NCONE + j], q, pr * sinf(a), pr * sinf(a), 0.0f, 0.0f, 1.0f);
    }
    normals(&h->v[NBRIM], NCONE);
    normals(&h->v[NBRIM + NCONE], NPOM);
}

/* The hat for a model: x sideways, -y forward, z up, in the units of the title's models (a head is about 17 wide). */
static void make(Hat *h, uint32_t lod, uint32_t gfx)
{
    uint32_t n = MEM32(lod), i, k, recs = MEM32(lod + 4u);
    float eyes = 0.0f, top = -1e9f, base, slope = 0.18f, cx = 0.0f, cy, rx, ry, x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    float need[5] = { 0 }, dome, side = 0.45f, c[3], dx, dy, fur, l;
    int pass, perched = 0, seen = 0, j;

    h->ok = 0;
    for (i = 0; i < n; i++) {
        uint32_t m = MEM32(recs + i * REC_SIZE + 0xCu), v = MEM32(m + MESH_VERTS), cnt = MEM16(m + MESH_NVERTS), slot = MEM8(m + MESH_SLOT);
        for (k = 0; k < cnt; k++) {
            float z = MEMF(v + k * 0x40u + 8u);
            if (slot == SLOT_EYES && z > eyes) eyes = z;
            if (is_hair_or_face(slot)) { seen = 1; if (z > top) top = z; }
        }
    }
    if (!seen || eyes < 30.0f || top < eyes || top > 200.0f) return;     /* not a rider's head */
    base = eyes + 4.0f;
    if (top - base > 20.0f) { perched = 1; base = top - 1.8f; slope = 0.0f; }
    for (pass = 0; pass < 2; pass++) {
        cy = pass ? (y0 + y1) * 0.5f : -8.0f;
        cx = pass ? (x0 + x1) * 0.5f : 0.0f;
        rx = pass ? (x1 - x0) * 0.5f : 1.0f;
        ry = pass ? (y1 - y0) * 0.5f : 1.0f;
        if (pass) {
            if (perched) { rx = 10.0f; ry = 10.5f; }
            rx = clampf(rx, 6.5f, 11.5f); ry = clampf(ry, 8.0f, 14.5f);
        }
        dome = perched ? 5.0f : top - base > 4.0f ? top - base : 4.0f;
        for (i = 0; i < n; i++) {
            uint32_t m = MEM32(recs + i * REC_SIZE + 0xCu), v = MEM32(m + MESH_VERTS), cnt = MEM16(m + MESH_NVERTS);
            if (!is_hair_or_face(MEM8(m + MESH_SLOT))) continue;
            for (k = 0; k < cnt; k++) {
                float x = MEMF(v + k * 0x40u), y = MEMF(v + k * 0x40u + 4u), z = MEMF(v + k * 0x40u + 8u), up = z - (base - slope * (y + 8.0f));
                if (up < -0.5f) continue;
                if (!pass) {
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                } else {
                    float r = sqrtf((x - cx) * (x - cx) / (rx * rx) + (y - cy) * (y - cy) / (ry * ry));
                    for (j = 0; j < 5; j++) if (up >= dome * ((float)j - 0.9f) / 4.0f && r > need[j]) need[j] = r;
                }
            }
        }
        if (!pass && x1 < x0) return;
    }
    if (perched) for (j = 0; j < 5; j++) need[j] = 0.0f;
    /* the crown holds the head at each height, up to a limit for odd hair */
    for (j = 0; j < 5; j++) {
        float t = (float)j / 4.0f, r = 1.0f - 0.38f * t * t;
        need[j] = clampf(need[j] * 1.07f, r, 1.22f);
        if (j && need[j] > need[j - 1]) need[j] = need[j - 1];
    }
    fur = 0.17f * rx + 0.35f;
    /* fur band */
    {
        static const float k_out[NBRIM] = { 0.0f, 0.95f, 1.3f, 0.95f, 0.0f }, k_up[NBRIM] = { -1.15f, -0.85f, 0.0f, 0.85f, 1.15f };
        for (j = 0; j < NBRIM; j++) {
            c[0] = cx; c[1] = cy; c[2] = base - slope * (cy + 8.0f) + fur * k_up[j];
            ring(h->v[j], c, rx * need[0] + fur * k_out[j], ry * need[0] + fur * k_out[j], 0.0f, 0.0f, 1.0f);
            for (i = 0; i <= SEG; i++) h->v[j][i].p[2] -= slope * (h->v[j][i].p[1] - cy);
        }
    }
    /* crown, then the tip that falls back and to the side */
    dx = side; dy = 1.0f; l = sqrtf(dx * dx + dy * dy); dx /= l; dy /= l;
    c[0] = cx; c[1] = cy; c[2] = base - slope * (cy + 8.0f);
    for (j = 0; j < 5; j++) {
        HV *o = h->v[NBRIM + j];
        c[2] = base - slope * (cy + 8.0f) + dome * (float)j / 4.0f * 1.06f;
        ring(o, c, rx * need[j], ry * need[j], 0.0f, dx, dy);
        for (i = 0; i <= SEG; i++) o[i].p[2] -= slope * (1.0f - (float)j / 4.0f) * (o[i].p[1] - cy);
    }
    for (j = 0; j < 3; j++) h->c0[j] = c[j];
    h->rx = rx; h->ry = ry; h->top_r = need[4]; h->len = (rx + ry) * 0.27f;
    normals(&h->v[0], NBRIM);
    /* hair that comes through the crown or over the fur band */
    h->poke = 0.0f;
    if (!perched) for (i = 0; i < n; i++) {
        uint32_t m = MEM32(recs + i * REC_SIZE + 0xCu), v = MEM32(m + MESH_VERTS), cnt = MEM16(m + MESH_NVERTS);
        if (!is_hair_or_face(MEM8(m + MESH_SLOT))) continue;
        for (k = 0; k < cnt; k++) {
            float x = MEMF(v + k * 0x40u), y = MEMF(v + k * 0x40u + 4u), up = MEMF(v + k * 0x40u + 8u) - (base - slope * (y + 8.0f)), q;
            if (up < -1.3f * fur) continue;
            j = (int)clampf(4.0f * up / dome, 0.0f, 4.0f);
            q = (sqrtf((x - cx) * (x - cx) / (rx * rx) + (y - cy) * (y - cy) / (ry * ry)) - need[j]) * ry;
            if (q > h->poke) h->poke = q;
        }
    }
    h->poke = clampf(h->poke + 2.8f, 2.8f, 9.0f);
    frame_of(h, lod, gfx, perched ? top - 9.0f : base - 0.5f);
    h->t = 0.0;
    h->ok = 1;
    if (s_made++ < 40u)
        fprintf(stderr, "[XMASHATS] hat for model %08X: eyes %.1f top %.1f, %.1f x %.1f%s; hair out %.1f; moved by %d bones, the first %u:%u %.0f%%\n", lod, eyes, top, rx, ry, perched ? ", on top of the hair" : "", h->poke, h->nfr, h->fr[0].slot, h->fr[0].bone, 100.0f * h->fr[0].w);
}

static Hat *hat_for(uint32_t lod, uint32_t gfx)
{
    uint32_t n = MEM32(lod), recs = MEM32(lod + 4u), i, sum = 0, verts = 0;
    Hat *h, *old = &s_hat[0];
    if (!n || n > 32u || recs < 0x1000u) return NULL;
    for (i = 0; i < n; i++) {       /* the same memory can hold another rider later */
        uint32_t m = MEM32(recs + i * REC_SIZE + 0xCu), v;
        if (m < 0x1000u || (v = MEM32(m + MESH_VERTS)) < 0x1000u) return NULL;
        sum = sum * 31u + MEM16(m + MESH_NVERTS) + MEM8(m + MESH_SLOT) * 65536u + MEM32(v) + MEM32(v + 8u) * 7u;
        verts += v;
    }
    for (i = 0; i < 16u; i++) {
        h = &s_hat[i];
        if (h->lod == lod && h->sum == sum && h->verts == verts) { h->used = ++s_tick; return h->ok ? h : NULL; }
        if (h->used < old->used) old = h;
    }
    old->lod = lod; old->sum = sum; old->verts = verts; old->used = ++s_tick;
    make(old, lod, gfx);
    return old->ok ? old : NULL;
}

/* The whitest solid 4x4 block among the textures the title has loaded: the hats
 * are drawn with its middle, and its shade is divided out of their colours.
 * (The title's untextured strips have room for 1,024 vertices a frame, and once
 * over, none is drawn any more.) Looked for again when it is gone. */
static struct { uint32_t tex, w, h, fmt, data, at, a, b; float u, v, gain[3]; int ok; uint32_t n, sum; } s_white;

/* the block's darkest channel (0-255), or 0 when it is not solid; its mean colour in rgb */
static uint32_t block_white(uint32_t at, uint32_t fmt, uint32_t rgb[3])
{
    uint32_t lo = 255u, j, k, c0, c1, idx;
    if (fmt == FMT_ARGB) {
        rgb[0] = rgb[1] = rgb[2] = 0;
        for (k = 0; k < 16u; k++) {
            uint32_t p = MEM32(at + 4u * k);
            if ((p >> 24) < 250u) return 0;
            for (j = 0; j < 3u; j++) { uint32_t c = (p >> (16u - 8u * j)) & 0xFFu; if (c < lo) lo = c; rgb[j] += c; }
        }
        for (j = 0; j < 3u; j++) rgb[j] /= 16u;
        return lo;
    }
    if (fmt == FMT_DXT3) {
        if (MEM32(at) != 0xFFFFFFFFu || MEM32(at + 4u) != 0xFFFFFFFFu) return 0;
        at += 8u;
    }
    c0 = MEM16(at); c1 = MEM16(at + 2u); idx = MEM32(at + 4u);
    if (fmt == FMT_DXT1 && c0 <= c1 && (idx & (idx >> 1) & 0x55555555u)) return 0;     /* see-through texels */
    for (j = 0; j < 3u; j++) {
        uint32_t a = j == 0 ? (c0 >> 11) * 255u / 31u : j == 1 ? ((c0 >> 5) & 63u) * 255u / 63u : (c0 & 31u) * 255u / 31u;
        uint32_t b = j == 0 ? (c1 >> 11) * 255u / 31u : j == 1 ? ((c1 >> 5) & 63u) * 255u / 63u : (c1 & 31u) * 255u / 31u;
        if (!idx) b = a;
        if (idx == 0x55555555u) a = b;
        if (a < lo) lo = a;
        if (b < lo) lo = b;
        rgb[j] = (a + b) / 2u;
    }
    return lo;
}

static int find_white(uint32_t gfx)
{
    uint32_t n = MEM32(gfx + GFX_TEX_N), i, k, j, sum = 0, best = 189u, rgb[3], e = gfx + GFX_TEX + s_white.tex * 0x28u;
    if (s_white.ok && s_white.tex < n && MEM32(e) == s_white.w && MEM32(e + 4u) == s_white.h && MEM32(e + 0xCu) == s_white.fmt
        && MEM32(e + 0x18u) == s_white.data && MEM32(s_white.at) == s_white.a && MEM32(s_white.at + 4u) == s_white.b) return 1;
    if (n > 1200u) return 0;
    for (i = 0; i < n; i++) sum = sum * 31u + MEM32(gfx + GFX_TEX + i * 0x28u + 0x18u);
    if (!s_white.ok && s_white.n == n && s_white.sum == sum) return 0;      /* the same textures: none has it */
    s_white.ok = 0; s_white.n = n; s_white.sum = sum;
    for (i = 1; i < n && best < 250u; i++) {     /* not 0: the title notes 0 as bound when it has unbound a texture (0x100988) */
        uint32_t w, h, fmt, data, size;
        e = gfx + GFX_TEX + i * 0x28u;
        w = MEM32(e); h = MEM32(e + 4u); fmt = MEM32(e + 0xCu); data = MEM32(e + 0x18u);
        if ((fmt != FMT_DXT1 && fmt != FMT_DXT3 && fmt != FMT_ARGB) || w < 4u || h < 4u || w > 512u || h > 512u || (w & (w - 1u)) || (h & (h - 1u))) continue;
        size = fmt == FMT_DXT1 ? 8u : fmt == FMT_DXT3 ? 16u : 64u;
        if (data < 0x80000000u || data >= 0x88000000u - w * h * 4u) continue;
        for (k = 0; k < w * h / 16u && best < 250u; k++) {
            uint32_t x = 0, y = 0, bw = w / 4u, bh = h / 4u, lo = block_white(data + k * size, fmt, rgb);
            if (lo <= best) continue;
            best = lo;
            if (fmt == FMT_ARGB) {      /* stored in Morton order */
                uint32_t bit = 1u, m = 1u;
                for (; m < bw || m < bh; m <<= 1) {
                    if (m < bw) { if (k & bit) x |= m; bit <<= 1; }
                    if (m < bh) { if (k & bit) y |= m; bit <<= 1; }
                }
            } else { x = k % bw; y = k / bw; }
            s_white.tex = i; s_white.w = w; s_white.h = h; s_white.fmt = fmt; s_white.data = data; s_white.at = data + k * size;
            s_white.a = MEM32(s_white.at); s_white.b = MEM32(s_white.at + 4u);
            s_white.u = ((float)x * 4.0f + 2.0f) / (float)w;
            s_white.v = ((float)y * 4.0f + 2.0f) / (float)h;
            for (j = 0; j < 3u; j++) s_white.gain[j] = 255.0f / (float)rgb[j];
            s_white.ok = 1;
        }
    }
    if (s_white.ok) fprintf(stderr, "[XMASHATS] white: texture %u of %u (%ux%u, format %X) at %.3f %.3f, shade %u\n", s_white.tex, n, s_white.w, s_white.h, s_white.fmt, s_white.u, s_white.v, best);
    else fprintf(stderr, "[XMASHATS] no white texture among %u: no hats for now\n", n);
    return s_white.ok;
}

/* The camera, and how far the hat is moved towards it: along the line of sight,
 * so it stays at its place in the picture but wins over hair that sticks out. */
static float s_eye[3], s_near;

static uint32_t put(uint32_t at, const HV *v, const float *m, int white)
{
    static const float k_red[3] = { 205.0f, 18.0f, 26.0f }, k_white[3] = { 250.0f, 250.0f, 255.0f };
    const float *c = white ? k_white : k_red;
    float w[3], q[3], l, s;
    int j;
    for (j = 0; j < 3; j++) {
        w[j] = v->p[0] * m[j] + v->p[1] * m[4 + j] + v->p[2] * m[8 + j] + m[12 + j];
        q[j] = v->n[0] * m[j] + v->n[1] * m[4 + j] + v->n[2] * m[8 + j];
    }
    l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    s = l > 1e-6f ? (0.30f * q[0] - 0.42f * q[1] + 0.85f * q[2]) / l : 0.0f;
    s = clampf(0.70f + 0.30f * s, 0.42f, 1.0f);
    if (s_near > 0.0f) {
        float d[3], far_;
        for (j = 0; j < 3; j++) d[j] = s_eye[j] - w[j];
        far_ = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (far_ > 1.0f) { float f = s_near / far_; if (f > 0.2f) f = 0.2f; for (j = 0; j < 3; j++) w[j] += f * d[j]; }
    }
    MEMF(at) = s_white.u; MEMF(at + 4u) = s_white.v; MEMF(at + 8u) = 1.0f; MEMF(at + 12u) = 0.0f;
    for (j = 0; j < 3; j++) MEM32(at + 0x10u + 4u * (uint32_t)j) = (uint32_t)clampf(c[j] * s * s_white.gain[j] * 0.5f, 0.0f, 128.0f);    /* 0x80 is full */
    MEM32(at + 0x1Cu) = 0x80u;
    for (j = 0; j < 3; j++) MEMF(at + 0x20u + 4u * (uint32_t)j) = w[j];
    MEMF(at + 0x2Cu) = 1.0f;
    return at + 0x30u;
}

static void draw(uint32_t gfx, const Hat *h, const float *m)
{
    uint32_t st = MEM32(gfx + GFX_STATE), save[5], esp0 = g_esp, va, at = 0, i;
    uint32_t sv[7] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_seh_ebp };
    int r, k, pairs = 0;
    void (*strip)(void) = recomp_resolve_icall(MEM32(MEM32(gfx) + VT_STRIP));
    if (!strip || st < 0x1000u || !find_white(gfx)) return;
    if (MEM32(gfx + GFX_VERTS) + NRING * (2u * SEG + 4u) + VERTS_SPARE > MEM32(gfx + GFX_VERTS_N)) { if (!s_full++) fprintf(stderr, "[XMASHATS] many vertices this frame: a hat left out\n"); return; }
    for (i = 0; i < 5u; i++) save[i] = MEM32(st + 4u * i);
    MEM32(st) = save[0] & ~0xFFFFFu;     /* depth test and write, no alpha test, opaque */
    MEM32(st + 4u) = save[1] & ~3u;      /* no culling */
    MEM32(st + 8u) = save[2] & 0xFF000000u;
    MEM32(st + 0xCu) = 0xFFFF0000u | s_white.tex; MEM32(st + 0x10u) = HAT_MARK << 16 | 0xFFFFu;
    {
        uint32_t view = MEM32(gfx + GFX_VIEW);
        s_near = 0.0f;
        if (view >= 0x1000u) {
            for (i = 0; i < 3u; i++) s_eye[i] = -(MEMF(view + 0x30u) * MEMF(view + 0x10u * i) + MEMF(view + 0x34u) * MEMF(view + 0x10u * i + 4u) + MEMF(view + 0x38u) * MEMF(view + 0x10u * i + 8u));
            s_near = h->poke * sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
        }
    }
    va = (g_esp - 0x40u - CHUNK_VERTS * 0x30u) & ~0xFu;
    for (r = 0; r + 1 < NRING; r++) {
        int white = r < NBRIM || r >= NBRIM + NCONE;
        int last = r + 2 >= NRING;
        if (r != NBRIM - 1 && r != NBRIM + NCONE - 1) {
            if (!pairs) at = va;
            else { memcpy((void *)XBOX_PTR(at), (const void *)XBOX_PTR(at - 0x30u), 0x30u); at += 0x30u; at = put(at, &h->v[r][0], m, white); }
            for (k = 0; k <= SEG; k++) { at = put(at, &h->v[r][k], m, white); at = put(at, &h->v[r + 1][k], m, white); }
            pairs++;
        }
        if (pairs == CHUNK || (last && pairs)) {
            g_esp = va - 0x40u;
            g_esp -= 4u; MEM32(g_esp) = 0;
            g_esp -= 4u; MEM32(g_esp) = va;
            g_esp -= 4u; MEM32(g_esp) = (at - va) / 0x30u;
            g_esp -= 4u; MEM32(g_esp) = 0;          /* return address */
            g_ecx = gfx;
            strip();
            g_esp = esp0;
            pairs = 0;
        }
    }
    for (i = 0; i < 5u; i++) MEM32(st + 4u * i) = save[i];
    g_eax = sv[0]; g_ecx = sv[1]; g_edx = sv[2]; g_ebx = sv[3]; g_esi = sv[4]; g_edi = sv[5]; g_seh_ebp = sv[6];
}

/* First person in a headset shrinks the player's head bone to a thousandth
 * (vr_stereo.c). Hair with bones of its own does not shrink with it, and a hat
 * that follows such hair would fill the view: no hat on a head like that. */
static int head_hidden(uint32_t bones, uint32_t starts)
{
    uint32_t b = bones + MEM32(starts + 4u * SLOT_BODY) * 0x40u, h = b + HEAD_BONE * 0x40u;
    float hips = 0.0f, head = 0.0f;
    uint32_t j;
    for (j = 0; j < 3u; j++) { hips += MEMF(b + 4u * j) * MEMF(b + 4u * j); head += MEMF(h + 4u * j) * MEMF(h + 4u * j); }
    return head < 0.01f * hips;         /* under a tenth of the body's scale */
}

static void hook_xmashats_000FDF30(void)
{
    uint32_t gfx = g_ecx, bones = MEM32(g_esp + 4u), starts = MEM32(g_esp + 8u), lod = MEM32(g_esp + 12u) - LOD_COMBOS;
    float m[16], g[3], at[3], down[3], one;
    Hat *h = lod >= 0x1000u ? hat_for(lod, gfx) : NULL;
    int f, j;
    if (h && head_hidden(bones, starts)) h = NULL;
    if (h) {
        memset(m, 0, sizeof m);
        for (f = 0; f < h->nfr; f++) {
            uint32_t b = bones + (MEM32(starts + 4u * h->fr[f].slot) + h->fr[f].bone) * 0x40u;
            for (j = 0; j < 16; j++) m[j] += h->fr[f].w * MEMF(b + 4u * (uint32_t)j);
        }
    }
    sub_000FDF30();
    if (!h) return;
    one = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    if (one < 1e-4f) return;            /* a hidden head (first person) */
    for (j = 0; j < 3; j++) at[j] = h->c0[0] * m[j] + h->c0[1] * m[4 + j] + h->c0[2] * m[8 + j] + m[12 + j];
    swing(h, at, one, down);
    for (j = 0; j < 3; j++) {           /* the way the tip points, in the hat's space */
        float l = sqrtf(m[4 * j] * m[4 * j] + m[4 * j + 1] * m[4 * j + 1] + m[4 * j + 2] * m[4 * j + 2]);
        g[j] = l > 1e-6f ? (m[4 * j] * down[0] + m[4 * j + 1] * down[1] + m[4 * j + 2] * down[2]) / l : 0.0f;
    }
    tail(h, g[0], g[1], g[2]);
    draw(gfx, h, m);
}

/* The strips' draw. On a course the title draws riders with the depth of a
 * place 9 units nearer (so that boards stay above the snow), which put hair and
 * head in front of the hat: the hat's strips get the same. Only the depth
 * changes. With depth = zz + zw / w, being `near` units nearer adds
 * zw * near / (w - near) before the division; w: the strip's first vertex. */
static void hook_xmashats_001009D0(void)
{
    uint32_t gfx = MEM32(g_esp + 4u), node = g_ecx, app, zw, vb, at;
    void (*draw_strip)(void) = fullfade_lookup(0x001009D0u);
    float near_, w, pull;
    if (!draw_strip) draw_strip = sub_001009D0;
    if (gfx < 0x1000u || MEM16(gfx + GFX_TEX3) != HAT_MARK || !(app = MEM32(APP)) || !MEM32(app + 0x72Cu) || !MEM32(gfx + GFX_FOG_ON)
        || (near_ = -MEMF(gfx + GFX_NEARER)) <= 0.0f || (vb = MEM32(gfx + GFX_VB + 4u * MEM32(gfx + GFX_VB_CUR))) < 0x1000u) {
        draw_strip();
        return;
    }
    if (MEM8(gfx + GFX_MATSET)) {       /* as the draw itself does it */
        g_ecx = gfx;
        g_esp -= 4u; MEM32(g_esp) = WORLD_MATRIX;
        g_esp -= 4u; MEM32(g_esp) = 0;
        sub_000FBFB0();
        MEM8(gfx + GFX_MATSET) = 0;
    }
    at = (MEM32(vb + 4u) | 0x80000000u) + MEM32(node + 0xCu) * 0x20u;
    w = MEMF(gfx + GFX_WROW) * MEMF(at) + MEMF(gfx + GFX_WROW + 4u) * MEMF(at + 4u) + MEMF(gfx + GFX_WROW + 8u) * MEMF(at + 8u) + MEMF(gfx + GFX_WROW + 12u);
    if (w < 4.0f * near_) w = 4.0f * near_;
    pull = MEMF(gfx + GFX_PROJ_ZW) * near_ / (w - near_);
    zw = MEM32(gfx + GFX_ZROW_W);
    MEMF(gfx + GFX_ZROW_W) += pull;
    g_ecx = gfx; g_esp -= 4u; MEM32(g_esp) = 0; sub_000FC630();
    g_ecx = node;
    draw_strip();
    MEM32(gfx + GFX_ZROW_W) = zw;
    g_ecx = gfx; g_esp -= 4u; MEM32(g_esp) = 0; sub_000FC630();
}

void (*xmashats_lookup(unsigned int xbox_va))(void)
{
    if (xbox_va == 0x000FDF30u && hats_on()) return hook_xmashats_000FDF30;
    if (xbox_va == 0x001009D0u && hats_on()) return hook_xmashats_001009D0;    /* before fullfade's: it goes on to that one */
    return 0;
}
