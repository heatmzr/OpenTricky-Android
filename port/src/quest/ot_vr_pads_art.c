/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_vr_pads_art.c -- see ot_vr_pads_art.h. Where the controls sit follows
 * the Touch Plus: the stick on the outer side, Y / B nearer the trigger than
 * X / A, Menu / Meta at the back. Moved apart a little so the letters are
 * large enough to read.
 */
#include "ot_vr_pads_art.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float r, g, b; } Col;
static const Col BODY = { 0.17f, 0.18f, 0.21f }, BODY_HI = { 0.29f, 0.31f, 0.35f }, RIM = { 0.66f, 0.70f, 0.76f },
                 BTN = { 0.06f, 0.06f, 0.08f }, BTN_RIM = { 0.48f, 0.51f, 0.57f }, WHITE = { 1.0f, 1.0f, 1.0f },
                 GOLD = { 1.0f, 0.80f, 0.16f }, GOLD_LO = { 0.80f, 0.56f, 0.06f }, CARD = { 0.05f, 0.06f, 0.09f };

typedef struct { uint8_t *px; int cx, cy, x0, y0, x1, y1; } Pen;   /* middle, and the cell it may touch */

/* ── one pixel, colour over what is there ── */
static void put(Pen *p, int x, int y, Col c, float a)
{
    uint8_t *d;
    float k;
    if (a <= 0.0f || x < p->x0 || x >= p->x1 || y < p->y0 || y >= p->y1) return;
    if (a > 1.0f) a = 1.0f;
    d = p->px + 4 * ((size_t)y * OT_VPA_W + (size_t)x);
    k = 1.0f - a;
    d[0] = (uint8_t)(d[0] * k + 255.0f * c.r * a + 0.5f);
    d[1] = (uint8_t)(d[1] * k + 255.0f * c.g * a + 0.5f);
    d[2] = (uint8_t)(d[2] * k + 255.0f * c.b * a + 0.5f);
    d[3] = (uint8_t)(d[3] * k + 255.0f * a + 0.5f);
}
static float cover(float d) { return d <= -0.5f ? 1.0f : d >= 0.5f ? 0.0f : 0.5f - d; }

/* Shapes: x right, y up from the pen's middle, pixels. */
static void disc(Pen *p, float x, float y, float r, Col lo, Col hi, float a)    /* lit from ahead */
{
    int i, j, sx = p->cx + (int)floorf(x), sy = p->cy - (int)floorf(y), n = (int)r + 2;
    for (j = -n; j <= n; j++) for (i = -n; i <= n; i++) {
        float px = (float)(sx + i - p->cx) + 0.5f - x, py = (float)(p->cy - sy - j) - 0.5f - y;
        float t = 0.5f + 0.5f * py / r;
        Col c;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        c.r = lo.r + (hi.r - lo.r) * t; c.g = lo.g + (hi.g - lo.g) * t; c.b = lo.b + (hi.b - lo.b) * t;
        put(p, sx + i, sy + j, c, a * cover(sqrtf(px * px + py * py) - r));
    }
}
static void line(Pen *p, float ax, float ay, float bx, float by, float w, Col c, float a)
{
    int x, y, x0 = p->cx + (int)floorf((ax < bx ? ax : bx) - w) - 1, x1 = p->cx + (int)ceilf((ax > bx ? ax : bx) + w) + 1;
    int y0 = p->cy - (int)ceilf((ay > by ? ay : by) + w) - 1, y1 = p->cy - (int)floorf((ay < by ? ay : by) - w) + 1;
    float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) {
        float px = (float)(x - p->cx) + 0.5f - ax, py = (float)(p->cy - y) - 0.5f - ay;
        float t = l2 > 0.0f ? (px * dx + py * dy) / l2 : 0.0f;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        px -= t * dx; py -= t * dy;
        put(p, x, y, c, a * cover(sqrtf(px * px + py * py) - 0.5f * w));
    }
}
static void box(Pen *p, float x0, float y0, float x1, float y1, float r, Col c, float a)
{
    float mx = 0.5f * (x0 + x1), my = 0.5f * (y0 + y1), hw = 0.5f * (x1 - x0) - r, hh = 0.5f * (y1 - y0) - r;
    int x, y;
    for (y = p->cy - (int)ceilf(y1) - 1; y <= p->cy - (int)floorf(y0) + 1; y++)
        for (x = p->cx + (int)floorf(x0) - 1; x <= p->cx + (int)ceilf(x1) + 1; x++) {
            float qx = fabsf((float)(x - p->cx) + 0.5f - mx) - hw, qy = fabsf((float)(p->cy - y) - 0.5f - my) - hh;
            float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f, in = qx > qy ? qx : qy;
            put(p, x, y, c, a * cover(sqrtf(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f) - r));
        }
}

