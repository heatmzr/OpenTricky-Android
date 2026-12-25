/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_phone.c -- the Android phone build's glue (OT_PHONE; port/android/).
 *
 * Nothing shared changes for the phone: the link wraps four calls
 * (port/posix.cmake, -Wl,--wrap) and this file stands between them.
 *
 *   SDL_GL_SwapWindow       the touch overlay drawn over the finished picture,
 *                           just before it is shown (ot_touch_draw.c)
 *   XInputGetState          player 1's pad = the controller, if any, together
 *                           with the touch controls (as the Quest's Touch
 *                           controllers join it in ot_pad.c)
 *   XInputSetState          the game's rumble also on the phone's own motor
 *                           while you play by touch (OT_TOUCH_RUMBLE)
 *   SDL_GameControllerRumble  a controller SDL cannot rumble itself (a
 *                           DualSense over Bluetooth: Android's own driver
 *                           has it, SDL 2's Android joystick code does not)
 *                           rumbles through Android's InputDevice vibrators
 *
 * Controllers. SDL's HIDAPI PlayStation 5 driver takes a DualSense on USB
 * (Android asks once to let the game use it): buttons, rumble, the light bar
 * and the player lights. Over Bluetooth Android's own driver (hid-playstation)
 * has it and SDL reads it as an Android game controller, with the same
 * button positions. Either way SDL reports buttons by position, as on an
 * Xbox pad -- Cross = A, Circle = B, Square = X, Triangle = Y, L1/R1 = the
 * bumpers, L2/R2 = the triggers, Create = Back, Options = Start -- which is
 * what ot_pad.c and the PS2 layout (ctlscheme.c) expect.
 *
 * Java side: port/android/java/com/opentricky/phone/PhoneActivity.java.
 */
#if defined(__ANDROID__) && defined(OT_PHONE)
#include <windows.h>
#include <xinput.h>
#include <math.h>
int d3d8_VideoFrameNow(void);           /* d3d8_gl_device.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jni.h>
#include <SDL.h>
#include <SDL_system.h>
#include <GLES3/gl3.h>

#include "ot_posix.h"
#include "recomp/recomp_types.h"
#include "ot_touch.h"
#include "ot_padrumble.h"     /* one rumble state per controller */
#include "ot_audio_mix.h"
#include "ot_tapmenu.h"
#include "ot_guide.h"         /* the controls guide, off unless OT_TOUCH_GUIDE */
#include "../ot_racemenu.h"    /* is the pause menu open */

/* ── Hints, before SDL starts (the library is loaded before SDL_main) ── */
__attribute__((constructor)) static void phone_hints(void)
{
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");      /* fingers are fingers, not a mouse */
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");/* Back pauses (ot_touch_back) */
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_PLAYER_LED, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
    /* the accelerometer is read as a sensor (tilt steering), not a joystick */
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
}

/* ── Java (PhoneActivity's static methods) ──────────────────────────── */
static jclass    s_cls;
static jmethodID s_m_haptic, s_m_phone_rumble, s_m_pad_rumble, s_m_insets;
static jmethodID s_m_pad_rumble1;               /* padRumbleOne: one pad */

static void java_init(void)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    jclass c;
    if (!env || !act) { printf("[phone] no activity: no haptics\n"); return; }
    c = (*env)->GetObjectClass(env, act);
    s_cls = (jclass)(*env)->NewGlobalRef(env, c);
    s_m_haptic       = (*env)->GetStaticMethodID(env, s_cls, "haptic", "(I)V");
    s_m_phone_rumble = (*env)->GetStaticMethodID(env, s_cls, "phoneRumble", "(I)V");
    s_m_pad_rumble   = (*env)->GetStaticMethodID(env, s_cls, "padRumble", "(II)V");
    s_m_insets       = (*env)->GetStaticMethodID(env, s_cls, "safeInsets", "()[I");
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        printf("[phone] PhoneActivity's methods are missing: no haptics\n");
        s_m_haptic = s_m_phone_rumble = s_m_pad_rumble = s_m_insets = NULL;
    }
    if (s_cls) {                                /* looked up apart: an older Java lacks it */
        s_m_pad_rumble1 = (*env)->GetStaticMethodID(env, s_cls, "padRumbleOne", "(IIIII)V");
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); s_m_pad_rumble1 = NULL; }
    }
    (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, act);
}

