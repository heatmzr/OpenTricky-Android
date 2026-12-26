/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_xr.c -- Meta Quest: OpenXR session, the game's picture on a screen in
 * the headset, controllers in. See ot_xr.h.
 *
 * Threads:
 *   game GL thread   draws each finished frame into one of three frame slots
 *                    (its own textures), fences it, publishes it.
 *   XR thread        its own EGL context sharing the game's textures; runs
 *                    the OpenXR frame loop at the headset's rate, copies the
 *                    newest slot into the quad layer's swapchain, reads the
 *                    controllers (ot_vr_input.c) and applies rumble.
 *
 * Settings (environment, from "SSX Tricky env.txt" beside the game):
 *   OT_XR=0                  no OpenXR (a 2D window on the Quest's panel)
 *   OT_XR_REFRESH=auto       display rate to ask for (72, 80, 90, 120). auto:
 *                            120 when the headset offers it (each of the
 *                            game's 60 frames shown exactly twice: no judder),
 *                            else 72 (one frame in five shown twice). The
 *                            game itself always runs and draws at 60.
 *   OT_XR_SCREEN_DIST=2.5    metres from the player
 *   OT_XR_SCREEN_WIDTH=2.8   metres
 *   OT_XR_SCREEN_Y=0.0       metres above eye height at the last recentre
 *   OT_VR_PAUSE_ON_FOCUS_LOSS=1  press Start once when the session loses focus
 *   OT_XR_MODE=screen        screen | screen3d | chase | pov (ot_xr.h; the game's
 *                            side is port/src/vr_stereo.c). Both sticks held 1 s:
 *                            the next mode.
 *   OT_XR_PREDICT=1          eyes for the game located this many refreshes ahead
 */
#if defined(__ANDROID__)
#include "ot_xr.h"
#include "ot_vr_input.h"
#include "../ot_racemenu.h"
#include "../vr_stereo.h"
#include "ot_dome_warp.h"
#include "ot_vr_aim.h"
#include "ot_vr_point.h"
#include "ot_vr_pads.h"
#include "ot_vr_pads_art.h"
#include "../android/ot_tapmenu.h"
#include "../aspect.h"
#include "../hud_anchor.h"
#include "../ot_guide_pages.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <jni.h>
#include <pthread.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <android/log.h>
#include <SDL.h>
#include <SDL_system.h>

#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#define LOG(...) do { fprintf(stderr, "[XR] " __VA_ARGS__); fputc('\n', stderr); \
                      __android_log_print(ANDROID_LOG_INFO, "OpenTrickyXR", __VA_ARGS__); } while (0)

#define NSLOT 6                         /* two eyes, double-buffered, plus the ones being read */

/* ── shared between the game thread and the XR thread ─────────────── */
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static volatile int s_running;          /* XR thread alive and the session usable */
static int      s_started;
static int      s_slot_latest = -1;     /* newest published slot */
static int      s_slot_reading[2] = { -1, -1 };   /* slots the XR thread is copying */
static int      s_slot_writing = -1;
static int      s_eye_latest[2] = { -1, -1 };     /* newest slot of each eye */
static int      s_pair_slot[2] = { -1, -1 };      /* the newest complete pair: left, then its right */
static int      s_slot_eye[NSLOT];      /* -1 plain picture, 0 left, 1 right */
static int      s_slot_world[NSLOT];
static unsigned s_slot_pair[NSLOT], s_slot_seq[NSLOT];
static OtXrEyeView s_slot_view[NSLOT][2];
static struct { int eye, world; unsigned pair; OtXrEyeView v[2]; } s_tag = { -1, 0, 0 };
static OtXrEyeView s_views[2];          /* newest located eyes (XR thread) */
static int      s_views_ok;
static volatile int s_mode = -1;        /* OT_XR_MODE_*, -1 = not read yet */
static GLuint   s_slot_tex[NSLOT], s_slot_fbo[NSLOT];
static GLsync   s_slot_ready[NSLOT];    /* producer -> XR */
static GLsync   s_slot_free[NSLOT];     /* XR -> producer: copy done */
static unsigned s_slot_w, s_slot_h;
static double   s_aspect = 4.0 / 3.0;
static unsigned s_frame_seq;            /* bumped per publish */

static OtXrPad  s_pad;
static int      s_pad_active;
/* A pause asked for when focus went (headset off, system menu): handed to the
 * game as Start on its own next pad reads, so it lands even when the XR frame
 * loop stopped, or the game thread was frozen while the headset was off. */
static int      s_pause_req, s_pause_polls;
static uint32_t s_pause_t0;
static uint16_t s_rumble_l, s_rumble_r;
static pthread_mutex_t s_tap_mx = PTHREAD_MUTEX_INITIALIZER;
static int point_on(void);              /* OT_VR_POINT: the menu pointer */

/* ── EGL ──────────────────────────────────────────────────────────── */
static EGLDisplay s_dpy = EGL_NO_DISPLAY;
static EGLConfig  s_cfg;
static EGLContext s_game_ctx = EGL_NO_CONTEXT, s_xr_ctx = EGL_NO_CONTEXT;
static EGLSurface s_xr_surf = EGL_NO_SURFACE;

/* ── Android ──────────────────────────────────────────────────────── */
static JavaVM  *s_vm;
static jobject  s_activity;

static double env_d(const char *n, double def)
{
    const char *e = getenv(n);
    return (e && *e) ? atof(e) : def;
}

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

/* ================================================================
 * Game thread
 * ================================================================ */
static void *xr_thread(void *arg);

int ot_xr_start(void)
{
    EGLint cfg_id = 0, n = 0;
    EGLint attr[] = { EGL_CONFIG_ID, 0, EGL_NONE };
    EGLint ctx_attr[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE };
    JNIEnv *env;
    pthread_t th;
    const char *e = getenv("OT_XR");

    if (s_started) return s_running;
    s_started = 1;
    if (e && e[0] == '0') { LOG("OT_XR=0: no OpenXR, window only"); return 0; }

    s_dpy = eglGetCurrentDisplay();
    s_game_ctx = eglGetCurrentContext();
    if (s_dpy == EGL_NO_DISPLAY || s_game_ctx == EGL_NO_CONTEXT) { LOG("no current EGL context"); return 0; }
    eglQueryContext(s_dpy, s_game_ctx, EGL_CONFIG_ID, &cfg_id);
    attr[1] = cfg_id;
    if (!eglChooseConfig(s_dpy, attr, &s_cfg, 1, &n) || n < 1) { LOG("EGL config %d not found", cfg_id); return 0; }
    s_xr_ctx = eglCreateContext(s_dpy, s_cfg, s_game_ctx, ctx_attr);
    if (s_xr_ctx == EGL_NO_CONTEXT) { LOG("shared EGL context failed: 0x%x", eglGetError()); return 0; }
    {   /* a 16x16 pbuffer only where the driver has no surfaceless contexts */
        const char *exts = eglQueryString(s_dpy, EGL_EXTENSIONS);
        if (!exts || !strstr(exts, "EGL_KHR_surfaceless_context")) {
            EGLint pb[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
            s_xr_surf = eglCreatePbufferSurface(s_dpy, s_cfg, pb);
        }
    }

    env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    if (!env) { LOG("no JNI environment"); return 0; }
    (*env)->GetJavaVM(env, &s_vm);
    {
        jobject act = (jobject)SDL_AndroidGetActivity();
        if (!act) { LOG("no activity"); return 0; }
        s_activity = (*env)->NewGlobalRef(env, act);
        (*env)->DeleteLocalRef(env, act);
    }

    s_running = 1;                      /* until the thread says otherwise */
    if (pthread_create(&th, NULL, xr_thread, NULL) != 0) { s_running = 0; return 0; }
    pthread_detach(th);
    return 1;
}

int ot_xr_active(void) { return s_running; }

static void slots_release(void)
{
    int i;
    for (i = 0; i < NSLOT; i++) {
        if (s_slot_fbo[i]) glDeleteFramebuffers(1, &s_slot_fbo[i]);
        if (s_slot_tex[i]) glDeleteTextures(1, &s_slot_tex[i]);
        s_slot_fbo[i] = s_slot_tex[i] = 0;
    }
}

static int slots_create(unsigned w, unsigned h)
{
    int i;
    for (i = 0; i < NSLOT; i++) {
        glGenTextures(1, &s_slot_tex[i]);
        glBindTexture(GL_TEXTURE_2D, s_slot_tex[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, (GLsizei)w, (GLsizei)h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1, &s_slot_fbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, s_slot_fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_slot_tex[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            LOG("frame slot %d incomplete", i);
            slots_release();
            return 0;
        }
    }
    s_slot_w = w;
    s_slot_h = h;
    return 1;
}

int ot_xr_begin_present(unsigned want_w, unsigned want_h, unsigned *fbo, unsigned *w, unsigned *h)
{
    int i, pick = -1;
    if (!s_running) return 0;
    pthread_mutex_lock(&s_mx);
    if (!s_slot_tex[0] || s_slot_w != want_w || s_slot_h != want_h) {
        /* a new size: wait until the XR thread is not reading any slot */
        if (s_slot_reading[0] >= 0 || s_slot_reading[1] >= 0) { pthread_mutex_unlock(&s_mx); return 0; }
        for (i = 0; i < NSLOT; i++) {
            if (s_slot_ready[i]) { glDeleteSync(s_slot_ready[i]); s_slot_ready[i] = 0; }
            if (s_slot_free[i])  { glDeleteSync(s_slot_free[i]);  s_slot_free[i] = 0; }
        }
        slots_release();
        s_slot_latest = s_eye_latest[0] = s_eye_latest[1] = -1;
        s_pair_slot[0] = s_pair_slot[1] = -1;
        if (!slots_create(want_w, want_h)) { pthread_mutex_unlock(&s_mx); return 0; }
    }
    for (i = 0; i < NSLOT; i++)
        if (i != s_slot_latest && i != s_eye_latest[0] && i != s_eye_latest[1] &&
            i != s_pair_slot[0] && i != s_pair_slot[1] &&
            i != s_slot_reading[0] && i != s_slot_reading[1]) { pick = i; break; }
    if (pick < 0) { pthread_mutex_unlock(&s_mx); return 0; }
    s_slot_writing = pick;
    if (s_slot_free[pick]) {            /* the XR thread's last read of it is done on the GPU */
        glWaitSync(s_slot_free[pick], 0, GL_TIMEOUT_IGNORED);
        glDeleteSync(s_slot_free[pick]);
        s_slot_free[pick] = 0;
    }
    pthread_mutex_unlock(&s_mx);
    *fbo = s_slot_fbo[pick];
    *w = s_slot_w;
    *h = s_slot_h;
    return 1;
}

void ot_xr_end_present(double aspect)
{
    GLsync f = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    int shown;
    glFlush();                          /* the fence must reach the GPU for the other context */
    pthread_mutex_lock(&s_mx);
    shown = s_tag.eye != 1;             /* a plain picture, or a pair's first */
    if (s_slot_writing >= 0) {
        int i = s_slot_writing;
        if (s_slot_ready[i]) glDeleteSync(s_slot_ready[i]);
        s_slot_ready[i] = f;
        s_slot_latest = i;
        s_slot_writing = -1;
        s_aspect = aspect > 0.1 ? aspect : 4.0 / 3.0;
        s_slot_seq[i] = ++s_frame_seq;
        s_slot_eye[i] = s_tag.eye;
        s_slot_world[i] = s_tag.world;
        s_slot_pair[i] = s_tag.pair;
        memcpy(s_slot_view[i], s_tag.v, sizeof s_tag.v);
        if (s_tag.eye == 0 || s_tag.eye == 1) s_eye_latest[s_tag.eye] = i;
        if (s_tag.eye == 1 && s_eye_latest[0] >= 0 && s_slot_pair[s_eye_latest[0]] == s_tag.pair &&
            s_slot_world[s_eye_latest[0]] == s_tag.world) {
            s_pair_slot[0] = s_eye_latest[0];
            s_pair_slot[1] = i;
        }
    } else {
        glDeleteSync(f);
    }
    s_tag.eye = -1;                     /* one present per tag */
    s_tag.world = 0;
    pthread_mutex_unlock(&s_mx);
    if (shown && point_on()) {          /* the menu reader counts the game's frames */
        pthread_mutex_lock(&s_tap_mx);
        ot_tapmenu_frame();
        pthread_mutex_unlock(&s_tap_mx);
    }
}

void ot_xr_tag(int eye, int world, unsigned pair, const OtXrEyeView v[2])
{
    pthread_mutex_lock(&s_mx);
    s_tag.eye = eye;
    s_tag.world = world;
    s_tag.pair = pair;
    if (v) memcpy(s_tag.v, v, sizeof s_tag.v); else memset(s_tag.v, 0, sizeof s_tag.v);
    pthread_mutex_unlock(&s_mx);
}

int ot_xr_current_tag(int *eye, int *world, OtXrEyeView *v)
{
    int ok;
    pthread_mutex_lock(&s_mx);
    ok = s_tag.eye == 0 || s_tag.eye == 1;
    if (ok) { *eye = s_tag.eye; *world = s_tag.world; *v = s_tag.v[s_tag.eye]; }
    pthread_mutex_unlock(&s_mx);
    return ok;
}

int ot_xr_views(OtXrEyeView v[2])
{
    int ok;
    pthread_mutex_lock(&s_mx);
    ok = s_running && s_views_ok;
    if (ok) memcpy(v, s_views, sizeof s_views);
    pthread_mutex_unlock(&s_mx);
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
        int m = OT_XR_MODE_SCREEN, i;    /* no line: the flat screen */
        if (e && *e) for (i = 0; i < OT_XR_MODE_COUNT; i++) if (!strcasecmp(e, k_mode_name[i])) m = i;
        s_mode = m;
        LOG("view mode %s (OT_XR_MODE; Menu held: the picker; both sticks held 1 s: next mode)", k_mode_name[m]);
    }
    return s_mode;
}

void ot_xr_set_mode(int mode)
{
    if (mode < 0 || mode >= OT_XR_MODE_COUNT) mode = OT_XR_MODE_SCREEN;
    s_mode = mode;
    LOG("view mode %s", k_mode_name[mode]);
}

/* ── the controls guide (OT_VR_GUIDE=1, off by default) ───────────────
 * The shared pages and hint lines (../ot_guide_pages.c). The pages come up
 * once, at the mode select, after 20 steady frames there: A next page, B
 * skip; both kept from the game while a page is up and until let go. A
 * "vr_guide_seen" file beside the game stops them coming back. The hint
 * line (the screen's own missing prompt) shows whenever no page is up.
 * Read on the game's thread here, drawn on the XR thread (guide_draw). */
const char *ot_android_base(void);
static int  s_gd_on = -1, s_gd_page = -1, s_gd_settle, s_gd_seen, s_gd_block, s_gd_prev;
static char s_gd_hint[64];

static void guide_seen_path(char *p, size_t n) { snprintf(p, n, "%s/vr_guide_seen", ot_android_base()); }

static void guide_pad(OtXrPad *pad)
{   /* the game's thread, s_mx held */
    const uint16_t A = 0x1000, B = 0x2000;          /* XINPUT_GAMEPAD_A / _B */
    uint16_t now = pad->buttons & (A | B), edge = (uint16_t)(now & ~s_gd_prev);
    const char *h;
    if (s_gd_on < 0) {
        char path[1100];
        FILE *f;
        s_gd_on = env_d("OT_VR_GUIDE", 0.0) != 0.0;
        guide_seen_path(path, sizeof path);
        if ((f = fopen(path, "rb")) != NULL) { s_gd_seen = 1; fclose(f); }
        if (s_gd_on) LOG("controls guide on (OT_VR_GUIDE), pages %s", s_gd_seen ? "already seen" : "at the mode select");
    }
    if (!s_gd_on) return;
    s_gd_prev = now;
    if (s_gd_page < 0 && !s_gd_seen) {
        if (ot_guide_fe_page() == OTG_VT_SELECT_MODE) { if (s_gd_settle < 20) s_gd_settle++; }
        else s_gd_settle = 0;
        if (s_gd_settle >= 20) { s_gd_page = 0; s_gd_block = 1; edge = 0; LOG("controls guide: page 1"); }
    }
    if (s_gd_page >= 0) {
        int done = 0;
        if (edge & B) done = 1;
        else if ((edge & A) && ++s_gd_page >= ot_guide_page_count()) done = 1;
        if (done) {
            char path[1100];
            FILE *f;
            s_gd_page = -1; s_gd_seen = 1;
            guide_seen_path(path, sizeof path);
            if ((f = fopen(path, "wb")) != NULL) { fputs("1\n", f); fclose(f); }
            LOG("controls guide: done");
        }
        s_gd_block = 1;
    }
    if (s_gd_block) {
        if (!now && s_gd_page < 0) s_gd_block = 0;
        pad->buttons &= (uint16_t)~(A | B);
    }
    h = s_gd_page < 0 ? ot_guide_hint("A") : NULL;
    snprintf(s_gd_hint, sizeof s_gd_hint, "%s", h ? h : "");
}

int ot_xr_get_pad(OtXrPad *pad)
{
    int on;
    pthread_mutex_lock(&s_mx);
    on = s_running && s_pad_active;
    if (on) *pad = s_pad; else memset(pad, 0, sizeof *pad);
    if (on) guide_pad(pad);
    if (s_running && s_pause_req) {
        /* Start alone, held for 3+ reads and 100+ ms of the game's own time,
         * then let go: one press, one pause */
        uint32_t t = now_ms();
        if (s_pause_polls++ == 0) s_pause_t0 = t;
        if (s_pause_polls > 3 && t - s_pause_t0 >= 100) {
            s_pause_req = 0;
        } else {
            memset(pad, 0, sizeof *pad);
            pad->buttons = 0x0010;          /* XINPUT_GAMEPAD_START */
            pad->pause = 1;                 /* not a Touch press: the pad in use stays (ot_pad.c) */
            on = 1;
        }
    }
    pthread_mutex_unlock(&s_mx);
    return on;
}

/* ── pointing at the menus (OT_VR_POINT=1, off by default) ─────────────
 * The XR thread finds where each aim meets the
 * menu screen (point_layers, below) and draws the beam; the game's thread
 * decides here, at its pad reads, whether the pointer or the stick has the
 * menu (ot_vr_point.h) and hands places and pulls to the menu reader
 * (../android/ot_tapmenu.h). s_tap_mx: the reader's one lock, taken before
 * s_mx, never inside it. */
static OtVrPoint s_vp;
static struct {
    OtVrPointHand hand[2];              /* from the XR thread; trigger unused */
    int picker;                         /* the view picker is up */
    int show, which, on_item;           /* to the XR thread: the beam */
    int idle;                           /* the beam only waits: thinner */
    int bt;                             /* a Bluetooth pad is in charge */
} s_pt;                                 /* under s_mx */

static int point_on(void)
{
    static volatile int on = -1;
    if (on < 0) {
        const char *e = getenv("OT_VR_POINT");
        on = e && *e && strcmp(e, "0") != 0;
        if (on) LOG("menu pointer on (OT_VR_POINT=%s)", e);
    }
    return on;
}

void ot_xr_point_pad(int pad_in_charge, OtXrPad *p)
{
    OtVrPointIn in;
    OtVrPointOut o;
    int can, item = 0;
    if (!s_running) return;
    if (ot_vr_pads_on()) {
        pthread_mutex_lock(&s_mx);
        s_pt.bt = pad_in_charge;
        pthread_mutex_unlock(&s_mx);
    }
    if (!point_on()) return;
    memset(&in, 0, sizeof in);
    in.idle_beam = ot_vr_pads_on();
    pthread_mutex_lock(&s_tap_mx);
    can = ot_tapmenu_can_point();
    pthread_mutex_lock(&s_mx);
    in.hand[0] = s_pt.hand[0];
    in.hand[1] = s_pt.hand[1];
    in.blocked = !can || s_pt.picker || s_gd_page >= 0;
    pthread_mutex_unlock(&s_mx);
    in.now_ms = now_ms();
    in.pad_in_charge = pad_in_charge;
    if (!pad_in_charge) {
        in.buttons = p->buttons;
        in.lx = p->lx; in.ly = p->ly; in.rx = p->rx; in.ry = p->ry;
        in.hand[0].trigger = p->lt;
        in.hand[1].trigger = p->rt;
    }
    ot_vr_point_step(&s_vp, &in, &o);
    if (o.cancel) ot_tapmenu_cancel();
    if (o.event) ot_tapmenu_point(o.ev_x, o.ev_y, o.event);
    if (o.show || o.idle) item = ot_tapmenu_on_item_at(in.hand[o.hand].mx, in.hand[o.hand].my);
    if (!pad_in_charge) {
        if (o.mask[0]) p->lt = 0;
        if (o.mask[1]) p->rt = 0;
        p->buttons |= ot_tapmenu_pad(in.now_ms);
    }
    pthread_mutex_unlock(&s_tap_mx);
    pthread_mutex_lock(&s_mx);
    if (s_pt.show != o.show) LOG("menu pointer %s", o.show ? (o.hand ? "shown, right hand" : "shown, left hand") : "hidden");
    s_pt.idle = o.idle;
    s_pt.show = o.show; s_pt.which = o.hand; s_pt.on_item = item;
    pthread_mutex_unlock(&s_mx);
}

void ot_xr_rumble(uint16_t left, uint16_t right)
{
    pthread_mutex_lock(&s_mx);
    s_rumble_l = left;
    s_rumble_r = right;
    pthread_mutex_unlock(&s_mx);
}

/* ================================================================
 * XR thread
 * ================================================================ */
typedef struct Sc {
    XrSwapchain handle;
    uint32_t   w, h, count;
    XrSwapchainImageOpenGLESKHR *images;
    GLuint    *fbo;
    int        has_image;               /* a picture was released into it at least once */
    float      warp_h;                  /* its picture went through the dome warp, for the game angle H (radians); 0 = plain */
} Sc;

typedef struct Xr {
    XrInstance instance;
    XrSystemId system;
    XrSession  session;
    XrSpace    local;
    XrSpace    view;                    /* follows the head: the view-mode picker */
    unsigned   pick_seq_seen;
    XrSessionState state;
    int        session_running, focused;
    Sc         sc[2];                   /* left (and the plain picture), right */
    int64_t    sc_format;
    int        sc_srgb;
    unsigned   copied_seq;              /* newest present shown */
    unsigned   pair_seq;                /* the right eye's s_slot_seq of the pair shown */
    int        show;                    /* 0 nothing, 1 plain picture, 2 a pair */
    int        show_world;              /* the pair is in the scene */
    OtXrEyeView show_view[2];           /* the eyes the pair was drawn for */
    /* input */
    XrActionSet set;
    XrAction   a_stick, a_click, a_grip, a_trigger, a_a, a_b, a_x, a_y, a_menu, a_haptic, a_pose, a_aim;
    XrSpace    aim_space[2];            /* aim poses, for the menu pointer (OT_VR_POINT) */
    XrSpace    hand_space[2];           /* grip poses, for the motion controls (ot_vr_input.h) */
    unsigned   tick_seen;               /* the adapter's motion buzz requests done */
    XrPath     hand[2];
    OtVrAdapter adapter;
    unsigned   mode_cycles_seen;
    int        had_focus;
    volatile int in_race;               /* a race on screen (vrs_in_race), for the wide screen's crop */
    uint16_t   rumble_on[2];
    int        held[2];                 /* bits 1 << OT_VPA_*: controls held, for the shown controllers */
    /* blit */
    GLuint     prog, vao;
    GLint      u_srgb, u_vig, u_tf;
} Xr;

static Xr X;

#define XR_CHECK(call) do { XrResult _r = (call); if (XR_FAILED(_r)) { \
    LOG("%s failed: %d", #call, (int)_r); return 0; } } while (0)

static XrPath path(const char *s)
{
    XrPath p = XR_NULL_PATH;
    xrStringToPath(X.instance, s, &p);
    return p;
}

static int ext_available(const XrExtensionProperties *ext, uint32_t n, const char *name)
{
    uint32_t i;
    for (i = 0; i < n; i++) if (!strcmp(ext[i].extensionName, name)) return 1;
    return 0;
}

static int s_has_perf;                  /* XR_EXT_performance_settings */
static int s_has_cyl;                   /* XR_KHR_composition_layer_cylinder: the wide screen curved */

static int xr_create_instance(int *has_refresh, int *has_touch_plus)
{
    PFN_xrInitializeLoaderKHR init_loader = NULL;
    XrLoaderInitInfoAndroidKHR li = { XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR };
    XrExtensionProperties *props;
    uint32_t n = 0, i;
    const char *want[8];
    uint32_t nwant = 0;
    XrInstanceCreateInfoAndroidKHR ai = { XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR };
    XrInstanceCreateInfo ci = { XR_TYPE_INSTANCE_CREATE_INFO };

    xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", (PFN_xrVoidFunction *)&init_loader);
    if (init_loader) {
        li.applicationVM = s_vm;
        li.applicationContext = s_activity;
        init_loader((const XrLoaderInitInfoBaseHeaderKHR *)&li);
    }
    XR_CHECK(xrEnumerateInstanceExtensionProperties(NULL, 0, &n, NULL));
    props = (XrExtensionProperties *)calloc(n ? n : 1, sizeof *props);
    for (i = 0; i < n; i++) props[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    xrEnumerateInstanceExtensionProperties(NULL, n, &n, props);
    if (!ext_available(props, n, XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME)) {
        LOG("runtime has no %s", XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME);
        free(props);
        return 0;
    }
    want[nwant++] = XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME;
    want[nwant++] = XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME;
    *has_refresh = ext_available(props, n, XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
    if (*has_refresh) want[nwant++] = XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME;
    *has_touch_plus = ext_available(props, n, XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME);
    if (*has_touch_plus) want[nwant++] = XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME;
    s_has_perf = ext_available(props, n, XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
    if (s_has_perf) want[nwant++] = XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME;
    s_has_cyl = ext_available(props, n, XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME);
    if (s_has_cyl) want[nwant++] = XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME;
    free(props);

    ai.applicationVM = s_vm;
    ai.applicationActivity = s_activity;
    ci.next = &ai;
    strcpy(ci.applicationInfo.applicationName, "OpenTricky Quest");
    ci.applicationInfo.applicationVersion = 1;
    strcpy(ci.applicationInfo.engineName, "xboxrecomp");
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 34);
    ci.enabledExtensionCount = nwant;
    ci.enabledExtensionNames = want;
    XR_CHECK(xrCreateInstance(&ci, &X.instance));
    {
        XrSystemGetInfo si = { XR_TYPE_SYSTEM_GET_INFO };
        si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XR_CHECK(xrGetSystem(X.instance, &si, &X.system));
    }
    return 1;
}

static int xr_create_actions(int has_touch_plus)
{
    XrActionSetCreateInfo sci = { XR_TYPE_ACTION_SET_CREATE_INFO };
    XrPath both[2];
    strcpy(sci.actionSetName, "gameplay");
    strcpy(sci.localizedActionSetName, "Gameplay");
    XR_CHECK(xrCreateActionSet(X.instance, &sci, &X.set));
    X.hand[0] = path("/user/hand/left");
    X.hand[1] = path("/user/hand/right");
    both[0] = X.hand[0];
    both[1] = X.hand[1];

#define MK(var, name, loc, type, nsub) do { \
        XrActionCreateInfo aci = { XR_TYPE_ACTION_CREATE_INFO }; \
        strcpy(aci.actionName, name); strcpy(aci.localizedActionName, loc); \
        aci.actionType = type; aci.countSubactionPaths = nsub; aci.subactionPaths = nsub ? both : NULL; \
        XR_CHECK(xrCreateAction(X.set, &aci, &var)); } while (0)
    MK(X.a_stick,   "stick",   "Thumbstick",       XR_ACTION_TYPE_VECTOR2F_INPUT, 2);
    MK(X.a_click,   "click",   "Thumbstick press", XR_ACTION_TYPE_BOOLEAN_INPUT, 2);
    MK(X.a_grip,    "grip",    "Grip",             XR_ACTION_TYPE_FLOAT_INPUT, 2);
    MK(X.a_trigger, "trigger", "Index trigger",    XR_ACTION_TYPE_FLOAT_INPUT, 2);
    MK(X.a_a,       "a",       "A",                XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    MK(X.a_b,       "b",       "B",                XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    MK(X.a_x,       "x",       "X",                XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    MK(X.a_y,       "y",       "Y",                XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    MK(X.a_menu,    "menu",    "Menu",             XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    MK(X.a_haptic,  "haptic",  "Vibration",        XR_ACTION_TYPE_VIBRATION_OUTPUT, 2);
    MK(X.a_pose,    "grip_pose", "Hand pose",       XR_ACTION_TYPE_POSE_INPUT, 2);
    if (point_on() || ot_vr_pads_on()) MK(X.a_aim, "aim_pose", "Pointing", XR_ACTION_TYPE_POSE_INPUT, 2);
#undef MK

    {
        /* the same components on Touch (Quest 2) and Touch Plus (Quest 3) */
        const char *profiles[3] = {
            "/interaction_profiles/oculus/touch_controller",
            has_touch_plus ? "/interaction_profiles/meta/touch_controller_plus" : NULL,
            "/interaction_profiles/meta/touch_plus_controller",   /* the OpenXR 1.1 name */
        };
        XrActionSuggestedBinding b[] = {
            { X.a_stick,   path("/user/hand/left/input/thumbstick") },
            { X.a_stick,   path("/user/hand/right/input/thumbstick") },
            { X.a_click,   path("/user/hand/left/input/thumbstick/click") },
            { X.a_click,   path("/user/hand/right/input/thumbstick/click") },
            { X.a_grip,    path("/user/hand/left/input/squeeze/value") },
            { X.a_grip,    path("/user/hand/right/input/squeeze/value") },
            { X.a_trigger, path("/user/hand/left/input/trigger/value") },
            { X.a_trigger, path("/user/hand/right/input/trigger/value") },
            { X.a_a,       path("/user/hand/right/input/a/click") },
            { X.a_b,       path("/user/hand/right/input/b/click") },
            { X.a_x,       path("/user/hand/left/input/x/click") },
            { X.a_y,       path("/user/hand/left/input/y/click") },
            { X.a_menu,    path("/user/hand/left/input/menu/click") },
            { X.a_haptic,  path("/user/hand/left/output/haptic") },
            { X.a_haptic,  path("/user/hand/right/output/haptic") },
            { X.a_pose,    path("/user/hand/left/input/grip/pose") },
            { X.a_pose,    path("/user/hand/right/input/grip/pose") },
            { X.a_aim,     path("/user/hand/left/input/aim/pose") },      /* these two last: only with the pointer or the shown controllers */
            { X.a_aim,     path("/user/hand/right/input/aim/pose") },
        };
        int k, ok = 0;
        for (k = 0; k < 3; k++) {
            XrInteractionProfileSuggestedBinding sb = { XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING };
            XrResult r;
            if (!profiles[k]) continue;
            sb.interactionProfile = path(profiles[k]);
            if (sb.interactionProfile == XR_NULL_PATH) continue;
            sb.countSuggestedBindings = (uint32_t)(sizeof b / sizeof b[0]) - (point_on() || ot_vr_pads_on() ? 0u : 2u);
            sb.suggestedBindings = b;
            r = xrSuggestInteractionProfileBindings(X.instance, &sb);
            LOG("bindings for %s: %d", profiles[k], (int)r);
            if (XR_SUCCEEDED(r)) ok = 1;
        }
        if (!ok) return 0;
    }
    {
        XrSessionActionSetsAttachInfo at = { XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO };
        at.countActionSets = 1;
        at.actionSets = &X.set;
        XR_CHECK(xrAttachSessionActionSets(X.session, &at));
    }
    {
        int k;
        for (k = 0; k < 2; k++) {
            XrActionSpaceCreateInfo ac = { XR_TYPE_ACTION_SPACE_CREATE_INFO };
            ac.action = X.a_pose;
            ac.subactionPath = X.hand[k];
            ac.poseInActionSpace.orientation.w = 1.0f;
            if (XR_FAILED(xrCreateActionSpace(X.session, &ac, &X.hand_space[k]))) X.hand_space[k] = XR_NULL_HANDLE;
            if (!point_on() && !ot_vr_pads_on()) continue;
            ac.action = X.a_aim;
            if (XR_FAILED(xrCreateActionSpace(X.session, &ac, &X.aim_space[k]))) X.aim_space[k] = XR_NULL_HANDLE;
        }
    }
    return 1;
}

static int xr_create_session(int has_refresh)
{
    PFN_xrGetOpenGLESGraphicsRequirementsKHR req_fn = NULL;
    XrGraphicsRequirementsOpenGLESKHR req = { XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR };
    XrGraphicsBindingOpenGLESAndroidKHR gb = { XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR };
    XrSessionCreateInfo sci = { XR_TYPE_SESSION_CREATE_INFO };
    XrReferenceSpaceCreateInfo rs = { XR_TYPE_REFERENCE_SPACE_CREATE_INFO };

    /* required before xrCreateSession */
    XR_CHECK(xrGetInstanceProcAddr(X.instance, "xrGetOpenGLESGraphicsRequirementsKHR",
                                   (PFN_xrVoidFunction *)&req_fn));
    XR_CHECK(req_fn(X.instance, X.system, &req));
    gb.display = s_dpy;
    gb.config = s_cfg;
    gb.context = s_xr_ctx;
    sci.next = &gb;
    sci.systemId = X.system;
    XR_CHECK(xrCreateSession(X.instance, &sci, &X.session));

    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    rs.poseInReferenceSpace.orientation.w = 1.0f;
    XR_CHECK(xrCreateReferenceSpace(X.session, &rs, &X.local));
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    XR_CHECK(xrCreateReferenceSpace(X.session, &rs, &X.view));

    if (has_refresh) {
        PFN_xrRequestDisplayRefreshRateFB req_rate = NULL;
        PFN_xrEnumerateDisplayRefreshRatesFB enum_rates = NULL;
        float rates[16], hz = (float)env_d("OT_XR_REFRESH", 0.0);   /* 0: auto ("auto" reads as 0) */
        uint32_t nr = 0, i;
        if (XR_SUCCEEDED(xrGetInstanceProcAddr(X.instance, "xrEnumerateDisplayRefreshRatesFB",
                                               (PFN_xrVoidFunction *)&enum_rates)) && enum_rates &&
            XR_SUCCEEDED(enum_rates(X.session, 16, &nr, rates))) {
            for (i = 0; i < nr; i++) LOG("display offers %.0f Hz", rates[i]);
        }
        if (hz <= 0.0f) {
            /* A whole multiple of the game's 60: every game frame stays on the
             * virtual screen for the same time. 60 itself flickers in a headset. */
            hz = 72.0f;
            for (i = 0; i < nr; i++)
                if (rates[i] > 119.5f && rates[i] < 120.5f) hz = rates[i];
        }
        if (XR_SUCCEEDED(xrGetInstanceProcAddr(X.instance, "xrRequestDisplayRefreshRateFB",
                                               (PFN_xrVoidFunction *)&req_rate)) && req_rate)
            LOG("refresh %.0f Hz: %d", hz, (int)req_rate(X.session, hz));
    }
    if (s_has_perf) {
        /* The translated game is CPU-heavy (three busy threads): sustained
         * high clocks, not the power-saving default (OT_XR_PERF=0: leave it). */
        PFN_xrPerfSettingsSetPerformanceLevelEXT set_level = NULL;
        const char *e = getenv("OT_XR_PERF");
        if (!(e && e[0] == '0') &&
            XR_SUCCEEDED(xrGetInstanceProcAddr(X.instance, "xrPerfSettingsSetPerformanceLevelEXT",
                                               (PFN_xrVoidFunction *)&set_level)) && set_level) {
            LOG("performance level CPU %d, GPU %d",
                (int)set_level(X.session, XR_PERF_SETTINGS_DOMAIN_CPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT),
                (int)set_level(X.session, XR_PERF_SETTINGS_DOMAIN_GPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT));
        }
    }
    return 1;
}

static int choose_format(void)
{
    int64_t *fmts;
    uint32_t n = 0, i;
    if (X.sc_format) return 1;
    /* count first: the Quest offers many formats, and a short array gets none */
    xrEnumerateSwapchainFormats(X.session, 0, &n, NULL);
    fmts = (int64_t *)calloc(n ? n : 1, sizeof *fmts);
    if (!fmts || XR_FAILED(xrEnumerateSwapchainFormats(X.session, n, &n, fmts))) n = 0;
    LOG("swapchain formats offered: %u", n);
    for (i = 0; i < n; i++) if (fmts[i] == GL_SRGB8_ALPHA8) { X.sc_format = GL_SRGB8_ALPHA8; X.sc_srgb = 1; }
    if (!X.sc_format) for (i = 0; i < n; i++) if (fmts[i] == GL_RGBA8) { X.sc_format = GL_RGBA8; X.sc_srgb = 0; }
    if (!X.sc_format && n) { X.sc_format = fmts[0]; X.sc_srgb = 0; }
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
    ci.width = w;
    ci.height = h;
    ci.faceCount = 1;
    ci.arraySize = 1;
    ci.mipCount = 1;
    XR_CHECK(xrCreateSwapchain(X.session, &ci, &c->handle));
    XR_CHECK(xrEnumerateSwapchainImages(c->handle, 0, &c->count, NULL));
    c->images = (XrSwapchainImageOpenGLESKHR *)calloc(c->count, sizeof *c->images);
    c->fbo = (GLuint *)calloc(c->count, sizeof *c->fbo);
    for (i = 0; i < c->count; i++) c->images[i].type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
    XR_CHECK(xrEnumerateSwapchainImages(c->handle, c->count, &c->count,
                                        (XrSwapchainImageBaseHeader *)c->images));
    glGenFramebuffers((GLsizei)c->count, c->fbo);
    for (i = 0; i < c->count; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, c->fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->images[i].image, 0);
    }
    c->w = w;
    c->h = h;
    c->has_image = 0;
    LOG("swapchain %d: %ux%u, format 0x%llx (%s), %u images", (int)(c - X.sc), w, h,
        (unsigned long long)X.sc_format, X.sc_srgb ? "sRGB" : "linear", c->count);
    return 1;
}

static void xr_destroy_swapchain(Sc *c)
{
    if (c->fbo) { glDeleteFramebuffers((GLsizei)c->count, c->fbo); free(c->fbo); c->fbo = NULL; }
    free(c->images);
    c->images = NULL;
    if (c->handle) xrDestroySwapchain(c->handle);
    c->handle = XR_NULL_HANDLE;
    c->w = c->h = 0;
    c->has_image = 0;
}

/* The game's picture holds sRGB-encoded values. Into an sRGB swapchain they
 * are decoded first, so the hardware's encode on write gives them back. */
static const char *k_vs =
    "#version 300 es\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "    uv = p;\n"
    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";
static const char *k_fs =
    "#version 300 es\n"
    "precision mediump float;\n"
    "in vec2 uv;\n"
    "uniform sampler2D t;\n"
    "uniform int srgb;\n"
    "uniform float vig;\n"     /* comfort vignette, 0 none */
    "uniform vec4 tf;\n"       /* the eye's tangents: left, right, up, down */
    "out vec4 o;\n"
    "void main() {\n"
    "    vec3 c = texture(t, uv).rgb;\n"
    "    if (srgb != 0) c = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));\n"
    "    if (vig > 0.001) {\n"
    "        float a = length(vec2(mix(tf.x, tf.y, uv.x), mix(tf.w, tf.z, uv.y)));\n"
    "        float r = mix(1.6, 0.45, vig);\n"   /* clear inside: tan 58 deg (none) to 24 deg (full) */
    "        c *= 1.0 - smoothstep(r, r + 0.4, a);\n"
    "    }\n"
    "    o = vec4(c, 1.0);\n"
    "}\n";

static GLuint sh(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, NULL, log); LOG("blit shader: %s", log); }
    return s;
}

static int blit_init(void)
{
    GLuint vs = sh(GL_VERTEX_SHADER, k_vs), fs = sh(GL_FRAGMENT_SHADER, k_fs);
    GLint ok = 0;
    X.prog = glCreateProgram();
    glAttachShader(X.prog, vs);
    glAttachShader(X.prog, fs);
    glLinkProgram(X.prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glGetProgramiv(X.prog, GL_LINK_STATUS, &ok);
    if (!ok) return 0;
    glUseProgram(X.prog);
    glUniform1i(glGetUniformLocation(X.prog, "t"), 0);
    X.u_srgb = glGetUniformLocation(X.prog, "srgb");
    X.u_vig = glGetUniformLocation(X.prog, "vig");
    X.u_tf = glGetUniformLocation(X.prog, "tf");
    glGenVertexArrays(1, &X.vao);
    return 1;
}

/* Blit one slot (its GPU work done) into the next image of swapchain c. */
/* Comfort vignette (vr_stereo.c: how fast the game turns the view, not your
 * head): the edges of the eyes' pictures go dark, around where each eye looks
 * straight ahead. */
static volatile float s_vig;
void ot_xr_set_vignette(float k) { s_vig = k; }

static int s_dome_ok;                   /* the dome warp's program is ready (ot_dome_warp_init) */

static int blit_slot(Sc *c, int slot, unsigned w, unsigned h, float vig, const OtXrEyeView *ev, float warp_h)
{
    uint32_t idx = 0;
    XrSwapchainImageAcquireInfo ai = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
    XrSwapchainImageWaitInfo wi = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
    XrSwapchainImageReleaseInfo ri = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
    if (c->handle && (c->w != w || c->h != h)) xr_destroy_swapchain(c);
    if (!c->handle && !xr_create_swapchain(c, w, h)) return 0;
    if (XR_FAILED(xrAcquireSwapchainImage(c->handle, &ai, &idx))) return 0;
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(c->handle, &wi))) return 0;
    glBindFramebuffer(GL_FRAMEBUFFER, c->fbo[idx]);
    if (warp_h > 0.0f && s_dome_ok) {
        /* the dome: the game's angle spread evenly over the arc (ot_dome_warp.h) */
        ot_dome_warp_set_srgb(X.sc_srgb);
        ot_dome_warp_draw(s_slot_tex[slot], (int)w, (int)h, warp_h,
                          (float)(env_d("OT_XR_SCREEN_ARC", 180.0) * 3.14159265358979 / 180.0), (int)w, (int)h);
        glBindTexture(GL_TEXTURE_2D, 0);
        xrReleaseSwapchainImage(c->handle, &ri);
        c->has_image = 1;
        c->warp_h = warp_h;
        return 1;
    }
    c->warp_h = 0.0f;
    glViewport(0, 0, (GLsizei)w, (GLsizei)h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(X.prog);
    glUniform1i(X.u_srgb, X.sc_srgb);
    if (ev && vig > 0.001f) {
        glUniform1f(X.u_vig, vig);
        glUniform4f(X.u_tf, tanf(ev->fov[0]), tanf(ev->fov[1]), tanf(ev->fov[2]), tanf(ev->fov[3]));
    } else {
        glUniform1f(X.u_vig, 0.0f);
    }
    glBindVertexArray(X.vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_slot_tex[slot]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, 0);
    xrReleaseSwapchainImage(c->handle, &ri);
    c->has_image = 1;
    return 1;
}

/* OT_XR_DUMP=N (diagnostic): every Nth pair shown, up to 6 of them, both
 * eyes' pictures as quarter-size PPM files beside the game (xrdump_<k>_L.ppm,
 * _R.ppm), with what each was tagged. To check the eyes without wearing the
 * headset: the two should show the same scene, a few pixels apart.
 * The slots' textures are shared with the game's context, their framebuffers
 * are not: s_slot_fbo's numbers mean other framebuffers here (the swapchains'
 * own, with older pictures), so the slots are read through one made here. */
const char *ot_android_base(void);
static void dump_pair(int e0, int e1, unsigned w, unsigned h, int world, const OtXrEyeView *v)
{
    static unsigned shown, done;
    static int every = -1;
    char dir[1024], path[1200];
    unsigned k, x, y, dw = w / 4u, dh = h / 4u;
    unsigned char *px, *row;
    GLuint fb = 0;
    if (every < 0) every = (int)env_d("OT_XR_DUMP", 0.0);
    if (every <= 0 || done >= 6u || (++shown % (unsigned)every) != 0u) return;
    snprintf(dir, sizeof dir, "%s", ot_android_base());
    px = (unsigned char *)malloc((size_t)w * h * 4u);
    row = (unsigned char *)malloc((size_t)dw * 3u);
    if (!px || !row) { free(px); free(row); return; }
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
    for (k = 0; k < 2; k++) {
        FILE *f;
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_slot_tex[k ? e1 : e0], 0);
        glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, px);
        snprintf(path, sizeof path, "%s/xrdump_%u_%c.ppm", dir, done, k ? 'R' : 'L');
        f = fopen(path, "wb");
        if (!f) continue;
        fprintf(f, "P6\n%u %u\n255\n", dw, dh);
        for (y = 0; y < dh; y++) {
            const unsigned char *src = px + (size_t)(h - 1u - y * 4u) * w * 4u;   /* GL rows bottom up */
            for (x = 0; x < dw; x++) memcpy(row + 3u * x, src + 16u * x, 3);
            fwrite(row, 1, (size_t)dw * 3u, f);
        }
        fclose(f);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    LOG("dump %u: pair shown %u, slots %d (eye %d) / %d (eye %d), %s, L pos %.3f %.3f %.3f fov %.2f %.2f %.2f %.2f,"
        " R pos %.3f %.3f %.3f fov %.2f %.2f %.2f %.2f", done, shown, e0, s_slot_eye[e0], e1, s_slot_eye[e1],
        world ? "in the scene" : "3D screen", v[0].pos[0], v[0].pos[1], v[0].pos[2],
        v[0].fov[0], v[0].fov[1], v[0].fov[2], v[0].fov[3], v[1].pos[0], v[1].pos[1], v[1].pos[2],
        v[1].fov[0], v[1].fov[1], v[1].fov[2], v[1].fov[3]);
    done++;
    free(px);
    free(row);
}

/* Under s_mx: is the slot's GPU work done (its fence consumed)? Never
 * waits: a frame not finished yet is shown at a later refresh (a heavy game
 * frame used to hold this loop down to 10-20 Hz). */
static int slot_done(int slot)
{
    if (s_slot_ready[slot] && glClientWaitSync(s_slot_ready[slot], 0, 0) == GL_TIMEOUT_EXPIRED) return 0;
    if (s_slot_ready[slot]) { glDeleteSync(s_slot_ready[slot]); s_slot_ready[slot] = 0; }
    return 1;
}

/* The slots read are free again once this thread's copies are done on the
 * GPU: one fence each, waited on by the game before it draws into them. */
static void slots_read_done(void)
{
    GLsync f[2];
    int k;
    for (k = 0; k < 2; k++) f[k] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    pthread_mutex_lock(&s_mx);
    for (k = 0; k < 2; k++) {
        int slot = s_slot_reading[k];
        if (slot < 0) { glDeleteSync(f[k]); continue; }
        if (s_slot_free[slot]) glDeleteSync(s_slot_free[slot]);
        s_slot_free[slot] = f[k];
        s_slot_reading[k] = -1;
    }
    pthread_mutex_unlock(&s_mx);
}

static float dome_warp_h(int world);   /* below, with the screen layers */

/* The newest picture into the swapchains: the newest complete pair of eyes
 * (left then right of the same pair), else -- no pair among the last few
 * presents: a plain picture, a stereo render refused -- the newest picture,
 * flat, on the screen. */
static void copy_latest_frame(void)
{
    int latest, e0, e1, pair = 0, plain = 0, world = 0;
    unsigned w, h, seq, seq1 = 0;
    OtXrEyeView view[2];

    pthread_mutex_lock(&s_mx);
    latest = s_slot_latest;
    seq = s_frame_seq;
    e0 = s_pair_slot[0];
    e1 = s_pair_slot[1];
    if (latest < 0 || seq == X.copied_seq) { pthread_mutex_unlock(&s_mx); return; }
    /* The newest complete pair (a left eye, then its right). A left eye
     * newer than it does not hide it: the headset samples between the
     * two eyes about half the time, and when its refresh fell into step
     * with the game's frames it saw "left newest" frame after frame and
     * went flat (the 3D / flat flicker seen in the headset). */
    if (e0 >= 0 && e1 >= 0 && s_slot_eye[latest] >= 0 && s_slot_seq[e1] > s_slot_seq[e0] &&
        seq - s_slot_seq[e1] < 3u) {
        if (s_slot_seq[e1] != X.pair_seq) {
            if (!slot_done(e0) || !slot_done(e1)) { pthread_mutex_unlock(&s_mx); return; }
            pair = 1;
            seq1 = s_slot_seq[e1];
            world = s_slot_world[e0];
            memcpy(view, s_slot_view[e0], sizeof view);
            s_slot_reading[0] = e0;
            s_slot_reading[1] = e1;
        }
    } else if (s_slot_eye[latest] < 0 || X.show != 2 || seq - X.pair_seq >= 30u) {
        /* no pair: the last one stays up to 30 presents (half a second), then
         * the newest picture goes flat (a plain one at once) */
        if (!slot_done(latest)) { pthread_mutex_unlock(&s_mx); return; }
        plain = 1;
        s_slot_reading[0] = latest;
    }
    w = s_slot_w;
    h = s_slot_h;
    pthread_mutex_unlock(&s_mx);
    if (!pair && !plain) return;

    if (pair) {
        /* OT_XR_SWAP_EYES=1 (diagnostic): each picture to the other eye, the
         * eyes' poses and fields of view staying where they are */
        int sw = env_d("OT_XR_SWAP_EYES", 0.0) != 0.0;
        float vg = world ? s_vig : 0.0f;
        float wh = dome_warp_h(world);
        if (blit_slot(&X.sc[0], sw ? e1 : e0, w, h, vg, &view[0], wh) && blit_slot(&X.sc[1], sw ? e0 : e1, w, h, vg, &view[1], wh)) {
            X.show = 2;
            X.show_world = world;
            memcpy(X.show_view, view, sizeof view);
            dump_pair(e0, e1, w, h, world, view);
        }
        X.pair_seq = seq1;              /* this pair: its right eye's number */
    } else if (blit_slot(&X.sc[0], latest, w, h, 0.0f, NULL, dome_warp_h(0))) {
        if (X.show == 2) {
            static unsigned n;
            if (++n <= 20u || n % 100u == 0u)
                LOG("3D to flat (%u times): newest picture eye %d, last pair %u presents ago", n,
                    s_slot_eye[latest], seq - X.pair_seq);
        }
        X.show = 1;
    }
    X.copied_seq = seq;
    slots_read_done();
}

/* The eyes for the game's next pair: where they will be about one refresh
 * after this frame's (the game draws then; the compositor corrects the rest
 * from the pose each eye was drawn with). */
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
    pthread_mutex_lock(&s_mx);
    for (k = 0; k < 2; k++) {
        OtXrEyeView *e = &s_views[k];
        e->pos[0] = v[k].pose.position.x; e->pos[1] = v[k].pose.position.y; e->pos[2] = v[k].pose.position.z;
        e->rot[0] = v[k].pose.orientation.x; e->rot[1] = v[k].pose.orientation.y;
        e->rot[2] = v[k].pose.orientation.z; e->rot[3] = v[k].pose.orientation.w;
        e->fov[0] = v[k].fov.angleLeft; e->fov[1] = v[k].fov.angleRight;
        e->fov[2] = v[k].fov.angleUp;   e->fov[3] = v[k].fov.angleDown;
    }
    s_views_ok = 1;
    pthread_mutex_unlock(&s_mx);
}

static void read_input(XrTime t)
{
    XrActiveActionSet as = { X.set, XR_NULL_PATH };
    XrActionsSyncInfo si = { XR_TYPE_ACTIONS_SYNC_INFO };
    OtVrRaw raw;
    OtXrPad pad;
    int k;

    memset(&raw, 0, sizeof raw);
    si.countActiveActionSets = 1;
    si.activeActionSets = &as;
    if (X.focused && XR_SUCCEEDED(xrSyncActions(X.session, &si))) {
        for (k = 0; k < 2; k++) {
            XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
            XrActionStateVector2f v = { XR_TYPE_ACTION_STATE_VECTOR2F };
            XrActionStateBoolean c = { XR_TYPE_ACTION_STATE_BOOLEAN };
            XrActionStateFloat g = { XR_TYPE_ACTION_STATE_FLOAT }, tr = { XR_TYPE_ACTION_STATE_FLOAT };
            gi.subactionPath = X.hand[k];
            gi.action = X.a_stick;   xrGetActionStateVector2f(X.session, &gi, &v);
            gi.action = X.a_click;   xrGetActionStateBoolean(X.session, &gi, &c);
            gi.action = X.a_grip;    xrGetActionStateFloat(X.session, &gi, &g);
            gi.action = X.a_trigger; xrGetActionStateFloat(X.session, &gi, &tr);
            raw.active[k] = v.isActive || c.isActive || g.isActive || tr.isActive;
            if (k == 0) { raw.lx = v.currentState.x; raw.ly = v.currentState.y; raw.lclick = c.currentState;
                          raw.lgrip = g.currentState; raw.ltrig = tr.currentState; }
            else        { raw.rx = v.currentState.x; raw.ry = v.currentState.y; raw.rclick = c.currentState;
                          raw.rgrip = g.currentState; raw.rtrig = tr.currentState; }
        }
        {
            XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
            XrActionStateBoolean s = { XR_TYPE_ACTION_STATE_BOOLEAN };
            gi.action = X.a_a;    xrGetActionStateBoolean(X.session, &gi, &s); raw.a = s.currentState;
            gi.action = X.a_b;    xrGetActionStateBoolean(X.session, &gi, &s); raw.b = s.currentState;
            gi.action = X.a_x;    xrGetActionStateBoolean(X.session, &gi, &s); raw.x = s.currentState;
            gi.action = X.a_y;    xrGetActionStateBoolean(X.session, &gi, &s); raw.y = s.currentState;
            gi.action = X.a_menu; xrGetActionStateBoolean(X.session, &gi, &s); raw.menu = s.currentState;
        }
        /* the hands, for the motion controls (OT_VR_MOTION_*) */
        if (X.adapter.cfg.motion_steer || X.adapter.cfg.motion_spin ||
            X.adapter.cfg.tilt_grab || X.adapter.cfg.tilt_brake)
            for (k = 0; k < 2; k++) {
                XrSpaceLocation loc = { XR_TYPE_SPACE_LOCATION };
                const XrSpaceLocationFlags need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
                if (X.hand_space[k] == XR_NULL_HANDLE) continue;
                if (XR_SUCCEEDED(xrLocateSpace(X.hand_space[k], X.local, t, &loc)) && (loc.locationFlags & need) == need) {
                    raw.hand_q[k][0] = loc.pose.orientation.x;
                    raw.hand_q[k][1] = loc.pose.orientation.y;
                    raw.hand_q[k][2] = loc.pose.orientation.z;
                    raw.hand_q[k][3] = loc.pose.orientation.w;
                    raw.hand_valid[k] = 1;
                }
            }
    }

    X.held[0] = (raw.lclick || raw.lx * raw.lx + raw.ly * raw.ly > 0.09f) << OT_VPA_STICK | !!raw.y << OT_VPA_HI |
                !!raw.x << OT_VPA_LO | !!raw.menu << OT_VPA_SYS | (raw.ltrig > 0.3f) << OT_VPA_TRIGGER | (raw.lgrip > 0.3f) << OT_VPA_GRIP;
    X.held[1] = (raw.rclick || raw.rx * raw.rx + raw.ry * raw.ry > 0.09f) << OT_VPA_STICK | !!raw.b << OT_VPA_HI |
                !!raw.a << OT_VPA_LO | (raw.rtrig > 0.3f) << OT_VPA_TRIGGER | (raw.rgrip > 0.3f) << OT_VPA_GRIP;

    X.in_race = vrs_in_race();
    /* a menu: the front end, or an in-race menu (pause, record name, points;
     * ot_racemenu.h), where Touch B is cancel and Touch X is X */
    raw.in_menu = !X.in_race || otrm_any_open();

    /* focus lost (system menu, boundary, headset off): release everything.
     * The pause itself (spec §4, §6) is queued in poll_events, because no
     * frame may run after the headset comes off, and ot_xr_get_pad hands it
     * to the game. */
    if (X.had_focus && !X.focused)
        ot_vr_adapter_release(&X.adapter);
    X.had_focus = X.focused;
    if (!X.focused) { raw.active[0] = raw.active[1] = 0; }
    raw.rider = X.in_race ? vrs_rider_state() : 0;
    if (raw.rider == OT_VR_RIDER_CROUCH) vrs_rider_wind(&raw.wind_spin, &raw.wind_flip);   /* F3 buzz */
    raw.recenter = ot_xr_recenter_count();
    ot_vr_adapter_step(&X.adapter, &raw, now_ms(), &pad);
    if (X.adapter.mode_cycles != X.mode_cycles_seen) {
        X.mode_cycles_seen = X.adapter.mode_cycles;
        ot_xr_set_mode((ot_xr_mode() + 1) % OT_XR_MODE_COUNT);
    }
    if (X.adapter.tick_seq != X.tick_seen) {          /* motion recognised: a short buzz */
        XrHapticActionInfo hi = { XR_TYPE_HAPTIC_ACTION_INFO };
        XrHapticVibration v = { XR_TYPE_HAPTIC_VIBRATION };
        X.tick_seen = X.adapter.tick_seq;
        hi.action = X.a_haptic;
        hi.subactionPath = X.hand[X.adapter.tick_hand ? 1 : 0];
        v.amplitude = 0.35f;
        v.duration = 30000000;          /* 30 ms */
        v.frequency = XR_FREQUENCY_UNSPECIFIED;
        if (X.focused) xrApplyHapticFeedback(X.session, &hi, (const XrHapticBaseHeader *)&v);
    }
    if (X.adapter.pick_seq != X.pick_seq_seen) {     /* the picker (Menu held) */
        X.pick_seq_seen = X.adapter.pick_seq;
        if (X.adapter.pick_mode != ot_xr_mode()) ot_xr_set_mode(X.adapter.pick_mode);
    }
    pthread_mutex_lock(&s_mx);
    s_pad = pad;
    s_pad_active = raw.active[0] || raw.active[1] || pad.buttons;
    pthread_mutex_unlock(&s_mx);
}

static void apply_rumble(void)
{
    uint16_t want[2];
    int k;
    pthread_mutex_lock(&s_mx);
    want[0] = s_rumble_l;               /* the heavy motor: left hand */
    want[1] = s_rumble_r;
    pthread_mutex_unlock(&s_mx);
    for (k = 0; k < 2; k++) {
        XrHapticActionInfo hi = { XR_TYPE_HAPTIC_ACTION_INFO };
        hi.action = X.a_haptic;
        hi.subactionPath = X.hand[k];
        if (!X.focused) want[k] = 0;
        if (want[k]) {
            XrHapticVibration v = { XR_TYPE_HAPTIC_VIBRATION };
            v.amplitude = (float)want[k] / 65535.0f;
            v.duration = 100000000;     /* 100 ms, renewed every frame while the game asks */
            v.frequency = XR_FREQUENCY_UNSPECIFIED;
            xrApplyHapticFeedback(X.session, &hi, (const XrHapticBaseHeader *)&v);
        } else if (X.rumble_on[k]) {
            xrStopHapticFeedback(X.session, &hi);
        }
        X.rumble_on[k] = want[k];
    }
}

/* The headset recentred (the Meta button held, or a new guardian): the LOCAL
 * space moved under the views. vr_stereo.c takes home again. */
static volatile unsigned s_recenter_n;
unsigned ot_xr_recenter_count(void) { return s_recenter_n; }

static int poll_events(void)
{
    XrEventDataBuffer ev;
    for (;;) {
        ev.type = XR_TYPE_EVENT_DATA_BUFFER;
        ev.next = NULL;
        if (xrPollEvent(X.instance, &ev) != XR_SUCCESS) break;
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            const XrEventDataSessionStateChanged *sc = (const XrEventDataSessionStateChanged *)&ev;
            /* leaving FOCUSED mid-race with no menu open: queue one Start.
             * Here, not in read_input, because frames may stop right after */
            if (X.state == XR_SESSION_STATE_FOCUSED && sc->state != XR_SESSION_STATE_FOCUSED &&
                vrs_in_race() && !otrm_any_open() &&
                env_d("OT_VR_PAUSE_ON_FOCUS_LOSS", 1.0) != 0.0) {
                pthread_mutex_lock(&s_mx);
                s_pause_req = 1;
                s_pause_polls = 0;
                pthread_mutex_unlock(&s_mx);
                LOG("focus lost mid-race: pausing");
            }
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
            X.focused = X.state == XR_SESSION_STATE_FOCUSED;
        } else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
            return 0;
        } else if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            s_recenter_n++;
            LOG("view recentred (%u)", s_recenter_n);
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


/* A picture wider than OT_XR_SCREEN_CURVE (default 2.0, 0 = never) on a
 * curved screen around the player (XR_KHR_composition_layer_cylinder): as
 * tall as the 16:9 screen, its sides wrapping round at the same distance,
 * OT_XR_SCREEN_ARC degrees round you (the dome, below). The game's picture that wide
 * comes from the ScreenShape setting (a wide Hor+ view, aspect.c). */
static int screen_curved(double aspect)
{
    double from = env_d("OT_XR_SCREEN_CURVE", 2.0);
    return s_has_cyl && from > 0.0 && aspect >= from;
}

int aspect_last_projection(float *tan_v, float *aspect);    /* aspect.c: the game's last 3D projection */

/* The dome: the picture wrapped OT_XR_SCREEN_ARC degrees round you (default
 * 180) at OT_XR_SCREEN_DIST, at its own proportions (arc length over height
 * = the picture's shape: nothing squeezed), so a 2.4:1 picture is 180 by
 * about 66 degrees. OT_XR_SCREEN_FIT=view: instead spans the angles the
 * game's camera sees (true scale, smaller; the picture's width per degree
 * then differs from its height's). */
static double s_cyl_tv;                 /* smoothed tan(V/2) of the game's camera (fit=view) */
static void cylinder_layer(XrCompositionLayerCylinderKHR *y, const Sc *c, XrEyeVisibility eye, double aspect)
{
    double dist = env_d("OT_XR_SCREEN_DIST", 2.5);
    double arc = env_d("OT_XR_SCREEN_ARC", 180.0) * 3.14159265358979 / 180.0;
    const char *fit = getenv("OT_XR_SCREEN_FIT");
    double ang = arc, ar = aspect;
    if (fit && !strcasecmp(fit, "view")) {
        float tv = 0.0f, pa = 0.0f;
        if (aspect_last_projection(&tv, &pa) && tv > 0.15f && tv < 2.0f && fabs(pa - aspect) < 0.05 * aspect)
            s_cyl_tv = s_cyl_tv > 0.0 ? s_cyl_tv + ((double)tv - s_cyl_tv) * 0.05 : (double)tv;
        if (s_cyl_tv > 0.0) {
            ang = 2.0 * atan(aspect * s_cyl_tv);
            ar = ang / (2.0 * s_cyl_tv);
            if (ang > arc) ang = arc;
        }
    }
    if (c->warp_h > 0.0f) {
        /* the warped picture: the height (arc / aspect) times the warp's factor */
        float k = ot_dome_warp_height_scale(c->warp_h, (float)ang);
        if (k > 0.01f) ar /= k;
    }
    if (ang < 0.5) ang = 0.5;
    if (ang > 6.2) ang = 6.2;
    memset(y, 0, sizeof *y);
    y->type = XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR;
    y->space = X.local;
    y->eyeVisibility = eye;
    y->subImage.swapchain = c->handle;
    y->subImage.imageRect.extent.width = (int32_t)c->w;
    y->subImage.imageRect.extent.height = (int32_t)c->h;
    y->pose.orientation.w = 1.0f;
    y->pose.position.y = (float)env_d("OT_XR_SCREEN_Y", 0.0);
    y->radius = (float)dist;
    y->centralAngle = (float)ang;
    y->aspectRatio = (float)ar;
}

/* The flat screen, or the curved one for a wide picture. */
typedef union { XrCompositionLayerQuad q; XrCompositionLayerCylinderKHR y; } ScreenLayer;
/* OT_XR_WIDE_RACE=crop (default): in a race the wide picture's centre 16:9
 * only, on the flat screen (less motion at the edges of sight: comfort);
 * the menus, their carousels and replays stay wide and curved. =wide: the
 * whole picture in races too. */
static int wide_race_crop(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("OT_XR_WIDE_RACE"); v = !(e && !strcasecmp(e, "wide")); }
    return v;
}

float aspect_view_hfov_rad(void);       /* aspect.c: the game's horizontal angle, 0 = none yet */

/* The dome warp (ot_dome_warp.h): for a picture that goes on the curved
 * screen (not in the scene, not the race's 16:9 crop, not OT_XR_SCREEN_FIT=
 * view), the game's horizontal angle H to spread over the arc; 0 = a plain
 * copy. OT_XR_DOME_WARP=0: always plain, as before. */
static float dome_warp_h(int world)
{
    const char *fit = getenv("OT_XR_SCREEN_FIT");
    double aspect;
    float H;
    if (world || !s_dome_ok || !ot_dome_warp_enabled()) return 0.0f;
    if (fit && !strcasecmp(fit, "view")) return 0.0f;
    pthread_mutex_lock(&s_mx);
    aspect = s_aspect;
    pthread_mutex_unlock(&s_mx);
    if (!screen_curved(aspect) || (X.in_race && wide_race_crop())) return 0.0f;
    H = aspect_view_hfov_rad();
    if (!(H > 0.0f)) H = 115.0f * 3.14159265f / 180.0f;
    return H;
}

static const XrCompositionLayerBaseHeader *screen_layer(ScreenLayer *l, const Sc *c, XrEyeVisibility eye, double aspect)
{
    if (screen_curved(aspect) && X.in_race && wide_race_crop()) {
        int32_t cw = (int32_t)((double)c->h * 16.0 / 9.0 + 0.5);
        quad_layer(&l->q, c, eye, 16.0 / 9.0);
        if (cw < (int32_t)c->w) {
            l->q.subImage.imageRect.offset.x = ((int32_t)c->w - cw) / 2;
            l->q.subImage.imageRect.extent.width = cw;
        }
        return (const XrCompositionLayerBaseHeader *)l;
    }
    if (screen_curved(aspect)) cylinder_layer(&l->y, c, eye, aspect);
    else quad_layer(&l->q, c, eye, aspect);
    return (const XrCompositionLayerBaseHeader *)l;
}

/* ── the view-mode picker (Menu held, ot_vr_input.h) ──────────────────
 * A small panel in front of the eyes, drawn with GL clears only: four boxes
 * in a cross (up flat screen, right 3D screen, down chase, left POV), the
 * current mode outlined, the one picked filled yellow. Redrawn only when
 * what it shows changes. */
static const struct { char c; unsigned char row[7]; } k_glyph[] = {   /* 5x7, bit 4 = left */
    { 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } }, { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
    { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } }, { 'D', { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E } },
    { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } }, { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
    { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } }, { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } }, { 'J', { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C } },
    { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } }, { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
    { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } }, { 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } },
    { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
    { 'Q', { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D } }, { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
    { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } }, { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
    { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
    { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A } }, { 'X', { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 } },
    { 'Y', { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 } }, { 'Z', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F } },
    { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } }, { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } }, { '3', { 0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E } },
    { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } }, { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
    { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } }, { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
    { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } }, { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
    { '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } }, { '+', { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 } },
    { '/', { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 } }, { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } },
};
#define PK_W 512
#define PK_H 512
#define PK_PX 4                         /* font pixel size */

