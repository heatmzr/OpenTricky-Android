/* d3d8_video_fit: see d3d8_video_fit.h. Shared by the D3D11, OpenGL (and
 * GLES: Android, the Quest) and Vulkan renderers. */
#include "d3d8_video_fit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIT_DARK        16u     /* a channel above this is picture, not border */
#define FIT_MIN_DOTS    3u      /* bright pixels a row/column needs (noise)  */
#define FIT_MIN_FRAMES  10      /* frames collected before the box is used   */
#define FIT_MAX_FRAMES  60      /* ... and the most, if it stays too small   */
#define FIT_END_PRESENTS 30     /* presents without a movie frame: it ended  */
#define FIT_SHRINK_FRAMES 20    /* frames inside a smaller box before it is taken */
#define FIT_GROW_FRAMES 5       /* frames outside the box before it grows    */
#define FIT_SLACK       4u      /* pixels of difference that are not a change */
#define FIT_CUT_WINDOW  8       /* frames after a cut (or black) that may switch at once */
#define FIT_GRID_X      80      /* the frame sampled for cuts: 80 x 60 */
#define FIT_GRID_Y      60

static int s_on = -1;
static int s_frames, s_locked, s_crop, s_idle;
static unsigned s_x0, s_y0, s_x1, s_y1, s_w, s_h;   /* box: [x0,x1) x [y0,y1) */
static float s_uv[4];
/* After the box is settled: a smaller box the frames keep inside (a logo
 * that fills more of the frame than the movie after it), or frames outside
 * the box. Either becomes the box once it lasts; a cut in the movie hides
 * the change. */
static unsigned s_cx0, s_cy0, s_cx1, s_cy1;
static int s_shrink, s_grow;
/* Cuts: a small grey copy of the last frame. A cut (most of it changed at
 * once), or a black frame, opens a short window in which a new box is taken
 * on its first frame: the switch lands exactly on the cut, never during a
 * shot. Without a cut (a slow fade) the frame counts above decide. */
static unsigned char s_prev[FIT_GRID_X * FIT_GRID_Y];
static int s_have_prev, s_cut_window;

static void cut_check(const unsigned char *fb, unsigned pitch, unsigned w, unsigned h, int has_extent)
{
    unsigned gx, gy, changed = 0, n = FIT_GRID_X * FIT_GRID_Y;
    for (gy = 0; gy < FIT_GRID_Y; gy++) {
        const unsigned char *r = fb + (size_t)(gy * h / FIT_GRID_Y + h / (2 * FIT_GRID_Y)) * pitch;
        for (gx = 0; gx < FIT_GRID_X; gx++) {
            const unsigned char *px = r + (size_t)(gx * w / FIT_GRID_X + w / (2 * FIT_GRID_X)) * 4u;
            unsigned char g = (unsigned char)((px[0] + 2u * px[1] + px[2]) / 4u);
            unsigned char *o = &s_prev[gy * FIT_GRID_X + gx];
            if (s_have_prev && (g > *o ? g - *o : *o - g) > 40) changed++;
            *o = g;
        }
    }
    if (!has_extent || (s_have_prev && changed * 2u > n)) s_cut_window = FIT_CUT_WINDOW;
    else if (s_cut_window) s_cut_window--;
    s_have_prev = 1;
}

static void box_settle(unsigned w, unsigned h, const char *why)
{
    int big = (s_x1 - s_x0) * 2u >= w && (s_y1 - s_y0) * 2u >= h;
    s_crop = big && ((s_x1 - s_x0) * 100u < w * 98u || (s_y1 - s_y0) * 100u < h * 98u);
    if (s_crop) {
        unsigned a = s_x0 + 1, b = s_y0 + 1, c = s_x1 - 1, d = s_y1 - 1;
        s_uv[0] = (float)a / (float)w; s_uv[1] = (float)b / (float)h;
        s_uv[2] = (float)c / (float)w; s_uv[3] = (float)d / (float)h;
    }
    fprintf(stderr, "  [VIDEO] picture %ux%u at %u,%u in the %ux%u frame (%s, %d frames): %s\n",
            s_x1 - s_x0, s_y1 - s_y0, s_x0, s_y0, w, h, why, s_frames,
            s_crop ? "shown without the border (Videos=fit)" : "shown as it is");
    fflush(stderr);
}