static void java_call_ii(jmethodID m, int a, int b, int two)
{
    JNIEnv *env;
    if (!s_cls || !m || !(env = (JNIEnv *)SDL_AndroidGetJNIEnv())) return;
    if (two) (*env)->CallStaticVoidMethod(env, s_cls, m, (jint)a, (jint)b);
    else     (*env)->CallStaticVoidMethod(env, s_cls, m, (jint)a);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
}

void ot_phone_haptic(int kind) { java_call_ii(s_m_haptic, kind, 0, 0); }

static void read_insets(int in[4])
{
    JNIEnv *env;
    jintArray a;
    in[0] = in[1] = in[2] = in[3] = 0;
    if (!s_cls || !s_m_insets || !(env = (JNIEnv *)SDL_AndroidGetJNIEnv())) return;
    a = (jintArray)(*env)->CallStaticObjectMethod(env, s_cls, s_m_insets);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return; }
    if (a) {
        if ((*env)->GetArrayLength(env, a) >= 4) (*env)->GetIntArrayRegion(env, a, 0, 4, (jint *)in);
        (*env)->DeleteLocalRef(env, a);
    }
}

/* ── Rumble ─────────────────────────────────────────────────────────── */
static SDL_SpinLock s_rlock;
static int s_phone_amp = -1;                 /* last amplitude sent, 0..255 */

static void phone_rumble(int lo, int hi)
{
    int amp = (int)((lo > hi ? lo : hi) / 257.0f * ot_touch_rumble_scale() + 0.5f), send;
    if (amp > 255) amp = 255;
    if (amp < 12) amp = 0;                   /* too weak to feel: off */
    SDL_AtomicLock(&s_rlock);
    send = amp != s_phone_amp;
    s_phone_amp = amp;
    SDL_AtomicUnlock(&s_rlock);
    if (send) java_call_ii(s_m_phone_rumble, amp, 0, 0);
}

/* Which pad this is, in terms Java can find: its USB vendor and product ids,
 * and how many pads with the same two ids come before it in SDL's list.
 * SDL's Android driver and its Java side add pads to their lists in the same
 * order (SDLControllerManager), so the nth "054c:0ce6" here is the nth there.
 * Returns 0 when the pad is not found (Java then rumbles every pad). */
static int pad_key(SDL_GameController *c, int *vendor, int *product, int *nth)
{
    SDL_Joystick *j = c ? SDL_GameControllerGetJoystick(c) : NULL;
    SDL_JoystickID id;
    int i, n;
    if (!j) return 0;
    id = SDL_JoystickInstanceID(j);
    *vendor = SDL_JoystickGetVendor(j);
    *product = SDL_JoystickGetProduct(j);
    *nth = 0;
    for (i = 0, n = SDL_NumJoysticks(); i < n; i++) {
        if (SDL_JoystickGetDeviceInstanceID(i) == id) return 1;
        if (SDL_JoystickGetDeviceVendor(i) == *vendor && SDL_JoystickGetDeviceProduct(i) == *product) (*nth)++;
    }
    return 0;
}

static void java_pad_rumble(int vendor, int product, int nth, int lo, int hi)
{
    JNIEnv *env;
    if (!s_cls || !(env = (JNIEnv *)SDL_AndroidGetJNIEnv())) return;
    if (s_m_pad_rumble1)
        (*env)->CallStaticVoidMethod(env, s_cls, s_m_pad_rumble1, (jint)vendor, (jint)product, (jint)nth, (jint)lo, (jint)hi);
    else if (s_m_pad_rumble)
        (*env)->CallStaticVoidMethod(env, s_cls, s_m_pad_rumble, (jint)lo, (jint)hi);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
}

