/*
 * d3d8_gl_compat017.c -- the OpenGL (ES) backend's side of the calls that
 * OpenTricky 0.1.4 to 0.1.7 added to the Direct3D 11 backend, for the
 * translator (nv2a_pgraph_d3d11.c, which every platform builds) and the
 * game's hooks (port/src).
 *
 * Each answers what the Direct3D 11 backend answers with the feature off,
 * so the game takes the same path as 0.1.3 did here: the effects that only
 * the Direct3D 11 backend draws (bloom, veil, temporal, render scale, speed
 * effect, lights), the shader prewarm, the render gate, the pump's
 * optimisation flags and the PlayStation controller layer (pad_sdl.c, SDL3)
 * are off. The calls with real work on this backend (textures from levels,
 * the state reads, occlusion, idle flush, exit and failure hooks) do it.
 * The video frame hand-over (0.1.5) is in d3d8_gl_device.c.
 */
#include "d3d8_gl_internal.h"
#include "d3d8_pumpflags.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ── Textures and state reads ─────────────────────────────────────── */

/* As CreateTexture + LockRect / UnlockRect per level (the translator's
 * 0.1.3 path), its levels given: level i is max(Width >> i, 1) x
 * max(Height >> i, 1) at the pitch LockRect gives (the upload's pitch). */
HRESULT d3d8_CreateTextureWithData(UINT Width, UINT Height, UINT Levels, D3DFORMAT Format,
                                   const void *const *level_bits, IDirect3DTexture8 **ppTex)
{
    IDirect3DTexture8 *t = NULL;
    HRESULT hr;
    UINT i;
    if (!ppTex || !level_bits || !Width || !Height || !Levels || Levels > 16) return E_INVALIDARG;
    *ppTex = NULL;
    hr = gld_texture_create(Width, Height, Levels, Format, &t);
    if (FAILED(hr) || !t) return FAILED(hr) ? hr : E_FAIL;
    for (i = 0; i < Levels; i++) {
        UINT lw = Width >> i ? Width >> i : 1, lh = Height >> i ? Height >> i : 1;
        int dxt = Format == D3DFMT_DXT1 || Format == D3DFMT_DXT3 || Format == D3DFMT_DXT5;
        UINT rows = dxt ? (lh + 3) / 4 : lh;
        D3DLOCKED_RECT lr;
        (void)lw;
        if (!level_bits[i]) continue;
        if (FAILED(t->lpVtbl->LockRect(t, i, &lr, NULL, 0)) || !lr.pBits) continue;
        memcpy(lr.pBits, level_bits[i], (size_t)rows * (UINT)lr.Pitch);
        t->lpVtbl->UnlockRect(t, i);
    }
    *ppTex = t;
    return S_OK;
}

const DWORD *d3d8_GetRenderStates(void) { return g_gld.rs; }
const DWORD *d3d8_GetTSS(DWORD stage) { return stage < GLD_MAX_STAGES ? g_gld.tss[stage] : NULL; }

/* Never a no-op: the pump always makes the call (its 0.1.3 path). */
int d3d8_SetTextureNoop(DWORD Stage, IDirect3DBaseTexture8 *pTexture)
{
    (void)Stage; (void)pTexture;
    return 0;
}

int d3d8_SceneSize(unsigned *w, unsigned *h)
{
    if (!g_gld.initialized || !g_gld.width || !g_gld.height) return 0;
    if (w) *w = g_gld.width;
    if (h) *h = g_gld.height;
    return 1;
}

/* ── Occlusion: no fence; reports at the pump's next tick (0.1.3) ──── */
unsigned long long d3d8_OcclusionMark(void) { return 0; }
unsigned long long d3d8_OcclusionMarkDone(void) { return 0; }
int d3d8_OcclusionPollDone(int h, unsigned long long *samples) { return d3d8_OcclusionPoll(h, samples); }

