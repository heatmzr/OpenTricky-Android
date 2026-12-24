#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenTricky for Android phones -- build the APK from your own SSX Tricky
# (USA) Xbox disc image. Same tools as the Quest build (docs/quest/BUILDING.md);
# see docs/android/BUILDING.md.
#
#   port/android/build_android.sh ["path/to/SSX Tricky (USA).iso"]
#
#   ANDROID_SDK, ANDROID_NDK, ANDROID_CMAKE, ANDROID_BUILD_TOOLS,
#   ANDROID_PLATFORM_JAR, PYTHON, JAVA_HOME   as for port/quest/build_quest.sh
#   PHONE_JOBS   how many files compile at once (default 4)
#   PHONE_OPTS   extra CMake options
#
# Result: dist/android/OpenTricky-Phone.apk (package com.opentricky.phone),
# signed with a debug key made on the first build
# ($HOME/.android/opentricky-android.keystore, or OT_ANDROID_KEYSTORE; kept out
# of the repo and of build/). It contains code translated from your copy
# of the game: keep it to yourself, never share it.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
ISO="${1:-}"

ON_WINDOWS=0
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) ON_WINDOWS=1 ;; esac
winpath() { if [ "$ON_WINDOWS" = 1 ]; then cygpath -m "$1"; else printf '%s' "$1"; fi; }
newest() { ls -1d "$1"/*/ 2>/dev/null | sort -V | tail -1 | sed 's:/$::'; }
exe() { if [ "$ON_WINDOWS" = 1 ] && [ -f "$1.exe" ]; then printf '%s.exe' "$1"; elif [ "$ON_WINDOWS" = 1 ] && [ -f "$1.bat" ]; then printf '%s.bat' "$1"; else printf '%s' "$1"; fi; }

echo "== [0/5] checking the tools"
: "${ANDROID_SDK:?set ANDROID_SDK to your Android SDK}"
ANDROID_SDK="$(cd "$ANDROID_SDK" && pwd)"
ANDROID_NDK="${ANDROID_NDK:-$(newest "$ANDROID_SDK/ndk")}"
ANDROID_CMAKE="${ANDROID_CMAKE:-$(newest "$ANDROID_SDK/cmake")}"
BT="${ANDROID_BUILD_TOOLS:-$(newest "$ANDROID_SDK/build-tools")}"
PLATFORM_JAR="${ANDROID_PLATFORM_JAR:-$(newest "$ANDROID_SDK/platforms")/android.jar}"
for p in "$ANDROID_NDK/build/cmake/android.toolchain.cmake" "$ANDROID_CMAKE/bin" "$BT" "$PLATFORM_JAR"; do
    [ -e "$p" ] || { echo "missing: $p"; exit 1; }
done
CMAKE="$(exe "$ANDROID_CMAKE/bin/cmake")"
NINJA="$(exe "$ANDROID_CMAKE/bin/ninja")"
PY="${PYTHON:-python3}"
"$PY" -c "import capstone, numpy, PIL" </dev/null || { echo "PYTHON needs capstone, numpy and pillow"; exit 1; }
if [ -z "${JAVA_HOME:-}" ] || [ ! -x "$JAVA_HOME/bin/javac" ] && [ ! -x "$JAVA_HOME/bin/javac.exe" ]; then
    JC="$(command -v javac || true)"
    [ -n "$JC" ] || { echo "no JDK: set JAVA_HOME"; exit 1; }
    JAVA_HOME="$(cd "$(dirname "$JC")/.." && pwd)"
fi
export JAVA_HOME
[ "$ON_WINDOWS" = 1 ] && export JAVA_HOME="$(cygpath -w "$JAVA_HOME")"
JBIN="$(cygpath -u "$JAVA_HOME" 2>/dev/null || echo "$JAVA_HOME")/bin"

echo "== [1/5] the translated game"
if [ -n "$ISO" ]; then
    "$PY" port/tools/extract_iso.py "$ISO" game_files
fi
GEN=port/src/recomp/gen
STAMP=build/gen.stamp
mkdir -p build
NEW_STAMP="$("$PY" port/tools/gen_cache.py stamp | tr -d '\r')"
if [ -d "$GEN" ] && [ "$(cat "$STAMP" 2>/dev/null | tr -d '\r')" = "$NEW_STAMP" ]; then
    echo "   up to date"
elif [ -n "$(ls -A "$GEN" 2>/dev/null)" ] && [ -f "$STAMP" ] && [ "${PHONE_REGEN:-0}" != 1 ]; then
    # (no stamp next to a filled gen/: a translation stopped part-way, since
    # the stamp is removed before translating; that case translates again)
    # The stamp covers all of port/src, host files included (the phone's
    # own too); the translated code is shared with the Quest build in the
    # same tree. Kept as it is: PHONE_REGEN=1 translates again.
    echo "   kept as it is (the stamp differs; PHONE_REGEN=1 to translate again)"
else
    [ -f game_files/default.xbe ] || { echo "no game_files/default.xbe: give the disc image"; exit 1; }
    rm -f "$STAMP"
    PYTHON="$PY" bash port/tools/fork_regen.sh
    echo "$NEW_STAMP" > "$STAMP"
fi

echo "== [2/5] SDL2"
# the same download as the Quest build's (build/quest-deps), shared
DEPS="$ROOT/build/quest-deps"
SDL_VER=2.32.10
mkdir -p "$DEPS"
if [ ! -f "$DEPS/SDL2-$SDL_VER/CMakeLists.txt" ]; then
    curl -fsSL -o "$DEPS/SDL2.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz"
    tar xzf "$DEPS/SDL2.tar.gz" -C "$DEPS"
fi

echo "== [3/5] compiling for phones (arm64-v8a)"
# OT_RELEASE=1 (an APK to hand out) has its own build folder, compiled without
# this PC's folder names in the code's file names.
BUILD=port/build-android
[ "${OT_RELEASE:-0}" = 1 ] && BUILD=port/build-android-release
if [ ! -f "$BUILD/build.ninja" ]; then
    PATHMAP=()
    [ "${OT_RELEASE:-0}" = 1 ] && for v in C CXX; do
        PATHMAP+=("-DCMAKE_${v}_FLAGS=\"-ffile-prefix-map=$(winpath "$ROOT")=.\"")
    done
    "$CMAKE" -S port -B "$BUILD" -G Ninja \
        -DCMAKE_MAKE_PROGRAM="$(winpath "$NINJA")" \
        -DCMAKE_TOOLCHAIN_FILE="$(winpath "$ANDROID_NDK")/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" \
        -DOT_PHONE=ON \
        -DOT_SDL2_SOURCE="$(winpath "$DEPS/SDL2-$SDL_VER")" \
        ${PATHMAP[@]+"${PATHMAP[@]}"} ${PHONE_OPTS:-}
fi
"$CMAKE" --build "$BUILD" -j "${PHONE_JOBS:-4}"

echo "== [4/5] packaging"
PKG="$ROOT/build/android-apk"
rm -rf "$PKG"
mkdir -p "$PKG/assets/res" "$PKG/lib/arm64-v8a" "$PKG/classes" "$PKG/dex"
cp "$BUILD/libmain.so" "$PKG/lib/arm64-v8a/"
cp "$(find "$BUILD/SDL2" -name libSDL2.so | head -1)" "$PKG/lib/arm64-v8a/"
# Strip the symbols: a much smaller install, and no build paths from them in
# the APK. The full libmain.so stays in the build folder for crash traces.
STRIP=""
for s in "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip*; do
    if [ -f "$s" ]; then STRIP="$s"; break; fi
done
if [ -n "$STRIP" ]; then
    for so in "$PKG"/lib/arm64-v8a/*.so; do "$STRIP" --strip-unneeded "$(winpath "$so")"; done
else
    echo "   warning: llvm-strip not found in the NDK; the app will be larger"
fi
# the port's own pictures (what the Windows build links in as resources)
( cd "$BUILD/romfs/res" && ls -1 ) > "$PKG/assets/res_list.txt"
cp "$BUILD/romfs/res/"* "$PKG/assets/res/"
cp "port/android/assets/SSX Tricky env.txt" port/android/assets/settings.ini "$PKG/assets/"
# a tablet's own first-run files (DeviceSetup.java, docs/android/TABLET.md)
cp -r port/android/assets/tablet "$PKG/assets/"

# Java: SDL's activity and ours (javac's @file splits on spaces: quoted paths)
find "$DEPS/SDL2-$SDL_VER/android-project/app/src/main/java" port/android/java -name '*.java' > "$PKG/java_sources.txt"
JAVA_SRC_LIST="$PKG/java_sources_q.txt"
while IFS= read -r f; do printf '"%s"\n' "$(winpath "$f")"; done < "$PKG/java_sources.txt" > "$JAVA_SRC_LIST"
"$JBIN/javac" -nowarn -encoding UTF-8 --release 11 -classpath "$(winpath "$PLATFORM_JAR")" \
    -d "$(winpath "$PKG/classes")" @"$(winpath "$JAVA_SRC_LIST")"
rm -f "$PKG/classes.jar"
"$JBIN/jar" cf "$(winpath "$PKG/classes.jar")" -C "$(winpath "$PKG/classes")" .
"$(exe "$BT/d8")" --release --min-api 29 --lib "$(winpath "$PLATFORM_JAR")" \
    --output "$(winpath "$PKG/dex")" "$(winpath "$PKG/classes.jar")"

# The app icon: the game's logo cut from your disc by
# port/tools/make_app_icons.py into build/app-icons (never in the repo, the
# same icons as the Quest build). Made here when the disc was given; without
# the folder the app keeps the plain icon. OT_RELEASE=1 (an APK to hand
# out) always keeps the plain icon: nothing from the disc goes in.
ICONS="$ROOT/build/app-icons"
if [ "${OT_RELEASE:-0}" != 1 ] && [ ! -d "$ICONS/res" ] && [ -n "$ISO" ]; then "$PY" port/tools/make_app_icons.py "$ISO" "$ICONS" || true; fi
MANIFEST="$ROOT/port/android/AndroidManifest.xml"
RES_ZIP=()
if [ "${OT_RELEASE:-0}" = 1 ]; then
    echo "   OT_RELEASE=1: the plain app icon"
elif [ -d "$ICONS/res" ]; then
    "$(exe "$BT/aapt2")" compile --dir "$(winpath "$ICONS/res")" -o "$(winpath "$PKG/icons.zip")"
    sed 's|<application|<application android:icon="@mipmap/icon" android:roundIcon="@mipmap/icon"|' "$MANIFEST" > "$PKG/AndroidManifest.xml"
    MANIFEST="$PKG/AndroidManifest.xml"
    RES_ZIP=("$(winpath "$PKG/icons.zip")")
fi
# The version is in AndroidManifest.xml: raise versionCode for every release
# (Android refuses an update with a lower one). OT_VERSION_CODE and
# OT_VERSION_NAME override it for one build.
VER=()
[ -n "${OT_VERSION_CODE:-}" ] && VER+=(--version-code "$OT_VERSION_CODE" --replace-version)
[ -n "${OT_VERSION_NAME:-}" ] && VER+=(--version-name "$OT_VERSION_NAME" --replace-version)
"$(exe "$BT/aapt2")" link -o "$(winpath "$PKG/base.apk")" \
    --manifest "$(winpath "$MANIFEST")" \
    -I "$(winpath "$PLATFORM_JAR")" -A "$(winpath "$PKG/assets")" \
    --min-sdk-version 29 --target-sdk-version 32 ${RES_ZIP[@]+"${RES_ZIP[@]}"} ${VER[@]+"${VER[@]}"}
"$PY" - "$PKG/base.apk" "$PKG" <<'EOF'
import os, sys, zipfile
apk, pkg = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk, "a", zipfile.ZIP_DEFLATED) as z:
    z.write(os.path.join(pkg, "dex", "classes.dex"), "classes.dex")
    libdir = os.path.join(pkg, "lib", "arm64-v8a")
    for n in sorted(os.listdir(libdir)):
        z.write(os.path.join(libdir, n), "lib/arm64-v8a/" + n)
EOF

echo "== [5/5] signing"
# The signing key lives outside build/ so a clean build never replaces it:
# a new key makes Android refuse the update, and uninstalling wipes the saves.
# Back this file up. OT_ANDROID_KEYSTORE picks another one.
KS="${OT_ANDROID_KEYSTORE:-$HOME/.android/opentricky-android.keystore}"
mkdir -p "$(dirname "$KS")"
if [ ! -f "$KS" ] && [ -f "$ROOT/build/android-debug.keystore" ]; then
    cp "$ROOT/build/android-debug.keystore" "$KS"          # keep the key the phone already has
fi
if [ ! -f "$KS" ]; then
    "$JBIN/keytool" -genkeypair -keystore "$(winpath "$KS")" -storepass android -keypass android \
        -alias opentricky -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=OpenTricky Phone debug" >/dev/null
fi
mkdir -p dist/android
"$(exe "$BT/zipalign")" -f -p 4 "$(winpath "$PKG/base.apk")" "$(winpath "$PKG/aligned.apk")"
"$(exe "$BT/apksigner")" sign --ks "$(winpath "$KS")" --ks-pass pass:android --key-pass pass:android \
    --out "$(winpath "$ROOT/dist/android/OpenTricky-Phone.apk")" "$(winpath "$PKG/aligned.apk")"
cp "port/android/assets/SSX Tricky env.txt" dist/android/ 2>/dev/null || true
cp "port/android/assets/tablet/SSX Tricky env.txt" "dist/android/SSX Tricky env (tablet).txt" 2>/dev/null || true
echo
echo "Done: dist/android/OpenTricky-Phone.apk"
echo "Install:  adb install -r dist/android/OpenTricky-Phone.apk"
echo "Game:     adb push \"SSX Tricky (USA).iso\" /sdcard/Android/data/com.opentricky.phone/files/"
echo "          (your own disc image; not game_files, which holds only what the build needs)"
echo "See docs/android/BUILDING.md."
