/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * ot_dome_warp.c -- Quest: the game image warped for the cylinder layer
 * (see ot_dome_warp.h for the map). Build with -DOT_DOME_WARP_NO_GL for the
 * CPU part alone (port/quest/tests/dome_warp_test.c).
 */
#include "ot_dome_warp.h"

#include <math.h>
#include <stdlib.h>

#define DW_MIN_H 0.0174533f     /* 1 degree */
#define DW_MAX_H 2.9670597f     /* 170 degrees: tan(H/2) stays finite */

static float clamp_h(float H)
{
    if (!(H > DW_MIN_H)) return DW_MIN_H;     /* also NaN */
    return H > DW_MAX_H ? DW_MAX_H : H;
}

int ot_dome_warp_enabled(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("OT_XR_DOME_WARP");
        on = !(e && e[0] == '0');
    }
    return on;
}

float ot_dome_warp_height_scale(float H_rad, float A_rad)
{
    float H = clamp_h(H_rad), h = 0.5f * H;
    (void)A_rad;                /* independent of the arc (header) */
    return 2.0f * tanf(h) / H;
}

int ot_dome_warp_map(float s, float t, float H_rad, float *u, float *v)
{
    float H = clamp_h(H_rad);
    float th = (s - 0.5f) * H;
    float x = tanf(th) / tanf(0.5f * H);
    float y = (2.0f * t - 1.0f) / cosf(th);
    *u = 0.5f + 0.5f * x;
    *v = 0.5f + 0.5f * y;
    return *u >= 0.0f && *u <= 1.0f && *v >= 0.0f && *v <= 1.0f;
}

int ot_dome_warp_unmap(float u, float v, float H_rad, float *s, float *t)
{
    float H = clamp_h(H_rad);
    float th = atanf((2.0f * u - 1.0f) * tanf(0.5f * H));
    *s = 0.5f + th / H;
    *t = 0.5f + 0.5f * (2.0f * v - 1.0f) * cosf(th);
    return *s >= 0.0f && *s <= 1.0f && *t >= 0.0f && *t <= 1.0f;
}

#ifndef OT_DOME_WARP_NO_GL
#include <GLES3/gl32.h>
#include <android/log.h>

#define DW_LOG(...) __android_log_print(ANDROID_LOG_INFO, "ot_dome_warp", __VA_ARGS__)

static GLuint s_prog, s_vao;
static GLint s_u_h, s_u_invtan, s_u_tex, s_u_srgb;
static int s_srgb;

void ot_dome_warp_set_srgb(int on) { s_srgb = on != 0; }

/* A full-screen triangle from gl_VertexID; st 0..1 over the viewport. */
static const char k_vs[] =
    "#version 300 es\n"
    "out vec2 st;\n"
    "void main() {\n"
    "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "    st = p;\n"
    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

/* The same map as ot_dome_warp_map. */
static const char k_fs[] =
    "#version 300 es\n"
    "precision highp float;\n"
    "in vec2 st;\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_h;        /* H, radians */\n"
    "uniform float u_invtan;   /* 1 / tan(H/2) */\n"
    "uniform int u_srgb;       /* 1: an sRGB target, decode first (as ot_xr.c's blit) */\n"
    "out vec4 o;\n"
    "void main() {\n"
    "    float th = (st.x - 0.5) * u_h;\n"
    "    vec2 uv = vec2(0.5 + 0.5 * tan(th) * u_invtan,\n"
    "                   0.5 + 0.5 * (2.0 * st.y - 1.0) / cos(th));\n"
    "    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))\n"
    "        o = vec4(0.0, 0.0, 0.0, 1.0);\n"
    "    else\n"
    "    {\n"
    "        vec3 c = texture(u_tex, uv).rgb;\n"
    "        if (u_srgb != 0) c = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));\n"
    "        o = vec4(c, 1.0);\n"
    "    }\n"
    "}\n";

static GLuint compile(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        DW_LOG("shader: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

int ot_dome_warp_init(void)
{
    GLuint vs, fs;
    GLint ok = 0;
    ot_dome_warp_shutdown();
    vs = compile(GL_VERTEX_SHADER, k_vs);
    fs = compile(GL_FRAGMENT_SHADER, k_fs);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    s_prog = glCreateProgram();
    glAttachShader(s_prog, vs);
    glAttachShader(s_prog, fs);
    glLinkProgram(s_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glGetProgramiv(s_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(s_prog, sizeof log, NULL, log);
        DW_LOG("link: %s", log);
        glDeleteProgram(s_prog);
        s_prog = 0;
        return 0;
    }
    s_u_h = glGetUniformLocation(s_prog, "u_h");
    s_u_invtan = glGetUniformLocation(s_prog, "u_invtan");
    s_u_tex = glGetUniformLocation(s_prog, "u_tex");
    s_u_srgb = glGetUniformLocation(s_prog, "u_srgb");
    glGenVertexArrays(1, &s_vao);
    DW_LOG("ready");
    return 1;
}

void ot_dome_warp_shutdown(void)
{
    if (s_prog) glDeleteProgram(s_prog);
    if (s_vao) glDeleteVertexArrays(1, &s_vao);
    s_prog = s_vao = 0;
}

void ot_dome_warp_draw(unsigned int src_tex, int src_w, int src_h,
                       float H_rad, float A_rad, int dst_w, int dst_h)
{
    float H = clamp_h(H_rad);
    (void)src_w; (void)src_h; (void)A_rad;
    if (!s_prog || dst_w <= 0 || dst_h <= 0) return;
    glViewport(0, 0, dst_w, dst_h);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(s_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)src_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glUniform1i(s_u_tex, 0);
    glUniform1f(s_u_h, H);
    glUniform1f(s_u_invtan, 1.0f / tanf(0.5f * H));
    glUniform1i(s_u_srgb, s_srgb);
    glBindVertexArray(s_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
}
#endif
