/* Designs: your own pictures and colours for the game's textures (the
 * riders' outfits, their boards, anything else), the Quest's take on the
 * PC Workshop's CUSTOM designs. See nv2a_designs.c.
 *
 *   XBOX_DESIGNS=<dir>         the designs folder ("" or unset: off)
 *   XBOX_DESIGNS_EXPORT=1      write every texture the game loads, once, as
 *                              <dir>/export/<key>_<w>x<h>.png
 *
 * In <dir>:
 *   <key>.png or <key>_<w>x<h>.png   drawn instead of that texture (any
 *                                    size; its alpha is kept)
 *   colours.txt                      "<key> RRGGBB [percent]" per line: that
 *                                    texture recoloured towards RRGGBB (100 =
 *                                    fully, default), from its design or from
 *                                    the game's own picture
 */
#ifndef NV2A_DESIGNS_H
#define NV2A_DESIGNS_H

#include <stdint.h>
#include "../d3d/d3d8_xbox.h"

/* 1 when XBOX_DESIGNS names a folder (read once). */
int designs_on(void);

/* A look: <dir>/<key>_<w>x<h>.png drawn before the designs folder, from the
 * next load of that texture on; NULL or "" = no look (customlook.c). */
void designs_set_look(const char *dir);

/* After a texture-cache miss (pump thread): the design's texture for the
 * guest texture whose level-0 bytes are given, or NULL (none: the game's).
 * dec: its level 0 decoded to BGRA (w x h), or NULL for DXT (xfmt names
 * which), whose blocks are level0. Also exports it, with
 * XBOX_DESIGNS_EXPORT=1. */
IDirect3DTexture8 *designs_texture(const uint8_t *level0, uint32_t n0, uint32_t w, uint32_t h,
                                   uint32_t levels, uint32_t xfmt, const uint8_t *dec);

#endif