static int   s_rt_h = PK_H;            /* the height of the surface drawn now */
static float s_rt_a = 1.0f;            /* its alpha (colours premultiplied) */
static void pk_rect(int x, int y, int w, int h, float r, float g, float b)
{   /* top-down pixels of the panel */
    if (w <= 0 || h <= 0) return;
    glScissor(x, s_rt_h - (y + h), w, h);
    glClearColor(r * s_rt_a, g * s_rt_a, b * s_rt_a, s_rt_a);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void pk_text_px(const char *s, int cx, int cy, int px, float r, float g, float b)
{
    int n = (int)strlen(s), x = cx - (n * 6 * px - px) / 2, y = cy - 7 * px / 2, i, k, row, col;
    for (i = 0; i < n; i++, x += 6 * px) {
        for (k = 0; k < (int)(sizeof k_glyph / sizeof k_glyph[0]); k++) if (k_glyph[k].c == s[i]) break;
        if (k == (int)(sizeof k_glyph / sizeof k_glyph[0])) continue;      /* a space */
        for (row = 0; row < 7; row++)
            for (col = 0; col < 5; col++)
                if (k_glyph[k].row[row] & (0x10 >> col)) pk_rect(x + col * px, y + row * px, px, px, r, g, b);
    }
}
static void pk_text(const char *s, int cx, int cy, float r, float g, float b) { pk_text_px(s, cx, cy, PK_PX, r, g, b); }

static Sc  s_pk;                        /* the panel's swapchain */
static int s_pk_drawn = -1;             /* (pick + 1) * 8 + mode last drawn */

static int picker_draw(int pick, int mode)
{
    static const char *const name[4] = { "FLAT", "3D SCREEN", "CHASE", "POV" };
    static const int box[4][2] = { { 256, 90 }, { 384, 256 }, { 256, 422 }, { 128, 256 } };    /* centres */
    uint32_t idx = 0;
    int k, key = (pick + 1) * 8 + mode;
    XrSwapchainImageAcquireInfo ai = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
    XrSwapchainImageWaitInfo wi = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
    XrSwapchainImageReleaseInfo ri = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
    if (!s_pk.handle && !xr_create_swapchain(&s_pk, PK_W, PK_H)) return 0;
    if (key == s_pk_drawn && s_pk.has_image) return 1;
    if (XR_FAILED(xrAcquireSwapchainImage(s_pk.handle, &ai, &idx))) return 0;
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(s_pk.handle, &wi))) return 0;
    glBindFramebuffer(GL_FRAMEBUFFER, s_pk.fbo[idx]);
    glViewport(0, 0, PK_W, PK_H);
    glDisable(GL_BLEND);
    glEnable(GL_SCISSOR_TEST);
    s_rt_h = PK_H; s_rt_a = 1.0f;
    pk_rect(0, 0, PK_W, PK_H, 0.02f, 0.02f, 0.04f);
    for (k = 0; k < 4; k++) {
        int x = box[k][0] - 118, y = box[k][1] - 48, cur = k == mode, sel = k == pick;
        if (cur) pk_rect(x - 6, y - 6, 236 + 12, 96 + 12, 0.2f, 0.6f, 1.0f);      /* the mode now */
        pk_rect(x, y, 236, 96, sel ? 1.0f : 0.15f, sel ? 0.85f : 0.15f, sel ? 0.1f : 0.18f);
        pk_text(name[k], box[k][0], box[k][1], sel ? 0.0f : 1.0f, sel ? 0.0f : 1.0f, sel ? 0.0f : 1.0f);
    }
    glDisable(GL_SCISSOR_TEST);
    xrReleaseSwapchainImage(s_pk.handle, &ri);
    s_pk.has_image = 1;
    s_pk_drawn = key;
    return 1;
}

