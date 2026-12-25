/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * pad_pause_test.c -- host test of the pause on focus loss with a Bluetooth
 * pad: the real port/src/posix/ot_pad.c, with a made-up pad in place of SDL
 * and made-up Touch controllers in place of quest/ot_xr.c.
 *
 *   cc -std=gnu11 -DOT_XR=1 -I port/src -I port/src/quest -I <SDL2 headers> \
 *      port/quest/tests/pad_pause_test.c port/src/quest/ot_pad_source.c -o pad_pause_test
 *   ./pad_pause_test
 * Not on Windows, add: -I port/src/posix/compat -I xboxrecomp/src -I xboxrecomp/include
 */
#define SDL_MAIN_HANDLED
#include <windows.h>
#include <xinput.h>
#define XInputGetState   game_get_state
#define XInputSetState   game_set_state
#define GetAsyncKeyState game_key_state
#include "../../src/posix/ot_pad.c"

/* ── the made-up pad ── */
static Uint32 t_ms = 1000;
static int    bt_on;
static int    meta_on;                  /* the system's own entry for the Touch controllers */
static int    bt2_on;                   /* a second real pad */
static int    bt2_b, bt2_l;             /* it holds B; what it was told to rumble */
static int    meta_last;                /* where it is listed: 0 first, 1 last */
static Uint32 bt_buttons;               /* 1 << SDL_GameControllerButton */
static Sint16 bt_axis[SDL_CONTROLLER_AXIS_MAX];
static int    bt_l, bt_r, xr_l, xr_r;  /* what each one was last told to rumble */
static int    obj;                      /* what the opaque pointers point at */
static int    meta_obj, obj2;
enum { D_PAD, D_PAD2, D_META, D_NONE };
/* which one is number i of the list */
static int dev(int i)
{
    int o[3], n = 0, k;
    if (meta_on && !meta_last) o[n++] = D_META;
    if (bt_on) o[n++] = D_PAD;
    if (bt2_on) o[n++] = D_PAD2;
    if (meta_on && meta_last) o[n++] = D_META;
    k = i >= 0 && i < n ? o[i] : D_NONE;
    return k;
}
#define IS_META(i) (dev(i) == D_META)
static int of(const void *c) { return c == (void *)&meta_obj ? D_META : c == (void *)&obj2 ? D_PAD2 : D_PAD; }

Uint32 SDL_GetTicks(void) { return t_ms; }
Uint32 SDL_WasInit(Uint32 f) { return f; }
int SDL_InitSubSystem(Uint32 f) { (void)f; return 0; }
SDL_bool SDL_SetHint(const char *n, const char *v) { (void)n; (void)v; return SDL_TRUE; }
SDL_mutex *SDL_CreateMutex(void) { return (SDL_mutex *)&obj; }
int SDL_LockMutex(SDL_mutex *m) { (void)m; return 0; }
int SDL_UnlockMutex(SDL_mutex *m) { (void)m; return 0; }
int SDL_NumJoysticks(void) { return meta_on + bt_on + bt2_on; }
SDL_bool SDL_IsGameController(int i) { (void)i; return SDL_TRUE; }
const char *SDL_JoystickNameForIndex(int i) { return IS_META(i) ? "Device 0x0123456789ABCDEF" : "DualSense Wireless Controller"; }
Uint16 SDL_JoystickGetDeviceVendor(int i) { return IS_META(i) ? 0x2833 : 0x054C; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int i) { return 10 + dev(i); }
SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *j) { return 10 + of(j); }
SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *c) { return (SDL_Joystick *)c; }
SDL_GameController *SDL_GameControllerOpen(int i) { return (SDL_GameController *)(IS_META(i) ? &meta_obj : dev(i) == D_PAD2 ? &obj2 : &obj); }
void SDL_GameControllerClose(SDL_GameController *c) { (void)c; }
SDL_bool SDL_GameControllerGetAttached(SDL_GameController *c) { int d = of(c); return (d == D_META ? meta_on : d == D_PAD2 ? bt2_on : bt_on) ? SDL_TRUE : SDL_FALSE; }
Uint8 SDL_GameControllerGetButton(SDL_GameController *c, SDL_GameControllerButton b) { int d = of(c); return d == D_META ? 0 : d == D_PAD2 ? bt2_b && b == SDL_CONTROLLER_BUTTON_B : (bt_buttons >> b) & 1; }
Sint16 SDL_GameControllerGetAxis(SDL_GameController *c, SDL_GameControllerAxis a) { return of(c) == D_PAD ? bt_axis[a] : 0; }
int SDL_GameControllerRumble(SDL_GameController *c, Uint16 l, Uint16 r, Uint32 ms) { (void)ms; if (of(c) == D_PAD2) bt2_l = l; else { bt_l = l; bt_r = r; } return 0; }
const Uint8 *SDL_GetKeyboardState(int *n) { static Uint8 k[SDL_NUM_SCANCODES]; *n = SDL_NUM_SCANCODES; return k; }

