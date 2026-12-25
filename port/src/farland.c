/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * farland -- land out to the horizon past the game's draw radius. See farland.h.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "recomp/recomp_types.h"
#include "farland.h"
#include "vr_stereo.h"
#include "../../xboxrecomp/src/kernel/xbox_logstats.h"
#include "alttracks.h"               /* alttracks_served_root: the pack served now */
#if defined(OT_XR)
#include "quest/ot_xr.h"            /* the eye this render is for (ot_xr_current_tag) */
#endif

#if !defined(_WIN32) && !defined(__stdcall)
#define __stdcall
#endif

/* ---- the D3D8 device, as the runtime lays it out (xboxrecomp/src/d3d/d3d8_xbox.h);
 * declared here, like the other port files do, to keep its header out. */
typedef struct FlDev FlDev;
typedef int32_t (__stdcall *fl_fn)(void);
typedef struct { float m[16]; } FlMat;
typedef struct { uint32_t X, Y, Width, Height; float MinZ, MaxZ; } FlViewport;
typedef struct {
    fl_fn QueryInterface, AddRef, Release, GetDirect3D, GetDeviceCaps, GetDisplayMode,
          GetCreationParameters, Reset, Present, GetBackBuffer, BeginScene, EndScene;
    int32_t (__stdcall *Clear)(FlDev *, uint32_t, const void *, uint32_t, uint32_t, float, uint32_t);
    int32_t (__stdcall *SetTransform)(FlDev *, int, const FlMat *);
    int32_t (__stdcall *GetTransform)(FlDev *, int, FlMat *);
    int32_t (__stdcall *SetRenderState)(FlDev *, int, uint32_t);
    int32_t (__stdcall *GetRenderState)(FlDev *, int, uint32_t *);
    int32_t (__stdcall *SetTextureStageState)(FlDev *, uint32_t, int, uint32_t);
    int32_t (__stdcall *GetTextureStageState)(FlDev *, uint32_t, int, uint32_t *);
    int32_t (__stdcall *SetTexture)(FlDev *, uint32_t, void *);
    fl_fn GetTexture, SetStreamSource, GetStreamSource, SetIndices, GetIndices,
          DrawPrimitive, DrawIndexedPrimitive;
    int32_t (__stdcall *DrawPrimitiveUP)(FlDev *, int, unsigned, const void *, unsigned);
    int32_t (__stdcall *DrawIndexedPrimitiveUP)(FlDev *, int, unsigned, unsigned, unsigned,
                                                 const void *, int, const void *, unsigned);
    fl_fn CreateTexture, CreateVertexBuffer, CreateIndexBuffer, CreateRenderTarget,
          CreateDepthStencilSurface, SetRenderTarget, GetRenderTarget, GetDepthStencilSurface;
    fl_fn SetViewport;
    int32_t (__stdcall *GetViewport)(FlDev *, FlViewport *);
    fl_fn SetMaterial, GetMaterial, SetLight, GetLight, LightEnable;
    int32_t (__stdcall *SetVertexShader)(FlDev *, uint32_t);
    int32_t (__stdcall *GetVertexShader)(FlDev *, uint32_t *);
    fl_fn SetVertexShaderConstant;
    int32_t (__stdcall *SetPixelShader)(FlDev *, uint32_t);
    int32_t (__stdcall *GetPixelShader)(FlDev *, uint32_t *);
} FlVtbl;
struct FlDev { const FlVtbl *v; };
FlDev *xbox_GetD3DDevice(void);     /* really IDirect3DDevice8 * */