/* The pump going idle: what it recorded starts on the GPU now. */
void d3d8_IdleFlush(void)
{
    if (g_gld.initialized && gld_on_gl_thread()) glFlush();
}

/* ── Exit and failure hooks ───────────────────────────────────────── */
#define HOST_EXIT_HOOKS 4
static void (*volatile s_exit_hooks[HOST_EXIT_HOOKS])(void);

void d3d8_SetHostExitHook(void (*fn)(void))
{
    int i;
    if (!fn) return;
    for (i = 0; i < HOST_EXIT_HOOKS; i++) {
        void *was = InterlockedCompareExchangePointer((PVOID volatile *)&s_exit_hooks[i], (PVOID)fn, NULL);
        if (!was || was == (void *)fn) return;
    }
}

void d3d8_RunHostExitHooks(void)
{
    int i;
    for (i = 0; i < HOST_EXIT_HOOKS; i++) {
        void (*fn)(void) = s_exit_hooks[i];
        if (fn) { s_exit_hooks[i] = NULL; fn(); }
    }
}

void d3d8_HostExitCode(unsigned code)
{
    d3d8_RunHostExitHooks();
    fflush(stdout);
    fflush(stderr);
#if defined(__SWITCH__)
    exit((int)code);
#else
    _exit((int)code);
#endif
}

typedef void (*D3D8GpuFailFnGl)(int lost, const char *what, unsigned long hr, unsigned long reason);
static D3D8GpuFailFnGl volatile s_gpu_fail;
void d3d8_SetGpuFailHook(D3D8GpuFailFnGl fn) { s_gpu_fail = fn; }
void d3d8_GpuStartFailed(unsigned long hr)
{
    fprintf(stderr, "D3D8: the OpenGL device could not start (0x%08lx)\n", hr);
    if (s_gpu_fail) s_gpu_fail(0, "the OpenGL device", hr, 0);
}

/* ── Effects the Direct3D 11 backend alone draws: off ────────────── */
int  d3d8_bloom_wanted(void)    { return 0; }
int  d3d8_post_wanted(void)     { return 0; }
int  d3d8_rscale_wanted(void)   { return 0; }
int  d3d8_speedfx_wanted(void)  { return 0; }
int  d3d8_temporal_wanted(void) { return 0; }
int  d3d8_temporal_active(void) { return 0; }
int  d3d8_temporal_moved(void)  { return 0; }
int  d3d8_lights_wanted(void)   { return 0; }
int  d3d8_lights_active(void)   { return 0; }
int   g_d3d8_temporal_mark;
float g_d3d8_temporal_delta[4];
int   g_d3d8_light_mark;
unsigned long long g_d3d8_light_tex_key;
unsigned long long g_d3d8_zc[4];
int   g_d3d8_zcost;

int  d3d8_VeilWanted(void)        { return 0; }
int  d3d8_VeilOn(void)            { return 0; }
int  d3d8_VeilAmbOn(void)         { return 0; }
int  d3d8_VeilProbe(void)         { return 0; }
int  d3d8_VeilSnapshot(void)      { return 0; }
int  d3d8_VeilTerrainDepth(void)  { return 0; }
void d3d8_VeilPrepare(void)       {}
void d3d8_VeilSetCullFn(int (*fn)(float *out)) { (void)fn; }
int  d3d8_VeilLimit(float *limit, float *cell) { (void)limit; (void)cell; return 0; }
int  d3d8_VeilDraw(const float k[16], const float eye[3], float clear_depth,
                   float near_z, float far_z, const float fog_rgb[3], float fog_rho,
                   const float *kw, const float eye_w[3])
{
    (void)k; (void)eye; (void)clear_depth; (void)near_z; (void)far_z;
    (void)fog_rgb; (void)fog_rho; (void)kw; (void)eye_w;
    return 0;
}