/* The panel 1 m ahead of the eyes, 0.6 m across, following the head. */
static void picker_layer(XrCompositionLayerQuad *q)
{
    memset(q, 0, sizeof *q);
    q->type = XR_TYPE_COMPOSITION_LAYER_QUAD;
    q->layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    q->space = X.view;
    q->eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    q->subImage.swapchain = s_pk.handle;
    q->subImage.imageRect.extent.width = PK_W;
    q->subImage.imageRect.extent.height = PK_H;
    q->pose.orientation.w = 1.0f;
    q->pose.position.z = -1.0f;
    q->size.width = 0.6f;
    q->size.height = 0.6f;
}
/* ── the controls guide's panel (guide_pad) ────────────────────────────
 * A page: 1.2 x 0.8 m, 1.5 m ahead. The hint: a strip 1.2 m wide, below the
 * middle of the view. Both follow the head and are redrawn only on a change. */
#define GD_W 960
#define GD_H 640
#define GH_W 1024
#define GH_H 64
static Sc  s_gd, s_gh;
static int s_gd_drawn = -2;
static char s_gh_drawn[64] = "\x01";

static void gd_box(float x, float y, float w, float h, float corner, float r, float g, float b, float a)
{
    float a0 = s_rt_a;
    (void)corner;
    s_rt_a = a;
    pk_rect((int)(x + 0.5f), (int)(y + 0.5f), (int)(w + 0.5f), (int)(h + 0.5f), r, g, b);
    s_rt_a = a0;
}
static void gd_text(float x, float y, float cap_h, const char *s, float r, float g, float b, float a)
{
    float a0 = s_rt_a;
    int px = (int)(cap_h / 7.0f + 0.5f);
    s_rt_a = a;
    pk_text_px(s, (int)x, (int)y, px < 1 ? 1 : px, r, g, b);
    s_rt_a = a0;
}