/* A settled box, and this frame's extent: keep, grow or shrink it. */
static void box_follow(unsigned w, unsigned h, unsigned x0, unsigned y0, unsigned x1, unsigned y1)
{
    int out = x0 + FIT_SLACK < s_x0 || y0 + FIT_SLACK < s_y0 || x1 > s_x1 + FIT_SLACK || y1 > s_y1 + FIT_SLACK;
    unsigned bw = s_x1 - s_x0, bh = s_y1 - s_y0;
    /* Smaller only as a letterbox or pillarbox is: one side keeps nearly the
     * box's full length, the other is shorter. A dark scene, bright only in
     * the middle, is shorter both ways and changes nothing. */
    int keeps_w = (x1 - x0) * 100u >= bw * 95u, keeps_h = (y1 - y0) * 100u >= bh * 95u;
    int shorter = (y1 - y0) + 2u * FIT_SLACK < bh || (x1 - x0) + 2u * FIT_SLACK < bw;
    if (out) {
        s_shrink = 0;
        if (++s_grow >= FIT_GROW_FRAMES || s_cut_window) {
            if (x0 < s_x0) s_x0 = x0;
            if (y0 < s_y0) s_y0 = y0;
            if (x1 > s_x1) s_x1 = x1;
            if (y1 > s_y1) s_y1 = y1;
            s_grow = 0;
            box_settle(w, h, s_cut_window ? "grown at a cut" : "grown");
        }
        return;
    }
    s_grow = 0;
    if ((keeps_w || keeps_h) && shorter) {
        if (!s_shrink) { s_cx0 = x0; s_cy0 = y0; s_cx1 = x1; s_cy1 = y1; }
        else {
            if (x0 < s_cx0) s_cx0 = x0;
            if (y0 < s_cy0) s_cy0 = y0;
            if (x1 > s_cx1) s_cx1 = x1;
            if (y1 > s_cy1) s_cy1 = y1;
        }
        /* A movie's border is centred: a smaller box off the centre is a dark
         * shot, not a new border, and never taken. */
        unsigned l = s_cx0, r = w - s_cx1, t = s_cy0, b = h - s_cy1;
        int centred = (l > r ? l - r : r - l) <= 2u * FIT_SLACK && (t > b ? t - b : b - t) <= 2u * FIT_SLACK;
        /* and a change under 4% is a dark scene's edge, not a new border */
        int worth = (s_cx1 - s_cx0) * 100u < bw * 96u || (s_cy1 - s_cy0) * 100u < bh * 96u;
        if (!centred || !worth) { s_shrink = 0; return; }
        if ((++s_shrink >= FIT_SHRINK_FRAMES || s_cut_window) && (s_cx1 - s_cx0) * 2u >= w && (s_cy1 - s_cy0) * 2u >= h) {
            const char *why = s_shrink >= FIT_SHRINK_FRAMES ? "smaller picture" : "smaller picture at a cut";
            s_x0 = s_cx0; s_y0 = s_cy0; s_x1 = s_cx1; s_y1 = s_cy1;
            s_shrink = 0;
            box_settle(w, h, why);
        }
    } else {
        s_shrink = 0;
    }
}

static int fit_on(void)
{
    if (s_on < 0) {
        const char *e = getenv("XBOX_VIDEO_FIT");
        s_on = !(e && (e[0] == '0' || !strcmp(e, "original") || !strcmp(e, "off")));
    }
    return s_on;
}

void d3d8_video_fit_reset(void)
{
    s_frames = s_locked = s_crop = s_idle = s_shrink = s_grow = 0;
    s_have_prev = s_cut_window = 0;
    s_w = s_h = 0;
}