enum {                              /* d3d8_xbox.h values */
    TS_VIEW = 2, TS_PROJECTION = 3, TS_WORLD = 256,
    RS_ZENABLE = 7, RS_ZWRITEENABLE = 14, RS_ALPHATESTENABLE = 15, RS_ZFUNC = 23,
    RS_CULLMODE = 22, RS_ALPHABLENDENABLE = 27, RS_FOGENABLE = 28, RS_SPECULARENABLE = 29,
    RS_FOGCOLOR = 34, RS_FOGTABLEMODE = 35, RS_FOGSTART = 36, RS_FOGEND = 37,
    RS_STENCILENABLE = 52, RS_LIGHTING = 137, RS_COLORWRITEENABLE = 168,
    TSS_COLOROP = 1, TSS_COLORARG1 = 2, TSS_ALPHAOP = 4, TSS_ALPHAARG1 = 5,
    TOP_DISABLE = 1, TOP_SELECTARG1 = 2, TA_DIFFUSE = 0,
    CMP_LESSEQUAL = 4, CMP_ALWAYS = 8, CULL_NONE = 1, PT_TRIANGLELIST = 4, PT_TRIANGLESTRIP = 5,
    FMT_INDEX16 = 101,
    FVF_XYZ = 0x002, FVF_XYZRHW = 0x004, FVF_DIFFUSE = 0x040,
    /* the fixed-function shaders read D3DRS_FOGTABLEMODE as 1 linear, 2 exp,
     * 3 exp2 (d3d8_shaders.c compute_fog), not D3DFOG_*'s numbers */
    FOG_SHADER_LINEAR = 1
};

/* ---- the game */
#define APP_GLOBAL   0x001E3C7Cu
#define GPU_CTX_VA   0x001776C0u    /* D3D push-buffer context (pumplag.c, vr_stereo.c) */
#define FAR_MARK     0x5B000000u
void sub_0016B920(void);            /* pushbuffer: guarantees wp < limit (stdcall, ret 4) */

/* ---- the land file (.otfl, little-endian), written by the far-land tool */
typedef struct {
    char     magic[4];              /* "OTFL" */
    uint32_t version;               /* 1 */
    uint32_t nx, ny;                /* grid points */
    float    x0, y0, step;          /* game units (cm): point (i, j) at x0 + i step, y0 + j step */
    float    fog_start, fog_end;    /* metres */
    uint32_t fog_color;             /* ARGB */
} FlHeader;                         /* then float z[ny][nx] (NaN = none), uint32 argb[ny][nx] */

typedef struct { float x, y, z; uint32_t c; } FlVert;
#define TILE 64                     /* cells a side: (TILE+1)^2 vertices fit 16-bit indices */
/* io[o]: the cells in 4 orders (bit 0: x high to low, bit 1: y high to low), for drawing back to front */
typedef struct { FlVert *v; uint16_t *io[4]; unsigned nv, ntri; float cx, cy, r, cz, rz; } FlTile;   /* rz: 3D radius around (cx, cy, cz) */

static int       s_on, s_log, s_up = 2;   /* s_up: 2 = world up from the view, 1 = old +Y, -1 = forced flip */
/* One pack's land. Each pack carries its own (<pack>/farland.otfl, or the
 * picked run's folder in a run pack); the one shown is the pack served at
 * that moment (alttracks_served_root), none when nothing is served or the
 * pack has no file (never one pack's land on another, on the disc's
 * Untracked or on the Built-in tracks). Loaded on the game thread the first
 * time its pack is seen, kept after (never freed: the pump thread may still
 * be drawing the previous one), so going back and forth costs nothing. */
typedef struct {
    FlTile  *tiles;
    unsigned ntiles, tris;
    float    fog0, fog1;            /* metres */
    uint32_t fogc;
    char     key[1024];             /* the pack folder it belongs to */
} FlLand;
#define LANDS 8
static FlLand    s_lands[LANDS];
static unsigned  s_nlands;
static FlLand   *s_cur;             /* game thread */
static const char *s_path;          /* XBOX_FAR_LAND as a file (tests): that file for every pack, NULL = each pack's own */
static float     s_fog_env0, s_fog_env1;   /* XBOX_FAR_LAND_FOG, 0 = the file's */

#define RING 8
static struct { FlMat view; float tan_v; int ok; const FlLand *land; } s_ring[RING];
static uint32_t s_ring_n;
static unsigned s_frame, s_marked_frame = ~0u;
static struct { unsigned marks, refused, draws, noview, split, stereo, tiles_drawn, course, eyes, notag, calls, culled; } st;

int farland_on(void) { return s_on; }

