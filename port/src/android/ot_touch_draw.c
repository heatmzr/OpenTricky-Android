/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_touch_draw.c -- draws the touch controls (ot_touch.c) with OpenGL ES 3
 * over the finished picture, on the window's framebuffer, just before it is
 * shown (ot_phone.c wraps SDL_GL_SwapWindow). Every shape is computed in the
 * fragment shader (discs, rings, the four PlayStation symbols, arrows,
 * rounded boxes) and the labels use a small 5x7 font made here: no image
 * files. The renderer's GL state is saved and put back around it.
 */
#if defined(__ANDROID__) && defined(OT_PHONE)
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <GLES3/gl3.h>
#include "ot_touch.h"
#include "ot_guide.h"

enum { S_DISC, S_RING, S_CROSS, S_SQUARE, S_TRIANGLE, S_CIRCLE, S_ARROW, S_BOX, S_GLYPH, S_ARC };

static const char *k_vs =
    "#version 300 es\n"
    "layout(location=0) in vec2 a;\n"
    "uniform vec4 u_rect;\n"           /* centre x, y, half w, half h (px, y down) */
    "uniform vec2 u_scr;\n"
    "out vec2 v_p;\n"
    "out vec2 v_uv;\n"
    "void main(){\n"
    "  vec2 p = u_rect.xy + a * u_rect.zw;\n"
    "  v_p = a * u_rect.zw;\n"
    "  v_uv = a * 0.5 + 0.5;\n"
    "  gl_Position = vec4(p.x / u_scr.x * 2.0 - 1.0, 1.0 - p.y / u_scr.y * 2.0, 0.0, 1.0);\n"
    "}\n";

static const char *k_fs =
    "#version 300 es\n"
    "precision highp float;\n"
    "in vec2 v_p;\n"
    "in vec2 v_uv;\n"
    "uniform int u_shape;\n"
    "uniform vec4 u_col;\n"
    "uniform vec4 u_par;\n"            /* r, stroke, angle/fraction, corner */
    "uniform vec4 u_uv;\n"             /* glyph: u0, v0, u1, v1 */
    "uniform sampler2D u_tex;\n"
    "out vec4 o;\n"
    "float seg(vec2 p, vec2 a, vec2 b){ vec2 pa=p-a, ba=b-a; float h=clamp(dot(pa,ba)/dot(ba,ba),0.0,1.0); return length(pa-ba*h); }\n"
    /* a filled triangle: the largest distance outside its three edges */
    "float edge(vec2 p, vec2 a, vec2 b, vec2 c){ vec2 n = normalize(vec2(b.y-a.y, a.x-b.x)); float s = dot(c-a, n) > 0.0 ? -1.0 : 1.0; return s * dot(p-a, n); }\n"
    "float tri(vec2 p, vec2 a, vec2 b, vec2 c){ return max(max(edge(p,a,b,c), edge(p,b,c,a)), edge(p,c,a,b)); }\n"
    "void main(){\n"
    "  float r = u_par.x, w = u_par.y, d = 1e5, aa = 1.0;\n"
    "  vec2 p = v_p;\n"
    "  if (u_shape == 0) d = length(p) - r;\n"
    "  else if (u_shape == 1) d = abs(length(p) - r) - w;\n"
    "  else if (u_shape == 2) { float k = r * 0.62; d = min(seg(p, vec2(-k,-k), vec2(k,k)), seg(p, vec2(-k,k), vec2(k,-k))) - w; }\n"
    "  else if (u_shape == 3) { vec2 q = abs(p) - vec2(r * 0.6); d = abs(max(q.x, q.y)) - w; }\n"
    "  else if (u_shape == 4) { vec2 a = vec2(0.0, -r*0.72), b = vec2(-r*0.68, r*0.48), c = vec2(r*0.68, r*0.48);\n"
    "    d = min(min(seg(p,a,b), seg(p,b,c)), seg(p,c,a)) - w; }\n"
    "  else if (u_shape == 5) d = abs(length(p) - r * 0.62) - w;\n"
    "  else if (u_shape == 6) { float s = sin(u_par.z), c = cos(u_par.z); vec2 q = vec2(c*p.x + s*p.y, -s*p.x + c*p.y);\n"
    "    d = tri(q, vec2(r, 0.0), vec2(-r*0.45, r*0.8), vec2(-r*0.45, -r*0.8)); }\n"
    "  else if (u_shape == 7) { vec2 q = abs(p) - (vec2(u_par.x, u_par.y) - vec2(u_par.w)); d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - u_par.w; }\n"
    "  else if (u_shape == 8) { vec2 uv = mix(u_uv.xy, u_uv.zw, v_uv); float g = texture(u_tex, uv).r;\n"
    "    o = vec4(u_col.rgb, u_col.a * smoothstep(0.25, 0.65, g)); return; }\n"
    "  else if (u_shape == 9) { float a = atan(p.x, -p.y) / 6.2831853 + 0.5; d = abs(length(p) - r) - w; if (a > u_par.z) d = 1e5; }\n"
    "  aa = max(fwidth(d), 0.75);\n"
    "  float k = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);\n"
    "  o = vec4(u_col.rgb, u_col.a * k);\n"
    "}\n";

