/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * test_touch.c -- the touch controls' logic (port/src/android/ot_touch.c) on
 * the PC, without a phone: fingers in, the console pad out.
 *
 *   gcc -O1 -I port/src/android port/android/tests/test_touch.c \
 *       port/src/android/ot_touch.c port/src/android/ot_tablet.c -lm -o build/test_touch && build/test_touch
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ot_touch.h"

extern uint32_t ot_touch_test_now;
extern int ot_touch_test_ready;
static int s_haptics[4];
void ot_phone_haptic(int kind) { if (kind >= 0 && kind < 4) s_haptics[kind]++; }

#define W 2340
#define H 1080
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static float s_lx[64], s_ly[64];           /* where each finger was last: a lift comes from there */
static void at(long long id, float x, float y) { s_lx[id & 63] = x; s_ly[id & 63] = y; }
static void down(long long id, float x, float y) { at(id, x, y); ot_touch_finger(1, 0, id, x / W, y / H); }
static void move(long long id, float x, float y) { at(id, x, y); ot_touch_finger(0, 0, id, x / W, y / H); }
static void up_at(long long id, float x, float y) { ot_touch_finger(0, 1, id, x / W, y / H); }
static void up(long long id) { up_at(id, s_lx[id & 63], s_ly[id & 63]); }
static OtTouchPad pad(void) { OtTouchPad p; CHECK(ot_touch_get_pad(&p), "pad not active"); return p; }

/* the game shows frames until the port's press (pause in a race, Back) is over */
static void press_over(void)
{
    OtTouchPad p;
    int i;
    for (i = 0; i < 12; i++) {
        ot_touch_screen(W, H, 80, 0, 0, 30);
        ot_touch_test_now += 16;
        (void)ot_touch_get_pad(&p);
    }
    CHECK(!(p.buttons & 0x2010), "the port's press ends, got %04x", p.buttons);
}

static void where(int c, float *x, float *y, float *r);
/* The game: reads at 60 Hz into 8 places; each shown frame takes the reads
 * that are still there (count modulo 8) (with none it waits for one) and acts on a new Start only: riding
 * it opens the pause menu, in the menu it is "continue". frame_ms: how long a
 * frame takes. The finger is on PAUSE from t0 to t1 (t1 < 0: Back instead).
 * menu: the touch layer is told that the menu is up. Counts opens, closes.
 * ride_bit 0x2000: Back in the pause menu's question instead: Circle = "no". */
static uint16_t ride_bit = 0x0010;
static void ride(int frame_ms, int t0, int t1, int menu, int *opens, int *closes)
{
    uint16_t ring[8] = { 0 }, prev = 0;
    float x, y, r;
    int t, next = frame_ms, wr = 0, rd = 0, open = 0, isdown = 0;
    uint32_t base;
    OtTouchPad p;
    *opens = *closes = 0;
    ot_touch_test_now += 2000;
    ot_touch_set_paused(0);
    ot_touch_set_context(0, 0);
    if (ride_bit == 0x0010) ot_touch_set_context(1, 1);
    else ot_touch_set_paused(1);
    (void)ot_touch_get_pad(&p);
    where(TC_START, &x, &y, &r);
    base = ot_touch_test_now;
    for (t = 0; t < 12000; t++) {
        ot_touch_test_now = base + (uint32_t)t;
        if (t == t0) { if (t1 < 0) ot_touch_back(); else { down(50, x, y); isdown = 1; } }
        if (isdown && t == t1) { up(50); isdown = 0; }
        if (t % 17 == 0) { (void)ot_touch_get_pad(&p); ring[wr] = p.buttons; wr = (wr + 1) & 7; }
        if (t >= next && rd != wr) {
            for (; rd != wr; rd = (rd + 1) & 7) {
                if ((ring[rd] & ride_bit) && !(prev & ride_bit)) { if (open) (*closes)++; else (*opens)++; open = !open; }
                prev = ring[rd];
            }
            ot_touch_screen(W, H, 80, 0, 0, 30);
            next = t + frame_ms;
            if (menu && ride_bit == 0x0010) ot_touch_set_paused(open);
        }
    }
    ot_touch_set_paused(0);
}

static void where(int c, float *x, float *y, float *r)
{
    OtTouchView v;
    ot_touch_view(&v);
    *x = v.cx[c]; *y = v.cy[c]; *r = v.r[c];
}

