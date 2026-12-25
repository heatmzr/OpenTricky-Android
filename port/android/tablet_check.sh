#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenTricky on a real tablet (docs/android/TABLET.md, section 6):
# install the APK, start the game once, and collect what the checks need.
#
#   port/android/tablet_check.sh <serial> [install|run|collect|all]
#
# <serial>: from `adb devices` (the tablet's, never guessed). Every adb call
# names it (-s). What this does on the device: installs or updates the APK
# (install), starts and stops the game (run), and reads its log, settings and
# a screenshot (collect). Nothing else: no reboot, no uninstall, no settings
# change, no data cleared. The game files are not pushed here (BUILDING.md).
# Results: build/tablet-check/<serial>/.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SER="${1:?usage: tablet_check.sh <serial> [install|run|collect|all]}"
STEP="${2:-all}"
ADB="${ADB:-adb}"
APK="$ROOT/dist/android/Tricky-Unbound-Phone.apk"
PKG=com.opentricky.phone
F=/sdcard/Android/data/$PKG/files
OUT="$ROOT/build/tablet-check/$SER"
a() { "$ADB" -s "$SER" "$@"; }
mkdir -p "$OUT"

[ "$(a get-state 2>/dev/null)" = device ] || { echo "$SER is not connected (adb devices)"; exit 1; }
MODEL="$(a shell getprop ro.product.model | tr -d '\r')"
SDK="$(a shell getprop ro.build.version.sdk | tr -d '\r')"
SW="$(a shell wm size | tr -d '\r' | tail -1)"; DEN="$(a shell wm density | tr -d '\r' | tail -1)"
echo "device: $MODEL, Android SDK $SDK, $SW, $DEN" | tee "$OUT/device.txt"
case "$MODEL" in SM-T86*) ;; *) echo "note: not a Galaxy Tab S6 ($MODEL); going on" ;; esac
[ "$SDK" -ge 29 ] || { echo "Android SDK $SDK: the APK needs 29 (Android 10) or later"; exit 1; }
a shell cat /proc/meminfo | head -3 > "$OUT/meminfo.txt"

if [ "$STEP" = install ] || [ "$STEP" = all ]; then
    echo "== installing $APK"
    a install -r "$APK"
fi

if [ "$STEP" = run ] || [ "$STEP" = all ]; then
    a shell ls "$F/game/default.xbe" >/dev/null 2>&1 || a shell "ls $F/*.iso $F/*.xiso 2>/dev/null | grep -q ." >/dev/null 2>&1 || \
        echo "note: no game in $F yet (BUILDING.md: push your disc image into it)"
    echo "== starting the game for 90 s (play a race on the tablet meanwhile if you like)"
    a shell am start -n $PKG/.PhoneActivity
    sleep 90
    a exec-out screencap -p > "$OUT/screen.png" || true
    a logcat -d -s OpenTricky > "$OUT/logcat.txt"
    echo "(the game keeps running on the tablet: this script does not stop it)"
fi

if [ "$STEP" = collect ] || [ "$STEP" = all ]; then
    for n in "SSX Tricky.log" "settings.ini" "SSX Tricky env.txt" "touch_layout.txt"; do
        a shell cat "'$F/$n'" > "$OUT/$n" 2>/dev/null || true
    done
    a shell dumpsys meminfo $PKG > "$OUT/meminfo_app.txt" 2>/dev/null || true
    a shell dumpsys thermalservice > "$OUT/thermal.txt" 2>/dev/null || true
    echo "== results in $OUT"
    grep -h "device: \|\[tablet\]\|\[HDTEX\] on\|\[touch\] mode" "$OUT/logcat.txt" "$OUT/SSX Tricky.log" 2>/dev/null | head -12 || true
    grep -m1 "TOTAL" "$OUT/meminfo_app.txt" 2>/dev/null || true
fi