/* ---- loading */
static int load(const char *path, FlLand *L)
{
    FILE *f = fopen(path, "rb");
    FlHeader h;
    float *z = NULL;
    uint32_t *c = NULL;
    unsigned tx, ty, ntx, nty, k = 0;
    size_t n;
    L->fog0 = 1500.0f; L->fog1 = 15000.0f; L->fogc = 0xFFB8C4D0u;
    if (!f) { fprintf(stderr, "[FARLAND] none for this pack: no %s\n", path); return 0; }
    if (fread(&h, sizeof h, 1, f) != 1 || memcmp(h.magic, "OTFL", 4) || h.version != 1 ||
        h.nx < 2 || h.ny < 2 || h.nx > 4096 || h.ny > 4096 || !(h.step > 0.0f)) {
        fprintf(stderr, "[FARLAND] %s: not a land file (OTFL v1)\n", path);
        fclose(f);
        return 0;
    }
    n = (size_t)h.nx * h.ny;
    z = (float *)malloc(n * sizeof *z);
    c = (uint32_t *)malloc(n * sizeof *c);
    if (!z || !c || fread(z, sizeof *z, n, f) != n || fread(c, sizeof *c, n, f) != n) {
        fprintf(stderr, "[FARLAND] %s: short file\n", path);
        free(z); free(c); fclose(f);
        return 0;
    }
    fclose(f);
    if (h.fog_end > h.fog_start && h.fog_start >= 0.0f) { L->fog0 = h.fog_start; L->fog1 = h.fog_end; }
    if (h.fog_color) L->fogc = h.fog_color;
    if (s_fog_env1 > 0.0f) { L->fog0 = s_fog_env0; L->fog1 = s_fog_env1; }

    ntx = (h.nx - 2) / TILE + 1; nty = (h.ny - 2) / TILE + 1;
    L->tiles = (FlTile *)calloc((size_t)ntx * nty, sizeof *L->tiles);
    if (!L->tiles) { free(z); free(c); return 0; }
    for (ty = 0; ty < nty; ty++)
        for (tx = 0; tx < ntx; tx++) {
            unsigned i0 = tx * TILE, j0 = ty * TILE, w, hh, i, j, nt = 0;
            FlTile *t = &L->tiles[k];
            float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f, minz = 1e30f, maxz = -1e30f;
            w = h.nx - 1 - i0; if (w > TILE) w = TILE;
            hh = h.ny - 1 - j0; if (hh > TILE) hh = TILE;
            t->nv = (w + 1) * (hh + 1);
            t->v = (FlVert *)malloc(t->nv * sizeof *t->v);
            {
                unsigned o;
                for (o = 0; o < 4u; o++) t->io[o] = (uint16_t *)malloc((size_t)w * hh * 6 * sizeof *t->io[0]);
            }
            if (!t->v || !t->io[0] || !t->io[1] || !t->io[2] || !t->io[3]) {
                free(t->v); free(t->io[0]); free(t->io[1]); free(t->io[2]); free(t->io[3]);
                memset(t, 0, sizeof *t);
                continue;
            }
            for (j = 0; j <= hh; j++)
                for (i = 0; i <= w; i++) {
                    size_t s = (size_t)(j0 + j) * h.nx + (i0 + i);
                    FlVert *v = &t->v[j * (w + 1) + i];
                    v->x = h.x0 + (float)(i0 + i) * h.step;
                    v->y = h.y0 + (float)(j0 + j) * h.step;
                    v->z = z[s];
                    v->c = c[s];
                }
            {   /* a height field drawn row by row from the far side in both
                 * axes paints back to front (the far land writes no depth) */
                unsigned o, jj, ii;
                for (o = 0; o < 4u; o++) {
                    uint16_t *ix = t->io[o];
                    nt = 0;
                    for (jj = 0; jj < hh; jj++)
                        for (ii = 0; ii < w; ii++) {
                            unsigned i1 = (o & 1u) ? w - 1 - ii : ii, j1 = (o & 2u) ? hh - 1 - jj : jj;
                            uint16_t a = (uint16_t)(j1 * (w + 1) + i1), b = (uint16_t)(a + 1),
                                     d = (uint16_t)(a + w + 1), e = (uint16_t)(d + 1);
                            if (isnan(t->v[a].z) || isnan(t->v[b].z) || isnan(t->v[d].z) || isnan(t->v[e].z)) continue;
                            ix[nt * 3 + 0] = a; ix[nt * 3 + 1] = b; ix[nt * 3 + 2] = e; nt++;
                            ix[nt * 3 + 0] = a; ix[nt * 3 + 1] = e; ix[nt * 3 + 2] = d; nt++;
                            if (t->v[a].x < minx) minx = t->v[a].x;
                            if (t->v[e].x > maxx) maxx = t->v[e].x;
                            if (t->v[a].y < miny) miny = t->v[a].y;
                            if (t->v[e].y > maxy) maxy = t->v[e].y;
                        }
                }
            }
            for (i = 0; i < t->nv; i++)
                if (isnan(t->v[i].z)) t->v[i].z = 0.0f;     /* unused corners */
            t->ntri = nt;
            for (i = 0; i < t->nv; i++) {
                float zz = t->v[i].z;
                if (zz < minz) minz = zz;
                if (zz > maxz) maxz = zz;
            }
            t->cx = 0.5f * (minx + maxx); t->cy = 0.5f * (miny + maxy);
            t->r = 0.5f * sqrtf((maxx - minx) * (maxx - minx) + (maxy - miny) * (maxy - miny));
            t->cz = 0.5f * (minz + maxz);
            t->rz = sqrtf(t->r * t->r + 0.25f * (maxz - minz) * (maxz - minz));
            if (nt) { L->tris += nt; k++; }
            else { free(t->v); free(t->io[0]); free(t->io[1]); free(t->io[2]); free(t->io[3]); memset(t, 0, sizeof *t); }
        }
    L->ntiles = k;
    free(z); free(c);
    fprintf(stderr, "[FARLAND] %s: %ux%u points, %.0f m apart, %u tiles, %u triangles, fog %.0f-%.0f m\n",
            path, h.nx, h.ny, h.step / 100.0f, L->ntiles, L->tris, L->fog0, L->fog1);
    xbox_log_flush();
    return L->ntiles > 0;
}

