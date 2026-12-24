#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
#
# The translated game (port/src/recomp/gen/), translated again when anything
# the translation reads has changed (gen_cache.py stamp), e.g. after updating
# the source. Used by the phone, TV and Quest builds, which can share one tree.
# Files that come out the same keep their time, so only the others compile again.
#
#   PYTHON=... bash port/tools/gen_update.sh
#   GEN_REGEN=1   translate again anyway (PHONE_REGEN=1 still works)
#   GEN_REGEN=0   keep what is there, even if it doesn't match this source
set -euo pipefail
cd "$(dirname "$0")/../.."
PY="${PYTHON:-python3}"
GEN=port/src/recomp/gen
STAMP=build/gen.stamp
FORCE="${GEN_REGEN:-${PHONE_REGEN:-}}"
mkdir -p build
NEW="$("$PY" port/tools/gen_cache.py stamp | tr -d '\r')"
OLD="$(tr -d '\r' < "$STAMP" 2>/dev/null || true)"
HAVE="$(ls -A "$GEN" 2>/dev/null | head -1 || true)"
if [ "$FORCE" != 1 ] && [ -n "$HAVE" ] && [ "$OLD" = "$NEW" ]; then
    echo "   up to date"; exit 0
fi
if [ "$FORCE" = 0 ] && [ -n "$HAVE" ]; then
    echo "   WARNING: kept, but it doesn't match this source (GEN_REGEN=0)"; exit 0
fi
[ -f game_files/default.xbe ] || { echo "no game_files/default.xbe: give the disc image"; exit 1; }
[ -z "$HAVE" ] || echo "   what the translation reads has changed, or the last one didn't finish: translating again"
# No stamp while it runs: a translation that stops part-way is done again.
rm -f "$STAMP"
PYTHON="$PY" bash port/tools/fork_regen.sh
[ ! -d build/gen.prev ] || "$PY" port/tools/gen_cache.py keep "$GEN" build/gen.prev
echo "$NEW" > "$STAMP"
