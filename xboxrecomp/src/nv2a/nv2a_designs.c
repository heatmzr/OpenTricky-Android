/*
 * nv2a_designs -- your own pictures and colours for the game's textures:
 * the riders' outfits (top, bottom, shoes, cap, hair, face), their boards,
 * or anything else the game draws. See nv2a_designs.h.
 *
 * The OpenTricky 0.1.7 Workshop (PC) is not in the published source; this is
 * the same idea built on what is: the translator's texture cache. Each
 * texture the game loads is known by the FNV-1a key of its level-0 bytes
 * (hdtex_key, the HD packs' key). With XBOX_DESIGNS_EXPORT=1 every one is
 * written once to <dir>/export/<key>_<w>x<h>.png: open the folder, find the
 * rider's pictures (load the rider select and the rider's outfits first,
 * they are then the newest files), copy one to <dir>, edit it, and the game
 * draws it from the next time it loads that texture (the next race or menu).
 * colours.txt recolours a texture towards a colour instead, keeping its
 * shading: "<key> RRGGBB [percent]".
 *
 * Everything happens on the pump thread at a texture-cache miss: a PNG is
 * read and decoded once per load of that texture (the rider's textures load
 * with the race). Off (XBOX_DESIGNS unset), nothing here runs.
 */
#include "nv2a_designs.h"
#include "nv2a_hdtex.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <strings.h>
#ifdef _WIN32
#include <direct.h>              /* _mkdir: the Windows build (MinGW) */
#define designs_mkdir(p) _mkdir(p)
#else
#define designs_mkdir(p) mkdir((p), 0775)
#endif
#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "bcdec/bcdec.h"
#pragma GCC diagnostic pop

/* PNG reading: stb_image as SDL ships it (public domain), PNG only. */
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define SDL_SetError(...) 0
typedef uint8_t Uint8;
typedef uint16_t Uint16;
typedef int16_t Sint16;
typedef uint32_t Uint32;
typedef int32_t Sint32;
#define SDL_TARGETING(x)
#define SDL_HasNEON() 0
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "../../../port/third_party/sdl3/src/video/stb_image.h"
#pragma GCC diagnostic pop

/* PNG writing: miniz (port/third_party/miniz, linked into the game). */
void *tdefl_write_image_to_png_file_in_memory_ex(const void *pImage, int w, int h, int num_chans,
                                                 size_t *pLen_out, unsigned int level, int flip);

typedef struct {
    uint64_t key;
    char    *png;                /* the design's file, or NULL (colour only) */
    int      has_tint;
    uint8_t  tint[3];            /* R, G, B */
    uint8_t  pct;                /* 0..100 */
} Design;

static int     g_state = -1;     /* -1 not read, 0 off, 1 on */
static char    g_dir[1024];
static int     g_export;
static Design *g_d;
static int     g_nd, g_capd;
static unsigned g_used, g_exported;

static Design *design_get(uint64_t key, int add)
{
    int i;
    for (i = 0; i < g_nd; i++) if (g_d[i].key == key) return &g_d[i];
    if (!add) return NULL;
    if (g_nd == g_capd) {
        int c = g_capd ? g_capd * 2 : 64;
        Design *n = (Design *)realloc(g_d, (size_t)c * sizeof *n);
        if (!n) return NULL;
        g_d = n;
        g_capd = c;
    }
    memset(&g_d[g_nd], 0, sizeof g_d[g_nd]);
    g_d[g_nd].key = key;
    return &g_d[g_nd++];
}