/* ---- game thread */
static int emit_marker(uint32_t tag)    /* as vr_stereo.c / pumplag.c */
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

/* The frame hook (0x105CE0) does not run on every build (it never did on
 * Windows); without it, each terrain draw call is taken as a frame's
 * (the log compares marks with frames). */
static int s_frame_seen;
void farland_frame(void) { s_frame++; s_frame_seen = 1; }

void farland_mark(void)
{
    uint32_t app, gs, i, k;
    float fov;
    if (!s_on) return;
    if (s_log && ++st.calls % 1200u == 0u) {       /* why it is or isn't drawn (the game is often killed, no exit line) */
        fprintf(stderr, "[FARLAND] calls %u: %u marks, %u drawn, %u eye renders, %u on the 3D screen, %u no eye tag, "
                "%u no view, %u split screen, %u other courses, %u refused; stereo %d; tiles drawn %u, left out %u\n", st.calls, st.marks, st.draws,
                st.eyes, st.stereo, st.notag, st.noview, st.split, st.course, st.refused, vrs_stereo(), st.tiles_drawn, st.culled);
        xbox_log_flush();
    }
    if (s_frame_seen && s_marked_frame == s_frame) return;
    s_marked_frame = s_frame;
    {   /* the pack served now (NULL: none, Built-in tracks, not Untracked) */
        const char *root = alttracks_served_root();
        if (!root) { st.course++; return; }
        if (!s_cur || strcmp(s_cur->key, root)) {
            unsigned q;
            s_cur = NULL;
            for (q = 0; q < s_nlands; q++) if (!strcmp(s_lands[q].key, root)) s_cur = &s_lands[q];
            if (!s_cur && s_nlands < LANDS) {
                char file[1100];
                s_cur = &s_lands[s_nlands++];
                snprintf(s_cur->key, sizeof s_cur->key, "%s", root);
                if (s_path) snprintf(file, sizeof file, "%s", s_path);
                else snprintf(file, sizeof file, "%s/farland.otfl", root);
                load(file, s_cur);              /* a miss stays an empty entry: no retry each frame */
            }
        }
        if (!s_cur || !s_cur->ntiles) { st.course++; return; }
    }
    /* the headset: each eye's render comes here with its own view (vr_stereo.c
     * move_view writes it in place); the draw picks the eye's frustum */
    app = MEM32(APP_GLOBAL);
    gs = app >= 0x1000u ? MEM32(app + 4u) : 0;     /* InGameState (aspect.c) */
    if (gs < 0x1000u) { st.noview++; return; }
    if (MEM32(gs + 0x298u) != 1u) { st.split++; return; }
    fov = MEMF(gs + 0x100u);                        /* view 0: vertical angle (InGameState_DrawViews) */
    if (!(fov > 0.2f && fov < 3.0f)) { st.noview++; return; }
    k = (++s_ring_n) & 0xFFFFFFu;
    i = k % RING;
    for (unsigned q = 0; q < 16u; q++) s_ring[i].view.m[q] = MEMF(gs + 0xC0u + 4u * q);
    s_ring[i].tan_v = tanf(0.5f * fov);
    s_ring[i].land = s_cur;
    s_ring[i].ok = 1;
    if (emit_marker(FAR_MARK | k)) st.marks++;
    else { s_ring[i].ok = 0; st.refused++; }
}