/* ── The pump's optimisation flags: none (its 0.1.3 path) ─────────── */
unsigned g_pump_flags;               /* 0: worked out, nothing on */
unsigned d3d8_pump_flags_refresh(void) { return g_pump_flags = 0; }
int  d3d8_pump_memo2_on(void) { return 0; }
void d3d8_nv2a_memo2_hits(unsigned long long *vsh, unsigned long long *il)
{
    if (vsh) *vsh = 0;
    if (il) *il = 0;
}

/* ── Shader prewarm (HLSL to disk): nothing to build ahead here ───── */
void shpw_set_xbe(const void *xbe, size_t size) { (void)xbe; (void)size; }
void shpw_start(void *ps_hlsl) { (void)ps_hlsl; }
void shpw_note(int type, const void *rec, int size) { (void)type; (void)rec; (void)size; }

/* ── Display rate and the render gate (fps_cap.c) ────────────────── */
int d3d8_monitor_hz(HWND hwnd);
double d3d8_monitor_rate(HWND hwnd, const char **src)
{
    int hz = d3d8_monitor_hz(hwnd);
    if (src) *src = "display mode";
    return hz > 0 ? (double)hz : 60.0;
}
double d3d8_display_rate(LONG *gen)
{
    if (gen) *gen = 0;               /* never changes: read once */
    return d3d8_monitor_rate(NULL, NULL);
}
void d3d8_test_display_hz_apply(void) {}
int  d3d8_sync_gate(void)      { return 0; }
int  d3d8_sync_queued(void)    { return 0; }
long d3d8_sync_retired(void)   { return 0; }
int  d3d8_sync_immediate(void) { return 1; }   /* no compositor queue to time against */
/* XBOX_HIDDEN, a game run unseen by the launcher, is Windows only: never here. */
int  d3d8_HostHidden(void)     { return 0; }
int  d3d8_HostNoDraw(void)     { return 0; }
void d3d8_sync_gate_stats(double *stats_minus_count, unsigned long long *resync)
{
    if (stats_minus_count) *stats_minus_count = 0.0;
    if (resync) *resync = 0;
}
void d3d8_sync_set_before_present(void (*fn)(void)) { (void)fn; }
void d3d8_sync_set_frame_clock(void (*shift)(double ms)) { (void)shift; }

/* ── PlayStation controller layer (SDL3, Windows): off; the XInput path
 * (ot_pad.c on POSIX) reads every pad ─────────────────────────────── */
int  padsdl_on(void) { return 0; }
int  padsdl_list(DWORD id[4]) { if (id) memset(id, 0, 4 * sizeof *id); return 0; }
void padsdl_name(int slot, DWORD id, char *buf, size_t size) { (void)slot; (void)id; if (buf && size) buf[0] = 0; }
BOOL padsdl_state(int slot, DWORD id, void *out) { (void)slot; (void)id; (void)out; return FALSE; }
void padsdl_rumble(int slot, DWORD id, WORD l, WORD r) { (void)slot; (void)id; (void)l; (void)r; }
void padsdl_set_player(int slot, DWORD id, int player) { (void)slot; (void)id; (void)player; }
void padsdl_quit(DWORD wait_ms) { (void)wait_ms; }

/* ── GPU failure report (crashreport.c, Windows): the log says it ──── */
int crashreport_on_gpu_failure(int lost, const char *details, wchar_t *dir_out, size_t dir_out_len)
{
    fprintf(stderr, "GPU failure (%s): %s\n", lost ? "device lost" : "start", details ? details : "");
    if (dir_out && dir_out_len) dir_out[0] = 0;
    return 0;
}
void crashreport_gpu_dialog(int lost, const char *what, unsigned long hr, unsigned long reason,
                            const wchar_t *dir)
{
    (void)dir;
    fprintf(stderr, "GPU failure (%s): %s, 0x%08lx, reason 0x%08lx\n",
            lost ? "device lost" : "start", what ? what : "", hr, reason);
}
