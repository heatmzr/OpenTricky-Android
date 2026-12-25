/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * vr_point_test.c -- host test of pointer-or-stick (port/src/quest/ot_vr_point.c):
 * every row of "Who is in charge".
 *
 *   cc -std=c11 -Wall -I port/src/quest port/quest/tests/vr_point_test.c port/src/quest/ot_vr_point.c -lm -o vr_point_test
 *   ./vr_point_test
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ot_vr_point.h"

static int fails, checks;
#define CHECK(c, msg) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); fails++; } } while (0)

static OtVrPoint S;
static OtVrPointIn I;
static OtVrPointOut O;
static int hovers, clicks, drags, cancels, unmasked;
static float yaw[2];

static void aim(int h, float deg)
{
    yaw[h] = deg;
    I.hand[h].dir[0] = sinf(deg * 0.0174533f);
    I.hand[h].dir[1] = 0.0f;
    I.hand[h].dir[2] = -cosf(deg * 0.0174533f);
}
static void zero(void) { hovers = clicks = drags = cancels = unmasked = 0; }
static void step(void)
{
    I.now_ms += 14;
    ot_vr_point_step(&S, &I, &O);
    hovers += O.event == OT_VRP_HOVER; clicks += O.event == OT_VRP_CLICK;
    drags += O.event == OT_VRP_DRAG; cancels += O.cancel;
    if (I.hand[S.hand].trigger > 20 && !O.mask[S.hand]) unmasked++;
}
static void run(int ms) { int t; for (t = 0; t < ms; t += 14) step(); }
/* turns the hand by deg over ms, the spot on the menu with it */
static void turn(int h, float deg, int ms)
{
    int i, n = ms / 14;
    float a = yaw[h], x = I.hand[h].mx;
    for (i = 1; i <= n; i++) {
        aim(h, a + deg * (float)i / (float)n);
        I.hand[h].mx = x + 8.0f * deg * (float)i / (float)n;
        step();
    }
}
static void fresh(uint32_t t0)
{
    int h;
    memset(&I, 0, sizeof I);
    I.now_ms = t0;
    ot_vr_point_init(&S);
    for (h = 0; h < 2; h++) { aim(h, 0); I.hand[h].tracked = 1; I.hand[h].mx = 200; I.hand[h].my = 200; }
    I.hand[1].hit = 1;
    zero();
}
static void pointing(uint32_t t0) { fresh(t0); run(500); turn(1, 12, 200); run(400); zero(); }

static void all(uint32_t t0)
{
    /* the stick first; a turn on purpose brings the beam */
    fresh(t0); run(2000); CHECK(!O.show, "at rest: no beam");
    turn(1, 4, 1500); CHECK(!O.show, "slow drift: no beam");
    turn(1, 12, 200); CHECK(O.show && O.hand == 1, "turned on purpose: beam");
    fresh(t0); I.hand[1].hit = 0; turn(1, 40, 300); CHECK(!O.show, "turned, not at the screen: no beam");

    /* resting marks once; sweeping marks nothing */
    pointing(t0); run(1000); CHECK(hovers == 0, "same spot: marked once only");
    turn(1, 20, 600); CHECK(hovers == 0, "sweep: nothing marked on the way");
    run(300); CHECK(hovers == 1, "rest: marked");

    /* pointer -> stick, at once, and the job is dropped */
    pointing(t0); I.lx = 20000; step(); CHECK(!O.show && O.cancel, "stick: beam gone at once");
    I.lx = 0; turn(1, 12, 200); CHECK(!O.show, "turned right after the stick: stays the stick's");
    run(1000); CHECK(!O.show, "resting hand: still no beam");
    turn(1, 12, 200); CHECK(O.show, "turned a second later: beam back");
    I.buttons = 0x1000; step(); CHECK(!O.show, "face button: beam gone"); I.buttons = 0;
    pointing(t0); I.buttons = 0x0300; run(500); CHECK(O.show && !cancels, "squeezed grips: stays the pointer's"); I.buttons = 0;
    pointing(t0); I.lx = 8000; run(100); CHECK(O.show, "stick drift: stays the pointer's");

    /* aiming away and back */
    pointing(t0); I.hand[1].hit = 0; step(); CHECK(!O.show && !O.cancel, "aimed away: beam gone, no cancel");
    I.hand[1].hit = 1; step(); CHECK(O.show, "aimed back: beam");
    I.hand[1].tracked = 0; step(); CHECK(!O.show, "tracking lost: no beam");

    /* the trigger */
    pointing(t0); I.hand[1].trigger = 60; step(); CHECK(clicks == 0 && O.mask[1], "light pull: no click, masked");
    I.hand[1].trigger = 255; I.hand[1].mx += 5; step();
    CHECK(clicks == 1, "pull: click");
    CHECK(fabsf(O.ev_x - S.sent_x) < .01f && fabsf(O.ev_x - I.hand[1].mx) > 4, "the kick: the marked spot counts");
    run(500); CHECK(clicks == 1 && drags <= 1 && hovers == 0, "held: one click");
    turn(1, 10, 300); CHECK(drags > 5, "moved while held: drag");
    I.blocked = 1; run(100); CHECK(O.mask[1] && !O.show, "next screen, still held: masked, no beam");
    I.blocked = 0; run(100); CHECK(clicks == 1, "back while held: no second click");
    I.blocked = 1; I.hand[1].trigger = 0; step(); CHECK(!O.mask[1], "let go: free");
    I.hand[1].trigger = 255; step(); CHECK(!O.mask[1], "in the race the trigger is the game's");
    CHECK(clicks == 1, "and is no click");
    pointing(t0); I.hand[1].trigger = 255; step(); I.lx = 30000; run(200);
    CHECK(O.mask[1] && !O.show, "stick with the trigger held: masked until let go");
    pointing(t0); I.hand[0].trigger = 255; I.hand[0].hit = 0; step(); CHECK(!O.mask[0] && !clicks, "other hand off the screen: its trigger is the game's");

    /* pulled before the beam came: no click */
    fresh(t0); run(500); I.hand[1].trigger = 255; run(50); turn(1, 12, 200); run(100);
    CHECK(O.show && clicks == 0, "pulled before the beam: no click");

    /* the other hand */
    pointing(t0); I.hand[0].hit = 1; turn(0, 12, 200); CHECK(O.show && O.hand == 0, "other hand turned: its beam");
    pointing(t0); I.hand[0].hit = 1; I.hand[0].trigger = 255; step(); step();
    CHECK(O.show && O.hand == 0 && clicks == 0 && O.mask[0], "other hand's first pull: beam only");
    I.hand[0].trigger = 0; step(); I.hand[0].trigger = 255; step(); CHECK(clicks == 1, "its second pull chooses");

    /* a Bluetooth pad */
    pointing(t0); I.pad_in_charge = 1; step(); CHECK(!O.show && O.cancel, "pad: beam gone");
    run(3000); turn(1, 40, 300); CHECK(!O.show, "pad in charge: motion ignored");
    I.hand[1].trigger = 255; I.pad_in_charge = 0; step();
    CHECK(O.show && clicks == 0 && O.mask[1], "trigger takes over: beam, no choice");
    run(300); CHECK(clicks == 0, "held: still none");
    I.hand[1].trigger = 0; step(); I.hand[1].trigger = 255; step(); CHECK(clicks == 1, "next pull chooses");
    pointing(t0); I.pad_in_charge = 1; run(100); I.pad_in_charge = 0; I.buttons = 0x1000; step(); I.buttons = 0; run(500);
    CHECK(!O.show, "a button takes over: the stick's");
    turn(1, 12, 200); CHECK(!O.show, "within a second of it: still"); run(1000); turn(1, 12, 200);
    CHECK(O.show, "then a turn: beam");

    /* a panel or the race */
    pointing(t0); I.blocked = 1; step(); CHECK(!O.show && O.cancel, "panel up: no beam, dropped");
    I.blocked = 0; step(); CHECK(O.show, "panel gone: beam");
}