/* ---- pump thread */
static uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static void farland_draw(uint32_t n)
{
    /* every state set here is read first and put back after (quest: the
     * game and the headset pass rely on state carrying over between draws) */
    static const int rs_list[] = { RS_ZENABLE, RS_ZWRITEENABLE, RS_ZFUNC, RS_ALPHATESTENABLE, RS_CULLMODE,
                                   RS_ALPHABLENDENABLE, RS_FOGENABLE, RS_SPECULARENABLE, RS_FOGCOLOR,
                                   RS_FOGTABLEMODE, RS_FOGSTART, RS_FOGEND, RS_STENCILENABLE,
                                   RS_LIGHTING, RS_COLORWRITEENABLE };
    static const int tss_list[][2] = { { 0, TSS_COLOROP }, { 0, TSS_COLORARG1 }, { 0, TSS_ALPHAOP },
                                       { 0, TSS_ALPHAARG1 }, { 1, TSS_COLOROP }, { 1, TSS_ALPHAOP } };
    enum { NRS = sizeof rs_list / sizeof rs_list[0], NTSS = sizeof tss_list / sizeof tss_list[0] };
    uint32_t rs_old[NRS], tss_old[NTSS], vs_old = 0, ps_old = 0, i;
    FlMat w_old, v_old, p_old, ident, proj;
    FlViewport vp;
    FlDev *d = xbox_GetD3DDevice();
    float aspect, zn = 1000.0f, zf, tv, cx, cy;
    const FlLand *L;
    const FlMat *view;
    int eye_world;
    unsigned drawn = 0, k, m = 0;
    const int slot = (int)(n % RING);
    static unsigned *s_ord, s_cap;             /* tiles to draw this time, far first */
    static float *s_dist;
    if (!d || !s_ring[slot].ok || !(L = s_ring[slot].land)) return;
    s_ring[slot].ok = 0;
    zf = L->fog1 * 100.0f * 1.2f;
    if (d->v->GetViewport(d, &vp) < 0 || !vp.Height || !vp.Width) return;
    aspect = (float)vp.Width / (float)vp.Height;
    view = &s_ring[slot].view;
    tv = s_ring[slot].tan_v;

    /* the camera's place in the world from the row-vector view matrix:
     * row 3 = -eye R, R orthonormal (mirrored), so eye = -row3 R^T */
    cx = -(view->m[12] * view->m[0] + view->m[13] * view->m[1] + view->m[14] * view->m[2]);
    cy = -(view->m[12] * view->m[4] + view->m[13] * view->m[5] + view->m[14] * view->m[6]);

    memset(&ident, 0, sizeof ident);
    ident.m[0] = ident.m[5] = ident.m[10] = ident.m[15] = 1.0f;
    memset(&proj, 0, sizeof proj);                  /* D3D left-handed perspective, row-vector */
    proj.m[0] = 1.0f / (tv * aspect);
    proj.m[5] = 1.0f / tv;
    eye_world = 0;
#if defined(OT_XR)
    if (vrs_stereo()) {
        /* the headset: this render's eye (tagged ahead of it in the stream).
         * In the scene, the eye's own off-centre frustum, as vrs_projection
         * builds the game's (x/z from tan left to tan right, w = z); on the
         * 3D screen (menus, staged shots, screen3d) no far land: that is a
         * flat picture at screen distance. */
        int eye, world;
        OtXrEyeView ev;
        float l, r, u, dn;
        if (!ot_xr_current_tag(&eye, &world, &ev)) { st.notag++; return; }
        if (!world) { st.stereo++; return; }
        l = tanf(ev.fov[0]); r = tanf(ev.fov[1]); u = tanf(ev.fov[2]); dn = tanf(ev.fov[3]);
        if (!(r > l) || !(u > dn)) { st.stereo++; return; }
        proj.m[0] = 2.0f / (r - l);
        proj.m[8] = -(r + l) / (r - l);
        proj.m[5] = 2.0f / (u - dn);
        proj.m[9] = -(u + dn) / (u - dn);
        st.eyes++;
        eye_world = 1;
    }
#endif
    /* world up (+Z) must land up on screen: the view's row 2 is the world Z
     * axis in view space, m[9] its view-Y part. The game's view is mirrored
     * (see CULL_NONE below) and its own projection puts that right; this one
     * must too, or land below the eye shows above the horizon as a ceiling.
     * Auto (2) flips when the view's rotation is mirrored (determinant < 0):
     * tested on a course pack (det -1, flip = land below the horizon, no ceiling). */
    {
        const float *v = view->m;
        float det = v[0] * (v[5] * v[10] - v[6] * v[9]) - v[1] * (v[4] * v[10] - v[6] * v[8]) + v[2] * (v[4] * v[9] - v[5] * v[8]);
        /* the headset's eye views (vr_stereo.c move_view) are mirrored too but
         * need no flip: tested on a course pack in the 3D chase view (flip
         * = upside-down hills above the horizon, none = right) */
        if (s_up == -1 || (s_up == 2 && det < 0.0f && !eye_world)) { proj.m[5] = -proj.m[5]; proj.m[9] = -proj.m[9]; }
    }
    /* Depth: every far-land pixel at one depth just under the far plane
     * (z/w = 1 - 2^-20), tested against the game's buffer and not written:
     * it shows only where the game drew nothing (cleared depth 1.0), never
     * over the course, trees or riders, whatever order they come in. Tiles
     * and the cells inside them go back to front instead of a depth test. */
    (void)zn;
    proj.m[10] = 1.0f - 1.0f / 1048576.0f;
    proj.m[11] = 1.0f;
    proj.m[14] = 0.0f;

    for (i = 0; i < NRS; i++) d->v->GetRenderState(d, rs_list[i], &rs_old[i]);
    for (i = 0; i < NTSS; i++) d->v->GetTextureStageState(d, (uint32_t)tss_list[i][0], tss_list[i][1], &tss_old[i]);
    d->v->GetVertexShader(d, &vs_old);
    d->v->GetPixelShader(d, &ps_old);
    d->v->GetTransform(d, TS_WORLD, &w_old);
    d->v->GetTransform(d, TS_VIEW, &v_old);
    d->v->GetTransform(d, TS_PROJECTION, &p_old);

    d->v->SetRenderState(d, RS_ZENABLE, 1);
    d->v->SetRenderState(d, RS_ZWRITEENABLE, 0);
    d->v->SetRenderState(d, RS_ZFUNC, CMP_LESSEQUAL);
    d->v->SetRenderState(d, RS_ALPHATESTENABLE, 0);
    d->v->SetRenderState(d, RS_CULLMODE, CULL_NONE);   /* the game's world is mirrored */
    d->v->SetRenderState(d, RS_ALPHABLENDENABLE, 0);
    d->v->SetRenderState(d, RS_STENCILENABLE, 0);
    d->v->SetRenderState(d, RS_LIGHTING, 0);
    d->v->SetRenderState(d, RS_SPECULARENABLE, 0);
    d->v->SetRenderState(d, RS_COLORWRITEENABLE, 0xF);
    d->v->SetRenderState(d, RS_FOGENABLE, 1);
    d->v->SetRenderState(d, RS_FOGCOLOR, L->fogc);
    d->v->SetRenderState(d, RS_FOGTABLEMODE, FOG_SHADER_LINEAR);
    d->v->SetRenderState(d, RS_FOGSTART, f2u(L->fog0 * 100.0f));
    d->v->SetRenderState(d, RS_FOGEND, f2u(L->fog1 * 100.0f));
    /* the bound texture is left alone (it can't be read back): stage 0 takes
     * the vertex colour only, stage 1 off */
    d->v->SetTextureStageState(d, 0, TSS_COLOROP, TOP_SELECTARG1);
    d->v->SetTextureStageState(d, 0, TSS_COLORARG1, TA_DIFFUSE);
    d->v->SetTextureStageState(d, 0, TSS_ALPHAOP, TOP_SELECTARG1);
    d->v->SetTextureStageState(d, 0, TSS_ALPHAARG1, TA_DIFFUSE);
    d->v->SetTextureStageState(d, 1, TSS_COLOROP, TOP_DISABLE);
    d->v->SetTextureStageState(d, 1, TSS_ALPHAOP, TOP_DISABLE);
    d->v->SetPixelShader(d, 0);
    d->v->SetVertexShader(d, FVF_XYZ | FVF_DIFFUSE);
    d->v->SetTransform(d, TS_WORLD, &ident);
    d->v->SetTransform(d, TS_VIEW, view);
    d->v->SetTransform(d, TS_PROJECTION, &proj);

    if (s_cap < L->ntiles) {             /* pump thread only: the largest land so far */
        free(s_ord); free(s_dist);
        s_ord = (unsigned *)malloc(L->ntiles * sizeof *s_ord);
        s_dist = (float *)malloc(L->ntiles * sizeof *s_dist);
        s_cap = s_ord && s_dist ? L->ntiles : 0u;
    }
    if (s_ord && s_dist) {
        for (i = 0; i < L->ntiles; i++) {        /* tiles past the fog's end left out; far first */
            const FlTile *t = &L->tiles[i];
            float dx = t->cx - cx, dy = t->cy - cy, dc = sqrtf(dx * dx + dy * dy);
            if (dc - t->r > zf) continue;
            {   /* outside the view sideways or behind: left out (the view's x/z
                 * from tl to tr, widened a little; no vertical test) */
                const float *V = view->m;
                float xv = t->cx * V[0] + t->cy * V[4] + t->cz * V[8] + V[12];
                float zv = t->cx * V[2] + t->cy * V[6] + t->cz * V[10] + V[14];
                float tl = (-1.0f - proj.m[8]) / proj.m[0] - 0.1f, tr = (1.0f - proj.m[8]) / proj.m[0] + 0.1f;
                if (zv < -t->rz) { st.culled++; continue; }
                if ((xv - tr * zv) > t->rz * sqrtf(1.0f + tr * tr) || (tl * zv - xv) > t->rz * sqrtf(1.0f + tl * tl)) { st.culled++; continue; }
            }
            for (k = m; k > 0 && s_dist[k - 1] < dc; k--) { s_ord[k] = s_ord[k - 1]; s_dist[k] = s_dist[k - 1]; }
            s_ord[k] = i; s_dist[k] = dc; m++;
        }
        for (k = 0; k < m; k++) {
            const FlTile *t = &L->tiles[s_ord[k]];
            unsigned o = (cx < t->cx ? 1u : 0u) | (cy < t->cy ? 2u : 0u);   /* far side first */
            d->v->DrawIndexedPrimitiveUP(d, PT_TRIANGLELIST, 0, t->nv, t->ntri, t->io[o], FMT_INDEX16,
                                         t->v, sizeof(FlVert));
            drawn++;
        }
    }

    /* put back everything set above */
    for (i = 0; i < NRS; i++) d->v->SetRenderState(d, rs_list[i], rs_old[i]);
    for (i = 0; i < NTSS; i++) d->v->SetTextureStageState(d, (uint32_t)tss_list[i][0], tss_list[i][1], tss_old[i]);
    d->v->SetTransform(d, TS_WORLD, &w_old);
    d->v->SetTransform(d, TS_VIEW, &v_old);
    d->v->SetTransform(d, TS_PROJECTION, &p_old);
    d->v->SetPixelShader(d, ps_old);
    d->v->SetVertexShader(d, vs_old);

    st.draws++;
    st.tiles_drawn += drawn;
    if (s_log && (st.draws == 1u || st.draws % 600u == 0u)) {
        const float *v = view->m, *q = p_old.m;
        float det = v[0] * (v[5] * v[10] - v[6] * v[9]) - v[1] * (v[4] * v[10] - v[6] * v[8]) + v[2] * (v[4] * v[9] - v[5] * v[8]);
        fprintf(stderr, "[FARLAND] maths: view R rows %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f, det %.2f; "
                "eye %.0f, %.0f m; tan_v %.3f aspect %.3f; ours m0 %.3f m5 %.3f; game proj m0 %.3f m5 %.3f m10 %.4f m11 %.2f m14 %.1f\n",
                v[0], v[1], v[2], v[4], v[5], v[6], v[8], v[9], v[10], det, cx / 100.0f, cy / 100.0f, tv, aspect,
                proj.m[0], proj.m[5], q[0], q[5], q[10], q[11], q[14]);
    }
    if (st.draws == 1u || (s_log && st.draws % 600u == 0u)) {
        fprintf(stderr, "[FARLAND] drawn %u times; this one %u of %u tiles, camera at %.0f, %.0f m, "
                "viewport %ux%u at %u,%u; %u marks, %u refused, %u split screen, %u no view, %u eye renders, %u 3D screen, %u other courses\n",
                st.draws, drawn, L->ntiles, cx / 100.0f, cy / 100.0f, vp.Width, vp.Height, vp.X, vp.Y,
                st.marks, st.refused, st.split, st.noview, st.eyes, st.stereo, st.course);
        xbox_log_flush();
    }
}