/* ── the made-up Touch controllers ── */
static OtXrPad  s_pad_touch;
static int      s_running = 1, s_touch_active = 1;
static int      s_pause_req, s_pause_polls;
static uint32_t s_pause_t0;

int  ot_xr_mode(void) { return 0; }
void ot_xr_set_mode(int m) { (void)m; }
void ot_xr_point_pad(int pad_in_charge, OtXrPad *p) { (void)pad_in_charge; (void)p; }   /* the menu pointer: off */
void ot_xr_rumble(uint16_t l, uint16_t r) { xr_l = l; xr_r = r; }
/* as in ot_xr.c: Start alone for 4+ reads and 100+ ms, marked as a pause */
int ot_xr_get_pad(OtXrPad *pad)
{
    int on = s_running && s_touch_active;
    if (on) *pad = s_pad_touch; else memset(pad, 0, sizeof *pad);
    if (s_running && s_pause_req) {
        if (s_pause_polls++ == 0) s_pause_t0 = t_ms;
        if (s_pause_polls > 3 && t_ms - s_pause_t0 >= 100) {
            s_pause_req = 0;
        } else {
            memset(pad, 0, sizeof *pad);
            pad->buttons = 0x0010;
            pad->pause = 1;
            on = 1;
        }
    }
    return on;
}

/* ── the game ── */
static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); fails++; } } while (0)
static XINPUT_GAMEPAD g;
static int starts;                      /* Start going down */

static void frames(int n)
{
    while (n-- > 0) {
        XINPUT_STATE st;
        WORD was = g.wButtons;
        t_ms += 16;
        if (XInputGetState(0, &st) != ERROR_SUCCESS) memset(&st, 0, sizeof st);
        g = st.Gamepad;
        if ((g.wButtons & ~was) & XINPUT_GAMEPAD_START) starts++;
    }
}

static void idle(void)
{
    bt_buttons = 0;
    memset(bt_axis, 0, sizeof bt_axis);
    memset(&s_pad_touch, 0, sizeof s_pad_touch);
    frames(5);
    starts = 0;
}

static void lose_focus(void) { s_pause_req = 1; s_pause_polls = 0; }