int __real_SDL_GameControllerRumble(SDL_GameController *c, Uint16 lo, Uint16 hi, Uint32 ms);
int __wrap_SDL_GameControllerRumble(SDL_GameController *c, Uint16 lo, Uint16 hi, Uint32 ms)
{
    int r = __real_SDL_GameControllerRumble(c, lo, hi, ms), send, vendor = 0, product = 0, nth = -1;
    SDL_Joystick *j;
    if (r == 0) return 0;
    /* SDL cannot (Bluetooth): Android's vibrators of this game controller
     * only (ot_padrumble.c keeps each pad's state apart).
     * Sent on a change, and again every 4 s (Java gives each 5 s). */
    j = c ? SDL_GameControllerGetJoystick(c) : NULL;
    SDL_AtomicLock(&s_rlock);
    send = ot_padrumble_should_send(j ? (int)SDL_JoystickInstanceID(j) : -1, lo >> 8, hi >> 8, SDL_GetTicks());
    SDL_AtomicUnlock(&s_rlock);
    if (!send) return 0;
    if (!pad_key(c, &vendor, &product, &nth)) nth = -1;        /* not found: every pad */
    java_pad_rumble(vendor, product, nth, lo >> 8, hi >> 8);
    return 0;
}

/* ── Player 1's pad: the controller and the touch controls together ── */
static DWORD s_touch_seq;
static OtTouchPad s_last_tp;

DWORD __real_XInputGetState(DWORD idx, XINPUT_STATE *st);
DWORD __wrap_XInputGetState(DWORD idx, XINPUT_STATE *st)
{
    DWORD r = __real_XInputGetState(idx, st);
    OtTouchPad tp;
    XINPUT_GAMEPAD *g;
    if (idx == 0 && st && r == ERROR_SUCCESS) {    /* the controller in use: touch hides again */
        const XINPUT_GAMEPAD *q = &st->Gamepad;
        if (q->wButtons || q->bLeftTrigger > 60 || q->bRightTrigger > 60 ||
            abs(q->sThumbLX) > 12000 || abs(q->sThumbLY) > 12000) ot_touch_pad_used();
    }
    if (idx != 0 || !st || !ot_touch_get_pad(&tp)) return r;
    g = &st->Gamepad;
    if (r != ERROR_SUCCESS) memset(st, 0, sizeof *st);
#define OT_BIGGER(a, b) (abs((int)(a)) >= abs((int)(b)) ? (a) : (b))
    g->wButtons |= tp.buttons;
    if (tp.lt > g->bLeftTrigger)  g->bLeftTrigger = tp.lt;
    if (tp.rt > g->bRightTrigger) g->bRightTrigger = tp.rt;
    g->sThumbLX = OT_BIGGER(tp.lx, g->sThumbLX);
    g->sThumbLY = OT_BIGGER(tp.ly, g->sThumbLY);
    g->sThumbRX = OT_BIGGER(tp.rx, g->sThumbRX);
    g->sThumbRY = OT_BIGGER(tp.ry, g->sThumbRY);
#undef OT_BIGGER
    if (memcmp(&tp, &s_last_tp, sizeof tp)) { s_last_tp = tp; s_touch_seq++; }
    st->dwPacketNumber += s_touch_seq << 16;   /* changes when either changes */
    return ERROR_SUCCESS;
}

DWORD __real_XInputSetState(DWORD idx, XINPUT_VIBRATION *v);
DWORD __wrap_XInputSetState(DWORD idx, XINPUT_VIBRATION *v)
{
    DWORD r = __real_XInputSetState(idx, v);
    if (idx == 0 && v && ot_touch_active()) {
        phone_rumble(v->wLeftMotorSpeed, v->wRightMotorSpeed);
        return ERROR_SUCCESS;
    }
    if (idx == 0 && s_phone_amp > 0) phone_rumble(0, 0);    /* a controller took over */
    return r;
}