/* ── letters: strokes on a 4 x 6 grid, y down; pairs of digits, a space
 * lifts the pen ── */
static const char *glyph(char c)
{
    static const char *const az[26] = {
        "062046 1434", "000636454433 033342413000", "413110010516 163645", "00062644422000", "40000646 0333",
        "400006 0333", "41301001051636454323", "0006 4046 0343", "2026 1030 1636", "404436261605", "0006 4003 1346",
        "000646", "0600234046", "06004640", "1030414536160501 0110", "0006 003041423303", "1030414536160501 0110 2446",
        "0006 003041423303 2346", "4130100102134344 443616 1605", "0040 2026", "000516364540", "002640", "0016233640",
        "0046 4006", "0023 402326", "00400646" };
    if (c >= 'A' && c <= 'Z') return az[c - 'A'];
    if (c == '-') return "1333";
    if (c == '/') return "4006";
    if (c == ',') return "2516";
    return "";
}
/* x, y: the text's left end and middle; h: a capital's height. Its width. */
static float text(Pen *p, float x, float y, float h, const char *s, Col c, int measure)
{
    const float u = h / 6.0f, adv = 5.4f * u, w = h * 0.155f;
    float x0 = x;
    for (; *s; s++, x += *s == ' ' ? adv * 0.55f : adv) {
        const char *g = glyph(*s);
        int have = 0;
        float lx = 0.0f, ly = 0.0f;
        if (measure) continue;
        for (; *g; ) {
            float nx, ny;
            if (*g == ' ') { have = 0; g++; continue; }
            nx = x + (float)(g[0] - '0') * u; ny = y + 0.5f * h - (float)(g[1] - '0') * u;
            if (have) line(p, lx, ly, nx, ny, w, c, 1.0f);
            lx = nx; ly = ny; have = 1; g += 2;
        }
    }
    return x - x0 - 1.4f * u;
}

/* ── the sheet ── */
void ot_vpa_cell(int what, int *x, int *w)
{
    if (what <= OT_VPA_RIDE)        { *x = OT_VPA_CELL_W * what; *w = OT_VPA_CELL_W; }
    else if (what == OT_VPA_HANDLE) { *x = OT_VPA_CELL_W * 3; *w = 128; }
    else if (what == OT_VPA_BACK)   { *x = OT_VPA_CELL_W * 3 + 128; *w = 224; }
    else                            { *x = OT_VPA_CELL_W * 3 + 352; *w = 96; }
}

void ot_vpa_control(int ctl, int hand, float *x, float *y, float *r)
{
    static const float at[OT_VPA_NCTL][3] = {       /* the left hand's */
        { -0.46f, 0.10f, 0.27f }, { 0.26f, 0.28f, 0.17f }, { 0.12f, -0.21f, 0.17f }, { -0.30f, -0.56f, 0.12f },
        { 0.10f, 1.04f, 0.20f }, { 0.97f, -0.42f, 0.18f } };
    if (ctl < 0 || ctl >= OT_VPA_NCTL) ctl = 0;
    *x = hand ? -at[ctl][0] : at[ctl][0]; *y = at[ctl][1]; *r = at[ctl][2];
}

static Pen pen(uint8_t *px, int what)
{
    Pen p;
    int w;
    p.px = px;
    ot_vpa_cell(what, &p.x0, &w);
    p.y0 = 0;
    p.x1 = p.x0 + w; p.y1 = OT_VPA_H; p.cx = p.x0 + w / 2; p.cy = OT_VPA_H / 2;
    return p;
}