void d3d8_video_fit_note_present(int video)
{
    if (video) { s_idle = 0; return; }
    if (s_frames && ++s_idle >= FIT_END_PRESENTS) d3d8_video_fit_reset();
}

/* The bright extent of one frame, sampling every other row and column. */
static int frame_extent(const unsigned char *fb, unsigned pitch, unsigned w, unsigned h,
                        unsigned *x0, unsigned *y0, unsigned *x1, unsigned *y1)
{
    static unsigned short *cols;
    static unsigned ncols;
    unsigned x, y, n;
    int found = 0;
    if (ncols < w) {
        free(cols);
        cols = (unsigned short *)calloc(w, sizeof *cols);
        ncols = cols ? w : 0;
        if (!cols) return 0;
    }
    memset(cols, 0, w * sizeof *cols);
    *y0 = h; *y1 = 0;
    for (y = 0; y < h; y += 2) {
        const unsigned char *r = fb + (size_t)y * pitch;
        n = 0;
        for (x = 0; x < w; x += 2) {
            const unsigned char *p = r + x * 4u;
            if (p[0] > FIT_DARK || p[1] > FIT_DARK || p[2] > FIT_DARK) { n++; cols[x]++; }
        }
        if (n >= FIT_MIN_DOTS) {
            if (y < *y0) *y0 = y;
            if (y + 2 > *y1) *y1 = y + 2 > h ? h : y + 2;
            found = 1;
        }
    }
    if (!found) return 0;
    *x0 = w; *x1 = 0;
    for (x = 0; x < w; x += 2)
        if (cols[x] >= FIT_MIN_DOTS) {
            if (x < *x0) *x0 = x;
            if (x + 2 > *x1) *x1 = x + 2 > w ? w : x + 2;
        }
    return *x1 > *x0;
}

int d3d8_video_fit_uv(const void *fb, unsigned pitch, unsigned w, unsigned h, float uv[4])
{
    if (!fit_on() || !w || !h) return 0;
    if (s_frames && (w != s_w || h != s_h)) d3d8_video_fit_reset();
    s_idle = 0;
    if (fb && s_locked && s_w && pitch >= w * 4u) {
        unsigned x0, y0, x1, y1;
        int ext;
        s_frames++;
        ext = frame_extent((const unsigned char *)fb, pitch, w, h, &x0, &y0, &x1, &y1);
        cut_check((const unsigned char *)fb, pitch, w, h, ext);
        if (ext) box_follow(w, h, x0, y0, x1, y1);
    } else if (fb && !s_locked && pitch >= w * 4u) {
        unsigned x0, y0, x1, y1;
        int ext = frame_extent((const unsigned char *)fb, pitch, w, h, &x0, &y0, &x1, &y1);
        cut_check((const unsigned char *)fb, pitch, w, h, ext);
        s_cut_window = 0;               /* the first frames settle the box as before */
        if (ext) {
            if (!s_w) { s_x0 = x0; s_y0 = y0; s_x1 = x1; s_y1 = y1; s_w = w; s_h = h; }
            else {
                if (x0 < s_x0) s_x0 = x0;
                if (y0 < s_y0) s_y0 = y0;
                if (x1 > s_x1) s_x1 = x1;
                if (y1 > s_y1) s_y1 = y1;
            }
        }
        s_frames++;
        if (s_w) {
            int big = (s_x1 - s_x0) * 2u >= w && (s_y1 - s_y0) * 2u >= h;
            if ((big && s_frames >= FIT_MIN_FRAMES) || s_frames >= FIT_MAX_FRAMES) {
                s_locked = 1;
                box_settle(w, h, "first frames");
                if (!big) s_crop = 0;
            }
        } else if (s_frames >= FIT_MAX_FRAMES) {
            s_locked = 1; s_crop = 0;           /* all black so far: as before */
        }
    }
    if (!s_locked || !s_crop) return 0;
    memcpy(uv, s_uv, sizeof s_uv);
    return 1;
}