/* ── A 5x7 font: the letters, digits and signs the overlay writes ───── */
static const char k_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+/ ";
static const unsigned char k_font[][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}, {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
    {14,4,4,4,4,4,14},      {7,2,2,2,2,18,12},      {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,17,25,21,19,17,17}, {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30},   {31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},  {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},     {31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},      {14,17,1,2,4,8,31},     {31,2,4,2,1,17,14},
    {2,6,10,18,31,2,2},     {31,16,30,1,1,17,14},   {6,8,16,30,17,17,14},   {31,1,2,4,8,8,8},
    {14,17,17,14,17,17,14}, {14,17,17,15,1,2,12},
    {0,0,0,31,0,0,0},       {0,4,4,31,4,4,0},       {1,1,2,4,8,16,16},      {0,0,0,0,0,0,0},
};
#define NCH ((int)(sizeof k_chars - 1))
#define GW 6        /* a cell: 5 columns and a gap */
#define GH 8

static GLuint s_prog, s_vbo, s_vao, s_tex;
static GLint  u_rect, u_scr, u_shape, u_col, u_par, u_uv, u_tex;
static int    s_ok = -1;
static float  s_w, s_h;

static GLuint shader(GLenum t, const char *src)
{
    GLuint s = glCreateShader(t);
    GLint ok = 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        printf("[touch] shader: %s\n", log);
    }
    return s;
}

