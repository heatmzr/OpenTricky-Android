/*
 * d3d8_gl_gles.c -- OpenGL ES 3.2 support for the OpenGL backend (Android,
 * Meta Quest). See d3d8_gl_gles.h.
 */
#if defined(XBOX_GLES)
#include "d3d8_gl_gles.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the real calls, not the macros of the header */
#undef glEnable
#undef glDisable
#undef glPolygonMode

GlesCaps g_gles;

typedef void (GL_APIENTRYP PFN_POLYGONMODENV)(GLenum face, GLenum mode);
static PFN_POLYGONMODENV s_polygon_mode_nv;

static int gles_has_ext(const char *name)
{
    GLint n = 0, i;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (i = 0; i < n; i++) {
        const char *e = (const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i);
        if (e && !strcmp(e, name)) return 1;
    }
    return 0;
}

int gles_init(void)
{
    static int done;
    if (done) return 1;
    done = 1;
    g_gles.s3tc           = gles_has_ext("GL_EXT_texture_compression_s3tc") ||
                            (gles_has_ext("GL_EXT_texture_compression_dxt1") &&
                             gles_has_ext("GL_ANGLE_texture_compression_dxt5"));
    g_gles.depth_clamp    = gles_has_ext("GL_EXT_depth_clamp");
    g_gles.polygon_mode   = gles_has_ext("GL_NV_polygon_mode");
    g_gles.buffer_storage = gles_has_ext("GL_EXT_buffer_storage");
    g_gles.mirror_clamp   = gles_has_ext("GL_EXT_texture_mirror_clamp_to_edge");
    g_gles.timer_query    = gles_has_ext("GL_EXT_disjoint_timer_query");
    /* Test switches, off by default: act as if the GPU lacked the extension
     * (the paths the emulator takes). For the far-slope gaps seen on an
     * Adreno GPU and nowhere else. */
    {
        const char *e = getenv("XBOX_GLES_NO_DEPTH_CLAMP");
        if (e && e[0] == '1' && g_gles.depth_clamp) { g_gles.depth_clamp = 0; fprintf(stderr, "[GLES] test: depth clamp off (XBOX_GLES_NO_DEPTH_CLAMP)\n"); }
        e = getenv("XBOX_GLES_NO_S3TC");
        if (e && e[0] == '1' && g_gles.s3tc) { g_gles.s3tc = 0; fprintf(stderr, "[GLES] test: S3TC off, DXT decoded on upload (XBOX_GLES_NO_S3TC)\n"); }
    }
    if (g_gles.polygon_mode)
        s_polygon_mode_nv = (PFN_POLYGONMODENV)eglGetProcAddress("glPolygonModeNV");
    fprintf(stderr, "[GLES] %s | s3tc %d, depth clamp %d, polygon mode %d, buffer storage %d, "
            "mirror clamp %d, timer query %d\n", (const char *)glGetString(GL_VERSION),
            g_gles.s3tc, g_gles.depth_clamp, g_gles.polygon_mode, g_gles.buffer_storage,
            g_gles.mirror_clamp, g_gles.timer_query);
    if (!g_gles.s3tc)
        fprintf(stderr, "[GLES] no S3TC: DXT textures are decoded on upload\n");
    return 1;
}

void gles_polygon_mode(GLenum face, GLenum mode)
{
    if (s_polygon_mode_nv) s_polygon_mode_nv(face, mode);
}

static int cap_supported(GLenum cap)
{
    if (cap == GL_DEPTH_CLAMP) return g_gles.depth_clamp;
    return 1;
}

void gles_enable(GLenum cap)  { if (cap_supported(cap)) glEnable(cap); }
void gles_disable(GLenum cap) { if (cap_supported(cap)) glDisable(cap); }

void gles_swap_rb32(void *px, size_t count)
{
    unsigned char *p = (unsigned char *)px;
    size_t i;
    for (i = 0; i < count; i++, p += 4) {
        unsigned char t = p[0];
        p[0] = p[2];
        p[2] = t;
    }
}

/* ── Shaders ──────────────────────────────────────────────────────── */

/* ES gives sampler2D and samplerCube a default precision (lowp) and the
 * other sampler types none: every type the generators use gets highp. */
static const char k_es_header[] =
    "#version 320 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "precision highp sampler2D;\n"
    "precision highp sampler3D;\n"
    "precision highp samplerCube;\n"
    "precision highp sampler2DShadow;\n"
    "precision highp samplerCubeShadow;\n"
    "precision highp sampler2DArray;\n"
    "precision highp usampler2D;\n"
    "precision highp isampler2D;\n";

const char *gles_shader_source(const char *src, int *len, GLenum type)
{
    static char *buf;
    static size_t cap;
    const char *body;
    size_t n, need;
    (void)type;
    if (!src) return src;
    n = (*len >= 0) ? (size_t)*len : strlen(src);
    /* skip leading blanks, then the "#version ..." line if there is one */
    body = src;
    while ((size_t)(body - src) < n && (*body == ' ' || *body == '\t' || *body == '\r' || *body == '\n')) body++;
    if ((size_t)(body - src) + 8 <= n && !strncmp(body, "#version", 8)) {
        while ((size_t)(body - src) < n && *body != '\n') body++;
        if ((size_t)(body - src) < n) body++;
    } else {
        body = src;
    }
    n -= (size_t)(body - src);
    need = sizeof k_es_header - 1 + n + 1;
    if (need > cap) {
        char *nb = (char *)realloc(buf, need);
        if (!nb) return src;
        buf = nb;
        cap = need;
    }
    memcpy(buf, k_es_header, sizeof k_es_header - 1);
    memcpy(buf + sizeof k_es_header - 1, body, n);
    buf[sizeof k_es_header - 1 + n] = 0;
    /* "noperspective" needs GL_NV_shader_noperspective_interpolation on ES:
     * plain perspective-correct interpolation instead (blanked in place). */
    {
        char *p = buf;
        while ((p = strstr(p, "noperspective")) != NULL) { memset(p, ' ', 13); p += 13; }
    }
    /* ES has no origin_upper_left re-declaration of gl_FragCoord (desktop GL
     * only): dropped, gl_FragCoord keeps its bottom-left origin. */
    {
        static const char k_frag[] = "layout(origin_upper_left) in vec4 gl_FragCoord;";
        char *p = buf;
        while ((p = strstr(p, k_frag)) != NULL) { memset(p, ' ', sizeof k_frag - 1); p += sizeof k_frag - 1; }
    }
    *len = (int)(sizeof k_es_header - 1 + n);
    return buf;
}

#endif /* XBOX_GLES */