static int parse_key(const char *s, uint64_t *key)
{
    char *e;
    unsigned long long v;
    int i;
    for (i = 0; i < 16; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F')))
            return 0;
    v = strtoull(s, &e, 16);
    if (e != s + 16) return 0;
    *key = (uint64_t)v;
    return 1;
}

static void read_colours(void)
{
    char path[1100], line[256];
    FILE *f;
    snprintf(path, sizeof path, "%s/colours.txt", g_dir);
    if (!(f = fopen(path, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        uint64_t key;
        unsigned rgb, pct = 100;
        Design *d;
        if (line[0] == '#' || !parse_key(line, &key)) continue;
        if (sscanf(line + 16, " %6x %u", &rgb, &pct) < 1) continue;
        if (!(d = design_get(key, 1))) break;
        d->has_tint = 1;
        d->tint[0] = (uint8_t)(rgb >> 16);
        d->tint[1] = (uint8_t)(rgb >> 8);
        d->tint[2] = (uint8_t)rgb;
        d->pct = (uint8_t)(pct > 100 ? 100 : pct);
    }
    fclose(f);
}

static int designs_base_on(void)
{
    const char *v;
    DIR *dir;
    struct dirent *de;
    if (g_state >= 0) return g_state;
    g_state = 0;
    v = getenv("XBOX_DESIGNS");
    if (!v || !v[0] || !strcmp(v, "0")) return 0;
    snprintf(g_dir, sizeof g_dir, "%s", v);
    v = getenv("XBOX_DESIGNS_EXPORT");
    g_export = v && v[0] == '1';
    if (!(dir = opendir(g_dir))) {
        fprintf(stderr, "[DESIGNS] off: no folder %s\n", g_dir);
        return 0;
    }
    while ((de = readdir(dir)) != NULL) {
        uint64_t key;
        size_t n = strlen(de->d_name);
        Design *d;
        if (n < 20 || strcasecmp(de->d_name + n - 4, ".png") || !parse_key(de->d_name, &key)) continue;
        if (de->d_name[16] != '.' && de->d_name[16] != '_') continue;
        if (!(d = design_get(key, 1))) break;
        free(d->png);
        d->png = strdup(de->d_name);
    }
    closedir(dir);
    read_colours();
    if (g_export) {
        char path[1100];
        snprintf(path, sizeof path, "%s/export", g_dir);
        designs_mkdir(path);
    }
    fprintf(stderr, "[DESIGNS] %s: %d design(s)%s\n", g_dir, g_nd,
            g_export ? ", exporting every texture to export/" : "");
    g_state = g_nd > 0 || g_export;
    return g_state;
}

static uint8_t *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b = NULL;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n < (64l << 20) && fseek(f, 0, SEEK_SET) == 0 &&
        (b = (uint8_t *)malloc((size_t)n)) != NULL && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    } else if (b) {
        *len = (size_t)n;
    }
    fclose(f);
    return b;
}

/* The game's level 0 as RGBA (w x h): from the BGRA decode, or the DXT blocks. */
static uint8_t *game_rgba(const uint8_t *level0, uint32_t w, uint32_t h, uint32_t xfmt, const uint8_t *dec)
{
    uint8_t *p = (uint8_t *)malloc((size_t)w * h * 4);
    uint32_t i, x, y;
    if (!p) return NULL;
    if (dec) {
        for (i = 0; i < w * h; i++) {
            p[i * 4 + 0] = dec[i * 4 + 2];
            p[i * 4 + 1] = dec[i * 4 + 1];
            p[i * 4 + 2] = dec[i * 4 + 0];
            p[i * 4 + 3] = dec[i * 4 + 3];
        }
        return p;
    }
    if (xfmt != D3DFMT_DXT1 && xfmt != D3DFMT_DXT3 && xfmt != D3DFMT_DXT5) { free(p); return NULL; }
    {
        uint32_t bb = xfmt == D3DFMT_DXT1 ? 8 : 16, bw = (w + 3) / 4, bh = (h + 3) / 4;
        uint8_t blk[64];
        for (y = 0; y < bh; y++)
            for (x = 0; x < bw; x++) {
                const uint8_t *b = level0 + ((size_t)y * bw + x) * bb;
                uint32_t r, c;
                if (xfmt == D3DFMT_DXT1)      bcdec_bc1(b, blk, 16);
                else if (xfmt == D3DFMT_DXT3) bcdec_bc2(b, blk, 16);
                else                          bcdec_bc3(b, blk, 16);
                for (r = 0; r < 4 && y * 4 + r < h; r++)
                    for (c = 0; c < 4 && x * 4 + c < w; c++)
                        memcpy(p + (((size_t)(y * 4 + r) * w) + x * 4 + c) * 4, blk + r * 16 + c * 4, 4);
            }
    }
    return p;
}

static void export_png(uint64_t key, const uint8_t *rgba, uint32_t w, uint32_t h)
{
    char path[1200];
    struct stat st;
    size_t len = 0;
    void *png;
    FILE *f;
    if (w < 8 || h < 8 || g_exported >= 6000) return;
    snprintf(path, sizeof path, "%s/export/%016llx_%ux%u.png", g_dir, (unsigned long long)key, w, h);
    if (stat(path, &st) == 0) return;          /* once per texture, over every session */
    png = tdefl_write_image_to_png_file_in_memory_ex(rgba, (int)w, (int)h, 4, &len, 6, 0);
    if (!png) return;
    if ((f = fopen(path, "wb")) != NULL) {
        fwrite(png, 1, len, f);
        fclose(f);
        g_exported++;
    }
    free(png);
}

/* Towards the colour, keeping the picture's shading: its brightness times
 * the colour (a mid grey gives the colour itself), mixed by pct. */
static void tint_rgba(uint8_t *p, size_t n, const uint8_t t[3], unsigned pct)
{
    size_t i;
    for (i = 0; i < n; i++) {
        uint8_t *q = p + i * 4;
        unsigned lum = (q[0] * 77u + q[1] * 150u + q[2] * 29u) >> 8, k;
        for (k = 0; k < 3; k++) {
            unsigned c = lum * t[k] / 128u;
            if (c > 255) c = 255;
            q[k] = (uint8_t)((q[k] * (100u - pct) + c * pct) / 100u);
        }
    }
}

static IDirect3DTexture8 *make_texture(uint8_t *rgba, uint32_t W, uint32_t H, uint32_t levels)
{
    const void *bits[16];
    uint8_t *lv[16];
    uint32_t i, n = 1, d;
    IDirect3DTexture8 *tex = NULL;
    for (d = W > H ? W : H; d > 1; d >>= 1) n++;
    if (levels < 1) levels = 1;
    if (levels > n) levels = n;
    if (levels > 16) levels = 16;
    for (i = 0; i < W * H; i++) {             /* RGBA -> BGRA */
        uint8_t r = rgba[i * 4];
        rgba[i * 4] = rgba[i * 4 + 2];
        rgba[i * 4 + 2] = r;
    }
    lv[0] = rgba;
    for (i = 1; i < levels; i++) {            /* box-filtered mips */
        uint32_t pw = W >> (i - 1) ? W >> (i - 1) : 1, ph = H >> (i - 1) ? H >> (i - 1) : 1;
        uint32_t lw = W >> i ? W >> i : 1, lh = H >> i ? H >> i : 1, x, y, k;
        if (!(lv[i] = (uint8_t *)malloc((size_t)lw * lh * 4))) { levels = i; break; }
        for (y = 0; y < lh; y++)
            for (x = 0; x < lw; x++)
                for (k = 0; k < 4; k++) {
                    uint32_t x0 = x * 2 < pw ? x * 2 : pw - 1, x1 = x * 2 + 1 < pw ? x * 2 + 1 : pw - 1;
                    uint32_t y0 = y * 2 < ph ? y * 2 : ph - 1, y1 = y * 2 + 1 < ph ? y * 2 + 1 : ph - 1;
                    const uint8_t *s = lv[i - 1];
                    lv[i][(y * lw + x) * 4 + k] = (uint8_t)((s[(y0 * pw + x0) * 4 + k] + s[(y0 * pw + x1) * 4 + k] +
                                                             s[(y1 * pw + x0) * 4 + k] + s[(y1 * pw + x1) * 4 + k] + 2) / 4);
                }
    }
    for (i = 0; i < levels; i++) bits[i] = lv[i];
    if (FAILED(d3d8_CreateTextureFromLevels(W, H, levels, bits, &tex))) tex = NULL;
    for (i = 1; i < levels; i++) free(lv[i]);
    return tex;
}

/* A look (customlook.c): a second folder of <key>_<w>x<h>.png, looked at
 * before the designs folder, switched at run time from the game thread. The
 * pump thread reads g_look; a table is never freed once handed over (a few
 * per session at most), so a reader never sees freed memory. */
typedef struct { char dir[1024]; int n; uint64_t *key; char **png; } Look;
static Look *volatile g_look;

void designs_set_look(const char *dir)
{
    Look *l = NULL;
    DIR *d;
    struct dirent *de;
    if (dir && dir[0] && (d = opendir(dir)) != NULL) {
        int cap = 0;
        l = (Look *)calloc(1, sizeof *l);
        if (l) snprintf(l->dir, sizeof l->dir, "%s", dir);
        while (l && (de = readdir(d)) != NULL) {
            uint64_t key;
            size_t n = strlen(de->d_name);
            if (n < 20 || strcasecmp(de->d_name + n - 4, ".png") || !parse_key(de->d_name, &key)) continue;
            if (de->d_name[16] != '.' && de->d_name[16] != '_') continue;
            if (l->n == cap) {
                int c = cap ? cap * 2 : 16;
                uint64_t *k = (uint64_t *)realloc(l->key, (size_t)c * sizeof *k);
                char **pn = k ? (char **)realloc(l->png, (size_t)c * sizeof *pn) : NULL;
                if (k) l->key = k;
                if (!pn) break;
                l->png = pn;
                cap = c;
            }
            l->key[l->n] = key;
            l->png[l->n++] = strdup(de->d_name);
        }
        closedir(d);
    }
    g_look = l;
    fprintf(stderr, "[DESIGNS] look: %s (%d picture(s))\n", l ? l->dir : "none", l ? l->n : 0);
}

/* The texture path asks this first: the designs folder or a look. */
int designs_on(void)
{
    return designs_base_on() || g_look != NULL;
}

static uint8_t *look_rgba(uint64_t key, uint32_t *W, uint32_t *H)
{
    Look *l = g_look;
    char path[1200];
    uint8_t *file, *rgba;
    size_t len = 0;
    int i, iw = 0, ih = 0, ch = 0;
    if (!l) return NULL;
    for (i = 0; i < l->n && l->key[i] != key; i++) ;
    if (i == l->n) return NULL;
    snprintf(path, sizeof path, "%s/%s", l->dir, l->png[i]);
    if (!(file = read_all(path, &len))) return NULL;
    rgba = stbi_load_from_memory(file, (int)len, &iw, &ih, &ch, 4);
    free(file);
    if (!rgba || iw < 1 || ih < 1 || iw > 4096 || ih > 4096) {
        if (rgba) stbi_image_free(rgba);
        return NULL;
    }
    *W = (uint32_t)iw; *H = (uint32_t)ih;
    return rgba;
}

IDirect3DTexture8 *designs_texture(const uint8_t *level0, uint32_t n0, uint32_t w, uint32_t h,
                                   uint32_t levels, uint32_t xfmt, const uint8_t *dec)
{
    uint64_t key;
    Design *d;
    uint8_t *rgba = NULL;
    uint32_t W = w, H = h;
    IDirect3DTexture8 *tex;
    if (!level0 || !n0) return NULL;
    if (g_look) {
        uint32_t lw = 0, lh = 0;
        key = hdtex_key(level0, n0);
        if ((rgba = look_rgba(key, &lw, &lh)) != NULL) {
            tex = make_texture(rgba, lw, lh, levels);
            stbi_image_free(rgba);
            if (tex && g_used++ < 200)
                fprintf(stderr, "[DESIGNS] %016llx: from the look\n", (unsigned long long)key);
            return tex;
        }
    }
    if (!designs_base_on()) return NULL;
    key = hdtex_key(level0, n0);
    d = design_get(key, 0);
    if (g_export || (d && !d->png)) {
        uint8_t *game = game_rgba(level0, w, h, xfmt, dec);
        if (game && g_export) export_png(key, game, w, h);
        if (d && !d->png) rgba = game;
        else free(game);
    }
    if (!d) return NULL;
    if (d->png) {
        char path[1200];
        size_t len = 0;
        uint8_t *file;
        int iw = 0, ih = 0, ch = 0;
        snprintf(path, sizeof path, "%s/%s", g_dir, d->png);
        if (!(file = read_all(path, &len))) return NULL;
        rgba = stbi_load_from_memory(file, (int)len, &iw, &ih, &ch, 4);
        free(file);
        if (!rgba || iw < 1 || ih < 1 || iw > 4096 || ih > 4096) {
            fprintf(stderr, "[DESIGNS] %s: not a PNG it can read\n", d->png);
            if (rgba) stbi_image_free(rgba);
            return NULL;
        }
        W = (uint32_t)iw;
        H = (uint32_t)ih;
    }
    if (!rgba) return NULL;
    if (d->has_tint) tint_rgba(rgba, (size_t)W * H, d->tint, d->pct);
    tex = make_texture(rgba, W, H, levels);
    if (d->png) stbi_image_free(rgba);
    else free(rgba);
    if (tex && g_used++ < 200)
        fprintf(stderr, "[DESIGNS] %016llx: %s%s\n", (unsigned long long)key,
                d->png ? d->png : "the game's picture", d->has_tint ? ", recoloured" : "");
    return tex;
}

