/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_xr_d3d11.c -- the PC test bench of the Quest's VR layer: ot_xr.h on
 * Windows, Direct3D 11, for an OpenXR runtime on the PC. Built only with
 * -DOT_XR_PC=ON; the Quest's own layer is port/src/quest/ot_xr.c (GLES), and
 * this file follows it step for step so what vr_stereo.c drives -- the eye
 * pairs, the 3D screen, the scene's projection layer, the vignette, recentre,
 * OT_XR_DUMP -- can be checked here without wearing the headset.
 *
 * Meant for the Meta XR Simulator (Meta's OpenXR runtime for PCs, which has
 * no OpenGL): point the game at it for one run with
 *   XR_RUNTIME_JSON=<simulator>\meta_openxr_simulator.json
 * and nothing on the system changes (_tools/run_xrsim.sh does that).
 *
 * Threads, as on the Quest:
 *   pump thread   at each present (d3d8_SetShownOverlay, 0.1.9) copies the
 *                 picture as shown in the window into one of six frame slots: textures
 *                 shared with the XR thread's own device, each guarded by a
 *                 keyed mutex (the GPU order between the two devices).
 *   XR thread     its own D3D11 device on the game's adapter; the OpenXR
 *                 frame loop at the runtime's rate, the newest pair (or
 *                 plain picture) into the swapchains.
 * The window keeps showing the picture as always (the overlay draws nothing).
 *
 * Input stays the PC's (keyboard, the Xbox pad): the headset's controllers
 * are the Quest's business (ot_vr_input.c), not this bench's.
 */
#if defined(_WIN32) && defined(OT_XR_PC)
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "quest/ot_xr.h"

/* d3d8_internal.h (0.1.9): called once the image is in the window's back buffer; x, y, w, h:
 * the whole picture, its bars included. Also called on the copy a screenshot is made from. */
typedef void (*D3D8ShownOverlay)(ID3D11RenderTargetView *rtv, UINT x, UINT y, UINT w, UINT h,
                                 const float white[3]);
void d3d8_SetShownOverlay(D3D8ShownOverlay fn);

#define LOG(...) do { fprintf(stderr, "[XR] " __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } while (0)

#define NSLOT 6

/* ── shared between the pump thread and the XR thread ─────────────── */
static SRWLOCK  s_mx = SRWLOCK_INIT;
#define LOCK()   AcquireSRWLockExclusive(&s_mx)
#define UNLOCK() ReleaseSRWLockExclusive(&s_mx)
static volatile LONG s_running;
static int      s_started;
static int      s_slot_latest = -1;
static int      s_slot_reading[2] = { -1, -1 };
static int      s_slot_writing = -1;
static int      s_eye_latest[2] = { -1, -1 };
static int      s_pair_slot[2] = { -1, -1 };   /* the newest complete pair: left, then its right */
static int      s_slot_eye[NSLOT];
static int      s_slot_world[NSLOT];
static unsigned s_slot_pair[NSLOT], s_slot_seq[NSLOT];
static OtXrEyeView s_slot_view[NSLOT][2];
static struct { int eye, world; unsigned pair; OtXrEyeView v[2]; } s_tag = { -1, 0, 0 };
static OtXrEyeView s_views[2];
static int      s_views_ok;
static volatile int s_mode = -1;
static unsigned s_slot_w, s_slot_h;
static DXGI_FORMAT s_slot_fmt;
static unsigned s_slot_gen;             /* bumped when the slots are made again */
static double   s_aspect = 4.0 / 3.0;
static unsigned s_frame_seq;
static char     s_eye_hist[64];          /* the last presents' eyes, L R or - (diagnostic) */

/* the game's side of the slots (pump thread) */
static ID3D11Device        *s_gdev;
static ID3D11DeviceContext *s_gctx;
static ID3D11Texture2D     *s_gslot[NSLOT];
static IDXGIKeyedMutex     *s_gmx[NSLOT];
static HANDLE               s_gshare[NSLOT];
static LUID                 s_luid;

/* Laptops with two GPUs: the game takes the system's default adapter (often
 * the integrated one) while the runtime draws on the fast one, and the
 * runtime's swapchains cannot be shared across adapters. These two exports
 * ask the NVIDIA / AMD drivers to make the fast GPU this program's default. */
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;

static double env_d(const char *n, double def)
{
    const char *e = getenv(n);
    return (e && *e) ? atof(e) : def;
}

static DWORD WINAPI xr_thread(LPVOID arg);
static void shown_overlay(ID3D11RenderTargetView *rtv, UINT x, UINT y, UINT w, UINT h, const float white[3]);

/* Registered before main: the renderer calls shown_overlay at its first
 * present, which starts the XR thread with the game's device. */
__attribute__((constructor)) static void ot_xr_pc_register(void)
{
    const char *e = getenv("OT_XR");
    if (e && e[0] == '0') return;
    d3d8_SetShownOverlay(shown_overlay);
}

int ot_xr_start(void)
{
    IDXGIDevice *dd = NULL;
    IDXGIAdapter *ad = NULL;
    DXGI_ADAPTER_DESC desc;
    HANDLE th;
    if (s_started) return s_running;
    s_started = 1;
    if (!s_gdev) return 0;
    if (FAILED(ID3D11Device_QueryInterface(s_gdev, &IID_IDXGIDevice, (void **)&dd)) ||
        FAILED(IDXGIDevice_GetAdapter(dd, &ad)) || FAILED(IDXGIAdapter_GetDesc(ad, &desc))) {
        if (ad) IDXGIAdapter_Release(ad);
        if (dd) IDXGIDevice_Release(dd);
        LOG("the game's adapter: unknown");
        return 0;
    }
    s_luid = desc.AdapterLuid;
    LOG("the game's adapter: %ls", desc.Description);
    IDXGIAdapter_Release(ad);
    IDXGIDevice_Release(dd);
    InterlockedExchange(&s_running, 1);
    th = CreateThread(NULL, 0, xr_thread, NULL, 0, NULL);
    if (!th) { InterlockedExchange(&s_running, 0); return 0; }
    CloseHandle(th);
    return 1;
}