static int gd_begin(Sc *c, uint32_t w, uint32_t h, uint32_t *idx)
{
    XrSwapchainImageAcquireInfo ai = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
    XrSwapchainImageWaitInfo wi = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
    if (!c->handle && !xr_create_swapchain(c, w, h)) return 0;
    if (XR_FAILED(xrAcquireSwapchainImage(c->handle, &ai, idx))) return 0;
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(c->handle, &wi))) return 0;
    glBindFramebuffer(GL_FRAMEBUFFER, c->fbo[*idx]);
    glViewport(0, 0, (GLsizei)w, (GLsizei)h);
    glDisable(GL_BLEND);
    glEnable(GL_SCISSOR_TEST);
    s_rt_h = (int)h;
    return 1;
}
static void gd_end(Sc *c)
{
    XrSwapchainImageReleaseInfo ri = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
    glDisable(GL_SCISSOR_TEST);
    xrReleaseSwapchainImage(c->handle, &ri);
    c->has_image = 1;
    s_rt_h = PK_H; s_rt_a = 1.0f;
}
static void gd_quad(XrCompositionLayerQuad *q, Sc *c, float wm, float hm, float y, float z)
{
    memset(q, 0, sizeof *q);
    q->type = XR_TYPE_COMPOSITION_LAYER_QUAD;
    q->layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    q->space = X.view;
    q->eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    q->subImage.swapchain = c->handle;
    q->subImage.imageRect.extent.width = (int32_t)c->w;
    q->subImage.imageRect.extent.height = (int32_t)c->h;
    q->pose.orientation.w = 1.0f;
    q->pose.position.y = y;
    q->pose.position.z = z;
    q->size.width = wm;
    q->size.height = hm;
}

