#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
#
# port/tools/gen_update.sh in a small copy of the tree, with a stand-in for the
# translation: when does it translate again?   PYTHON=... bash port/tests/gen_update_test.sh
set -uo pipefail
R="$(cd "$(dirname "$0")/../.." && pwd)"; export PYTHON="${PYTHON:-python3}"
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
mkdir -p "$T"/{port/src/android,port/tools/fork,xboxrecomp/tools,game_files}; cd "$T" || exit 1
cp "$R"/port/tools/gen_{cache.py,update.sh} port/tools/
cp "$R"/port/tools/fork/{fix_manual_hook_calls.py,hook_chains.txt} port/tools/fork/
echo xbe > game_files/default.xbe; echo '[]' > port/src/seeds.json; echo 1 > xboxrecomp/tools/t.py
echo 'if (xbox_va == 0x00012345u) return hook_a;' > port/src/a.c; echo 'int x;' > port/src/android/b.c
cat > port/tools/fork_regen.sh <<'E'
echo run >> runs
if [ -d port/src/recomp/gen ]; then rm -rf build/gen.prev; mv port/src/recomp/gen build/gen.prev; fi
mkdir -p port/src/recomp/gen; echo same > port/src/recomp/gen/s.c
[ ! -f stop ] || exit 1
cat xboxrecomp/tools/t.py > port/src/recomp/gen/t.c
E
fails=0; : > runs
# want <0|1 translations> <name> [VAR=value]
want() { local a b; a=$(wc -l < runs); env "${@:3}" X= bash port/tools/gen_update.sh > out 2>&1; b=$(wc -l < runs)
  if [ $((b-a)) = "$1" ]; then echo "ok   $2"; else echo "FAIL $2"; cat out; fails=$((fails+1)); fi; }
want 1 "nothing there yet"
want 0 "nothing changed"
echo 'int y;' > port/src/android/b.c;       want 0 "a source file of the port that the translation doesn't read"
touch -d '2001-01-01' port/src/recomp/gen/s.c
echo 2 > xboxrecomp/tools/t.py;             want 1 "the translator changed (updated source)"
[ "$(cat port/src/recomp/gen/t.c)" = 2 ] && [ port/src/recomp/gen/s.c -ot game_files/default.xbe ] \
  && echo "ok   an unchanged translated file keeps its time" || { echo "FAIL kept time"; fails=$((fails+1)); }
echo 'if (xbox_va == 0x00012346u) return hook_a;' > port/src/a.c; want 1 "a hook moved"
echo '[{}]' > port/src/seeds.json;          want 1 "the seeds changed"
echo xbe2 > game_files/default.xbe;         want 1 "another disc"
echo 3 > xboxrecomp/tools/t.py; touch stop; want 1 "a translation that stops part-way"
rm stop;                                    want 1 "... is done again"
want 1 "asked for: PHONE_REGEN=1" PHONE_REGEN=1
echo 4 > xboxrecomp/tools/t.py;             want 0 "asked to keep: GEN_REGEN=0" GEN_REGEN=0
grep -q WARNING out || { echo "FAIL no warning"; fails=$((fails+1)); }
want 1 "... and the next normal build catches up"
[ $fails = 0 ] && echo "gen_update_test: all passed"; exit $fails