int ot_xr_active(void) { return s_running; }

static void gslots_release(void)
{
    int i;
    for (i = 0; i < NSLOT; i++) {
        if (s_gmx[i]) IDXGIKeyedMutex_Release(s_gmx[i]);
        if (s_gslot[i]) ID3D11Texture2D_Release(s_gslot[i]);
        s_gmx[i] = NULL; s_gslot[i] = NULL; s_gshare[i] = NULL;
    }
}

static int gslots_create(unsigned w, unsigned h, DXGI_FORMAT fmt)
{
    D3D11_TEXTURE2D_DESC td;
    int i;
    memset(&td, 0, sizeof td);
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = fmt; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    for (i = 0; i < NSLOT; i++) {
        IDXGIResource *r = NULL;
        if (FAILED(ID3D11Device_CreateTexture2D(s_gdev, &td, NULL, &s_gslot[i])) ||
            FAILED(ID3D11Texture2D_QueryInterface(s_gslot[i], &IID_IDXGIKeyedMutex, (void **)&s_gmx[i])) ||
            FAILED(ID3D11Texture2D_QueryInterface(s_gslot[i], &IID_IDXGIResource, (void **)&r)) ||
            FAILED(IDXGIResource_GetSharedHandle(r, &s_gshare[i]))) {
            if (r) IDXGIResource_Release(r);
            LOG("frame slot %d: not made (format %d)", i, (int)fmt);
            gslots_release();
            return 0;
        }
        IDXGIResource_Release(r);
    }
    s_slot_w = w; s_slot_h = h; s_slot_fmt = fmt;
    s_slot_gen++;
    LOG("frame slots %ux%u, format %d", w, h, (int)fmt);
    return 1;
}

/* The pump thread, at each present: the picture into a free slot, tagged
 * with what vr_stereo.c said it is (as ot_xr_end_present on the Quest). */
/* Is this the window's back buffer? Only a swap chain's buffer has one as its
 * parent: the copy a screenshot is made from has none, and is left alone. */
static int is_back_buffer(ID3D11Texture2D *t)
{
    IDXGISurface *sf = NULL;
    IDXGISwapChain *sc = NULL;
    int yes;
    if (FAILED(ID3D11Texture2D_QueryInterface(t, &IID_IDXGISurface, (void **)&sf))) return 0;
    yes = SUCCEEDED(IDXGISurface_GetParent(sf, &IID_IDXGISwapChain, (void **)&sc));
    if (sc) IDXGISwapChain_Release(sc);
    IDXGISurface_Release(sf);
    return yes;
}

static void shown_overlay(ID3D11RenderTargetView *rtv, UINT x, UINT y, UINT w, UINT h, const float white[3])
{
    ID3D11Resource *res = NULL;
    ID3D11Texture2D *img = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_BOX box;
    int i, pick = -1;
    (void)white;                        /* the palette is already in the picture */
    if (!rtv || !w || !h) return;
    ID3D11RenderTargetView_GetResource(rtv, &res);
    if (!res) return;
    if (FAILED(ID3D11Resource_QueryInterface(res, &IID_ID3D11Texture2D, (void **)&img)) || !is_back_buffer(img)) {
        if (img) ID3D11Texture2D_Release(img);
        ID3D11Resource_Release(res);
        return;
    }
    ID3D11Resource_Release(res);
    if (!s_gdev) {
        ID3D11Texture2D_GetDevice(img, &s_gdev);
        ID3D11Device_GetImmediateContext(s_gdev, &s_gctx);
        ot_xr_start();
    }
    if (!s_running) { ID3D11Texture2D_Release(img); return; }
    ID3D11Texture2D_GetDesc(img, &td);
    td.Width = w; td.Height = h;        /* the slots hold the picture, not the whole window */
    box.left = x; box.top = y; box.front = 0; box.right = x + w; box.bottom = y + h; box.back = 1;
    LOCK();
    if (!s_gslot[0] || s_slot_w != td.Width || s_slot_h != td.Height || s_slot_fmt != td.Format) {
        if (s_slot_reading[0] >= 0 || s_slot_reading[1] >= 0) { UNLOCK(); ID3D11Texture2D_Release(img); return; }
        gslots_release();
        s_slot_latest = s_eye_latest[0] = s_eye_latest[1] = -1;
        s_pair_slot[0] = s_pair_slot[1] = -1;
        if (!gslots_create(td.Width, td.Height, td.Format)) {
            UNLOCK(); ID3D11Texture2D_Release(img); InterlockedExchange(&s_running, 0); return;
        }
    }
    for (i = 0; i < NSLOT; i++)
        if (i != s_slot_latest && i != s_eye_latest[0] && i != s_eye_latest[1] &&
            i != s_pair_slot[0] && i != s_pair_slot[1] &&
            i != s_slot_reading[0] && i != s_slot_reading[1]) { pick = i; break; }
    if (pick < 0) { s_tag.eye = -1; s_tag.world = 0; UNLOCK(); ID3D11Texture2D_Release(img); return; }
    s_slot_writing = pick;
    UNLOCK();

    if (IDXGIKeyedMutex_AcquireSync(s_gmx[pick], 0, 200) == S_OK) {
        /* the back buffer is never multisampled (the scene is resolved before it) */
        ID3D11DeviceContext_CopySubresourceRegion(s_gctx, (ID3D11Resource *)s_gslot[pick], 0, 0, 0, 0,
                                                  (ID3D11Resource *)img, 0, &box);
        IDXGIKeyedMutex_ReleaseSync(s_gmx[pick], 0);
        ID3D11DeviceContext_Flush(s_gctx);
    } else {
        pick = -1;
    }

    LOCK();
    if (pick >= 0) {
        s_slot_latest = pick;
        s_aspect = env_d("OT_XR_ASPECT", 0.0) > 0.1 ? env_d("OT_XR_ASPECT", 0.0) : (double)td.Width / (double)td.Height;
        s_slot_seq[pick] = ++s_frame_seq;
        s_slot_eye[pick] = s_tag.eye;
        s_slot_world[pick] = s_tag.world;
        s_slot_pair[pick] = s_tag.pair;
        memcpy(s_slot_view[pick], s_tag.v, sizeof s_tag.v);
        if (s_tag.eye == 0 || s_tag.eye == 1) s_eye_latest[s_tag.eye] = pick;
        if (s_tag.eye == 1 && s_eye_latest[0] >= 0 && s_slot_pair[s_eye_latest[0]] == s_tag.pair &&
            s_slot_world[s_eye_latest[0]] == s_tag.world) {
            s_pair_slot[0] = s_eye_latest[0];
            s_pair_slot[1] = pick;
        }
    }
    if (!s_eye_hist[0]) memset(s_eye_hist, '.', sizeof s_eye_hist - 1);
    memmove(s_eye_hist, s_eye_hist + 1, sizeof s_eye_hist - 2);
    s_eye_hist[sizeof s_eye_hist - 2] = pick < 0 ? 'x' : s_tag.eye == 0 ? 'L' : s_tag.eye == 1 ? 'R' : '-';
    s_slot_writing = -1;
    s_tag.eye = -1;
    s_tag.world = 0;
    UNLOCK();
    ID3D11Texture2D_Release(img);       /* the window shows the picture as always */
}

