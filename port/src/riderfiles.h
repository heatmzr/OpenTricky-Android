/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * riderfiles.h -- custom rider models/textures from a folder; see riderfiles.c. */
#ifndef RIDERFILES_H
#define RIDERFILES_H
/* Reads XBOX_RIDER_FILES (<folder>, or 1 = <game folder>\riders); unset hooks nothing. */
void riderfiles_init(void);
/* Rider files from <root>/data/char from the next file open on; "" = the disc (customlook.c). */
void riderfiles_set_root(const char *root);
#endif