/* returns 1 with *q filled when something of the guide is to be shown */
static int guide_layer(XrCompositionLayerQuad *q)
{
    static const OtGuideDraw d = { gd_box, gd_text };
    int page;
    char hint[64];
    uint32_t idx = 0;
    pthread_mutex_lock(&s_mx);
    page = s_gd_on > 0 ? s_gd_page : -1;
    snprintf(hint, sizeof hint, "%s", s_gd_on > 0 ? s_gd_hint : "");
    pthread_mutex_unlock(&s_mx);
    if (page >= 0) {
        if ((page != s_gd_drawn || !s_gd.has_image)) {
            if (!gd_begin(&s_gd, GD_W, GD_H, &idx)) return 0;
            s_rt_a = 1.0f;
            pk_rect(0, 0, GD_W, GD_H, 0.0f, 0.0f, 0.0f);
            ot_guide_page_draw(&d, OTG_QUEST, page, (float)GD_W, (float)GD_H);
            gd_end(&s_gd);
            s_gd_drawn = page;
        }
        gd_quad(q, &s_gd, 1.2f, 0.8f, 0.0f, -1.5f);
        return 1;
    }
    s_gd_drawn = -2;
    if (!hint[0]) return 0;
    if (strcmp(hint, s_gh_drawn) || !s_gh.has_image) {
        float u = 22.0f, tw = (float)strlen(hint) * u * 6.0f / 7.0f;
        if (!gd_begin(&s_gh, GH_W, GH_H, &idx)) return 0;
        s_rt_a = 0.0f;
        pk_rect(0, 0, GH_W, GH_H, 0.0f, 0.0f, 0.0f);            /* clear */
        gd_box(GH_W * 0.5f - tw * 0.5f - u, GH_H * 0.5f - u, tw + 2.0f * u, 2.0f * u, u, 0.0f, 0.0f, 0.0f, 0.6f);
        gd_text(GH_W * 0.5f, GH_H * 0.5f, u, hint, 1.0f, 0.92f, 0.55f, 0.95f);
        gd_end(&s_gh);
        snprintf(s_gh_drawn, sizeof s_gh_drawn, "%s", hint);
    }
    gd_quad(q, &s_gh, 1.2f, 1.2f * GH_H / GH_W, -0.45f, -1.5f);
    return 1;
}