/* The GLES entry points have no use here: the renderer is Direct3D. */
int  ot_xr_begin_present(unsigned want_w, unsigned want_h, unsigned *fbo, unsigned *w, unsigned *h)
{ (void)want_w; (void)want_h; (void)fbo; (void)w; (void)h; return 0; }
void ot_xr_end_present(double aspect) { (void)aspect; }

void ot_xr_tag(int eye, int world, unsigned pair, const OtXrEyeView v[2])
{
    LOCK();
    s_tag.eye = eye;
    s_tag.world = world;
    s_tag.pair = pair;
    if (v) memcpy(s_tag.v, v, sizeof s_tag.v); else memset(s_tag.v, 0, sizeof s_tag.v);
    UNLOCK();
}

int ot_xr_current_tag(int *eye, int *world, OtXrEyeView *v)
{
    int ok;
    LOCK();
    ok = s_tag.eye == 0 || s_tag.eye == 1;
    if (ok) { *eye = s_tag.eye; *world = s_tag.world; *v = s_tag.v[s_tag.eye]; }
    UNLOCK();
    return ok;
}

int ot_xr_views(OtXrEyeView v[2])
{
    int ok;
    LOCK();
    ok = s_running && s_views_ok;
    if (ok) memcpy(v, s_views, sizeof s_views);
    UNLOCK();
    return ok;
}

static const char *const k_mode_name[OT_XR_MODE_COUNT] = { "screen", "screen3d", "chase", "pov" };
const char *ot_xr_mode_name(int mode)
{
    return mode >= 0 && mode < OT_XR_MODE_COUNT ? k_mode_name[mode] : "?";
}

int ot_xr_mode(void)
{
    if (s_mode < 0) {
        const char *e = getenv("OT_XR_MODE");
        int m = OT_XR_MODE_SCREEN, i;   /* the Quest's safe default */
        if (e && *e) for (i = 0; i < OT_XR_MODE_COUNT; i++) if (!_stricmp(e, k_mode_name[i])) m = i;
        s_mode = m;
        LOG("view mode %s (OT_XR_MODE; F11 in the game window: next mode)", k_mode_name[m]);
    }
    return s_mode;
}

void ot_xr_set_mode(int mode)
{
    if (mode < 0 || mode >= OT_XR_MODE_COUNT) mode = OT_XR_MODE_SCREEN;
    s_mode = mode;
    LOG("view mode %s", k_mode_name[mode]);
}

int  ot_xr_get_pad(OtXrPad *pad) { memset(pad, 0, sizeof *pad); return 0; }
void ot_xr_rumble(uint16_t left, uint16_t right) { (void)left; (void)right; }

static volatile float s_vig;
void ot_xr_set_vignette(float k) { s_vig = k; }

static volatile LONG s_recenter_n;
unsigned ot_xr_recenter_count(void) { return (unsigned)s_recenter_n; }

/* ================================================================
 * XR thread
 * ================================================================ */
typedef struct Sc {
    XrSwapchain handle;
    uint32_t    w, h, count;
    XrSwapchainImageD3D11KHR *images;
    ID3D11RenderTargetView  **rtv;
    int         has_image;
} Sc;

static struct {
    XrInstance instance;
    XrSystemId system;
    XrSession  session;
    XrSpace    local;
    XrSessionState state;
    int        session_running;
    Sc         sc[2];
    DXGI_FORMAT sc_format;
    int        sc_srgb;
    unsigned   copied_seq, pair_seq;
    int        show, show_world;
    OtXrEyeView show_view[2];
    /* the XR thread's device and its side of the slots */
    ID3D11Device        *dev;
    ID3D11DeviceContext *ctx;
    unsigned             slot_gen;
    ID3D11Texture2D     *slot[NSLOT];
    ID3D11ShaderResourceView *slot_srv[NSLOT];
    IDXGIKeyedMutex     *slot_mx[NSLOT];
    ID3D11Texture2D     *dump_tex;      /* staging, for OT_XR_DUMP */
    /* blit */
    ID3D11VertexShader *vs;
    ID3D11PixelShader  *ps;
    ID3D11Buffer       *cb;
    ID3D11SamplerState *smp;
    ID3D11RasterizerState *rs;
} X;

