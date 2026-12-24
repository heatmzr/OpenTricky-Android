/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_tablet.h -- tablets in the Android build (OT_PHONE): see ot_tablet.c
 * and docs/android/TABLET.md.
 */
#ifndef OT_TABLET_H
#define OT_TABLET_H

#include "ot_touch.h"

/* 1 when OT_FORM=tablet (PhoneActivity's DeviceSetup sets it from the
 * screen's smallest width; env.txt may change it), else 0. Read once. */
int ot_tablet_form(void);

/* A tablet's default places for a layout (TL_*): TC_COUNT entries, or NULL
 * on a phone (ot_touch.c then keeps its own k_def). */
const OtPlace *ot_tablet_layout(int layout);

#endif