static int setup(void)
{
    static const float quad[8] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    GLint ok = 0;
    unsigned char px[GH][NCH * GW];
    int i, row, col;
    s_prog = glCreateProgram();
    glAttachShader(s_prog, shader(GL_VERTEX_SHADER, k_vs));
    glAttachShader(s_prog, shader(GL_FRAGMENT_SHADER, k_fs));
    glLinkProgram(s_prog);
    glGetProgramiv(s_prog, GL_LINK_STATUS, &ok);
    if (!ok) { printf("[touch] overlay program did not link: no touch overlay drawn\n"); return 0; }
    u_rect = glGetUniformLocation(s_prog, "u_rect");
    u_scr = glGetUniformLocation(s_prog, "u_scr");
    u_shape = glGetUniformLocation(s_prog, "u_shape");
    u_col = glGetUniformLocation(s_prog, "u_col");
    u_par = glGetUniformLocation(s_prog, "u_par");
    u_uv = glGetUniformLocation(s_prog, "u_uv");
    u_tex = glGetUniformLocation(s_prog, "u_tex");
    glGenVertexArrays(1, &s_vao);
    glBindVertexArray(s_vao);
    glGenBuffers(1, &s_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    /* the font atlas: one row of cells */
    memset(px, 0, sizeof px);
    for (i = 0; i < NCH; i++)
        for (row = 0; row < 7; row++)
            for (col = 0; col < 5; col++)
                if (k_font[i][row] & (16 >> col)) px[row][i * GW + col] = 255;
    glGenTextures(1, &s_tex);
    glBindTexture(GL_TEXTURE_2D, s_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, NCH * GW, GH, 0, GL_RED, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    printf("[touch] overlay ready (OpenGL ES %s)\n", (const char *)glGetString(GL_VERSION));
    return 1;
}

/* ── Primitives ─────────────────────────────────────────────────────── */
static void prim(int shape, float x, float y, float hw, float hh, float r, float stroke, float ang, float corner,
                 float cr, float cg, float cb, float ca)
{
    if (ca <= 0.003f) return;
    glUniform4f(u_rect, x, y, hw, hh);
    glUniform1i(u_shape, shape);
    glUniform4f(u_col, cr, cg, cb, ca);
    glUniform4f(u_par, r, stroke, ang, corner);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void disc(float x, float y, float r, float cr, float cg, float cb, float ca)
{
    prim(S_DISC, x, y, r + 2, r + 2, r, 0, 0, 0, cr, cg, cb, ca);
}

static void ring(float x, float y, float r, float w, float cr, float cg, float cb, float ca)
{
    prim(S_RING, x, y, r + w + 2, r + w + 2, r, w, 0, 0, cr, cg, cb, ca);
}

static void box(float x, float y, float w, float h, float corner, float cr, float cg, float cb, float ca)
{
    prim(S_BOX, x + w / 2, y + h / 2, w / 2 + 2, h / 2 + 2, w / 2, h / 2, 0, corner, cr, cg, cb, ca);
}

/* Text centred on (x, y), cap height h. */
static void text(float x, float y, float h, const char *s, float cr, float cg, float cb, float ca)
{
    float px = h / 7.0f, cw = GW * px, x0;
    int n = (int)strlen(s), i;
    if (ca <= 0.003f) return;
    x0 = x - 0.5f * (n * cw - px);
    glUniform1i(u_shape, S_GLYPH);
    glUniform4f(u_col, cr, cg, cb, ca);
    for (i = 0; i < n; i++) {
        const char *k = strchr(k_chars, s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
        int g = k ? (int)(k - k_chars) : NCH - 1;
        float u0 = (float)(g * GW) / (float)(NCH * GW), u1 = (float)(g * GW + 5) / (float)(NCH * GW);
        if (s[i] == ' ') continue;
        glUniform4f(u_rect, x0 + i * cw + 2.5f * px, y, 2.5f * px, 3.5f * px);
        /* the quad's top (a.y = -1) is the glyph's first row */
        glUniform4f(u_uv, u0, 0.0f, u1, 7.0f / GH);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
}

/* ── The controls ───────────────────────────────────────────────────── */
static const float k_sym[4][3] = {             /* the PlayStation colours */
    { 0.49f, 0.66f, 1.00f },    /* cross: blue */
    { 1.00f, 0.38f, 0.45f },    /* circle: red */
    { 1.00f, 0.56f, 0.82f },    /* square: pink */
    { 0.20f, 0.85f, 0.62f },    /* triangle: green */
};

static void button(const OtTouchView *v, int c, float op)
{
    float x = v->cx[c], y = v->cy[c], r = v->r[c], dim = 1.0f;
    int held = v->held[c];
    if (c >= TC_L1 && c <= TC_R2) dim = v->grab_dim;
    op *= dim;
    disc(x, y, r, 0.06f, 0.07f, 0.10f, (held ? 0.70f : 0.45f) * op);
    if (held) disc(x, y, r * 0.96f, 1.0f, 1.0f, 1.0f, 0.28f * op);
    ring(x, y, r - 1.5f, 1.5f + r * 0.02f, 1.0f, 1.0f, 1.0f, (held ? 0.95f : 0.60f) * op);
    if (c >= TC_CROSS && c <= TC_TRIANGLE && v->labels) {
        /* Xbox: A B X Y in their colours. GameCube: A (jump) big green, B
         * (boost, "Turbo" on the GameCube) red, X and Y grey, as the
         * GameCube's own buttons. Same buttons underneath. */
        static const char *const xl[4] = { "A", "B", "X", "Y" };          /* cross circle square triangle */
        static const float xk[4][3] = { { 0.45f, 0.85f, 0.30f }, { 1.0f, 0.35f, 0.35f }, { 0.35f, 0.60f, 1.0f }, { 1.0f, 0.85f, 0.25f } };
        static const char *const gl[4] = { "A", "X", "B", "Y" };
        static const float gk[4][3] = { { 0.30f, 0.85f, 0.55f }, { 0.85f, 0.85f, 0.88f }, { 1.0f, 0.30f, 0.30f }, { 0.85f, 0.85f, 0.88f } };
        int i = c - TC_CROSS;
        const float *k = v->labels == 2 ? gk[i] : xk[i];
        disc(x, y, r * 0.80f, k[0], k[1], k[2], 0.30f * op);
        text(x, y, 0.70f * r, v->labels == 2 ? gl[i] : xl[i], k[0], k[1], k[2], 0.95f * op);
    } else if (c >= TC_CROSS && c <= TC_TRIANGLE) {
        static const int shape[4] = { S_CROSS, S_CIRCLE, S_SQUARE, S_TRIANGLE };
        const float *k = k_sym[c - TC_CROSS];
        float sr = r * 0.62f;
        prim(shape[c - TC_CROSS], x, y, r, r, sr, sr * 0.085f + 1.0f, 0, 0, k[0], k[1], k[2], 0.95f * op);
    } else {
        static const char *const lab[3][TC_COUNT] = {
            { [TC_L1] = "L1", [TC_R1] = "R1", [TC_L2] = "L2", [TC_R2] = "R2" },
            { [TC_L1] = "LB", [TC_R1] = "RB", [TC_L2] = "LT", [TC_R2] = "RT" },
            { [TC_L1] = "L",  [TC_R1] = "R",  [TC_L2] = "ZL", [TC_R2] = "Z" },  /* the GameCube had L R Z only */
        };
        const char *s = lab[v->labels > 2 ? 0 : v->labels][c];
        if (c == TC_START) s = v->layout == TL_RACE ? "PAUSE" : "START";
        if (c == TC_SELECT) s = v->layout == TL_RACE ? "RESET" : v->labels ? "BACK" : "SELECT";
        if (c == TC_EDIT) s = "EDIT";
        if (s) text(x, y, (strlen(s) > 2 ? 0.30f : 0.55f) * r, s, 1, 1, 1, 0.95f * op);
    }
}

static void caption(float x, float y, float r, const char *s, float op)
{
    text(x, y + r + 0.16f * r + 6.0f, 0.22f * r + 4.0f, s, 1, 1, 1, 0.55f * op);
}

static void stick(const OtTouchView *v, float op)
{
    float r = v->r[TC_STICK];
    float a = v->held[TC_STICK] ? 1.0f : (v->stick_float ? 0.45f : 0.8f);
    disc(v->stick_bx, v->stick_by, r, 0.06f, 0.07f, 0.10f, 0.30f * op * a);
    ring(v->stick_bx, v->stick_by, r, 1.5f + r * 0.015f, 1, 1, 1, 0.50f * op * a);
    ring(v->stick_bx, v->stick_by, r * 0.55f, 1.0f, 1, 1, 1, 0.18f * op * a);  /* where the D-pad starts */
    disc(v->stick_kx, v->stick_ky, r * 0.42f, 0.85f, 0.88f, 0.95f, (v->held[TC_STICK] ? 0.75f : 0.45f) * op * a);
}

static void dpad(const OtTouchView *v, float op)
{
    float x = v->cx[TC_DPAD], y = v->cy[TC_DPAD], r = v->r[TC_DPAD];
    static const struct { int bit; float ang, dx, dy; } k[4] = {
        { 1, -1.5707963f, 0, -1 }, { 2, 1.5707963f, 0, 1 }, { 4, 3.1415926f, -1, 0 }, { 8, 0.0f, 1, 0 },
    };
    int i;
    disc(x, y, r, 0.06f, 0.07f, 0.10f, 0.40f * op);
    ring(x, y, r - 1.5f, 1.5f, 1, 1, 1, 0.45f * op);
    for (i = 0; i < 4; i++) {
        int on = (v->dpad_dir & k[i].bit) != 0;
        float ax = x + k[i].dx * r * 0.58f, ay = y + k[i].dy * r * 0.58f, ar = r * 0.24f;
        if (on) disc(ax, ay, r * 0.34f, 1, 1, 1, 0.30f * op);
        /* the arrow points along +x before turning: y is down on screen */
        prim(S_ARROW, ax, ay, ar + 2, ar + 2, ar, 0, k[i].ang, 0, 1, 1, 1, (on ? 1.0f : 0.75f) * op);
    }
}

void ot_touch_draw(const OtTouchView *v, int w, int h)
{
    GLint prog, vao, abuf, tex, atex, fbo, vp[4], bsrc, bdst, bsrca, bdsta, beq, beqa;
    GLboolean blend, depth, cull, sciss, stencil, cmask[4];
    float op = v->opacity;
    int c;

    if (!s_ok) return;
    s_w = (float)w; s_h = (float)h;

    glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &atex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_VIEWPORT, vp);
    glGetIntegerv(GL_BLEND_SRC_RGB, &bsrc);
    glGetIntegerv(GL_BLEND_DST_RGB, &bdst);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &bsrca);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &bdsta);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &beq);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &beqa);
    glGetBooleanv(GL_COLOR_WRITEMASK, cmask);
    blend = glIsEnabled(GL_BLEND);
    depth = glIsEnabled(GL_DEPTH_TEST);
    cull = glIsEnabled(GL_CULL_FACE);
    sciss = glIsEnabled(GL_SCISSOR_TEST);
    stencil = glIsEnabled(GL_STENCIL_TEST);

    if (s_ok < 0) {                 /* the first time: after the state is kept, setup() binds its own */
        GLint align;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
        s_ok = setup();
        glPixelStorei(GL_UNPACK_ALIGNMENT, align);
        if (!s_ok) goto restore;
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glUseProgram(s_prog);
    glBindVertexArray(s_vao);
    glBindTexture(GL_TEXTURE_2D, s_tex);
    glUniform1i(u_tex, 0);
    glUniform2f(u_scr, s_w, s_h);

    if (v->editing) box(0, 0, s_w, s_h, 0, 0, 0, 0, 0.35f);       /* the game dimmed behind */

    if (v->on[TC_STICK]) stick(v, op);
    if (v->on[TC_DPAD]) dpad(v, op);
    for (c = TC_CROSS; c < TC_COUNT; c++) {
        if (!v->on[c]) continue;
        if (c == TC_START || c == TC_SELECT || c == TC_BACK || c == TC_EDIT) {
            float r = v->r[c], bw = (c == TC_EDIT ? 2.4f : 3.0f) * r, bh = 1.3f * r;
            float a = (c == TC_EDIT ? 0.7f : 1.0f) * op;
            box(v->cx[c] - bw / 2, v->cy[c] - bh / 2, bw, bh, bh / 2, 0.06f, 0.07f, 0.10f, (v->held[c] ? 0.75f : 0.45f) * a);
            text(v->cx[c], v->cy[c], 0.48f * r, c == TC_START ? (v->layout == TL_RACE ? "PAUSE" : "START")
                                              : c == TC_SELECT ? (v->layout == TL_RACE ? "RESET" : "SELECT")
                                              : c == TC_BACK ? "BACK" : "EDIT",
                 1, 1, 1, 0.9f * a);
            continue;
        }
        button(v, c, op);
    }
    if (v->layout == TL_RACE && !v->editing) {
        if (v->on[TC_CROSS]) {
            float r = v->r[TC_CROSS];
            if (v->jump_charge > 0)
                prim(S_ARC, v->cx[TC_CROSS], v->cy[TC_CROSS], r * 1.25f, r * 1.25f, r * 1.12f, r * 0.05f + 1,
                     v->jump_charge, 0, 1.0f, 0.85f, 0.30f, 0.9f * op + 0.1f);
            if (v->cancel_armed) {
                ring(v->cx[TC_CROSS], v->cy[TC_CROSS], r * 1.2f, 2.5f, 1.0f, 0.3f, 0.3f, 0.95f);
                text(v->cx[TC_CROSS], v->cy[TC_CROSS] - r * 1.5f, 0.28f * r + 6, "LET GO TO CANCEL", 1.0f, 0.5f, 0.5f, 0.95f);
            } else caption(v->cx[TC_CROSS], v->cy[TC_CROSS], r, "JUMP", op);
        }
        if (v->on[TC_SQUARE]) caption(v->cx[TC_SQUARE], v->cy[TC_SQUARE], v->r[TC_SQUARE], "BOOST", op);
        if (v->on[TC_TRIANGLE]) caption(v->cx[TC_TRIANGLE], v->cy[TC_TRIANGLE], v->r[TC_TRIANGLE], "LOOK", op);
    }
    if (v->tilt_on) {          /* tilt steering: a small level above Pause and Reset */
        float u = s_h, cx = s_w / 2, cy = v->cy[TC_START] - 0.10f * u, hw = 0.11f * u;
        box(cx - hw, cy - 2, 2 * hw, 4, 2, 1, 1, 1, 0.35f * op);
        disc(cx + v->tilt * hw, cy, 0.018f * u, 1.0f, 0.85f, 0.3f, 0.9f * op + 0.1f);
        text(cx, cy - 0.04f * u, 0.022f * u, "TILT", 1, 1, 1, 0.6f * op);
    }
    if (v->editing) {
        int i;
        if (v->edit_sel >= 0 && v->edit_sel < TC_COUNT) {
            float r = v->r[v->edit_sel] * (v->edit_sel == TC_START || v->edit_sel == TC_SELECT ? 1.6f : 1.15f);
            ring(v->cx[v->edit_sel], v->cy[v->edit_sel], r, 3.0f, 1.0f, 0.85f, 0.2f, 1.0f);
        }
        for (i = 0; i < v->ed_n; i++) {
            box(v->ed[i].x, v->ed[i].y, v->ed[i].w, v->ed[i].h, v->ed[i].h * 0.3f, 0.10f, 0.12f, 0.16f, 0.92f);
            /* the label's cap height, smaller where it would run past its box
             * (a narrow screen: STICK FLOAT, XBOX NAMES, HIDE/SHOW) */
            float th = v->ed[i].h * 0.32f, n = (float)strlen(v->ed[i].label);
            if (n > 0.0f && n * GW * th / 7.0f > 0.88f * v->ed[i].w) th = 0.88f * v->ed[i].w * 7.0f / (n * GW);
            text(v->ed[i].x + v->ed[i].w / 2, v->ed[i].y + v->ed[i].h / 2, th, v->ed[i].label, 1, 1, 1, 1);
        }
    }
    if (v->ed_msg[0]) {
        float th = s_h * 0.035f;
        float y = v->editing && v->ed_n ? v->ed[0].y + v->ed[0].h + th * 1.6f : s_h * 0.30f;
        box(s_w / 2 - th * 0.86f * (float)strlen(v->ed_msg) / 2 - th, y - th, th * 0.86f * (float)strlen(v->ed_msg) + 2 * th, 2 * th,
            th, 0, 0, 0, 0.55f);
        text(s_w / 2, y, th, v->ed_msg, 1.0f, 0.92f, 0.55f, 1.0f);
    }

    { static const OtGuideDraw d = { box, text }; ot_guide_draw(&d); }   /* the guide, on top */

restore:    /* the renderer's state back */
    glUseProgram((GLuint)prog);
    glBindVertexArray((GLuint)vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)abuf);
    glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
    glActiveTexture((GLenum)atex);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)fbo);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glBlendFuncSeparate((GLenum)bsrc, (GLenum)bdst, (GLenum)bsrca, (GLenum)bdsta);
    glBlendEquationSeparate((GLenum)beq, (GLenum)beqa);
    glColorMask(cmask[0], cmask[1], cmask[2], cmask[3]);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (sciss) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (stencil) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
}

#endif /* __ANDROID__ && OT_PHONE */