/* ── SDL events: fingers and Back (any thread: Android sends them from
 * its UI thread, so ot_touch.c locks) ──────────────────────────────── */
static int SDLCALL on_event(void *ud, SDL_Event *e)
{
    (void)ud;
    switch (e->type) {
    case SDL_FINGERDOWN:
        ot_touch_finger(1, 0, (long long)e->tfinger.fingerId, e->tfinger.x, e->tfinger.y);
        break;
    case SDL_FINGERMOTION:
        ot_touch_finger(0, 0, (long long)e->tfinger.fingerId, e->tfinger.x, e->tfinger.y);
        break;
    case SDL_FINGERUP:
        ot_touch_finger(0, 1, (long long)e->tfinger.fingerId, e->tfinger.x, e->tfinger.y);
        break;
    case SDL_KEYDOWN:
        if (e->key.keysym.sym == SDLK_AC_BACK && !e->key.repeat) ot_touch_back();
        break;
    case SDL_APP_WILLENTERBACKGROUND:
        ot_touch_finger(0, 1, -1, 0, 0);      /* every finger up */
        phone_rumble(0, 0);
        break;
    default:
        break;
    }
    return 1;
}

/* ── The game's state: race or menus, riding on the ground ─────────── */
static void read_context(void)
{
    uint32_t app = MEM32(0x001E3C7Cu), lvl, race, st, rider;
    int in_race = 0, ground = 0, ev = -1;
    if (app >= 0x1000u && (lvl = MEM32(app + 0x72Cu)) >= 0x1000u &&
        (race = MEM32(lvl + 0x1Cu)) >= 0x1000u) {
        st = MEM32(race + 0x1Cu);      /* 3 countdown, 4 race (hud_anchor.c race_state) */
        in_race = st == 3u || st == 4u;
        if (in_race && MEM32(race + 0x88u) != 0u && (rider = MEM32(race + 0xC4u)) >= 0x1000u) {
            ev = (int)MEM32(rider + 0x458u);   /* event state: 13 = air without a jump */
            ground = MEM32(rider + 0x454u) == 2u && ev == 3;  /* fps_cap.c */
        }
    }
    /* an in-race menu that takes taps (the record-name keyboard after a
     * race): the menu layout, so short taps reach ot_tapmenu */
    if (in_race && ot_tapmenu_race_menu_up()) in_race = ground = 0;
    ot_touch_set_context(in_race, ground);
    ot_touch_set_paused(otrm_pause() != 0 || otrm_panel(0x9, 0x19D4D8u) != 0);  /* the race's, the replay's */
    ot_touch_set_rider_event(in_race ? ev : -1);   /* the bump latch (liftoff-crash.md) */
}

/* ── Tilt steering (OT_TOUCH_TILT / the editor's TILT): the phone's roll
 * from gravity in the screen's plane. Turning the phone clockwise (as you
 * look at it) turns gravity the other way in the phone's own axes: the
 * angle grows, and ot_touch.c steers right. Either landscape way round,
 * since ot_touch.c centres on the angle you hold. Open only while on. ── */
static void tilt(void)
{
    static SDL_Sensor *acc;
    static float sx, sy;
    float a[3];
    int on = ot_touch_tilt_on();
    if (on && !acc) {
        int i, n;
        if (!SDL_WasInit(SDL_INIT_SENSOR)) SDL_InitSubSystem(SDL_INIT_SENSOR);
        n = SDL_NumSensors();
        for (i = 0; i < n && !acc; i++)
            if (SDL_SensorGetDeviceType(i) == SDL_SENSOR_ACCEL) acc = SDL_SensorOpen(i);
        printf("[phone] tilt steering: %s\n", acc ? "accelerometer open" : "no accelerometer");
        sx = 0.0f; sy = 0.0f;
        if (!acc) { ot_touch_tilt(0, 0); return; }
    } else if (!on && acc) {
        SDL_SensorClose(acc);
        acc = NULL;
        ot_touch_tilt(0, 0);
        return;
    }
    if (!acc) return;
    if (SDL_SensorGetData(acc, a, 3) != 0) { ot_touch_tilt(0, 0); return; }
    /* a little smoothing: no shake from the hands, ~50 ms behind */
    sx += 0.35f * (a[0] - sx);
    sy += 0.35f * (a[1] - sy);
    if (sx * sx + sy * sy < 9.0f) { ot_touch_tilt(0, 0); return; }   /* lying flat: no steering */
    ot_touch_tilt(atan2f(sy, sx) * 57.29578f, 1);
}