/* ── the menu pointer's aim and beam (OT_VR_POINT; ot_xr_point_pad) ─────
 * Every headset frame: each hand's aim against the screen layer just placed,
 * then the beam and a dot (yellow on something to choose) as layers of their
 * own at their real depth, so they move at the headset's rate and both eyes
 * see them where they are. */
#define PT_S 64
static Sc    s_ptc;                     /* white dot | yellow dot | beam, side by side */
static float s_aim_s[2][3];
static int   s_aim_have[2];

static int point_art(void)
{
    uint32_t idx = 0;
    int k, y;
    if (s_ptc.has_image) return 1;
    if (!gd_begin(&s_ptc, PT_S * 3, PT_S, &idx)) return 0;
    s_rt_a = 0.0f;
    pk_rect(0, 0, PT_S * 3, PT_S, 0.0f, 0.0f, 0.0f);
    for (k = 0; k < 2; k++)
        for (y = -28; y < 28; y++) {
            int w = (int)(sqrtf(28.0f * 28.0f - ((float)y + 0.5f) * ((float)y + 0.5f)) + 0.5f);
            int i = (int)(sqrtf(fmaxf(0.0f, 20.0f * 20.0f - ((float)y + 0.5f) * ((float)y + 0.5f))) + 0.5f);
            s_rt_a = 0.7f;              /* a dark rim: seen on snow too */
            pk_rect(PT_S * k + PT_S / 2 - w, PT_S / 2 + y, 2 * w, 1, 0.0f, 0.0f, 0.0f);
            s_rt_a = 1.0f;
            pk_rect(PT_S * k + PT_S / 2 - i, PT_S / 2 + y, 2 * i, 1, 1.0f, k ? 0.85f : 1.0f, k ? 0.1f : 1.0f);
        }
    for (y = 0; y < PT_S; y++) {        /* top = the screen's end: fainter there */
        s_rt_a = 0.15f + 0.6f * (float)y / (float)PT_S;
        pk_rect(PT_S * 2 + 20, y, 24, 1, 1.0f, 1.0f, 1.0f);
    }
    gd_end(&s_ptc);
    return 1;
}