static void plate(Pen *p, int hand)
{
    const float R = (float)OT_VPA_R;
    float x, y, r, m = hand ? -1.0f : 1.0f;
    int i;
    /* the trigger ahead and the grip on the inner side look out from under */
    ot_vpa_control(OT_VPA_TRIGGER, hand, &x, &y, &r);
    box(p, x * R - 34, y * R - 22, x * R + 34, y * R + 14, 13, RIM, 1.0f);
    box(p, x * R - 31, y * R - 19, x * R + 31, y * R + 11, 10, GOLD, 1.0f);
    ot_vpa_control(OT_VPA_GRIP, hand, &x, &y, &r);
    box(p, x * R - 20, y * R - 30, x * R + 14 + (m < 0 ? 6 : 0), y * R + 30, 12, RIM, 1.0f);
    box(p, x * R - 17, y * R - 27, x * R + 11 + (m < 0 ? 6 : 0), y * R + 27, 9, GOLD_LO, 1.0f);
    disc(p, 0, 0, R, RIM, RIM, 1.0f);
    disc(p, 0, 0, R - 4, BODY, BODY_HI, 1.0f);
    /* the stick: its well, its cap with a dished top */
    ot_vpa_control(OT_VPA_STICK, hand, &x, &y, &r);
    disc(p, x * R, y * R, r * R + 4, BTN, BTN, 1.0f);
    disc(p, x * R, y * R, r * R - 1, BTN_RIM, RIM, 1.0f);
    disc(p, x * R, y * R, r * R - 5, BODY_HI, BODY, 1.0f);
    disc(p, x * R, y * R, r * R - 12, BODY, BODY_HI, 1.0f);
    for (i = OT_VPA_HI; i <= OT_VPA_SYS; i++) {
        static const char *const face[2][2] = { { "Y", "X" }, { "B", "A" } };
        ot_vpa_control(i, hand, &x, &y, &r);
        x *= R; y *= R; r *= R;
        disc(p, x, y, r + 2, BTN_RIM, RIM, 1.0f);
        disc(p, x, y, r - 1, BTN, BTN, 1.0f);
        if (i != OT_VPA_SYS) text(p, x - 6.9f, y, 20.6f, face[hand][i - OT_VPA_HI], WHITE, 0);
        else if (!hand) { int k; for (k = -1; k <= 1; k++) line(p, x - 5, y + 4.0f * k, x + 5, y + 4.0f * k, 1.8f, WHITE, 1.0f); }
        else {                                  /* two loops */
            int k;
            for (k = 0; k < 24; k++) {
                float a = 0.2618f * k, b = 0.2618f * (k + 1);
                line(p, x + 7.0f * sinf(a), y + 3.6f * sinf(2 * a), x + 7.0f * sinf(b), y + 3.6f * sinf(2 * b), 1.8f, WHITE, 1.0f);
            }
        }
    }
}

static void card(Pen *p, int hand, const char *head, const char *const say[OT_VPA_NCTL])
{
    static const float row[OT_VPA_NCTL] = { 40, 44, -4, -74, 96, -62 };     /* a label's height on the card */
    const float R = (float)OT_VPA_R, H = 14.0f, m = hand ? -1.0f : 1.0f;
    float w;
    int i;
    for (i = 0; i < OT_VPA_NCTL; i++) {
        float x, y, r, inner = i == OT_VPA_STICK || i == OT_VPA_SYS ? -m : m, ex = inner * (R + (i == OT_VPA_TRIGGER ? -10.0f : 24.0f)), sx, tx;
        if (!say[i]) continue;
        ot_vpa_control(i, hand, &x, &y, &r);
        x *= R; y *= R;
        w = text(p, 0, 0, H, say[i], WHITE, 1);
        sx = x + inner * (i == OT_VPA_TRIGGER ? 26.0f : i == OT_VPA_GRIP ? 4.0f : r * R + 1.0f);
        line(p, sx, y, ex, row[i], 5.0f, CARD, 0.9f);
        line(p, sx, y, ex, row[i], 2.2f, i >= OT_VPA_TRIGGER ? GOLD : WHITE, 1.0f);
        tx = inner > 0.0f ? ex + 9.0f : ex - 9.0f - w;
        box(p, tx - 10, row[i] - 15, tx + w + 10, row[i] + 15, 10, CARD, 0.9f);
        text(p, tx, row[i], H, say[i], i >= OT_VPA_TRIGGER ? GOLD : WHITE, 0);
    }
    w = text(p, 0, 0, H, head, WHITE, 1);
    box(p, -0.5f * w - 14, 158, 0.5f * w + 14, 190, 10, CARD, 0.9f);
    text(p, -0.5f * w, 174, H, head, GOLD, 0);
}