#define XR_CHECK(call) do { XrResult _r = (call); if (XR_FAILED(_r)) { \
    LOG("%s failed: %d", #call, (int)_r); return 0; } } while (0)

static int ext_available(const XrExtensionProperties *ext, uint32_t n, const char *name)
{
    uint32_t i;
    for (i = 0; i < n; i++) if (!strcmp(ext[i].extensionName, name)) return 1;
    return 0;
}

static int xr_create_instance(void)
{
    XrExtensionProperties *props;
    uint32_t n = 0, i;
    const char *want[2];
    XrInstanceCreateInfo ci = { XR_TYPE_INSTANCE_CREATE_INFO };
    XrInstanceProperties ip = { XR_TYPE_INSTANCE_PROPERTIES };

    XR_CHECK(xrEnumerateInstanceExtensionProperties(NULL, 0, &n, NULL));
    props = (XrExtensionProperties *)calloc(n ? n : 1, sizeof *props);
    for (i = 0; i < n; i++) props[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    xrEnumerateInstanceExtensionProperties(NULL, n, &n, props);
    if (!ext_available(props, n, XR_KHR_D3D11_ENABLE_EXTENSION_NAME)) {
        LOG("the runtime has no %s", XR_KHR_D3D11_ENABLE_EXTENSION_NAME);
        free(props);
        return 0;
    }
    free(props);
    want[0] = XR_KHR_D3D11_ENABLE_EXTENSION_NAME;
    strcpy(ci.applicationInfo.applicationName, "OpenTricky PC bench");
    ci.applicationInfo.applicationVersion = 1;
    strcpy(ci.applicationInfo.engineName, "xboxrecomp");
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 34);
    ci.enabledExtensionCount = 1;
    ci.enabledExtensionNames = want;
    XR_CHECK(xrCreateInstance(&ci, &X.instance));
    if (XR_SUCCEEDED(xrGetInstanceProperties(X.instance, &ip)))
        LOG("runtime: %s %u.%u.%u", ip.runtimeName, (unsigned)XR_VERSION_MAJOR(ip.runtimeVersion),
            (unsigned)XR_VERSION_MINOR(ip.runtimeVersion), (unsigned)XR_VERSION_PATCH(ip.runtimeVersion));
    {
        XrSystemGetInfo si = { XR_TYPE_SYSTEM_GET_INFO };
        si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XR_CHECK(xrGetSystem(X.instance, &si, &X.system));
    }
    return 1;
}

/* The XR thread's device: on the adapter the runtime asks for, which must be
 * the game's (the slots are shared between the two devices). */
static int create_device(void)
{
    PFN_xrGetD3D11GraphicsRequirementsKHR req_fn = NULL;
    XrGraphicsRequirementsD3D11KHR req = { XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR };
    IDXGIFactory1 *f = NULL;
    IDXGIAdapter1 *ad = NULL;
    UINT i;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr;
    XR_CHECK(xrGetInstanceProcAddr(X.instance, "xrGetD3D11GraphicsRequirementsKHR", (PFN_xrVoidFunction *)&req_fn));
    XR_CHECK(req_fn(X.instance, X.system, &req));
    if (memcmp(&req.adapterLuid, &s_luid, sizeof s_luid) != 0)
        LOG("the runtime asks for another adapter than the game's: the game's is used (the slots must be shared)");
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f))) return 0;
    for (i = 0; IDXGIFactory1_EnumAdapters1(f, i, &ad) == S_OK; i++) {
        DXGI_ADAPTER_DESC1 d;
        IDXGIAdapter1_GetDesc1(ad, &d);
        if (!memcmp(&d.AdapterLuid, &s_luid, sizeof s_luid)) break;
        IDXGIAdapter1_Release(ad);
        ad = NULL;
    }
    IDXGIFactory1_Release(f);
    if (!ad) { LOG("the game's adapter is gone"); return 0; }
    if (req.minFeatureLevel > fl) fl = req.minFeatureLevel;
    hr = D3D11CreateDevice((IDXGIAdapter *)ad, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, &fl, 1,
                           D3D11_SDK_VERSION, &X.dev, NULL, &X.ctx);
    IDXGIAdapter1_Release(ad);
    if (FAILED(hr)) { LOG("the XR thread's device: 0x%08lx", (unsigned long)hr); return 0; }
    return 1;
}