typedef void (*pgraph_far_fn)(uint32_t n);
void pgraph_d3d11_set_far_draw(pgraph_far_fn fn);

static void at_exit(void)
{
    fprintf(stderr, "[FARLAND] exit: %u frames drawn, %u marks, %u refused, %u split screen, %u eye renders, %u on the 3D screen, %u no view, %u other courses\n",
            st.draws, st.marks, st.refused, st.split, st.eyes, st.stereo, st.noview, st.course);
    xbox_log_flush();
}

void farland_init(void)
{
    const char *e = getenv("XBOX_FAR_LAND"), *f = getenv("XBOX_FAR_LAND_FOG");
    float a, b;
    /* XBOX_FAR_LAND=1 (or on): each pack's own farland.otfl; a file path
     * (tests): that file, still only while a pack is served */
    if (!e || !e[0] || !strcmp(e, "0") || !_stricmp(e, "off")) return;
    if (strcmp(e, "1") && _stricmp(e, "on")) s_path = e;
    s_log = getenv("XBOX_FAR_LAND_LOG") && atoi(getenv("XBOX_FAR_LAND_LOG")) > 0;
    if (getenv("XBOX_FAR_LAND_UP")) s_up = atoi(getenv("XBOX_FAR_LAND_UP"));   /* 2 auto, 1 old, -1 flipped */
    if (f && sscanf(f, "%f,%f", &a, &b) == 2 && a >= 0.0f && b > a) { s_fog_env0 = a; s_fog_env1 = b; }
    pgraph_d3d11_set_far_draw(farland_draw);
    s_on = 1;
    atexit(at_exit);
    fprintf(stderr, "[FARLAND] on: %s\n", s_path ? s_path : "each pack's farland.otfl");
    xbox_log_flush();
}
