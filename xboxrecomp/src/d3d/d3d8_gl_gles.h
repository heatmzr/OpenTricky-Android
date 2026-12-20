/*
 * d3d8_gl_gles.h -- the OpenGL backend on OpenGL ES 3.2 (Android, Meta Quest).
 *
 * The backend is written for desktop GL 3.3 core. ES 3.2 has nearly all of
 * it; what it lacks is mapped here, so the backend's sources keep their
 * desktop spelling:
 *
 *   glClearDepth / glDepthRange      -> the float versions ES has
 *   glPolygonMode                    -> GL_NV_polygon_mode when the driver
 *                                       has it, otherwise ignored (wireframe
 *                                       is a debugging aid only)
 *   GL_DEPTH_CLAMP                   -> GL_EXT_depth_clamp when present,
 *                                       otherwise ignored (gles_enable)
 *   GL_SAMPLES_PASSED                -> GL_ANY_SAMPLES_PASSED: ES has no
 *                                       sample counts (see d3d8_gl_device.c)
 *   glBufferStorage                  -> glBufferStorageEXT (GL_EXT_buffer_storage)
 *   GL_BGRA / *_REV packed formats   -> converted on upload (d3d8_gl_resources.c)
 *   S3TC (DXT1/3/5)                  -> decoded on upload when the driver has
 *                                       no GL_EXT_texture_compression_s3tc
 *
 * Shader text is rewritten from "#version 330 core" to "#version 320 es" at
 * the one place shaders are compiled (gles_shader_source in d3d8_gl_draw.c).
 */
#ifndef D3D8_GL_GLES_H
#define D3D8_GL_GLES_H

#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>
#include <EGL/egl.h>

/* ── Enums desktop GL has and ES does not ─────────────────────────── */
#ifndef GL_BGRA
#define GL_BGRA 0x80E1                 /* never handed to ES: see d3d8_gl_resources.c */
#endif
#ifndef GL_UNSIGNED_SHORT_1_5_5_5_REV
#define GL_UNSIGNED_SHORT_1_5_5_5_REV 0x8366
#endif
#ifndef GL_UNSIGNED_SHORT_4_4_4_4_REV
#define GL_UNSIGNED_SHORT_4_4_4_4_REV 0x8365
#endif
#ifndef GL_FILL
#define GL_FILL  0x1B02
#endif
#ifndef GL_LINE
#define GL_LINE  0x1B01
#endif
#ifndef GL_POINT
#define GL_POINT 0x1B00
#endif
#ifndef GL_DEPTH_CLAMP
#define GL_DEPTH_CLAMP 0x864F          /* = GL_DEPTH_CLAMP_EXT */
#endif
#ifndef GL_SAMPLES_PASSED
#define GL_SAMPLES_PASSED GL_ANY_SAMPLES_PASSED
#endif
#ifndef GL_MAP_PERSISTENT_BIT
#define GL_MAP_PERSISTENT_BIT 0x0040   /* = GL_MAP_PERSISTENT_BIT_EXT */
#endif
#ifndef GL_MAP_COHERENT_BIT
#define GL_MAP_COHERENT_BIT 0x0080
#endif
#ifndef GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT
#define GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT 0x00004000
#endif
#ifndef GL_TIME_ELAPSED
#define GL_TIME_ELAPSED 0x88BF         /* = GL_TIME_ELAPSED_EXT; gpuprof checks the extension */
#endif

#ifndef APIENTRY
#define APIENTRY GL_APIENTRY
#endif
#ifndef APIENTRYP
#define APIENTRYP GL_APIENTRYP
#endif

/* ── Calls ────────────────────────────────────────────────────────── */
#define glClearDepth(d)      glClearDepthf((GLfloat)(d))
#define glDepthRange(n, f)   glDepthRangef((GLfloat)(n), (GLfloat)(f))
#define glPolygonMode(f, m)  gles_polygon_mode((f), (m))

/* The capability calls go through gles_enable/gles_disable, which drop the
 * ones the driver lacks instead of raising GL_INVALID_ENUM every draw. */
#define glEnable(cap)        gles_enable(cap)
#define glDisable(cap)       gles_disable(cap)

void gles_polygon_mode(GLenum face, GLenum mode);
void gles_enable(GLenum cap);
void gles_disable(GLenum cap);

/* Filled in once the context exists (gles_init, from d3d8_gl_load). */
typedef struct GlesCaps {
    int s3tc;            /* GL_EXT_texture_compression_s3tc */
    int depth_clamp;     /* GL_EXT_depth_clamp */
    int polygon_mode;    /* GL_NV_polygon_mode */
    int buffer_storage;  /* GL_EXT_buffer_storage */
    int mirror_clamp;    /* GL_EXT_texture_mirror_clamp_to_edge */
    int timer_query;     /* GL_EXT_disjoint_timer_query */
} GlesCaps;
extern GlesCaps g_gles;
int gles_init(void);

/* GLSL 330 core -> GLSL ES 320. Returns the source to compile (static
 * buffer, or `src` unchanged); *len is updated. Not thread-safe: the
 * backend compiles on its render thread only. */
const char *gles_shader_source(const char *src, int *len, GLenum type);

/* B and R exchanged in place, for 32-bit BGRA <-> RGBA. */
void gles_swap_rb32(void *px, size_t count);

#endif /* D3D8_GL_GLES_H */
