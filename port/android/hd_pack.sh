#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenTricky for Android: put YOUR copy of an HD texture pack on a phone or
# tablet. See docs/android/TEXTURE-PACKS.md. Nothing is downloaded here: you
# give the folder you extracted the pack into yourself.
#
#   port/android/hd_pack.sh <pack folder> [staging folder]
#
# <pack folder>: the extracted pack. For Bl4ckH4nd's "SSX Tricky.7z" that is
# the folder that holds "SSX Tricky" (or any folder down to "replacements").
# If the folder has its own hdtex_index.txt (a merged pack), that index is
# used and copied; else the index built into the game.
#
# Only the files the index names are copied: for Bl4ckH4nd's pack about 1,800
# of its 3,968 files (the rest match nothing on the Xbox disc), about half
# the space. Then, with a device connected (adb devices), they are pushed to
#   /sdcard/Android/data/com.opentricky.phone/files/hd
# OT_HD_AUTO=1 in env.txt turns it on (a new phone install has it, a tablet doesn't). ADB=... names adb,
# SERIAL=... (or ANDROID_SERIAL) the device: it pushes only to a named one;
# NO_PUSH=1 only fills the staging folder (default: build/android-hd).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PACK="${1:?usage: hd_pack.sh <pack folder> [staging folder]}"
STAGE="${2:-$ROOT/build/android-hd}"
ADB="${ADB:-adb}"
DEST=/sdcard/Android/data/com.opentricky.phone/files/hd

INDEX="$ROOT/port/assets/hdtex_index.txt"
[ -f "$PACK/hdtex_index.txt" ] && INDEX="$PACK/hdtex_index.txt"
SRC=""
first="$(awk '!/^#/ && NF>=5 {print $NF; exit}' "$INDEX")"
for sub in "" /replacements /SLUS-20326/replacements "/SSX Tricky/SLUS-20326/replacements"; do
    if [ -f "$PACK$sub/$first" ]; then SRC="$PACK$sub"; break; fi
done
[ -n "$SRC" ] || { echo "no file of the index ($INDEX) in $PACK: is it the extracted pack?"; exit 1; }

rm -rf "$STAGE"
mkdir -p "$STAGE"
n=0; miss=0
while IFS= read -r f; do
    if [ -f "$SRC/$f" ]; then
        mkdir -p "$STAGE/$(dirname "$f")"
        cp "$SRC/$f" "$STAGE/$f"; n=$((n + 1))
    else
        miss=$((miss + 1))
    fi
done < <(awk '!/^#/ && NF>=5 {print $NF}' "$INDEX" | sort -u)
[ "$INDEX" = "$PACK/hdtex_index.txt" ] && cp "$INDEX" "$STAGE/"
echo "$n file(s) staged in $STAGE ($(du -sh "$STAGE" | cut -f1)); $miss named by the index but not in the pack"

[ "${NO_PUSH:-0}" = 1 ] && exit 0
SER="${SERIAL:-${ANDROID_SERIAL:-}}"
[ -n "$SER" ] || { echo "staged; to push, name the device: SERIAL=<serial from adb devices> $0 $PACK"; exit 0; }
a() { "$ADB" -s "$SER" "$@"; }
a get-state >/dev/null 2>&1 || { echo "no device $SER (adb): copy $STAGE to $DEST yourself"; exit 0; }
# Git Bash would turn /sdcard into a Windows path: no conversion, and the
# staging folder given to adb in Windows form
export MSYS_NO_PATHCONV=1
LSTAGE="$(cygpath -m "$STAGE" 2>/dev/null || echo "$STAGE")"
a shell mkdir -p "$DEST"
a push "$LSTAGE/." "$DEST/"
echo "Done. Check that SSX Tricky env.txt has OT_HD_AUTO=1 without a # before it, then start the game (SSX Tricky.log: [HDTEX] on ...)."
