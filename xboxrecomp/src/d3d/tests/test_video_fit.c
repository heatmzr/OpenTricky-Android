/* PC test of d3d8_video_fit.c: gcc -I.. test_video_fit.c ../d3d8_video_fit.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "d3d8_video_fit.h"
static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)
static unsigned char fb[640 * 480 * 4];
static void frame(int bright, int x0, int y0, int w, int h)
{
    int x, y;
    memset(fb, 0, sizeof fb);
    for (y = y0; y < y0 + h; y++) for (x = x0; x < x0 + w; x++) {
        unsigned char *p = fb + (y * 640 + x) * 4;
        p[0] = p[1] = p[2] = (unsigned char)bright;
    }
}
int main(void)
{
    float uv[4];
    int i, r = 0;
    /* a black opening, a slow fade, then the picture: 576x384 at 32,48 */
    for (i = 0; i < 20; i++) { frame(0, 32, 48, 576, 384); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(!r, "black opening: drawn as before");
    frame(40, 300, 220, 40, 40); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv);
    CHECK(!r, "small fade: not yet");
    for (i = 0; i < 12; i++) { frame(120, 32, 48, 576, 384); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(r, "picture: cropped");
    if (r) {
        printf("uv %.4f %.4f %.4f %.4f -> %.1f x %.1f px, shape %.3f\n", uv[0], uv[1], uv[2], uv[3],
               (uv[2] - uv[0]) * 640, (uv[3] - uv[1]) * 480, ((uv[2] - uv[0]) * 640) / ((uv[3] - uv[1]) * 480));
        CHECK(fabs(uv[0] * 640 - 33) < 2 && fabs(uv[2] * 640 - 607) < 2, "x box");
        CHECK(fabs(uv[1] * 480 - 49) < 2 && fabs(uv[3] * 480 - 431) < 2, "y box");
    }
    frame(0, 0, 0, 1, 1); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv);
    CHECK(r, "a dark scene later does not move it");
    r = d3d8_video_fit_uv(NULL, 2560, 640, 480, uv);
    CHECK(r, "frame shown again");
    for (i = 0; i < 30; i++) d3d8_video_fit_note_present(0);
    frame(120, 0, 0, 640, 480);
    for (i = 0; i < 12; i++) r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv);
    CHECK(!r, "next movie fills the frame: no crop");
    for (i = 0; i < 30; i++) d3d8_video_fit_note_present(0);
    for (i = 0; i < 70; i++) { frame(0, 0, 0, 1, 1); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(!r, "all black movie: as before");
    /* The intro: a logo taller than the movie (574x448), then the movie
     * (574x382): the box follows the movie once it lasts. */
    for (i = 0; i < 30; i++) d3d8_video_fit_note_present(0);
    for (i = 0; i < 15; i++) { frame(120, 34, 16, 574, 448); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(r && fabs((uv[3] - uv[1]) * 480 - 446) < 3, "logo: its own box");
    /* A cut from the logo to the movie: switched on that very frame. */
    frame(200, 34, 49, 574, 382); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv);
    CHECK(r && fabs((uv[3] - uv[1]) * 480 - 380) < 3, "movie: its own box on the cut's frame");
    for (i = 0; i < 19; i++) { frame(200, 34, 49, 574, 382); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(r && fabs((uv[3] - uv[1]) * 480 - 380) < 3, "movie: stays");
    /* A dark scene, bright only in the middle, changes nothing. */
    for (i = 0; i < 40; i++) { frame(120, 200, 150, 240, 180); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(r && fabs((uv[3] - uv[1]) * 480 - 380) < 3 && fabs((uv[2] - uv[0]) * 640 - 572) < 3, "dark scene: box kept");
    /* A wider shot afterwards grows it back. */
    for (i = 0; i < 5; i++) { frame(120, 34, 16, 574, 448); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(r && fabs((uv[3] - uv[1]) * 480 - 446) < 3, "taller again: grown");
    /* Fast dark action: cuts every frame, the picture off the centre: kept. */
    for (i = 0; i < 10; i++) { frame(i & 1 ? 60 : 220, 96 + (i & 1) * 20, 16, 470, 448); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(r && fabs((uv[2] - uv[0]) * 640 - 572) < 3, "dark action off the centre: box kept");
    /* A slow change without a cut (same brightness, shorter): only after 20 frames. */
    for (i = 0; i < 10; i++) { frame(120, 34, 16, 574, 448); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    for (i = 0; i < 19; i++) { frame(120, 34, 49, 574, 382); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv); }
    CHECK(r && fabs((uv[3] - uv[1]) * 480 - 446) < 3, "no cut: not before it lasts");
    frame(120, 34, 49, 574, 382); r = d3d8_video_fit_uv(fb, 2560, 640, 480, uv);
    CHECK(r && fabs((uv[3] - uv[1]) * 480 - 380) < 3, "no cut: after 20 frames");
    printf("%s: %d failure(s)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