int main(void)
{
    int touch_awake;
    ot_pad_init();

    /* the Touch controllers lie beside the player (awake), or sleep */
    for (touch_awake = 1; touch_awake >= 0; touch_awake--) {
        s_touch_active = touch_awake;
        bt_on = 1;
        t_ms += 1000;                   /* the next look for new pads */
        bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
        frames(5);
        CHECK(g.wButtons == XINPUT_GAMEPAD_A && s_src.src == OT_SRC_PAD, "the pad plays");
        idle();

        lose_focus();
        frames(60);
        CHECK(starts == 1, "idle pad, focus lost: one pause");
        CHECK(!(g.wButtons & XINPUT_GAMEPAD_START), "and Start is let go");
        CHECK(s_src.src == OT_SRC_PAD, "the pad is still the one in use");
        bt_axis[SDL_CONTROLLER_AXIS_LEFTX] = 12000;
        frames(2);
        CHECK(g.sThumbLX == 12000, "a stick less than half way still steers");

        /* steering a little and holding a grab while focus goes */
        starts = 0;
        bt_buttons = 1u << SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
        lose_focus();
        frames(2);
        CHECK(g.wButtons == (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_LEFT_SHOULDER) && g.sThumbLX == 12000,
              "in use: Start on top of what the pad holds");
        frames(60);
        CHECK(starts == 1 && s_src.src == OT_SRC_PAD, "in use: one pause, still the pad");
        idle();
    }

    /* a real press on a Touch controller still takes over, Menu (Start) too */
    s_touch_active = 1;
    s_pad_touch.buttons = XINPUT_GAMEPAD_START;
    frames(3);
    CHECK(s_src.src == OT_SRC_TOUCH && g.wButtons == XINPUT_GAMEPAD_START && starts == 1,
          "Touch Menu pressed: Touch, and Start arrives");
    idle();
    CHECK(s_src.src == OT_SRC_TOUCH, "let go: stays Touch");

    /* Touch in use, the pad idle: one pause, and Touch stays */
    lose_focus();
    frames(60);
    CHECK(starts == 1 && s_src.src == OT_SRC_TOUCH, "Touch in use: one pause, still Touch");
    s_pad_touch.lx = 12000;
    frames(2);
    CHECK(g.sThumbLX == 12000, "Touch still steers");
    idle();

    /* a Touch press right after the pause takes over from the pad */
    bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
    frames(2);
    idle();
    CHECK(s_src.src == OT_SRC_PAD, "back to the pad");
    lose_focus();
    frames(20);
    s_pad_touch.buttons = XINPUT_GAMEPAD_A;
    frames(2);
    CHECK(s_src.src == OT_SRC_TOUCH && g.wButtons == XINPUT_GAMEPAD_A, "Touch A after the pause: Touch");
    idle();

    /* rumble: only the controller in use, and it moves along on a change */
    {
        XINPUT_VIBRATION v = { 30000, 20000 }, off = { 0, 0 };
        CHECK(XInputSetState(0, &v) == ERROR_SUCCESS && xr_l == 30000 && xr_r == 20000 && !bt_l && !bt_r, "rumble: Touch only");
        bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
        frames(2);
        CHECK(s_src.src == OT_SRC_PAD && bt_l == 30000 && bt_r == 20000 && !xr_l && !xr_r, "rumble moves to the pad");
        idle();
        v.wLeftMotorSpeed = 10000;
        XInputSetState(0, &v);
        CHECK(bt_l == 10000 && !xr_l && !xr_r, "rumble: the pad only");
        s_pad_touch.buttons = XINPUT_GAMEPAD_A;
        frames(2);
        CHECK(xr_l == 10000 && !bt_l && !bt_r, "rumble moves back to Touch");
        XInputSetState(0, &off);
        CHECK(!xr_l && !xr_r && !bt_l && !bt_r, "rumble off");
        idle();
        CHECK(XInputSetState(1, &v) == ERROR_DEVICE_NOT_CONNECTED, "no second pad: no rumble");
    }

    /* no pad at all, the Touch controllers awake or asleep */
    bt_on = 0;
    for (touch_awake = 1; touch_awake >= 0; touch_awake--) {
        s_touch_active = touch_awake;
        t_ms += 1000;
        idle();
        lose_focus();
        frames(60);
        CHECK(starts == 1 && !(g.wButtons & XINPUT_GAMEPAD_START), "no pad: one pause");
    }

    /* the system's own entry for the Touch controllers comes first */
    {
        XINPUT_STATE st;
        s_touch_active = 1;
        t_ms += 1000;
        idle();
        CHECK(s_src.src == OT_SRC_TOUCH, "no pad: Touch");
        meta_on = 1;
        t_ms += 1000;
        frames(2);
        CHECK(s_src.src == OT_SRC_TOUCH, "Meta's own entry doesn't take over");
        s_pad_touch.lx = 12000;
        frames(2);
        CHECK(g.sThumbLX == 12000, "a gentle push on Touch still steers");
        idle();
        bt_on = 1;
        t_ms += 1000;
        bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
        frames(3);
        CHECK(s_src.src == OT_SRC_PAD && g.wButtons == XINPUT_GAMEPAD_A, "a Bluetooth pad after it plays as player 1");
        CHECK(XInputGetState(1, &st) == ERROR_DEVICE_NOT_CONNECTED, "and nobody is player 2");
        idle();

        /* it goes and comes back while the pad is steering a little */
        bt_axis[SDL_CONTROLLER_AXIS_LEFTX] = 12000;
        for (meta_last = 0; meta_last < 2; meta_last++) {
            int k, ok = 1;
            for (k = 0; k < 400; k++) {
                meta_on = (k / 100) & 1;
                frames(1);
                ok &= s_src.src == OT_SRC_PAD && g.sThumbLX == 12000;
            }
            CHECK(ok, "it goes and comes back: the pad steers in every read");
        }
        idle();

        /* the pad is there first, then the entry */
        bt_on = meta_on = 0;
        frames(100);
        meta_last = 1;
        bt_on = 1;
        frames(100);
        meta_on = 1;
        frames(100);
        bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
        frames(2);
        CHECK(s_src.src == OT_SRC_PAD && g.wButtons == XINPUT_GAMEPAD_A, "pad first: player 1");
        CHECK(XInputGetState(1, &st) == ERROR_DEVICE_NOT_CONNECTED, "pad first: nobody is player 2");
        idle();

        /* two real pads and the entry: it takes neither one's place */
        meta_last = 0;
        bt2_on = 1;
        frames(100);
        bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
        frames(2);
        CHECK(g.wButtons == XINPUT_GAMEPAD_A, "two pads: the first one is player 1");
        bt2_b = 1;
        frames(5);
        CHECK(g.wButtons == XINPUT_GAMEPAD_A, "both pressed: the one in use stays");
        bt_buttons = 0;
        frames(2);
        CHECK(g.wButtons == XINPUT_GAMEPAD_B && s_src.src == OT_SRC_PAD, "the other pad drives player 1 too");
        for (int k = 1; k < 4; k++)
            CHECK(XInputGetState((DWORD)k, &st) == ERROR_DEVICE_NOT_CONNECTED, "two pads: never a second player");
        {   /* the rumble goes to the one in use only */
            XINPUT_VIBRATION v = { 30000, 20000 }, off = { 0, 0 };
            bt_l = bt_r = 0;
            XInputSetState(0, &v);
            CHECK(bt2_l == 30000 && !bt_l && !xr_l, "rumble: the other pad only");
            CHECK(XInputSetState(1, &v) == ERROR_DEVICE_NOT_CONNECTED, "no rumble for a second player");
            bt2_b = 0;
            bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
            frames(2);
            CHECK(g.wButtons == XINPUT_GAMEPAD_A && bt_l == 30000 && !bt2_l, "back to the first, and the rumble with it");
            XInputSetState(0, &off);
        }
        /* the one in use is switched off: the one left plays */
        bt_buttons = 0;
        bt_on = 0;
        frames(100);
        bt2_b = 1;
        frames(2);
        CHECK(g.wButtons == XINPUT_GAMEPAD_B, "the first one off: the other plays");
        CHECK(XInputGetState(1, &st) == ERROR_DEVICE_NOT_CONNECTED, "still one player");
        /* Touch takes over, and gives back */
        bt2_b = 0;
        s_pad_touch.buttons = XINPUT_GAMEPAD_X;
        frames(2);
        CHECK(g.wButtons == XINPUT_GAMEPAD_X && s_src.src == OT_SRC_TOUCH, "Touch takes over from the second pad");
        idle();
        bt2_on = 0;
        bt_on = 1;
        frames(100);
        bt_buttons = 1u << SDL_CONTROLLER_BUTTON_A;
        frames(2);
        idle();

        /* only the entry: Touch plays, a press at once */
        bt_on = 0;
        frames(100);
        CHECK(s_src.src == OT_SRC_TOUCH, "only the entry: Touch");
        s_pad_touch.buttons = XINPUT_GAMEPAD_A;
        frames(1);
        CHECK(g.wButtons == XINPUT_GAMEPAD_A, "only the entry: a Touch press arrives in the same read");
        idle();
    }

    if (fails) { printf("%d FAILED\n", fails); return 1; }
    printf("pad_pause_test: all passed\n");
    return 0;
}