/* ── Controllers: count them, light the DualSense ───────────────────── */
static void controllers(void)
{
    static int last = -1;
    static SDL_JoystickID lit[8];
    int i, n = 0, nj;
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) return;
    nj = SDL_NumJoysticks();
    for (i = 0; i < nj; i++) {
        SDL_JoystickID id;
        SDL_GameController *gc;
        int k, done = 0;
        if (!SDL_IsGameController(i)) continue;
        id = SDL_JoystickGetDeviceInstanceID(i);
        gc = SDL_GameControllerFromInstanceID(id);      /* opened by ot_pad.c */
        /* A keyboard, TV remote or the emulator's "qwerty2" shows up as a
         * controller with buttons and a D-pad but no stick: it must not hide
         * the touch controls. Count only what has a real left stick. */
        if (gc && (!SDL_GameControllerHasAxis(gc, SDL_CONTROLLER_AXIS_LEFTX) ||
                   SDL_JoystickNumAxes(SDL_GameControllerGetJoystick(gc)) < 2)) continue;
        n++;
        if (!gc) continue;
        for (k = 0; k < 8; k++) if (lit[k] == id + 1) done = 1;
        if (done) continue;
        for (k = 0; k < 8 && lit[k]; k++) {}
        if (k < 8) lit[k] = id + 1;
        /* the light bar: snow blue-white; nothing happens on pads without one */
        SDL_GameControllerSetLED(gc, 0x40, 0xA0, 0xFF);
        printf("[phone] controller \"%s\" (%s, %s)\n", SDL_GameControllerName(gc),
               SDL_GameControllerGetType(gc) == SDL_CONTROLLER_TYPE_PS5 ? "DualSense" : "other",
               SDL_GameControllerHasRumble(gc) ? "rumble by SDL" : "rumble by Android");
    }
    if (n != last) {
        printf("[phone] %d controller(s): touch controls %s\n", n, n ? "hidden" : "shown");
        last = n;
    }
    ot_touch_set_hidden(n > 0);
}

/* ── Testing in the Android Emulator only: OT_PHONE_GLES_MINOR=1 ───────
 * The emulator's OpenGL ES stops at 3.1; the renderer asks for 3.2 and
 * writes "#version 320 es" shaders, which use nothing 3.1 lacks. With the
 * variable set (env.txt on the emulator; never on a phone) the context
 * asked for is 3.<n> and the shaders say 310. Unset: nothing changes. */
static int s_gles_minor = -2;
static int gles_minor(void)
{
    if (s_gles_minor == -2) {
        const char *e = getenv("OT_PHONE_GLES_MINOR");
        s_gles_minor = e && *e ? atoi(e) : -1;
        if (s_gles_minor >= 0) printf("[phone] emulator test: OpenGL ES 3.%d asked for\n", s_gles_minor);
    }
    return s_gles_minor;
}

int __real_SDL_GL_SetAttribute(SDL_GLattr attr, int value);
int __wrap_SDL_GL_SetAttribute(SDL_GLattr attr, int value)
{
    if (attr == SDL_GL_CONTEXT_MINOR_VERSION && gles_minor() >= 0) value = gles_minor();
    return __real_SDL_GL_SetAttribute(attr, value);
}

/* No OpenGL ES 3.2 (the Android Emulator stops at 3.1, and its settings
 * file kept losing the OT_PHONE_GLES_MINOR line): ask for 3.1 once, and
 * the shaders say 310 as above. A phone that has 3.2 never gets here. */
