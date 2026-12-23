/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * np_menu -- the title screen's MULTIPLAYER item (OFF / HOST / JOIN).
 * Shown only with XBOX_NET_MENU=1. See np_menu.c.
 */
#ifndef NP_MENU_H
#define NP_MENU_H

#include <stdint.h>

/* recomp_lookup_manual(): the title hooks, only with XBOX_NET_MENU=1. */
void (*np_menu_lookup(uint32_t xbox_va))(void);

#endif /* NP_MENU_H */