static int xr_create_session(void)
{
    XrGraphicsBindingD3D11KHR gb = { XR_TYPE_GRAPHICS_BINDING_D3D11_KHR };
    XrSessionCreateInfo sci = { XR_TYPE_SESSION_CREATE_INFO };
    XrReferenceSpaceCreateInfo rs = { XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
    if (!create_device()) return 0;
    gb.device = X.dev;
    sci.next = &gb;
    sci.systemId = X.system;
    XR_CHECK(xrCreateSession(X.instance, &sci, &X.session));
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    rs.poseInReferenceSpace.orientation.w = 1.0f;
    XR_CHECK(xrCreateReferenceSpace(X.session, &rs, &X.local));
    return 1;
}

static int choose_format(void)
{
    int64_t *fmts;
    uint32_t n = 0, i;
    if (X.sc_format) return 1;
    xrEnumerateSwapchainFormats(X.session, 0, &n, NULL);
    fmts = (int64_t *)calloc(n ? n : 1, sizeof *fmts);
    if (!fmts || XR_FAILED(xrEnumerateSwapchainFormats(X.session, n, &n, fmts))) n = 0;
    for (i = 0; i < n && !X.sc_format; i++)
        if (fmts[i] == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) { X.sc_format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; X.sc_srgb = 1; }
    for (i = 0; i < n && !X.sc_format; i++)
        if (fmts[i] == DXGI_FORMAT_R8G8B8A8_UNORM) { X.sc_format = DXGI_FORMAT_R8G8B8A8_UNORM; X.sc_srgb = 0; }
    if (!X.sc_format && n) { X.sc_format = (DXGI_FORMAT)fmts[0]; X.sc_srgb = 0; }
    free(fmts);
    return X.sc_format != 0;
}

static int xr_create_swapchain(Sc *c, uint32_t w, uint32_t h)
{
    uint32_t i;
    XrSwapchainCreateInfo ci = { XR_TYPE_SWAPCHAIN_CREATE_INFO };
    if (!choose_format()) return 0;
    ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    ci.format = X.sc_format;
    ci.sampleCount = 1;
    ci.width = w; ci.height = h;
    ci.faceCount = 1; ci.arraySize = 1; ci.mipCount = 1;
    XR_CHECK(xrCreateSwapchain(X.session, &ci, &c->handle));
    XR_CHECK(xrEnumerateSwapchainImages(c->handle, 0, &c->count, NULL));
    c->images = (XrSwapchainImageD3D11KHR *)calloc(c->count, sizeof *c->images);
    c->rtv = (ID3D11RenderTargetView **)calloc(c->count, sizeof *c->rtv);
    for (i = 0; i < c->count; i++) c->images[i].type = XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR;
    XR_CHECK(xrEnumerateSwapchainImages(c->handle, c->count, &c->count, (XrSwapchainImageBaseHeader *)c->images));
    for (i = 0; i < c->count; i++) {
        D3D11_RENDER_TARGET_VIEW_DESC rd;
        memset(&rd, 0, sizeof rd);
        rd.Format = X.sc_format;        /* the images may be typeless: the view says sRGB */
        rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        if (FAILED(ID3D11Device_CreateRenderTargetView(X.dev, (ID3D11Resource *)c->images[i].texture, &rd, &c->rtv[i]))) {
            LOG("swapchain image %u: no render target view", i);
            return 0;
        }
    }
    c->w = w; c->h = h; c->has_image = 0;
    LOG("swapchain %d: %ux%u, format %d (%s), %u images", (int)(c - X.sc), w, h, (int)X.sc_format,
        X.sc_srgb ? "sRGB" : "linear", c->count);
    return 1;
}

static void xr_destroy_swapchain(Sc *c)
{
    uint32_t i;
    if (c->rtv) { for (i = 0; i < c->count; i++) if (c->rtv[i]) ID3D11RenderTargetView_Release(c->rtv[i]); free(c->rtv); c->rtv = NULL; }
    free(c->images);
    c->images = NULL;
    if (c->handle) xrDestroySwapchain(c->handle);
    c->handle = XR_NULL_HANDLE;
    c->w = c->h = 0;
    c->has_image = 0;
}

/* The same copy as the Quest's (ot_xr.c k_fs): sRGB values decoded for an
 * sRGB swapchain; the comfort vignette around where each eye looks ahead. */
static const char k_hlsl[] =
    "cbuffer C : register(b0) { float4 tf; float vig; float srgb; float2 pad; };\n"
    "Texture2D t : register(t0); SamplerState s : register(s0);\n"
    "struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "V vs_main(uint id : SV_VertexID) {\n"
    "    V o; float2 p = float2((id << 1) & 2, id & 2);\n"
    "    o.uv = p; o.p = float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0); return o;\n"
    "}\n"
    "float4 ps_main(V i) : SV_Target {\n"
    "    float3 c = t.Sample(s, i.uv).rgb;\n"
    "    if (srgb != 0.0) c = lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(0.04045, c));\n"
    "    if (vig > 0.001) {\n"
    "        float a = length(float2(lerp(tf.x, tf.y, i.uv.x), lerp(tf.z, tf.w, i.uv.y)));\n"
    "        float r = lerp(1.6, 0.45, vig);\n"
    "        c *= 1.0 - smoothstep(r, r + 0.4, a);\n"
    "    }\n"
    "    return float4(c, 1.0);\n"
    "}\n";

typedef struct { float tf[4]; float vig, srgb, pad[2]; } BlitCB;

static int blit_init(void)
{
    ID3DBlob *vb = NULL, *pb = NULL, *err = NULL;
    D3D11_BUFFER_DESC bd;
    D3D11_SAMPLER_DESC sd;
    D3D11_RASTERIZER_DESC rd;
    if (FAILED(D3DCompile(k_hlsl, sizeof k_hlsl - 1, "ot_xr_blit", NULL, NULL, "vs_main", "vs_4_0", 0, 0, &vb, &err)) ||
        FAILED(D3DCompile(k_hlsl, sizeof k_hlsl - 1, "ot_xr_blit", NULL, NULL, "ps_main", "ps_4_0", 0, 0, &pb, &err))) {
        LOG("blit shader: %s", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        return 0;
    }
    ID3D11Device_CreateVertexShader(X.dev, ID3D10Blob_GetBufferPointer(vb), ID3D10Blob_GetBufferSize(vb), NULL, &X.vs);
    ID3D11Device_CreatePixelShader(X.dev, ID3D10Blob_GetBufferPointer(pb), ID3D10Blob_GetBufferSize(pb), NULL, &X.ps);
    ID3D10Blob_Release(vb);
    ID3D10Blob_Release(pb);
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = sizeof(BlitCB);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ID3D11Device_CreateBuffer(X.dev, &bd, NULL, &X.cb);
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11Device_CreateSamplerState(X.dev, &sd, &X.smp);
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    ID3D11Device_CreateRasterizerState(X.dev, &rd, &X.rs);
    return X.vs && X.ps && X.cb && X.smp && X.rs;
}

/* The XR thread's side of the slots: opened again whenever the game made new ones. */
static void xslots_release(void)
{
    int i;
    for (i = 0; i < NSLOT; i++) {
        if (X.slot_srv[i]) ID3D11ShaderResourceView_Release(X.slot_srv[i]);
        if (X.slot_mx[i]) IDXGIKeyedMutex_Release(X.slot_mx[i]);
        if (X.slot[i]) ID3D11Texture2D_Release(X.slot[i]);
        X.slot_srv[i] = NULL; X.slot_mx[i] = NULL; X.slot[i] = NULL;
    }
    if (X.dump_tex) { ID3D11Texture2D_Release(X.dump_tex); X.dump_tex = NULL; }
}

static int xslots_open(void)            /* under s_mx */
{
    int i;
    xslots_release();
    for (i = 0; i < NSLOT; i++) {
        if (FAILED(ID3D11Device_OpenSharedResource(X.dev, s_gshare[i], &IID_ID3D11Texture2D, (void **)&X.slot[i])) ||
            FAILED(ID3D11Texture2D_QueryInterface(X.slot[i], &IID_IDXGIKeyedMutex, (void **)&X.slot_mx[i])) ||
            FAILED(ID3D11Device_CreateShaderResourceView(X.dev, (ID3D11Resource *)X.slot[i], NULL, &X.slot_srv[i]))) {
            LOG("frame slot %d: not opened on the XR thread", i);
            xslots_release();
            return 0;
        }
    }
    X.slot_gen = s_slot_gen;
    return 1;
}

static int blit_slot(Sc *c, int slot, unsigned w, unsigned h, float vig, const OtXrEyeView *ev)
{
    uint32_t idx = 0;
    XrSwapchainImageAcquireInfo ai = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
    XrSwapchainImageWaitInfo wi = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
    XrSwapchainImageReleaseInfo ri = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
    D3D11_VIEWPORT vp;
    BlitCB cb;
    int ok = 1;
    if (c->handle && (c->w != w || c->h != h)) xr_destroy_swapchain(c);
    if (!c->handle && !xr_create_swapchain(c, w, h)) return 0;
    if (XR_FAILED(xrAcquireSwapchainImage(c->handle, &ai, &idx))) return 0;
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(c->handle, &wi))) return 0;
    memset(&cb, 0, sizeof cb);
    cb.srgb = X.sc_srgb ? 1.0f : 0.0f;
    if (ev && vig > 0.001f) {
        cb.vig = vig;
        /* uv.y goes down here (top row first): up at the top, down at the bottom */
        cb.tf[0] = tanf(ev->fov[0]); cb.tf[1] = tanf(ev->fov[1]);
        cb.tf[2] = tanf(ev->fov[2]); cb.tf[3] = tanf(ev->fov[3]);
    }
    ID3D11DeviceContext_UpdateSubresource(X.ctx, (ID3D11Resource *)X.cb, 0, NULL, &cb, 0, 0);
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (FLOAT)w; vp.Height = (FLOAT)h; vp.MinDepth = 0; vp.MaxDepth = 1;
    if (IDXGIKeyedMutex_AcquireSync(X.slot_mx[slot], 0, 100) != S_OK) ok = 0;
    if (ok) {
        ID3D11DeviceContext_OMSetRenderTargets(X.ctx, 1, &c->rtv[idx], NULL);
        ID3D11DeviceContext_OMSetBlendState(X.ctx, NULL, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_OMSetDepthStencilState(X.ctx, NULL, 0);
        ID3D11DeviceContext_RSSetViewports(X.ctx, 1, &vp);
        ID3D11DeviceContext_RSSetState(X.ctx, X.rs);
        ID3D11DeviceContext_IASetInputLayout(X.ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(X.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(X.ctx, X.vs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(X.ctx, X.ps, NULL, 0);
        ID3D11DeviceContext_PSSetConstantBuffers(X.ctx, 0, 1, &X.cb);
        ID3D11DeviceContext_PSSetSamplers(X.ctx, 0, 1, &X.smp);
        ID3D11DeviceContext_PSSetShaderResources(X.ctx, 0, 1, &X.slot_srv[slot]);
        ID3D11DeviceContext_Draw(X.ctx, 3, 0);
        {
            ID3D11ShaderResourceView *none = NULL;
            ID3D11RenderTargetView *rnone = NULL;
            ID3D11DeviceContext_PSSetShaderResources(X.ctx, 0, 1, &none);
            ID3D11DeviceContext_OMSetRenderTargets(X.ctx, 1, &rnone, NULL);
        }
        IDXGIKeyedMutex_ReleaseSync(X.slot_mx[slot], 0);
    }
    xrReleaseSwapchainImage(c->handle, &ri);
    if (ok) c->has_image = 1;
    return ok;
}

/* OT_XR_DUMP=N: as on the Quest (ot_xr.c dump_pair), every Nth pair shown,
 * up to 6, both eyes as quarter-size PPMs (xrdump_<k>_L.ppm / _R.ppm) in
 * OT_XR_DUMP_DIR (default: the current folder). */
static void dump_pair(int e0, int e1, unsigned w, unsigned h, int world, const OtXrEyeView *v)
{
    static unsigned shown, done, max_n;
    static int every = -1;
    static ULONGLONG t0, after_ms;
    const char *dir = getenv("OT_XR_DUMP_DIR");
    char path[1200];
    unsigned k, x, y, dw = w / 4u, dh = h / 4u;
    unsigned char *row;
    if (every < 0) {
        /* tests: OT_XR_DUMP_AFTER=seconds from the first pair before any dump,
         * OT_XR_DUMP_MAX pairs at most (6) */
        every = (int)env_d("OT_XR_DUMP", 0.0);
        after_ms = (ULONGLONG)(env_d("OT_XR_DUMP_AFTER", 0.0) * 1000.0);
        max_n = (unsigned)env_d("OT_XR_DUMP_MAX", 6.0);
        t0 = GetTickCount64();
    }
    if (every <= 0 || done >= max_n || GetTickCount64() - t0 < after_ms || (++shown % (unsigned)every) != 0u) return;
    if (!dir || !*dir) dir = ".";
    if (s_slot_fmt != DXGI_FORMAT_R8G8B8A8_UNORM && s_slot_fmt != DXGI_FORMAT_B8G8R8A8_UNORM &&
        s_slot_fmt != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB && s_slot_fmt != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) {
        LOG("dump: picture format %d not dumped", (int)s_slot_fmt);
        done = max_n;
        return;
    }
    if (!X.dump_tex) {
        D3D11_TEXTURE2D_DESC td;
        ID3D11Texture2D_GetDesc(X.slot[0], &td);
        td.BindFlags = 0; td.MiscFlags = 0;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(ID3D11Device_CreateTexture2D(X.dev, &td, NULL, &X.dump_tex))) return;
    }
    row = (unsigned char *)malloc((size_t)dw * 3u);
    if (!row) return;
    for (k = 0; k < 2; k++) {
        int slot = k ? e1 : e0;
        D3D11_MAPPED_SUBRESOURCE m;
        FILE *f;
        int bgr = s_slot_fmt == DXGI_FORMAT_B8G8R8A8_UNORM || s_slot_fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        if (IDXGIKeyedMutex_AcquireSync(X.slot_mx[slot], 0, 100) != S_OK) continue;
        ID3D11DeviceContext_CopyResource(X.ctx, (ID3D11Resource *)X.dump_tex, (ID3D11Resource *)X.slot[slot]);
        IDXGIKeyedMutex_ReleaseSync(X.slot_mx[slot], 0);
        if (FAILED(ID3D11DeviceContext_Map(X.ctx, (ID3D11Resource *)X.dump_tex, 0, D3D11_MAP_READ, 0, &m))) continue;
        snprintf(path, sizeof path, "%s/xrdump_%u_%c.ppm", dir, done, k ? 'R' : 'L');
        f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n%u %u\n255\n", dw, dh);
            for (y = 0; y < dh; y++) {
                const unsigned char *src = (const unsigned char *)m.pData + (size_t)(y * 4u) * m.RowPitch;
                for (x = 0; x < dw; x++) {
                    const unsigned char *p = src + 16u * x;
                    row[3u * x + 0] = bgr ? p[2] : p[0];
                    row[3u * x + 1] = p[1];
                    row[3u * x + 2] = bgr ? p[0] : p[2];
                }
                fwrite(row, 1, (size_t)dw * 3u, f);
            }
            fclose(f);
        }
        ID3D11DeviceContext_Unmap(X.ctx, (ID3D11Resource *)X.dump_tex, 0);
    }
    free(row);
    LOG("dump %u: pair shown %u, slots %d (eye %d) / %d (eye %d), %s, L pos %.3f %.3f %.3f fov %.2f %.2f %.2f %.2f,"
        " R pos %.3f %.3f %.3f fov %.2f %.2f %.2f %.2f", done, shown, e0, s_slot_eye[e0], e1, s_slot_eye[e1],
        world ? "in the scene" : "3D screen", v[0].pos[0], v[0].pos[1], v[0].pos[2],
        v[0].fov[0], v[0].fov[1], v[0].fov[2], v[0].fov[3], v[1].pos[0], v[1].pos[1], v[1].pos[2],
        v[1].fov[0], v[1].fov[1], v[1].fov[2], v[1].fov[3]);
    done++;
}

/* As ot_xr.c copy_latest_frame: the newest complete pair, else the newest
 * picture flat on the screen (after half a second without a pair). The keyed
 * mutexes do what the Quest's fences do. */
static void copy_latest_frame(void)
{
    int latest, e0, e1, pair = 0, plain = 0, world = 0;
    unsigned w, h, seq, seq1 = 0;
    OtXrEyeView view[2];

    LOCK();
    latest = s_slot_latest;
    seq = s_frame_seq;
    e0 = s_pair_slot[0];
    e1 = s_pair_slot[1];
    if (latest < 0 || seq == X.copied_seq) { UNLOCK(); return; }
    if (X.slot_gen != s_slot_gen && !xslots_open()) { UNLOCK(); return; }
    /* The newest complete pair (a left eye, then its right). A left eye
     * newer than it does not hide it: the headset samples between the
     * two eyes about half the time, and when its refresh fell into step
     * with the game's frames it saw "left newest" frame after frame and
     * went flat (the 3D / flat flicker seen in the headset). */
    if (e0 >= 0 && e1 >= 0 && s_slot_eye[latest] >= 0 && s_slot_seq[e1] > s_slot_seq[e0] &&
        seq - s_slot_seq[e1] < 3u) {
        if (s_slot_seq[e1] != X.pair_seq) {
            pair = 1;
            seq1 = s_slot_seq[e1];
            world = s_slot_world[e0];
            memcpy(view, s_slot_view[e0], sizeof view);
            s_slot_reading[0] = e0;
            s_slot_reading[1] = e1;
        }
    } else if (s_slot_eye[latest] < 0 || X.show != 2 || seq - X.pair_seq >= 30u) {
        plain = 1;
        s_slot_reading[0] = latest;
    }
    w = s_slot_w;
    h = s_slot_h;
    UNLOCK();
    if (!pair && !plain) return;

    if (pair) {
        int sw = env_d("OT_XR_SWAP_EYES", 0.0) != 0.0;
        float vg = world ? s_vig : 0.0f;
        if (blit_slot(&X.sc[0], sw ? e1 : e0, w, h, vg, &view[0]) && blit_slot(&X.sc[1], sw ? e0 : e1, w, h, vg, &view[1])) {
            X.show = 2;
            X.show_world = world;
            memcpy(X.show_view, view, sizeof view);
            dump_pair(e0, e1, w, h, world, view);
        }
        X.pair_seq = seq1;
    } else if (blit_slot(&X.sc[0], latest, w, h, 0.0f, NULL)) {
        if (X.show == 2) {
            static unsigned n;
            if (++n <= 20u || n % 100u == 0u)
                LOG("3D to flat (%u times): newest picture eye %d, last pair %u presents ago; last presents %s", n,
                    s_slot_eye[latest], seq - X.pair_seq, s_eye_hist);
        }
        X.show = 1;
    }
    X.copied_seq = seq;
    ID3D11DeviceContext_Flush(X.ctx);
    LOCK();
    s_slot_reading[0] = s_slot_reading[1] = -1;
    UNLOCK();
}

static void locate_views(const XrFrameState *fs)
{
    XrViewLocateInfo li = { XR_TYPE_VIEW_LOCATE_INFO };
    XrViewState vs = { XR_TYPE_VIEW_STATE };
    XrView v[2] = { { XR_TYPE_VIEW }, { XR_TYPE_VIEW } };
    uint32_t n = 0;
    int k;
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = fs->predictedDisplayTime + (XrTime)((double)fs->predictedDisplayPeriod * env_d("OT_XR_PREDICT", 1.0));
    li.space = X.local;
    if (XR_FAILED(xrLocateViews(X.session, &li, &vs, 2, &n, v)) || n != 2 ||
        !(vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT))
        return;
    LOCK();
    for (k = 0; k < 2; k++) {
        OtXrEyeView *e = &s_views[k];
        e->pos[0] = v[k].pose.position.x; e->pos[1] = v[k].pose.position.y; e->pos[2] = v[k].pose.position.z;
        e->rot[0] = v[k].pose.orientation.x; e->rot[1] = v[k].pose.orientation.y;
        e->rot[2] = v[k].pose.orientation.z; e->rot[3] = v[k].pose.orientation.w;
        e->fov[0] = v[k].fov.angleLeft; e->fov[1] = v[k].fov.angleRight;
        e->fov[2] = v[k].fov.angleUp;   e->fov[3] = v[k].fov.angleDown;
    }
    s_views_ok = 1;
    UNLOCK();
}

static int poll_events(void)
{
    XrEventDataBuffer ev;
    for (;;) {
        ev.type = XR_TYPE_EVENT_DATA_BUFFER;
        ev.next = NULL;
        if (xrPollEvent(X.instance, &ev) != XR_SUCCESS) break;
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            const XrEventDataSessionStateChanged *sc = (const XrEventDataSessionStateChanged *)&ev;
            X.state = sc->state;
            LOG("session state %d", (int)X.state);
            switch (X.state) {
            case XR_SESSION_STATE_READY: {
                XrSessionBeginInfo bi = { XR_TYPE_SESSION_BEGIN_INFO };
                bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                if (XR_SUCCEEDED(xrBeginSession(X.session, &bi))) X.session_running = 1;
                break;
            }
            case XR_SESSION_STATE_STOPPING:
                xrEndSession(X.session);
                X.session_running = 0;
                break;
            case XR_SESSION_STATE_EXITING:
            case XR_SESSION_STATE_LOSS_PENDING:
                return 0;
            default:
                break;
            }
        } else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
            return 0;
        } else if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            InterlockedIncrement(&s_recenter_n);
            LOG("view recentred (%u)", (unsigned)s_recenter_n);
        }
    }
    return 1;
}