static int idles;
static void irun(int ms) { int t; for (t = 0; t < ms; t += 14) { step(); idles += O.idle; CHECK(!(O.idle && O.show), "never both beams"); } }
static void idle_fresh(uint32_t t0) { fresh(t0); I.idle_beam = 1; idles = 0; }

/* the waiting beam (idle_beam: the controllers are shown) */
static void idle(uint32_t t0)
{
    idle_fresh(t0); step(); CHECK(O.idle && !O.show && O.hand == 1, "menu opens: a beam at once");
    irun(3000); CHECK(!hovers && !clicks, "it marks nothing");
    I.hand[1].trigger = 60; step(); CHECK(O.mask[1] && !clicks, "light pull: masked, no choice");
    I.hand[1].trigger = 255; step(); CHECK(clicks == 1 && O.show && O.mask[1], "pull: chooses there");
    run(300); CHECK(clicks == 1, "held: once"); I.hand[1].trigger = 0; run(300); CHECK(O.show, "and the pointer has the menu");

    idle_fresh(t0); step(); I.ly = 30000; step(); CHECK(!O.idle && !O.show, "stick: no beam");
    I.ly = 0; irun(900); CHECK(!idles, "nor right after it"); irun(400); CHECK(O.idle && !hovers, "a second later it waits again");
    turn(1, 12, 200); CHECK(O.show, "turned on purpose: the pointer");

    /* A opens the next screen and is still held there */
    idle_fresh(t0); I.blocked = 1; run(100); I.buttons = 0x1000; run(50); CHECK(!O.idle, "blocked: none");
    I.blocked = 0; run(50); CHECK(!O.idle, "still held: none"); I.buttons = 0; step(); CHECK(O.idle, "let go: there at once");
    I.lx = 30000; step(); I.lx = 0; irun(500); CHECK(!idles, "the stick there takes it away");

    idle_fresh(t0); I.pad_in_charge = 1; irun(2000); CHECK(!idles, "Bluetooth pad: none");
    idle_fresh(t0); I.hand[1].hit = 0; irun(500); CHECK(!idles, "aimed elsewhere: none");
    I.hand[0].hit = 1; step(); CHECK(O.idle && O.hand == 0, "the hand that aims at it has it");
    I.hand[1].trigger = 255; step(); CHECK(!O.mask[1] && !clicks, "the other trigger is the game's");
    idle_fresh(t0); I.blocked = 1; I.hand[1].trigger = 255; run(200); I.blocked = 0; run(200);
    CHECK(!clicks && !O.idle, "pulled since before the menu: no choice");
    I.hand[1].trigger = 0; step(); step(); CHECK(O.idle, "let go: the beam");
}

int main(void)
{
    all(1000u);
    all(0xFFFFFF00u);           /* the clock wraps */
    idle(1000u);
    idle(0xFFFFFF00u);
    printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