static void handle(Pen *p, int hand)
{
    int x, y;
    for (y = p->y0; y < p->y1; y++) {
        float t = ((float)(y - p->y0) + 0.5f) / (float)OT_VPA_H;     /* 0 at the thumb's end */
        float hw = 46.0f + 12.0f * sinf(3.14159f * (0.15f + 0.75f * t)), e = 0.0f;
        if (t < 0.06f) e = (0.06f - t) / 0.06f;
        if (t > 0.86f) e = (t - 0.86f) / 0.14f;
        hw *= sqrtf(e < 1.0f ? 1.0f - e * e : 0.0f);
        for (x = p->x0; x < p->x1; x++) {
            float d = fabsf((float)(x - p->cx) + 0.5f), n = hw > 1.0f ? d / hw : 1.0f;
            Col c = BODY;
            float l = 1.0f - n * n;
            c.r += (BODY_HI.r - BODY.r) * l; c.g += (BODY_HI.g - BODY.g) * l; c.b += (BODY_HI.b - BODY.b) * l;
            if (hw - d < 4.0f || t < 0.012f || t > 0.985f) c = RIM;
            put(p, x, y, c, cover(d - hw));
        }
    }
    {   /* the grip button, on the inner side under the plate */
        float s = hand ? -1.0f : 1.0f, a = s * 30.0f, b = s * 58.0f;
        box(p, a < b ? a : b, 74, a < b ? b : a, 150, 10, RIM, 1.0f);
        a += s * 3.0f; b -= s * 3.0f;
        box(p, a < b ? a : b, 77, a < b ? b : a, 147, 8, GOLD_LO, 1.0f);
    }
}

void ot_vpa_draw(uint8_t *rgba, int hand, int srgb, int pointer)
{
    static const char *const ride[2][OT_VPA_NCTL] = {
        { "STICK - STEER", "HOLD Y - RESET", "X - CANCEL JUMP", "MENU - PAUSE", "TRIGGER - GRAB", "GRIP - GRAB" },
        { "STICK - SPIN", "B - BOOST", "A - JUMP", "META", "TRIGGER - GRAB", "GRIP - GRAB" } };
    const char *menu[2][OT_VPA_NCTL] = {
        { "STICK - MOVE", "Y", "X - OPTIONS", "MENU - START", "TRIGGER", "GRIP" },
        { "STICK", "B - BACK", "A - CHOOSE", "META", "TRIGGER", "GRIP" } };
    Pen p;
    int x, y;
    hand = hand ? 1 : 0;
    if (pointer) menu[0][OT_VPA_TRIGGER] = menu[1][OT_VPA_TRIGGER] = "TRIGGER - CHOOSE";
    memset(rgba, 0, (size_t)OT_VPA_W * OT_VPA_H * 4u);
    p = pen(rgba, OT_VPA_PLAIN);  plate(&p, hand);
    p = pen(rgba, OT_VPA_MENU);   plate(&p, hand); card(&p, hand, "IN MENUS", menu[hand]);
    p = pen(rgba, OT_VPA_RIDE);   plate(&p, hand); card(&p, hand, "WHILE RIDING", ride[hand]);
    p = pen(rgba, OT_VPA_HANDLE); handle(&p, hand);
    p = pen(rgba, OT_VPA_BACK);
    disc(&p, 0, 0, OT_VPA_R, RIM, RIM, 1.0f);
    disc(&p, 0, 0, OT_VPA_R - 4, BODY, BODY, 1.0f);
    p = pen(rgba, OT_VPA_GLOW);                  /* a pressed control: a ring and a light */
    for (y = p.y0; y < p.y1; y++) for (x = p.x0; x < p.x1; x++) {
        float dx = (float)(x - p.cx) + 0.5f, dy = (float)(y - p.cy) + 0.5f, d = sqrtf(dx * dx + dy * dy);
        put(&p, x, y, GOLD, d < 38.0f ? 0.35f : 0.0f);
        put(&p, x, y, GOLD, cover(fabsf(d - 38.0f) - 5.0f));
    }
    if (!srgb) return;
    for (y = 0; y < OT_VPA_H; y++) for (x = 0; x < OT_VPA_W; x++) {
        /* the headset blends in linear light: premultiply there */
        uint8_t *d = rgba + 4 * ((size_t)y * OT_VPA_W + (size_t)x);
        float a = (float)d[3] / 255.0f;
        int i;
        if (d[3] == 0 || d[3] == 255) continue;
        for (i = 0; i < 3; i++) {
            float v = (float)d[i] / (255.0f * a);
            v = powf(v > 1.0f ? 1.0f : v, 2.2f) * a;
            d[i] = (uint8_t)(255.0f * powf(v, 1.0f / 2.2f) + 0.5f);
        }
    }
}