static void quad_layer(XrCompositionLayerQuad *q, const Sc *c, XrEyeVisibility eye, double aspect)
{
    double dist = env_d("OT_XR_SCREEN_DIST", 2.5), width = env_d("OT_XR_SCREEN_WIDTH", 2.8);
    memset(q, 0, sizeof *q);
    q->type = XR_TYPE_COMPOSITION_LAYER_QUAD;
    q->space = X.local;
    q->eyeVisibility = eye;
    q->subImage.swapchain = c->handle;
    q->subImage.imageRect.extent.width = (int32_t)c->w;
    q->subImage.imageRect.extent.height = (int32_t)c->h;
    q->pose.orientation.w = 1.0f;
    q->pose.position.y = (float)env_d("OT_XR_SCREEN_Y", 0.0);
    q->pose.position.z = (float)-dist;
    q->size.width = (float)width;
    q->size.height = (float)(width / aspect);
}

static void frame(void)
{
    XrFrameWaitInfo wi = { XR_TYPE_FRAME_WAIT_INFO };
    XrFrameState fs = { XR_TYPE_FRAME_STATE };
    XrFrameBeginInfo bi = { XR_TYPE_FRAME_BEGIN_INFO };
    XrFrameEndInfo ei = { XR_TYPE_FRAME_END_INFO };
    XrCompositionLayerQuad quad[2];
    XrCompositionLayerProjection proj = { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
    XrCompositionLayerProjectionView pv[2];
    const XrCompositionLayerBaseHeader *layers[2];
    double aspect;
    int k;

    if (XR_FAILED(xrWaitFrame(X.session, &wi, &fs))) return;
    if (XR_FAILED(xrBeginFrame(X.session, &bi))) return;
    locate_views(&fs);
    if (fs.shouldRender) copy_latest_frame();

    ei.displayTime = fs.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = 0;
    ei.layers = layers;
    LOCK();
    aspect = s_aspect;
    UNLOCK();
    if (fs.shouldRender && X.show == 2 && X.sc[0].has_image && X.sc[1].has_image) {
        if (X.show_world) {
            for (k = 0; k < 2; k++) {
                const OtXrEyeView *e = &X.show_view[k];
                memset(&pv[k], 0, sizeof pv[k]);
                pv[k].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
                pv[k].pose.position.x = e->pos[0]; pv[k].pose.position.y = e->pos[1]; pv[k].pose.position.z = e->pos[2];
                pv[k].pose.orientation.x = e->rot[0]; pv[k].pose.orientation.y = e->rot[1];
                pv[k].pose.orientation.z = e->rot[2]; pv[k].pose.orientation.w = e->rot[3];
                pv[k].fov.angleLeft = e->fov[0]; pv[k].fov.angleRight = e->fov[1];
                pv[k].fov.angleUp = e->fov[2];   pv[k].fov.angleDown = e->fov[3];
                pv[k].subImage.swapchain = X.sc[k].handle;
                pv[k].subImage.imageRect.extent.width = (int32_t)X.sc[k].w;
                pv[k].subImage.imageRect.extent.height = (int32_t)X.sc[k].h;
            }
            proj.space = X.local;
            proj.viewCount = 2;
            proj.views = pv;
            layers[0] = (const XrCompositionLayerBaseHeader *)&proj;
            ei.layerCount = 1;
        } else {
            quad_layer(&quad[0], &X.sc[0], XR_EYE_VISIBILITY_LEFT, aspect);
            quad_layer(&quad[1], &X.sc[1], XR_EYE_VISIBILITY_RIGHT, aspect);
            layers[0] = (const XrCompositionLayerBaseHeader *)&quad[0];
            layers[1] = (const XrCompositionLayerBaseHeader *)&quad[1];
            ei.layerCount = 2;
        }
    } else if (fs.shouldRender && X.show >= 1 && X.sc[0].has_image) {
        quad_layer(&quad[0], &X.sc[0], XR_EYE_VISIBILITY_BOTH, aspect);
        layers[0] = (const XrCompositionLayerBaseHeader *)&quad[0];
        ei.layerCount = 1;
    }
    xrEndFrame(X.session, &ei);
}

static DWORD WINAPI xr_thread(LPVOID arg)
{
    (void)arg;
    if (!xr_create_instance() || !xr_create_session() || !blit_init()) {
        LOG("OpenXR unavailable: the game stays in its window only");
        InterlockedExchange(&s_running, 0);
        return 0;
    }
    LOG("OpenXR session created");
    for (;;) {
        if (!poll_events()) break;
        if (X.session_running) frame();
        else Sleep(20);
    }
    LOG("session ended: the game stays in its window only");
    InterlockedExchange(&s_running, 0);
    xslots_release();
    if (X.session) xrDestroySession(X.session);
    if (X.instance) xrDestroyInstance(X.instance);
    return 0;
}

#endif /* _WIN32 && OT_XR_PC */