static void point_quad(XrCompositionLayerQuad *q, int part, const float p[3], const float up[3], const float eye[3], float w, float h)
{
    float r[4];
    ot_vr_aim_face(p, up, eye, r);
    gd_quad(q, &s_ptc, w, h, 0.0f, 0.0f);
    q->space = X.local;
    q->subImage.imageRect.offset.x = PT_S * part;
    q->subImage.imageRect.extent.width = PT_S;
    q->pose.position.x = p[0]; q->pose.position.y = p[1]; q->pose.position.z = p[2];
    q->pose.orientation.x = r[0]; q->pose.orientation.y = r[1];
    q->pose.orientation.z = r[2]; q->pose.orientation.w = r[3];
}

/* scr: the menu screen's layer this frame, NULL = none. Returns how many of
 * q[2] to show. */
static int point_layers(XrCompositionLayerQuad q[2], const XrCompositionLayerBaseHeader *scr, XrTime t)
{
    OtVrPointHand hand[2];
    OtAimScreen s;
    float org[2][3], hit[2][3], eye[3], up[3], mid[3], len, frame, size, d;
    int k, i, show, which, item, idle;
    if (!point_on()) return 0;
    memset(hand, 0, sizeof hand);
    memset(&s, 0, sizeof s);
    if (scr && scr->type == XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR) {
        const XrCompositionLayerCylinderKHR *y = (const XrCompositionLayerCylinderKHR *)scr;
        s.curved = 1;
        s.pos[0] = y->pose.position.x; s.pos[1] = y->pose.position.y; s.pos[2] = y->pose.position.z;
        s.radius = y->radius; s.angle = y->centralAngle;
        s.h = y->radius * y->centralAngle / y->aspectRatio;
        s.u1 = 1.0f;
    } else if (scr && scr->type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
        const XrCompositionLayerQuad *y = (const XrCompositionLayerQuad *)scr;
        s.pos[0] = y->pose.position.x; s.pos[1] = y->pose.position.y; s.pos[2] = y->pose.position.z;
        s.w = y->size.width; s.h = y->size.height;
        s.u0 = (float)y->subImage.imageRect.offset.x / (float)X.sc[0].w;
        s.u1 = s.u0 + (float)y->subImage.imageRect.extent.width / (float)X.sc[0].w;
    }
    s.warp_h = X.sc[0].warp_h;
    /* the menus' frame in the picture, as hud_anchor.c draws them */
    {
        double shape, fr = (g_aspect_menus43 || g_aspect_menus_wide) && g_aspect_hook_on ? 4.0 / 3.0 : 16.0 / 9.0;
        int boxed = X.in_race ? g_race2d_on : g_box_on;
        if (X.in_race) fr = 4.0 / 3.0;
        pthread_mutex_lock(&s_mx);
        shape = s_aspect;
        for (i = 0; i < 3; i++) eye[i] = 0.5f * (s_views[0].pos[i] + s_views[1].pos[i]);
        pthread_mutex_unlock(&s_mx);
        frame = boxed && shape > fr ? (float)(fr / shape) : 1.0f;
        size = !X.in_race && g_aspect_menus_wide ? g_aspect_menu_2d : 1.0f;
    }
    for (k = 0; k < 2; k++) {
        XrSpaceLocation loc = { XR_TYPE_SPACE_LOCATION };
        const XrSpaceLocationFlags need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT |
                                          XR_SPACE_LOCATION_POSITION_VALID_BIT;
        float r[4], raw[3], u, v;
        if (!X.focused || X.aim_space[k] == XR_NULL_HANDLE ||
            XR_FAILED(xrLocateSpace(X.aim_space[k], X.local, t, &loc)) || (loc.locationFlags & need) != need) {
            s_aim_have[k] = 0;
            continue;
        }
        r[0] = loc.pose.orientation.x; r[1] = loc.pose.orientation.y;
        r[2] = loc.pose.orientation.z; r[3] = loc.pose.orientation.w;
        org[k][0] = loc.pose.position.x; org[k][1] = loc.pose.position.y; org[k][2] = loc.pose.position.z;
        ot_vr_aim_dir(r, raw);
        ot_vr_aim_smooth(s_aim_s[k], &s_aim_have[k], raw);
        hand[k].tracked = 1;
        memcpy(hand[k].dir, s_aim_s[k], sizeof hand[k].dir);
        hand[k].hit = scr && ot_vr_aim_hit(&s, org[k], s_aim_s[k], hit[k], &u, &v) &&
                      ot_vr_aim_menu(u, v, frame, size, &hand[k].mx, &hand[k].my);
    }
    pthread_mutex_lock(&s_mx);
    s_pt.hand[0] = hand[0];
    s_pt.hand[1] = hand[1];
    s_pt.picker = X.adapter.picker_open;
    idle = !s_pt.show && s_pt.idle;
    show = s_pt.show || idle; which = s_pt.which ? 1 : 0; item = s_pt.on_item;
    pthread_mutex_unlock(&s_mx);
    if (!show || !hand[which].hit || X.adapter.picker_open || !point_art()) return 0;
    for (len = 0.0f, i = 0; i < 3; i++) { up[i] = hit[which][i] - org[which][i]; len += up[i] * up[i]; }
    len = sqrtf(len);
    if (len < 0.2f) return 0;
    /* the beam from 5 cm ahead of the hand to the screen */
    for (i = 0; i < 3; i++) mid[i] = org[which][i] + up[i] * (0.5f + 0.025f / len);
    point_quad(&q[0], 2, mid, up, eye, idle ? 0.007f : 0.012f, len - 0.05f);
    /* the dot: about 1.4 degrees across, 2 cm in front of the screen */
    for (d = 0.0f, i = 0; i < 3; i++) { mid[i] = eye[i] - hit[which][i]; d += mid[i] * mid[i]; }
    d = sqrtf(d);
    if (d < 0.2f) return 1;
    for (i = 0; i < 3; i++) mid[i] = hit[which][i] + mid[i] * 0.02f / d;
    up[0] = up[2] = 0.0f; up[1] = 1.0f;
    point_quad(&q[1], item ? 1 : 0, mid, up, eye, d * 0.025f, d * 0.025f);
    return 2;
}