SDL_GLContext __real_SDL_GL_CreateContext(SDL_Window *w);
SDL_GLContext __wrap_SDL_GL_CreateContext(SDL_Window *w)
{
    SDL_GLContext c = __real_SDL_GL_CreateContext(w);
    int minor = 0;
    if (!c && gles_minor() < 0 && SDL_GL_GetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, &minor) == 0 && minor == 2) {
        printf("[phone] no OpenGL ES 3.2 context (%s): trying 3.1\n", SDL_GetError());
        s_gles_minor = 1;
        __real_SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        c = __real_SDL_GL_CreateContext(w);
        printf("[phone] OpenGL ES 3.1 context: %s\n", c ? "ok" : SDL_GetError());
        if (!c) { s_gles_minor = -1; __real_SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2); }
    }
    return c;
}

void __real_glShaderSource(GLuint sh, GLsizei count, const GLchar *const *str, const GLint *len);
void __wrap_glShaderSource(GLuint sh, GLsizei count, const GLchar *const *str, const GLint *len)
{
    const GLchar *one[16];
    GLchar *fixed[16];
    GLint lens[16];
    GLsizei i;
    if (gles_minor() < 0 || gles_minor() >= 2 || count > 16) { __real_glShaderSource(sh, count, str, len); return; }
    for (i = 0; i < count; i++) {
        size_t n = len && len[i] >= 0 ? (size_t)len[i] : strlen(str[i]);
        fixed[i] = NULL;
        one[i] = str[i];
        lens[i] = (GLint)n;
        if (n >= 15 && !strncmp(str[i], "#version 320 es", 15) && (fixed[i] = (GLchar *)malloc(n + 128)) != NULL) {
            /* 320 -> 310, plus the one 3.2 feature the shaders use */
            static const char k_head[] = "#version 310 es\n#extension GL_EXT_shader_io_blocks : enable\n";
            const GLchar *rest = memchr(str[i], '\n', n);
            size_t skip = rest ? (size_t)(rest + 1 - str[i]) : n;
            memcpy(fixed[i], k_head, sizeof k_head - 1);
            memcpy(fixed[i] + sizeof k_head - 1, str[i] + skip, n - skip);
            lens[i] = (GLint)(sizeof k_head - 1 + n - skip);
            fixed[i][lens[i]] = 0;
            one[i] = fixed[i];
        }
    }
    __real_glShaderSource(sh, count, one, lens);
    for (i = 0; i < count; i++) free(fixed[i]);
}

/* ── Every frame, before it is shown ───────────────────────────────── */
void __real_SDL_GL_SwapWindow(SDL_Window *w);
void __wrap_SDL_GL_SwapWindow(SDL_Window *w)
{
    static int inited;
    static unsigned frame;
    static int ins[4];
    int dw = 0, dh = 0;
    OtTouchView v;
    if (!inited) {
        inited = 1;
        java_init();
        ot_touch_init(ot_android_base());
        ot_guide_init(ot_android_base());
        SDL_AddEventWatch(on_event, NULL);
        printf("[phone] touch controls ready\n");
    }
    SDL_GL_GetDrawableSize(w, &dw, &dh);
    if (frame % 30u == 0u) { controllers(); read_insets(ins); }
    frame++;
    read_context();
    tilt();
    ot_audio_mix_frame();     /* the game's music next to a music app (ot_audio_mix.c) */
    if (d3d8_VideoFrameNow()) ot_touch_video_frame();
    ot_touch_screen(dw, dh, ins[0], ins[1], ins[2], ins[3]);
    ot_touch_view(&v);
    ot_guide_frame(&v, dw, dh);
    if (v.visible && dw > 0 && dh > 0) ot_touch_draw(&v, dw, dh);
    __real_SDL_GL_SwapWindow(w);
}

#endif /* __ANDROID__ && OT_PHONE */