int main(void)
{
    OtTouchPad p;
    OtTouchView v;
    float x, y, r, x2, y2, r2;
    int c, d;

    putenv("OT_TOUCH=auto");
    ot_touch_init(NULL);
    ot_touch_screen(W, H, 80, 0, 0, 30);        /* a camera hole on the left, a gesture bar */
    ot_touch_set_context(1, 1);                 /* a race, on the ground */

    /* every race control on screen, inside the safe area, none overlapping */
    ot_touch_view(&v);
    CHECK(v.visible && v.layout == TL_RACE, "race layout");
    for (c = TC_CROSS; c < TC_COUNT; c++) {
        if (!v.on[c]) continue;
        CHECK(v.cx[c] - v.r[c] >= 80 && v.cx[c] + v.r[c] <= W && v.cy[c] - v.r[c] >= 0 && v.cy[c] + v.r[c] <= H - 30,
              "control %d off the safe area", c);
        CHECK(v.r[c] >= 0.035f * H, "control %d under 48 dp", c);
        for (d = c + 1; d < TC_COUNT; d++) {
            float dx = v.cx[c] - v.cx[d], dy = v.cy[c] - v.cy[d];
            if (v.on[d] && c != TC_EDIT && d != TC_EDIT)
                CHECK(dx * dx + dy * dy > (v.r[c] + v.r[d]) * (v.r[c] + v.r[d]) * 0.95f, "controls %d and %d overlap", c, d);
        }
        /* the top quarter is the HUD's */
        if (c != TC_EDIT) CHECK(v.cy[c] - v.r[c] > 0.25f * H, "control %d in the HUD's top quarter", c);
    }

    /* jump: hold, release */
    where(TC_CROSS, &x, &y, &r);
    ot_touch_test_now = 1000;
    down(1, x, y);
    p = pad(); CHECK(p.buttons == 0x1000, "cross held: A, got %04x", p.buttons);
    ot_touch_test_now = 1400;
    up(1);
    p = pad(); CHECK(p.buttons == 0, "cross released, got %04x", p.buttons);
    CHECK(s_haptics[OT_HAPTIC_CLICK] == 1, "a click on the jump");

    /* a quick tap, down and up between two reads: the game still gets it,
     * once, for a short while; a press it did read is not stretched */
    ot_touch_test_now = 1500;
    down(1, x, y); up(1);
    p = pad(); CHECK(p.buttons == 0x1000, "quick tap: A at the next read, got %04x", p.buttons);
    ot_touch_test_now = 1530;
    p = pad(); CHECK(p.buttons == 0x1000, "quick tap: still A in the next frame, got %04x", p.buttons);
    ot_touch_test_now = 1560;
    p = pad(); CHECK(p.buttons == 0, "quick tap over, got %04x", p.buttons);
    down(1, x, y);
    p = pad(); CHECK(p.buttons == 0x1000, "held: A");
    up(1);
    p = pad(); CHECK(p.buttons == 0, "a read press ends at the lift, got %04x", p.buttons);
    /* a quick grab-and-flick: grab and square arrive together */
    {
        float lx, ly, lr;
        where(TC_L1, &lx, &ly, &lr);
        ot_touch_test_now = 1700;
        down(2, lx, ly); move(2, lx + 0.07f * H, ly + 0.14f * H); up(2);
        p = pad(); CHECK((p.buttons & 0x4100) == 0x4100, "quick flick: L1 + square together, got %04x", p.buttons);
        ot_touch_test_now = 1800;
        p = pad(); CHECK(p.buttons == 0, "quick flick over, got %04x", p.buttons);
        /* the usual Uber: the grab held and read, then a flick down and the
         * lift before the next read: grab + square arrive together */
        down(2, lx, ly);
        p = pad(); CHECK(p.buttons == 0x0100, "grab read, got %04x", p.buttons);
        move(2, lx + 0.02f * H, ly + 0.15f * H); up(2);
        p = pad(); CHECK((p.buttons & 0x4100) == 0x4100, "read grab, then a quick flick: grab + square, got %04x", p.buttons);
        ot_touch_test_now = 1900;
        p = pad(); CHECK(p.buttons == 0, "Uber over, got %04x", p.buttons);
        /* a grab read, then lifted as it was: nothing more */
        down(2, lx, ly); p = pad(); up(2);
        p = pad(); CHECK(p.buttons == 0, "a read grab lifted: nothing, got %04x", p.buttons);
        /* a quick press nobody reads for half a second is dropped */
        down(2, lx, ly); up(2);
        ot_touch_test_now = 2500;
        p = pad(); CHECK(p.buttons == 0, "an unread quick press half a second on: dropped, got %04x", p.buttons);
        /* the app left the screen: a stored press is gone */
        ot_touch_test_now = 2600;
        down(2, lx, ly); up(2);
        ot_touch_finger(0, 0, -1, 0, 0);
        p = pad(); CHECK(p.buttons == 0, "app left: stored press gone, got %04x", p.buttons);
        /* two quick grabs, one after the other: each on its own, in order */
        {
            float rx, ry, rr;
            where(TC_R1, &rx, &ry, &rr);
            ot_touch_test_now = 3000; down(2, lx, ly);
            ot_touch_test_now = 3005; up(2);
            ot_touch_test_now = 3010; down(3, rx, ry);
            ot_touch_test_now = 3015; up(3);
            p = pad(); CHECK(p.buttons == 0x0100, "L1 then R1 unread: L1 first, got %04x", p.buttons);
            ot_touch_test_now = 3050;
            p = pad(); CHECK(p.buttons == 0x0100, "L1 then R1: still L1, got %04x", p.buttons);
            ot_touch_test_now = 3070;
            p = pad(); CHECK(p.buttons == 0x0200, "L1 then R1: then R1, got %04x", p.buttons);
            ot_touch_test_now = 3125;
            p = pad(); CHECK(p.buttons == 0, "L1 then R1 over, got %04x", p.buttons);
            /* L1 read and past its time, no read since, then R1: R1 only */
            down(2, lx, ly); up(2);
            p = pad(); CHECK(p.buttons == 0x0100, "L1 read, got %04x", p.buttons);
            ot_touch_test_now = 3300; down(3, rx, ry);
            ot_touch_test_now = 3305; up(3);
            p = pad(); CHECK(p.buttons == 0x0200, "L1 long over, then R1: R1 only, got %04x", p.buttons);
            ot_touch_test_now = 3400; (void)pad();
            /* fingers down together: one press, both at once */
            down(2, lx, ly); ot_touch_test_now = 3403; down(3, rx, ry);
            ot_touch_test_now = 3406; up(2); up(3);
            p = pad(); CHECK(p.buttons == 0x0300, "L1 and R1 together: both, got %04x", p.buttons);
            ot_touch_test_now = 3500;
            p = pad(); CHECK(p.buttons == 0, "both over, got %04x", p.buttons);
            /* the same grab twice, both unread: two presses, up between them */
            down(2, lx, ly); up(2);
            ot_touch_test_now = 3510; down(2, lx, ly);
            ot_touch_test_now = 3515; up(2);
            p = pad(); CHECK(p.buttons == 0x0100, "L1 twice: the first, got %04x", p.buttons);
            ot_touch_test_now = 3570;
            p = pad(); CHECK(p.buttons == 0, "L1 twice: up between, got %04x", p.buttons);
            ot_touch_test_now = 3575;
            p = pad(); CHECK(p.buttons == 0x0100, "L1 twice: the second, got %04x", p.buttons);
            ot_touch_test_now = 3630;
            p = pad(); CHECK(p.buttons == 0, "L1 twice over, got %04x", p.buttons);
            /* Back in a race, then a menu before the next read: no Start there */
            ot_touch_back();
            ot_touch_set_context(0, 0);
            p = pad(); CHECK(p.buttons == 0, "race over: Back's Start doesn't reach the menu, got %04x", p.buttons);
            ot_touch_back();                    /* Back in a menu: Circle, also when that changes the screen */
            ot_touch_set_context(1, 1);
            p = pad(); CHECK(p.buttons == 0x2000, "menu's Back stays, got %04x", p.buttons);
            press_over(); ot_touch_test_now = 3830; (void)pad();
            ot_touch_set_paused(1);             /* the pause menu: Back is no, never Start (yes) */
            ot_touch_back();
            p = pad(); CHECK(p.buttons == 0x2000, "paused: Back is Circle, got %04x", p.buttons);
            ot_touch_set_hidden(1);
            press_over(); ot_touch_test_now = 4030; (void)ot_touch_get_pad(&p);
            ot_touch_back(); (void)ot_touch_get_pad(&p);
            CHECK(p.buttons == 0x2000, "paused, controls hidden: Back is Circle, got %04x", p.buttons);
            ot_touch_set_hidden(0);
            press_over(); (void)pad();
            ot_touch_set_paused(0);
            ot_touch_back();
            p = pad(); CHECK(p.buttons == 0x0010, "racing: Back is Start, got %04x", p.buttons);
            press_over(); ot_touch_test_now = 4450;
            /* a race, a menu and a race again before the next read: gone */
            down(2, lx, ly); up(2);
            ot_touch_set_context(0, 0); ot_touch_set_context(1, 1);
            p = pad(); CHECK(p.buttons == 0, "screen changed and back: stored press gone, got %04x", p.buttons);
            /* a pad is connected, a touch showed the controls: the regular
             * check for pads doesn't take a press away */
            ot_touch_set_hidden(1);
            down(4, W * 0.5f, H * 0.5f); up(4); (void)pad();
            ot_touch_test_now = 4470;
            down(2, lx, ly); up(2);
            ot_touch_set_hidden(1);
            p = pad(); CHECK(p.buttons == 0x0100, "pads checked again: the press stays, got %04x", p.buttons);
            ot_touch_set_hidden(0);
            ot_touch_test_now = 4570; (void)pad();
            /* the jump: where the thumb lifts decides whether it is cancelled */
            where(TC_CROSS, &rx, &ry, &rr);
            down(1, rx, ry); (void)pad(); move(1, rx - 2.1f * rr, ry); (void)pad(); up_at(1, rx - 2.5f * rr, ry);
            p = pad(); CHECK(p.buttons == 0x1040, "lifted outside: jump cancelled, got %04x", p.buttons);
            ot_touch_test_now = 4800; (void)pad();
            down(1, rx, ry); (void)pad(); move(1, rx - 2.5f * rr, ry); (void)pad(); up_at(1, rx, ry);
            p = pad(); CHECK(p.buttons == 0, "lifted back on it: a jump, got %04x", p.buttons);
            /* the app left the screen: what the port was pressing ends too */
            ot_touch_test_now = 5050;
            down(1, rx, ry); (void)pad(); move(1, rx - 2.5f * rr, ry); up(1);
            ot_touch_back();
            ot_touch_finger(0, 0, -1, 0, 0);
            p = pad(); CHECK(p.buttons == 0, "app left: no cancel, no Start, got %04x", p.buttons);
        }
    }
    /* the d-pad read, then rolling to another direction as it lifts: no extra direction */
    {
        float dx, dy, dr;
        ot_touch_set_context(0, 0);
        where(TC_DPAD, &dx, &dy, &dr);
        ot_touch_test_now = 2700;
        down(3, dx, dy + 0.7f * dr);
        p = pad(); CHECK(p.buttons == 0x0002, "dpad down read, got %04x", p.buttons);
        move(3, dx + 0.7f * dr, dy); up(3);
        p = pad(); CHECK(p.buttons == 0, "dpad rolled as it lifts: nothing, got %04x", p.buttons);
        ot_touch_set_context(1, 1);
    }
    ot_touch_test_now = 1400;

    /* drag away from jump: L3 then release */
    down(1, x, y);
    move(1, x - 3.0f * r, y - 1.0f * r);
    ot_touch_view(&v); CHECK(v.cancel_armed, "cancel armed");
    up(1);
    p = pad(); CHECK(p.buttons == (0x1000 | 0x0040), "cancel: A + L3, got %04x", p.buttons);
    ot_touch_test_now += 200;
    p = pad(); CHECK(p.buttons == 0, "after the cancel, nothing, got %04x", p.buttons);

    /* grabs: the middle of the pad = all four */
    {
        float gx = 0, gy = 0, gx1, gy1, gr;
        for (c = TC_L1; c <= TC_R2; c++) { where(c, &gx1, &gy1, &gr); gx += gx1 / 4; gy += gy1 / 4; }
        down(2, gx, gy);
        p = pad();
        CHECK(p.buttons == (0x0100 | 0x0200) && p.lt == 255 && p.rt == 255, "four grabs, got %04x lt %d rt %d", p.buttons, p.lt, p.rt);
        up(2);
    }
    /* the seam between L1 and R1 = both */
    where(TC_L1, &x, &y, &r); where(TC_R1, &x2, &y2, &r2);
    down(3, (x + x2) / 2, (y + y2) / 2 - 0.3f * r);       /* on the top seam, a little off it */
    p = pad(); CHECK(p.buttons == (0x0100 | 0x0200) && !p.lt && !p.rt, "L1+R1 seam, got %04x lt %d rt %d", p.buttons, p.lt, p.rt);
    up(3);
    /* slide L1 -> R2 (diagonal, through the gap) = L1 + R2 only... */
    where(TC_R2, &x2, &y2, &r2);
    down(4, x, y);
    move(4, (x + x2) / 2 + 0.3f, (y + y2) / 2 + 0.2f);
    move(4, x2, y2);
    p = pad(); CHECK((p.buttons & 0x0100) && p.rt == 255, "L1 then R2, got %04x rt %d", p.buttons, p.rt);
    /* ... then down onto Square: the tweak (grab + boost) */
    where(TC_SQUARE, &x2, &y2, &r2);
    move(4, x2, y2);
    p = pad(); CHECK((p.buttons & 0x4000) && (p.buttons & 0x0100), "grab + square, got %04x", p.buttons);
    up(4);
    p = pad(); CHECK(p.buttons == 0 && !p.lt && !p.rt, "all released, got %04x", p.buttons);
    /* flick down for the Uber: hold L1, a short stroke down anywhere adds
     * Square; a sideways drift or a small wobble does not */
    where(TC_L1, &x, &y, &r);
    down(4, x, y);
    move(4, x + 0.06f * H, y + 0.02f * H);
    p = pad(); CHECK(!(p.buttons & 0x4000), "grab drift: no square, got %04x", p.buttons);
    move(4, x + 0.06f * H, y + 0.04f * H);
    p = pad(); CHECK(!(p.buttons & 0x4000), "small wobble down: no square, got %04x", p.buttons);
    move(4, x + 0.07f * H, y + 0.14f * H);
    p = pad(); CHECK((p.buttons & 0x4000) && (p.buttons & 0x0100), "flick down: grab + square (Uber), got %04x", p.buttons);
    up(4);
    /* square alone sliding down stays square, nothing else */
    where(TC_SQUARE, &x, &y, &r);
    down(4, x, y);
    move(4, x, y + 0.05f * H);
    p = pad(); CHECK(p.buttons == 0x4000, "square alone, got %04x", p.buttons);
    up(4);

    /* the stick: floating, pushed right past half way = stick + D-pad right */
    down(5, 400, 700);
    move(5, 400 + 0.15f * H, 700);
    p = pad();
    CHECK(p.lx > 30000 && abs(p.ly) < 200 && (p.buttons & 0x0008), "stick right, got lx %d ly %d b %04x", p.lx, p.ly, p.buttons);
    move(5, 400, 700 - 0.15f * H);                 /* up */
    p = pad(); CHECK(p.ly > 30000 && (p.buttons & 0x0001), "stick up, got ly %d b %04x", p.ly, p.buttons);
    move(5, 400 + 0.015f * H, 700);                /* in the dead zone... */
    p = pad(); CHECK(p.lx == 0 && p.ly == 0 && !(p.buttons & 0x000F), "dead zone, got %d %d", p.lx, p.ly);
    move(5, 400 + 0.06f * H, 700);                 /* ...a little past it: small, no D-pad */
    p = pad(); CHECK(p.lx > (int)(0.38f * 32767) && p.lx < 22000 && !(p.buttons & 0x000F), "small push: just past the game dead zone, got %d b %04x", p.lx, p.buttons);
    /* two thumbs at once: stick and jump */
    where(TC_CROSS, &x, &y, &r);
    down(6, x, y);
    p = pad(); CHECK((p.buttons & 0x1000) && p.lx > 0, "stick + jump together");
    up(6); up(5);

    /* shove: a quick swipe on the right, off the buttons */
    ot_touch_test_now = 5000;
    down(7, 0.62f * W, 0.35f * H);
    ot_touch_test_now = 5080;
    move(7, 0.62f * W - 0.12f * H, 0.35f * H);
    p = pad(); CHECK(p.rx < -30000, "shove left, got rx %d", p.rx);
    up(7);
    ot_touch_test_now = 5400;
    p = pad(); CHECK(p.rx == 0, "shove over");

    /* Back in a race = pause */
    ot_touch_back();
    p = pad(); CHECK(p.buttons & 0x0010, "back = start in a race");
    press_over();

    /* menus: the D-pad and Circle; Back = Circle */
    ot_touch_set_context(0, 0);
    ot_touch_view(&v); CHECK(v.layout == TL_MENU && v.on[TC_DPAD] && !v.on[TC_STICK], "menu layout");
    where(TC_DPAD, &x, &y, &r);
    down(8, x, y + 0.7f * r);
    p = pad(); CHECK(p.buttons == 0x0002, "dpad down, got %04x", p.buttons);
    up(8);
    ot_touch_back();
    p = pad(); CHECK(p.buttons & 0x2000, "back = circle in menus");
    press_over();

    /* a controller: hidden, the pad not merged; a touch brings it back */
    ot_touch_set_hidden(1);
    CHECK(!ot_touch_active(), "hidden with a controller");
    { OtTouchPad q; CHECK(!ot_touch_get_pad(&q), "no touch pad with a controller"); }
    down(9, 100, 100); up(9);
    CHECK(ot_touch_active(), "touch brings them back");
    ot_touch_pad_used();
    CHECK(!ot_touch_active(), "the controller used: hidden again");
    /* the phone's Back with a controller: still Circle in a menu, Start in a
     * race, the controls stay hidden, and nothing else comes from touch */
    ot_touch_back();
    { OtTouchPad q; CHECK(ot_touch_get_pad(&q) && q.buttons == 0x2000 && !q.lx && !q.lt,
                          "hidden: back = circle in menus, got %04x", q.buttons); }
    CHECK(!ot_touch_active(), "hidden: back keeps the controls hidden");
    press_over();
    { OtTouchPad q; CHECK(!ot_touch_get_pad(&q), "hidden: back over"); }
    ot_touch_set_context(1, 0);
    ot_touch_back();
    { OtTouchPad q; CHECK(ot_touch_get_pad(&q) && q.buttons == 0x0010, "hidden: back = start in a race, got %04x", q.buttons); }
    CHECK(!ot_touch_active(), "hidden: pause keeps the controls hidden");
    press_over();
    ot_touch_set_context(0, 0);
    ot_touch_set_hidden(0);

    /* the editor: enter, move Cross, done */
    ot_touch_set_context(1, 0);
    where(TC_EDIT, &x, &y, &r);
    down(10, x, y); up(10);
    ot_touch_view(&v); CHECK(v.editing && v.ed_n == 11, "editor open");
    where(TC_CROSS, &x, &y, &r);
    down(11, x, y);
    move(11, x - 100, y - 50);
    up(11);
    where(TC_CROSS, &x2, &y2, &r2);
    CHECK(x2 < x - 90 && y2 < y - 40, "cross moved (%.0f,%.0f -> %.0f,%.0f)", x, y, x2, y2);
    { OtTouchPad q; ot_touch_get_pad(&q); CHECK(q.buttons == 0, "no input while editing"); }
    ot_touch_view(&v);
    down(12, v.ed[5].x + 5, v.ed[5].y + 5); up(12);      /* TILT on */
    ot_touch_view(&v); CHECK(!strcmp(v.ed[5].label, "TILT ON"), "tilt switched on");
    ot_touch_tilt_set(0); ot_touch_view(&v);             /* the game's Options have the same switch */
    CHECK(!ot_touch_tilt_on() && !strcmp(v.ed[5].label, "TILT OFF"), "tilt off from Options");
    ot_touch_tilt_set(1); CHECK(ot_touch_tilt_on(), "tilt on from Options");
    down(12, v.ed[6].x + 5, v.ed[6].y + 5); up(12);      /* EASY on */
    ot_touch_view(&v); CHECK(!strcmp(v.ed[6].label, "EASY ON"), "easy switched on");
    { float re; where(TC_CROSS, &x2, &y2, &re); CHECK(re > 1.14f * r2, "easy: bigger at once"); }
    down(12, v.ed[6].x + 5, v.ed[6].y + 5); up(12);      /* EASY off */
    ot_touch_view(&v); CHECK(!strcmp(v.ed[6].label, "EASY OFF"), "easy switched off");
    down(12, v.ed[7].x + 5, v.ed[7].y + 5); up(12);      /* names: PS -> Xbox */
    ot_touch_view(&v); CHECK(v.labels == 1 && !strcmp(v.ed[7].label, "XBOX NAMES"), "names switched");
    down(12, v.ed[7].x + 5, v.ed[7].y + 5); up(12);
    down(12, v.ed[7].x + 5, v.ed[7].y + 5); up(12);      /* -> GameCube -> PS */
    ot_touch_view(&v); CHECK(v.labels == 0, "names cycle back");
    /* every label fits its box, in two rows that don't overlap, on the
     * phone and on a tablet held upright */
    {
        static const char *const all[] = { "SIZE -", "SIZE +", "FADE -", "FADE +", "STICK FLOAT", "STICK FIXED",
            "TILT ON", "TILT OFF", "EASY ON", "EASY OFF", "XBOX NAMES", "GC NAMES", "PS NAMES", "HIDE/SHOW", "RESET", "DONE" };
        static const int size[2][2] = { { W, H }, { 1600, 2560 } };
        int s, i, j, k;
        for (s = 0; s < 2; s++) {
            ot_touch_screen(size[s][0], size[s][1], 0, 0, 0, 0);
            ot_touch_view(&v);
            for (i = 0; i < v.ed_n; i++) {
                CHECK(v.ed[i].x >= 0 && v.ed[i].x + v.ed[i].w <= size[s][0], "%dx%d: button %d off screen", size[s][0], size[s][1], i);
                for (j = i + 1; j < v.ed_n; j++)
                    CHECK(v.ed[j].x >= v.ed[i].x + v.ed[i].w || v.ed[i].x >= v.ed[j].x + v.ed[j].w ||
                          v.ed[j].y >= v.ed[i].y + v.ed[i].h || v.ed[i].y >= v.ed[j].y + v.ed[j].h,
                          "%dx%d: buttons %d and %d overlap", size[s][0], size[s][1], i, j);
                for (k = 0; k < (int)(sizeof all / sizeof all[0]); k++) {
                    float th = ot_touch_label_h(v.ed[i].w, v.ed[i].h, all[k]);
                    CHECK(strlen(all[k]) * 6.0f * th / 7.0f <= 0.92f * v.ed[i].w + 0.01f, "%dx%d: \"%s\" wider than its box",
                          size[s][0], size[s][1], all[k]);
                    /* readable: a cap height of at least 1/60 of the short side (18 px on a 1080p phone) */
                    CHECK(th >= (size[s][0] < size[s][1] ? size[s][0] : size[s][1]) / 60.0f,
                          "%dx%d: \"%s\" too small (%.1f px)", size[s][0], size[s][1], all[k], th);
                }
            }
            CHECK(v.ed_n == 11 && v.ed[10].y > v.ed[0].y, "%dx%d: more than one row", size[s][0], size[s][1]);
            CHECK(v.ed[10].y + v.ed[10].h < 0.45f * size[s][1], "%dx%d: the rows stay in the top part", size[s][0], size[s][1]);
        }
        ot_touch_screen(W, H, 80, 0, 0, 30);
        ot_touch_view(&v);
    }
    down(12, v.ed[10].x + 5, v.ed[10].y + 5); up(12);     /* DONE */
    ot_touch_view(&v); CHECK(!v.editing, "editor closed");

    /* tilt: centred at the race start, steers, the stick wins, off in menus */
    ot_touch_set_context(0, 0);
    ot_touch_set_context(1, 0);                 /* a race starts: centre on what comes next */
    ot_touch_tilt(93.0f, 1);                    /* held a little turned: that is the middle */
    p = pad(); CHECK(p.lx == 0, "tilt centred, got %d", p.lx);
    ot_touch_tilt(93.0f + 14.0f, 1);            /* turned right by 14 degrees: half lock */
    p = pad(); CHECK(p.lx > 14000 && p.lx < 19000, "tilt right half, got %d", p.lx);
    ot_touch_tilt(93.0f - 40.0f, 1);            /* far left: full */
    p = pad(); CHECK(p.lx == -32767, "tilt left full, got %d", p.lx);
    ot_touch_tilt(93.0f + 1.5f, 1);             /* within the 2.5 degrees: nothing */
    p = pad(); CHECK(p.lx == 0, "tilt dead zone, got %d", p.lx);
    ot_touch_tilt(93.0f - 10.0f, 1);
    down(13, 400, 700); move(13, 400 + 0.15f * H, 700);   /* the stick, full right, wins */
    p = pad(); CHECK(p.lx > 30000, "stick over tilt, got %d", p.lx);
    up(13);
    /* tilt full left, the thumb steering a little right: the thumb steers */
    ot_touch_tilt(93.0f - 40.0f, 1);
    down(13, 400, 700); move(13, 400 + 0.05f * H, 700);
    p = pad(); CHECK(p.lx > 0, "a thumb steering against tilt wins, got %d", p.lx);
    move(13, 400, 700);                         /* the thumb rests in the middle: tilt again */
    p = pad(); CHECK(p.lx == -32767, "thumb in the middle: tilt, got %d", p.lx);
    up(13);
    p = pad(); CHECK(p.lx == -32767, "thumb lifted: tilt, got %d", p.lx);
    /* the thumb pushed up (or down) and a little sideways: not steering, tilt steers */
    down(13, 400, 700); move(13, 400 + 0.03f * H, 700 - 0.15f * H);
    p = pad(); CHECK(p.lx == -32767 && p.ly > 0, "thumb up, a little right: tilt steers, got lx %d ly %d", p.lx, p.ly);
    move(13, 400 - 0.03f * H, 700 + 0.15f * H);
    p = pad(); CHECK(p.lx == -32767 && p.ly < 0, "thumb down, a little left: tilt steers, got lx %d ly %d", p.lx, p.ly);
    up(13);
    ot_touch_tilt(93.0f + 40.0f, 1);            /* tilt full right, the same thumbs */
    down(13, 400, 700); move(13, 400 - 0.03f * H, 700 - 0.15f * H);
    p = pad(); CHECK(p.lx == 32767, "tilt right, thumb up a little left: tilt steers, got %d", p.lx);
    move(13, 400 - 0.12f * H, 700 - 0.15f * H); /* up and well to the left: the thumb steers */
    p = pad(); CHECK(p.lx < 0, "tilt right, thumb up and well left: the thumb steers, got %d", p.lx);
    up(13);
    ot_touch_tilt(93.0f - 10.0f, 1);
    ot_touch_set_context(0, 0);
    p = pad(); CHECK(p.lx == 0, "no tilt in menus, got %d", p.lx);
    ot_touch_tilt(0, 0);

    /* a video: nothing drawn, a tap skips it with Start, no other input */
    ot_touch_video_frame();
    ot_touch_view(&v); CHECK(!v.visible, "hidden during a video");
    down(14, 2000, 900);
    p = pad(); CHECK(p.buttons == 0x0010, "tap skips the video, got %x", p.buttons);
    up(14);
    ot_touch_test_now += 1000;                  /* the video ended */
    ot_touch_view(&v); CHECK(v.visible, "back after the video");

    /* a small push already turns (past the game's 0.38 dead zone); a hard
     * right does not also flip; a light forward lean stays under the game's
     * 0.38 (no flip when a bump tosses you up); full push is full */
    ot_touch_set_context(1, 1);
    ot_touch_test_now += 1000;
    where(TC_STICK, &x2, &y2, &r2);
    down(50, x2, y2);
    move(50, x2 + 0.35f * r2, y2);
    p = pad(); CHECK(p.lx > (int)(0.385f * 32767) && p.ly == 0, "small push turns: lx %d ly %d", p.lx, p.ly);
    move(50, x2 + 1.0f * r2, y2 - 0.12f * r2);
    p = pad(); CHECK(p.lx > 32000 && p.ly < (int)(0.38f * 32767), "hard right, no flip: lx %d ly %d", p.lx, p.ly);
    move(50, x2, y2 - 0.40f * r2);
    p = pad(); CHECK(p.ly > 0 && p.ly < (int)(0.38f * 32767), "light forward lean stays under the game's dead zone: ly %d", p.ly);
    move(50, x2, y2 - 1.0f * r2);
    p = pad(); CHECK(p.ly > 32000 && p.lx == 0, "full up: lx %d ly %d", p.lx, p.ly);
    move(50, x2 + 0.05f * r2, y2);
    p = pad(); CHECK(p.lx == 0, "inside the dead zone: lx %d", p.lx);
    up(50);
    ot_touch_test_now += 300;

    /* the bump latch (liftoff-crash.md): an air without a jump ignores a
     * thumb resting forward until it centres once or 500 ms pass; spins
     * stay live; a jump's air is not latched */
    ot_touch_set_context(1, 1);
    ot_touch_set_rider_event(3);
    where(TC_STICK, &x2, &y2, &r2);
    down(51, x2, y2);
    move(51, x2 + 0.3f * r2, y2 - 1.0f * r2);
    p = pad(); CHECK(p.ly > 30000, "riding, thumb forward: ly %d", p.ly);
    ot_touch_set_context(1, 0);
    ot_touch_set_rider_event(13);
    p = pad(); CHECK(p.ly == 0 && !(p.buttons & 0x0003) && p.lx > 0, "bump: no flip, steering kept: lx %d ly %d b %04x", p.lx, p.ly, p.buttons);
    ot_touch_set_rider_event(16);
    ot_touch_test_now += 200;
    p = pad(); CHECK(p.ly == 0, "bump air goes on: still no flip: ly %d", p.ly);
    move(51, x2 + 1.0f * r2, y2 - 0.1f * r2);
    p = pad(); CHECK(p.lx > 32000 && (p.buttons & 0x0008), "spin stays live: lx %d b %04x", p.lx, p.buttons);
    move(51, x2, y2);
    p = pad();
    move(51, x2, y2 - 1.0f * r2);
    p = pad(); CHECK(p.ly > 30000, "after the thumb centred, a flip is yours: ly %d", p.ly);
    ot_touch_set_context(1, 1);
    ot_touch_set_rider_event(3);
    ot_touch_set_context(1, 0);
    ot_touch_set_rider_event(13);
    p = pad(); CHECK(p.ly == 0, "second bump latches again: ly %d", p.ly);
    ot_touch_test_now += 501;
    p = pad(); CHECK(p.ly > 30000, "after 500 ms a long drop can flip: ly %d", p.ly);
    ot_touch_set_context(1, 1);
    ot_touch_set_rider_event(3);
    ot_touch_set_rider_event(14);
    ot_touch_set_rider_event(10);
    ot_touch_set_context(1, 0);
    ot_touch_set_rider_event(16);
    p = pad(); CHECK(p.ly > 30000, "a jump's air is not latched: ly %d", p.ly);
    ot_touch_set_context(1, 1);
    ot_touch_set_rider_event(12);
    ot_touch_set_context(1, 0);
    ot_touch_set_rider_event(16);
    p = pad(); CHECK(p.ly == 0, "air straight from a landing (13 missed) latches: ly %d", p.ly);
    up(51);
    ot_touch_set_rider_event(-1);
    ot_touch_set_context(1, 1);
    ot_touch_test_now += 300;

    /* steer while holding jump */
    ot_touch_set_context(1, 1);
    ot_touch_test_now += 1000;
    where(TC_CROSS, &x, &y, &r);
    down(40, x, y);
    ot_touch_test_now += 300;
    where(TC_STICK, &x2, &y2, &r2);
    down(41, x2, y2);
    move(41, x2 + 1.0f * r2, y2);
    p = pad(); CHECK(p.lx > 8000, "steer while jump held: lx %d", p.lx);
    CHECK(p.buttons & 0x1000, "jump still held: %04x", p.buttons);
    up(41); up(40);
    ot_touch_test_now += 300;
    /* and the other order: steering, then jump */
    down(42, x2, y2); move(42, x2 - 1.0f * r2, y2);
    down(43, x, y);
    ot_touch_test_now += 300;
    move(42, x2 - 1.1f * r2, y2);
    p = pad(); CHECK(p.lx < -8000 && (p.buttons & 0x1000), "jump while steering: lx %d buttons %04x", p.lx, p.buttons);
    up(43); up(42);
    ot_touch_test_now += 300;

    /* one finger owns the stick: a palm landing beside a steering thumb
     * changes nothing, also when it moves or lifts first */
    down(44, x2, y2); move(44, x2 + 1.0f * r2, y2);
    { int lx0 = pad().lx;
      down(45, x2 - 0.5f * r2, y2 - 1.2f * r2);
      p = pad(); CHECK(p.lx == lx0, "palm beside the thumb: lx %d, was %d", p.lx, lx0);
      move(45, x2 - 1.5f * r2, y2 - 1.2f * r2);
      p = pad(); CHECK(p.lx == lx0, "palm moves: lx %d, was %d", p.lx, lx0);
      up(45);
      p = pad(); CHECK(p.lx == lx0, "palm lifts: lx %d, was %d", p.lx, lx0); }
    up(44);
    p = pad(); CHECK(p.lx == 0, "thumb lifts: lx %d", p.lx);
    /* the palm first, resting: the thumb still gets the stick */
    down(46, x2 - 0.5f * r2, y2 - 1.2f * r2);
    down(47, x2, y2); move(47, x2 - 1.0f * r2, y2);
    p = pad(); CHECK(p.lx < -8000, "thumb after a resting palm: lx %d", p.lx);
    move(46, x2 + 0.5f * r2, y2 - 1.2f * r2);
    p = pad(); CHECK(p.lx < -8000, "the palm rolls: lx %d", p.lx);
    up(46); up(47);
    ot_touch_test_now += 300;

    /* easy mode: bigger race controls, any grab press is a grab
     * (a different one each press), lighter flips in a jump's air only */
    {
        float rn, re, u0, u1;
        unsigned seen = 0;
        int k;
        ot_touch_set_context(1, 1);
        where(TC_CROSS, &x, &y, &rn);
        putenv("OT_TOUCH_EASY=1");
        ot_touch_init(NULL);
        ot_touch_screen(W, H, 80, 0, 0, 30);
        ot_touch_set_context(1, 1);
        ot_touch_test_now += 1000;
        where(TC_CROSS, &x, &y, &re);
        CHECK(re > 1.14f * rn && re < 1.16f * rn, "easy: Cross 15%% bigger (%.1f vs %.1f)", re, rn);
        ot_touch_view(&v);
        for (c = TC_CROSS; c < TC_COUNT; c++) {
            if (!v.on[c] || c == TC_EDIT) continue;
            CHECK(v.cx[c] - v.r[c] >= 80 && v.cx[c] + v.r[c] <= W && v.cy[c] + v.r[c] <= H - 30, "easy: control %d off the safe area", c);
            CHECK(v.cy[c] - v.r[c] > 0.25f * H, "easy: control %d in the HUD's top quarter", c);
            for (d = c + 1; d < TC_COUNT; d++) {
                float dx = v.cx[c] - v.cx[d], dy = v.cy[c] - v.cy[d];
                if (v.on[d] && d != TC_EDIT)
                    CHECK(dx * dx + dy * dy > (v.r[c] + v.r[d]) * (v.r[c] + v.r[d]) * 0.95f, "easy: controls %d and %d overlap", c, d);
            }
        }
        /* the same grab button, pressed eight times: eight grabs, not all the same */
        ot_touch_set_context(1, 0);
        where(TC_L1, &x, &y, &r);
        for (k = 0; k < 8; k++) {
            unsigned g;
            down(60, x, y);
            p = pad();
            g = (p.buttons & 0x0100 ? 1u : 0) | (p.buttons & 0x0200 ? 2u : 0) | (p.lt ? 4u : 0) | (p.rt ? 8u : 0);
            CHECK(g != 0 && !(p.buttons & 0x4000), "easy: press %d is a grab, no boost (b %04x)", k, p.buttons);
            seen |= 1u << g;
            up(60);
            ot_touch_test_now += 100;
        }
        for (k = 0, d = 0; k < 16; k++) d += (seen >> k) & 1u;
        CHECK(d >= 6, "easy: varied grabs (%d different)", d);
        /* the pad's middle too, and flick-down still adds boost (the Uber) */
        down(61, x, y);
        move(61, x, y + 0.14f * H);
        p = pad(); CHECK(p.buttons & 0x4000, "easy: flick down adds boost: %04x", p.buttons);
        up(61);
        /* flips: a 45% push up is a flip in a jump's air, not on the ground */
        where(TC_STICK, &x2, &y2, &r2);
        ot_touch_set_context(1, 1);
        ot_touch_set_rider_event(3);
        down(62, x2, y2);
        move(62, x2, y2 - 0.45f * r2);
        p = pad(); u0 = p.ly / 32767.0f;
        CHECK(u0 < 0.38f, "easy: on the ground a 45%% push stays light: %.2f", u0);
        ot_touch_set_rider_event(14);
        ot_touch_set_rider_event(10);
        ot_touch_set_context(1, 0);
        ot_touch_set_rider_event(16);
        p = pad(); u1 = p.ly / 32767.0f;
        CHECK(u1 > 0.5f, "easy: in a jump's air a 45%% push flips: %.2f", u1);
        move(62, x2 + 0.10f * r2, y2 - 0.10f * r2);
        p = pad(); CHECK(abs(p.ly) < (int)(0.38f * 32767), "easy: a resting thumb does not flip: ly %d", p.ly);
        up(62);
        /* a bump's air stays latched in easy mode */
        ot_touch_set_context(1, 1);
        ot_touch_set_rider_event(3);
        down(63, x2, y2);
        move(63, x2, y2 - 1.0f * r2);
        ot_touch_set_context(1, 0);
        ot_touch_set_rider_event(13);
        ot_touch_set_rider_event(16);
        p = pad(); CHECK(p.ly == 0, "easy: a bump still latches: ly %d", p.ly);
        up(63);
        ot_touch_set_rider_event(-1);
        putenv("OT_TOUCH_EASY=0");
        ot_touch_init(NULL);
        ot_touch_screen(W, H, 80, 0, 0, 30);
        ot_touch_set_context(1, 1);
        ot_touch_test_now += 300;
    }

    /* menu taps near a button: on the button itself the
     * button wins; around it a menu item under the finger wins; with no item
     * the old ring still keeps the tap from the menu (and logs it) */
    {
        extern int ot_touch_test_on_item, ot_touch_test_taps, ot_touch_test_dropped;
        int t0, d0;
        ot_touch_set_context(0, 0);
        ot_touch_test_now += 1000;
        where(TC_CROSS, &x, &y, &r);
        ot_touch_test_on_item = 1;
        down(70, x, y + 0.5f * r); p = pad(); up(70);
        CHECK(p.buttons & 0x1000, "on Cross itself, over an item: Cross (%04x)", p.buttons);
        for (c = 0; c < 6; c++) { ot_touch_screen(W, H, 80, 0, 0, 30); p = pad(); ot_touch_test_now += 50; }
        CHECK(!(p.buttons & 0x1000), "a menu press: over after its minimums (%04x)", p.buttons);
        t0 = ot_touch_test_taps; d0 = ot_touch_test_dropped;
        down(71, x, y + 1.2f * r); p = pad(); up(71);
        CHECK(!(p.buttons & 0x1000) && ot_touch_test_taps == t0 + 1, "1.2x off Cross, over an item: the item (%04x, taps %d)", p.buttons, ot_touch_test_taps - t0);
        down(72, x, y + 1.7f * r); up(72);
        CHECK(ot_touch_test_taps == t0 + 2 && ot_touch_test_dropped == d0, "1.7x off Cross, over an item: the item");
        ot_touch_test_on_item = 0;
        down(73, x, y + 1.2f * r); p = pad(); up(73);
        CHECK(p.buttons & 0x1000, "1.2x off Cross, no item: still Cross (%04x)", p.buttons);
        down(74, x, y + 1.7f * r); up(74);
        CHECK(ot_touch_test_taps == t0 + 2 && ot_touch_test_dropped == d0 + 1, "1.7x off Cross, no item: dropped and logged (taps %d dropped %d)",
              ot_touch_test_taps - t0, ot_touch_test_dropped - d0);
        ot_touch_test_now += 300;
    }

    /* OT_TOUCH_MENU_BUTTONS=auto: a tap-ready menu shows BACK and EDIT only */
    putenv("OT_TOUCH_MENU_BUTTONS=auto");
    ot_touch_init(NULL);
    ot_touch_screen(W, H, 80, 0, 0, 30);
    ot_touch_set_context(0, 0);
    ot_touch_test_now += 1000;
    ot_touch_test_ready = 1;
    ot_touch_view(&v);
    for (c = 0, d = 0; c < TC_COUNT; c++) if (v.on[c] && c != TC_BACK && c != TC_EDIT) d++;
    CHECK(v.on[TC_BACK] && v.on[TC_EDIT] && d == 0, "tap-ready menu: BACK and EDIT only (%d others)", d);
    CHECK(v.cy[TC_BACK] < 0.2f * H && v.cx[TC_BACK] < 0.3f * W, "BACK top left");
    where(TC_BACK, &x, &y, &r);
    down(30, x, y);
    p = pad(); CHECK(!(p.buttons & 0x2000), "BACK held: no circle yet, got %04x", p.buttons);
    up(30);
    /* lift-off: one Circle press of at least 6 reads, 250 ms and 4 frames */
    for (c = 0, d = 0; c < 6; c++) { p = pad(); if (p.buttons & 0x2000) d++; }
    CHECK(d == 6, "BACK lift-off: circle for the first 6 reads (%d)", d);
    p = pad(); CHECK(p.buttons & 0x2000, "BACK: still circle before 250 ms");
    ot_touch_test_now += 300;
    p = pad(); CHECK(p.buttons & 0x2000, "BACK: still circle before 4 frames");
    for (c = 0; c < 4; c++) ot_touch_screen(W, H, 80, 0, 0, 30);
    p = pad(); CHECK(!(p.buttons & 0x2000), "BACK: released after the press, got %04x", p.buttons);
    ot_touch_test_now += 200;
    ot_touch_test_ready = 0;
    ot_touch_view(&v);
    CHECK(!v.on[TC_BACK] && v.on[TC_DPAD] && v.on[TC_CROSS], "untested menu: all buttons, no BACK");
    ot_touch_set_context(1, 0);
    ot_touch_test_ready = 1;
    ot_touch_view(&v);
    CHECK(!v.on[TC_BACK] && v.on[TC_CROSS], "race: unchanged");

    /* a finger held across a screen change does nothing there: lifted soon
     * after the race ends, on no control, it is no menu tap */
    {
    extern int ot_touch_test_on_item, ot_touch_test_taps;
    ot_touch_set_context(1, 0);
    ot_touch_test_ready = 1;
    ot_touch_test_on_item = 1;
    ot_touch_test_now += 1000;
    {
        int taps = ot_touch_test_taps;
        down(31, 0.55f * W, 0.40f * H);         /* the race's open right half: a shove finger */
        ot_touch_set_context(0, 0);             /* the race ends under it */
        ot_touch_test_now += 200;
        up(31);
        CHECK(ot_touch_test_taps == taps, "a finger from the race is no menu tap");
        p = pad(); CHECK(p.buttons == 0, "a finger from the race: nothing, got %04x", p.buttons);
        down(32, 0.55f * W, 0.40f * H); up(32); /* a new tap there is one */
        CHECK(ot_touch_test_taps == taps + 1, "a new finger taps the menu");
    }
    ot_touch_test_on_item = 0;
    }

    /* slow frames (an emulator at 3-4 fps reads every 250-330 ms): a press
     * the port makes for a set time (Back, a tap on a video) still reaches a
     * read, once; at 60 fps it lasts as before; nobody reading: dropped */
    {
        int i, n;
        ot_touch_test_now += 2000;
        ot_touch_set_hidden(0);
        ot_touch_set_context(0, 0);
        p = pad(); CHECK(p.buttons == 0, "slow frames: nothing held, got %04x", p.buttons);
        ot_touch_back();                        /* Back in a menu: Circle */
        ot_touch_test_now += 300;               /* the next read comes 300 ms later */
        p = pad(); CHECK(p.buttons & 0x2000, "slow frames: back reaches the next read, got %04x", p.buttons);
        press_over();
        ot_touch_set_context(1, 0);             /* Back in a race: Start */
        ot_touch_back();
        ot_touch_test_now += 250;
        p = pad(); CHECK(p.buttons & 0x0010, "slow frames: back = start reaches the next read, got %04x", p.buttons);
        press_over();
        ot_touch_set_context(0, 0);
        ot_touch_video_frame();                 /* a video: a quick tap skips it */
        down(40, 2000, 900); up(40);
        ot_touch_test_now += 200;
        ot_touch_video_frame();
        { OtTouchPad q; CHECK(ot_touch_get_pad(&q) && q.buttons == 0x0010, "slow frames: a tap on a video reaches the next read, got %04x", q.buttons); }
        ot_touch_test_now += 1000;              /* the video ended */
        ot_touch_back();                        /* nobody reads for 1.5 s: no late Circle */
        ot_touch_test_now += 1500;
        p = pad(); CHECK(!(p.buttons & 0x2000), "slow frames: an unread back is dropped, got %04x", p.buttons);
        ot_touch_back();                        /* 60 fps: about 120 ms, as before */
        for (i = n = 0; i < 20; i++) {
            ot_touch_screen(W, H, 80, 0, 0, 30);
            p = pad();
            if (p.buttons & 0x2000) n++;
            ot_touch_test_now += 16;
        }
        CHECK(n >= 7 && n <= 8, "60 fps: back held 7-8 reads, got %d", n);
    }

    /* menus: a quick press lasts the menu minimums (6 reads, 250 ms, 4 frames
     * from the first read that had it), as BACK does; in a race it does not */
    {
        int i, n, last;
        ot_touch_test_ready = 0;
        ot_touch_set_context(0, 0);
        ot_touch_test_now += 2000;
        ot_touch_view(&v);
        CHECK(v.layout == TL_MENU && v.on[TC_CROSS], "menu with Cross");
        where(TC_CROSS, &x, &y, &r);
        /* 60 fps: down and up between two reads */
        down(50, x, y); up(50);
        for (i = n = last = 0; i < 40; i++) {
            ot_touch_screen(W, H, 80, 0, 0, 30);
            p = pad();
            if (p.buttons & 0x1000) { n++; last = i; }
            ot_touch_test_now += 16;
        }
        CHECK(n == last + 1 && n >= 15 && n <= 17, "menu quick tap at 60 fps: Cross for 250 ms in one go, got %d reads", n);
        /* 60 fps: read once while down, then lifted: the rest of the press */
        ot_touch_test_now += 500;
        down(51, x, y);
        ot_touch_screen(W, H, 80, 0, 0, 30);
        p = pad(); CHECK(p.buttons & 0x1000, "menu press read while down, got %04x", p.buttons);
        ot_touch_test_now += 16;
        up(51);
        for (i = n = 0; i < 40; i++) {
            ot_touch_screen(W, H, 80, 0, 0, 30);
            p = pad();
            if (p.buttons & 0x1000) n++;
            ot_touch_test_now += 16;
        }
        CHECK(n >= 13 && n <= 16, "menu press read once, then lifted: held to 250 ms in all, got %d more reads", n);
        /* 3 fps: one read every 300 ms, a frame each: 6 reads */
        ot_touch_test_now += 500;
        down(52, x, y); up(52);
        for (i = n = 0; i < 12; i++) {
            ot_touch_screen(W, H, 80, 0, 0, 30);
            p = pad();
            if (p.buttons & 0x1000) n++;
            ot_touch_test_now += 300;
        }
        CHECK(n == 6, "menu quick tap at 3 fps: Cross for 6 reads, got %d", n);
        /* a long press in a menu ends at the lift, as before */
        ot_touch_test_now += 500;
        down(53, x, y);
        for (i = 0; i < 20; i++) { ot_touch_screen(W, H, 80, 0, 0, 30); p = pad(); ot_touch_test_now += 16; }
        up(53);
        ot_touch_screen(W, H, 80, 0, 0, 30);
        p = pad(); CHECK(!(p.buttons & 0x1000), "menu long press: ends at the lift, got %04x", p.buttons);
        /* a race: read once, then lifted: ends at the lift; unread: QUICK_MS */
        ot_touch_set_context(1, 1);
        ot_touch_test_now += 500;
        where(TC_CROSS, &x, &y, &r);
        down(54, x, y);
        p = pad(); CHECK(p.buttons & 0x1000, "race: Cross read while down, got %04x", p.buttons);
        ot_touch_test_now += 16;
        up(54);
        p = pad(); CHECK(!(p.buttons & 0x1000), "race: a read press ends at the lift, got %04x", p.buttons);
        ot_touch_test_now += 500;
        down(55, x, y); up(55);
        for (i = n = 0; i < 20; i++) {
            p = pad();
            if (p.buttons & 0x1000) n++;
            ot_touch_test_now += 16;
        }
        CHECK(n >= 3 && n <= 4, "race quick tap: QUICK_MS only, got %d reads", n);
    }

    {   /* Options > Extras: tilt steering changes one line of the layout file */
        char b[256] = "";
        size_t k;
        FILE *f;
        remove("touch_layout.txt");
        ot_touch_init(".");
        CHECK(ot_touch_tilt_set(1) && ot_touch_tilt_on(), "tilt set: on and kept%s", "");
        ot_touch_init(".");
        CHECK(ot_touch_tilt_on(), "tilt set: read back%s", "");
        if ((f = fopen("touch_layout.txt", "wb")) != NULL) { fputs("opacity 0.30\ntilt on\neasy on\n", f); fclose(f); }
        CHECK(ot_touch_tilt_set(0) && !ot_touch_tilt_on(), "tilt set: off and kept%s", "");
        if ((f = fopen("touch_layout.txt", "r")) != NULL) { k = fread(b, 1, sizeof b - 1, f); b[k] = 0; fclose(f); }
        CHECK(!strcmp(b, "opacity 0.30\ntilt off\neasy on\n"), "tilt set: the other lines stay, got %s", b);
        remove("touch_layout.txt");
    }

    {   /* the trick tutorial: its menu comes up over the ride (menu layout), then the ride goes on */
        extern int ot_touch_test_on_item, ot_touch_test_taps;
        int taps;
        ot_touch_screen(W, H, 80, 0, 0, 30);
        ot_touch_set_context(1, 1);
        ot_touch_test_now += 500;
        ot_touch_test_on_item = 1;              /* a stale answer must not matter in the ride */
        taps = ot_touch_test_taps;
        down(60, W * 0.5f, H * 0.5f); ot_touch_test_now += 60; up(60);
        CHECK(ot_touch_test_taps == taps, "tutorial, riding: a tap is no menu tap%s", "");
        ot_touch_set_context(0, 0);
        ot_touch_test_now += 500;
        down(61, W * 0.5f, H * 0.5f); ot_touch_test_now += 60; up(61);
        CHECK(ot_touch_test_taps == taps + 1, "tutorial menu: the tap goes to the menu%s", "");
        ot_touch_set_context(1, 1);             /* "perform": riding again */
        where(TC_CROSS, &x, &y, &r);
        ot_touch_test_now += 16;
        down(62, x, y);
        p = pad(); CHECK(p.buttons & 0x1000, "tutorial, riding again: Cross at once, got %04x", p.buttons);
        up(62);
        CHECK(ot_touch_test_taps == taps + 1, "tutorial, riding again: Cross is no menu tap%s", "");
        ot_touch_test_on_item = 0;
    }

    {   /* a card before the race ("continue"): the menu layout is on; then the countdown */
        extern int ot_touch_test_on_item, ot_touch_test_taps;
        int taps;
        ot_touch_screen(W, H, 80, 0, 0, 30);
        ot_touch_set_context(0, 0);
        ot_touch_test_now += 500;
        taps = ot_touch_test_taps;
        /* "continue" lies between the middle and the buttons on the right, near Square */
        ot_touch_test_on_item = 1;
        down(63, W * 0.72f, H * 0.82f); ot_touch_test_now += 60; up(63);
        CHECK(ot_touch_test_taps == taps + 1, "card: a tap on continue goes to the menu%s", "");
        p = pad(); CHECK(p.buttons == 0, "card: the tap presses no button itself, got %04x", p.buttons);
        down(64, W * 0.72f, H * 0.82f);         /* still down as the countdown starts */
        ot_touch_set_context(1, 1);
        ot_touch_test_now += 60; up(64);
        CHECK(ot_touch_test_taps == taps + 1, "card gone: its finger is no menu tap%s", "");
        p = pad(); CHECK(!(p.buttons & 0x1000), "card gone: no Cross in the ride, got %04x", p.buttons);
        ot_touch_test_on_item = 0;
    }

    {   /* a pause in a race opens the menu once, at any frame time, and never closes it again */
        static const int fr[] = { 8, 16, 33, 50, 133, 136, 250, 330, 600, 1000 };
        int i, o, n, t0, bad = 0, runs = 0, m;
        for (i = 0; i < (int)(sizeof fr / sizeof fr[0]); i++)
            for (t0 = 40; t0 < 40 + 1100; t0 += 53)
                for (m = 0; m < 2; m++) {
                    static const int len[] = { 5, 60, 300, 1500, -1 };
                    int k;
                    for (k = 0; k < 5; k++) {
                        ride(fr[i], t0, len[k] < 0 ? -1 : t0 + len[k], m, &o, &n);
                        runs++;
                        if ((o != 1 || n) && bad++ < 5)
                            printf("  frames of %d ms, press at %d for %d ms, menu known %d: %d opened, %d closed\n", fr[i], t0, len[k], m, o, n);
                    }
                }
        CHECK(!bad, "pause in a race: %d of %d presses wrong", bad, runs);
        ride_bit = 0x2000;                      /* Back in a menu: one Circle, at any frame time */
        for (bad = runs = i = 0; i < (int)(sizeof fr / sizeof fr[0]); i++)
            for (t0 = 40; t0 < 40 + 1100; t0 += 53) {
                ride(fr[i], t0, -1, 1, &o, &n);
                runs++;
                if ((o != 1 || n) && bad++ < 5) printf("  frames of %d ms, Back at %d: %d taken, %d more\n", fr[i], t0, o, n);
            }
        CHECK(!bad, "Back in a menu: %d of %d presses wrong", bad, runs);
        ride_bit = 0x0010;
        ot_touch_set_paused(1);                 /* Back closes the last menu: its Circle ends with the ride's first read */
        ot_touch_back(); p = pad(); CHECK(p.buttons & 0x2000, "Back in a menu is Circle, got %04x", p.buttons);
        ot_touch_set_paused(0);
        ot_touch_set_context(1, 1);
        p = pad(); CHECK(!(p.buttons & 0x2000), "riding again: no Circle left, got %04x", p.buttons);
        ot_touch_set_context(0, 0);
        ot_touch_back(); ot_touch_test_now += 5000;     /* never read; the next Back counts from its own time */
        ot_touch_back(); p = pad(); CHECK(p.buttons & 0x2000, "a new Back after an unread one, got %04x", p.buttons);
        press_over();
        ot_touch_test_now += 2000;
        ot_touch_set_context(1, 1); (void)pad();
        ot_touch_back();                        /* nobody reads for 4 s: no late pause */
        ot_touch_test_now += 4000;
        p = pad(); CHECK(!(p.buttons & 0x0010), "an unread pause is dropped, got %04x", p.buttons);
        ot_touch_back(); (void)pad();
        ot_touch_set_paused(1);                 /* the menu is up: Start ends at once ("yes" there) */
        p = pad(); CHECK(!(p.buttons & 0x0010), "menu up: Start is over, got %04x", p.buttons);
        ot_touch_set_paused(0);
        p = pad(); CHECK(!(p.buttons & 0x0010), "and doesn't come back, got %04x", p.buttons);
    }

    printf("%s: %d failure(s)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