/* ── the controllers in the menus (OT_VR_SHOW_PADS; ot_vr_pads.h) ─────────
 * Per hand a handle and a plate, layers at their real place like the beam. */
static Sc s_psc[2];                     /* a hand's sheet, ot_vr_pads_art.h */
static int s_ps_look[2];

/* Drawn once, on the processor, then copied in (a blit: the swapchain is made
 * to be drawn into, not written to). */
static int pads_art(int hand)
{
    Sc *c = &s_psc[hand];
    uint8_t *px;
    GLuint tex = 0, fb = 0;
    uint32_t idx = 0;
    if (c->has_image) return 1;
    if (!(px = (uint8_t *)malloc(OT_VPA_W * OT_VPA_H * 4u))) return 0;
    ot_vpa_draw(px, hand, X.sc_srgb, point_on());
    if (!gd_begin(c, OT_VPA_W, OT_VPA_H, &idx)) { free(px); return 0; }
    glDisable(GL_SCISSOR_TEST);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, X.sc_srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, OT_VPA_W, OT_VPA_H, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, c->fbo[idx]);
    glBlitFramebuffer(0, 0, OT_VPA_W, OT_VPA_H, 0, OT_VPA_H, OT_VPA_W, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, c->fbo[idx]);
    glDeleteFramebuffers(1, &fb);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &tex);
    free(px);
    gd_end(c);
    return 1;
}

/* wm: the picture's width in metres, 0 = the plate's own scale */
static void pads_quad(XrCompositionLayerQuad *q, int hand, int what, const float p[3], const float r[4], float wm, float hm)
{
    int x, w;
    ot_vpa_cell(what, &x, &w);
    if (wm <= 0.0f) {
        const float m = OT_VR_PAD_PLATE_R / (float)OT_VPA_R;
        wm = m * (float)w; hm = m * (float)OT_VPA_H;
    }
    gd_quad(q, &s_psc[hand], wm, hm, 0.0f, 0.0f);
    q->space = X.local;
    q->subImage.imageRect.offset.x = x;
    q->subImage.imageRect.extent.width = w;
    q->pose.position.x = p[0]; q->pose.position.y = p[1]; q->pose.position.z = p[2];
    q->pose.orientation.x = r[0]; q->pose.orientation.y = r[1];
    q->pose.orientation.z = r[2]; q->pose.orientation.w = r[3];
}

/* Returns how many of q[6] to show. */
static int pads_layers(XrCompositionLayerQuad q[6], XrTime t)
{
    const XrSpaceLocationFlags need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT |
                                      XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    float eye[3], head[4];
    int k, i, n = 0, bt;
    if (!ot_vr_pads_on()) return 0;
    pthread_mutex_lock(&s_mx);
    bt = s_pt.bt;
    memcpy(head, s_views[0].rot, sizeof head);
    for (i = 0; i < 3; i++) eye[i] = 0.5f * (s_views[0].pos[i] + s_views[1].pos[i]);
    pthread_mutex_unlock(&s_mx);
    if (!ot_vr_pads_visible(!X.in_race || otrm_any_open(), bt, X.focused, X.adapter.picker_open)) {
        s_ps_look[0] = s_ps_look[1] = 0;
        return 0;
    }
    for (k = 0; k < 2; k++) {
        XrSpaceLocation g = { XR_TYPE_SPACE_LOCATION }, a = { XR_TYPE_SPACE_LOCATION };
        OtVrPadPlace o;
        float gp[3], gq[4], aq[4], at[3], x, y, rad;
        if (!pads_art(k)) continue;
        if (X.hand_space[k] == XR_NULL_HANDLE || X.aim_space[k] == XR_NULL_HANDLE ||
            XR_FAILED(xrLocateSpace(X.hand_space[k], X.local, t, &g)) || (g.locationFlags & need) != need ||
            XR_FAILED(xrLocateSpace(X.aim_space[k], X.local, t, &a)) || (a.locationFlags & need) != need) continue;
        gp[0] = g.pose.position.x; gp[1] = g.pose.position.y; gp[2] = g.pose.position.z;
        gq[0] = g.pose.orientation.x; gq[1] = g.pose.orientation.y; gq[2] = g.pose.orientation.z; gq[3] = g.pose.orientation.w;
        aq[0] = a.pose.orientation.x; aq[1] = a.pose.orientation.y; aq[2] = a.pose.orientation.z; aq[3] = a.pose.orientation.w;
        ot_vr_pads_place(gp, gq, aq, eye, &o);
        s_ps_look[k] = ot_vr_pads_looked(s_ps_look[k], eye, head, &o);
        pads_quad(&q[n++], k, OT_VPA_HANDLE, o.handle, o.handle_q, OT_VR_PAD_HANDLE_W, o.handle_len);
        pads_quad(&q[n++], k, !o.front ? OT_VPA_BACK : !s_ps_look[k] ? OT_VPA_PLAIN : X.in_race ? OT_VPA_RIDE : OT_VPA_MENU,
                  o.plate, o.plate_q, 0.0f, 0.0f);
        /* the control held now lights up */
        for (i = 0; i < OT_VPA_NCTL && !(X.held[k] & (1 << i)); i++) { }
        if (o.front && i < OT_VPA_NCTL) {
            ot_vpa_control(i, k, &x, &y, &rad);
            ot_vr_pads_on_plate(&o, x, y, at);
            /* its ring is 38 of the picture's 96 pixels from the middle */
            rad *= OT_VR_PAD_PLATE_R * 1.15f / 38.0f;
            pads_quad(&q[n++], k, OT_VPA_GLOW, at, o.plate_q, 96.0f * rad, (float)OT_VPA_H * rad);
        }
    }
    return n;
}

static void frame(void)
{
    XrFrameWaitInfo wi = { XR_TYPE_FRAME_WAIT_INFO };
    XrFrameState fs = { XR_TYPE_FRAME_STATE };
    XrFrameBeginInfo bi = { XR_TYPE_FRAME_BEGIN_INFO };
    XrFrameEndInfo ei = { XR_TYPE_FRAME_END_INFO };
    ScreenLayer quad[2];
    XrCompositionLayerProjection proj = { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
    XrCompositionLayerProjectionView pv[2];
    const XrCompositionLayerBaseHeader *layers[12], *scr = NULL;   /* 2 screens, 6 controllers, 2 beam, 1 panel */
    XrCompositionLayerQuad pk, gq, pt[2], ps[6];
    double aspect;
    int k;

    if (XR_FAILED(xrWaitFrame(X.session, &wi, &fs))) return;
    if (XR_FAILED(xrBeginFrame(X.session, &bi))) return;
    read_input(fs.predictedDisplayTime);
    apply_rumble();
    locate_views(&fs);
    if (fs.shouldRender) copy_latest_frame();

    ei.displayTime = fs.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = 0;
    ei.layers = layers;
    pthread_mutex_lock(&s_mx);
    aspect = s_aspect;
    pthread_mutex_unlock(&s_mx);
    if (fs.shouldRender && X.show == 2 && X.sc[0].has_image && X.sc[1].has_image) {
        if (X.show_world) {
            /* in the scene: each eye where it was when the game drew it,
             * the compositor turns that into where it is now */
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
            /* the 3D screen: each eye sees its own picture on it */
            layers[0] = screen_layer(&quad[0], &X.sc[0], XR_EYE_VISIBILITY_LEFT, aspect);
            layers[1] = screen_layer(&quad[1], &X.sc[1], XR_EYE_VISIBILITY_RIGHT, aspect);
            ei.layerCount = 2;
            scr = layers[0];
        }
    } else if (fs.shouldRender && X.show >= 1 && X.sc[0].has_image) {
        layers[0] = screen_layer(&quad[0], &X.sc[0], XR_EYE_VISIBILITY_BOTH, aspect);
        ei.layerCount = 1;
        scr = layers[0];
    }
    if (fs.shouldRender && ei.layerCount > 0) {
        int n = pads_layers(ps, fs.predictedDisplayTime);
        for (k = 0; k < n; k++) layers[ei.layerCount++] = (const XrCompositionLayerBaseHeader *)&ps[k];
    }
    {
        int n = point_layers(pt, scr, fs.predictedDisplayTime);
        for (k = 0; k < n; k++) layers[ei.layerCount++] = (const XrCompositionLayerBaseHeader *)&pt[k];
    }
    if (fs.shouldRender && X.adapter.picker_open && picker_draw(X.adapter.pick, ot_xr_mode())) {
        picker_layer(&pk);
        layers[ei.layerCount++] = (const XrCompositionLayerBaseHeader *)&pk;
    } else if (fs.shouldRender && ei.layerCount > 0 && guide_layer(&gq)) {
        layers[ei.layerCount++] = (const XrCompositionLayerBaseHeader *)&gq;
    }
    xrEndFrame(X.session, &ei);
}

static void *xr_thread(void *arg)
{
    JNIEnv *env = NULL;
    int has_refresh = 0, has_touch_plus = 0;
    OtVrConfig cfg;
    (void)arg;
    (*s_vm)->AttachCurrentThread(s_vm, &env, NULL);
    if (!eglMakeCurrent(s_dpy, s_xr_surf, s_xr_surf, s_xr_ctx)) {
        LOG("eglMakeCurrent on the XR thread failed: 0x%x", eglGetError());
        goto fail;
    }
    ot_vr_config_default(&cfg);
    ot_vr_config_from_env(&cfg);
    ot_vr_adapter_init(&X.adapter, &cfg);
    if (!xr_create_instance(&has_refresh, &has_touch_plus) || !xr_create_session(has_refresh) ||
        !xr_create_actions(has_touch_plus) || !blit_init()) {
        LOG("OpenXR unavailable: the game stays in its window");
        goto fail;
    }
    s_dome_ok = ot_dome_warp_init();    /* the context is current here, as for blit_init */
    LOG("dome warp: %s", !s_dome_ok ? "unavailable (plain copy)" : ot_dome_warp_enabled() ? "on" : "off (OT_XR_DOME_WARP=0)");
    LOG("OpenXR session created");
    for (;;) {
        if (!poll_events()) break;
        if (X.session_running) frame();
        else usleep(20000);
    }
    LOG("session ended: closing the game");
    if (X.session) xrDestroySession(X.session);
    if (X.instance) xrDestroyInstance(X.instance);
    exit(0);                            /* the activity goes with the process */
fail:
    s_running = 0;
    eglMakeCurrent(s_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    (*s_vm)->DetachCurrentThread(s_vm);
    return NULL;
}

#endif /* __ANDROID__ */
