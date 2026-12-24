#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenTricky for Meta Quest -- build the APK from your own SSX Tricky (USA)
# Xbox disc image.
#
#   port/quest/build_quest.sh ["path/to/SSX Tricky (USA).iso"]
#
# Needs (see docs/quest/BUILDING.md):
#   ANDROID_SDK   an Android SDK with build-tools and a platform (android.jar)
#   ANDROID_NDK   NDK r26 or later       (default: $ANDROID_SDK/ndk/<newest>)
#   ANDROID_CMAKE the SDK's cmake folder  (default: $ANDROID_SDK/cmake/<newest>)
#   PYTHON        Python 3 with capstone, numpy, pillow (MSYS2's on Windows)
#   a JDK (javac, keytool) on PATH or in JAVA_HOME
# SDL2 and the Khronos OpenXR loader are downloaded into build/quest-deps on
# the first build. QUEST_JOBS sets how many files compile at once.
#
# Result: dist/quest/OpenTricky-Quest.apk, signed with a debug key made on the
# first build ($HOME/.android/opentricky-quest.keystore, or OT_QUEST_KEYSTORE). It contains code translated from
# your copy of the game: keep it to yourself.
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
# A JDK: JAVA_HOME when it is a real one, else the javac on PATH.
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
else
    [ -f game_files/default.xbe ] || { echo "no game_files/default.xbe: give the disc image"; exit 1; }
    rm -f "$STAMP"
    PYTHON="$PY" bash port/tools/fork_regen.sh
    echo "$NEW_STAMP" > "$STAMP"
fi

echo "== [2/5] SDL2 and the OpenXR loader"
DEPS="$ROOT/build/quest-deps"
SDL_VER=2.32.10
XR_VER=1.1.65
mkdir -p "$DEPS"
if [ ! -f "$DEPS/SDL2-$SDL_VER/CMakeLists.txt" ]; then
    curl -fsSL -o "$DEPS/SDL2.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz"
    tar xzf "$DEPS/SDL2.tar.gz" -C "$DEPS"
fi
if [ ! -f "$DEPS/openxr/prefab/modules/headers/include/openxr/openxr.h" ]; then
    curl -fsSL -o "$DEPS/openxr.aar" "https://repo1.maven.org/maven2/org/khronos/openxr/openxr_loader_for_android/$XR_VER/openxr_loader_for_android-$XR_VER.aar"
    mkdir -p "$DEPS/openxr"
    "$PY" -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$DEPS/openxr.aar" "$DEPS/openxr"
fi

echo "== [3/5] compiling for the Quest (arm64-v8a)"
BUILD=port/build-quest
if [ ! -f "$BUILD/build.ninja" ]; then
    # An APK to hand out: keep this PC's folder names out of the code's file names.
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
        -DOT_SDL2_SOURCE="$(winpath "$DEPS/SDL2-$SDL_VER")" \
        -DOT_OPENXR_SDK="$(winpath "$DEPS/openxr")" \
        ${PATHMAP[@]+"${PATHMAP[@]}"} ${QUEST_OPTS:-}
fi
"$CMAKE" --build "$BUILD" -j "${QUEST_JOBS:-4}"

echo "== [4/5] packaging"
PKG="$ROOT/build/quest-apk"
rm -rf "$PKG"
mkdir -p "$PKG/assets/res" "$PKG/lib/arm64-v8a" "$PKG/classes" "$PKG/dex"
cp "$BUILD/libmain.so" "$PKG/lib/arm64-v8a/"
cp "$(find "$BUILD/SDL2" -name libSDL2.so | head -1)" "$PKG/lib/arm64-v8a/"
cp "$DEPS/openxr/prefab/modules/openxr_loader/libs/android.arm64-v8a/libopenxr_loader.so" "$PKG/lib/arm64-v8a/"
# Strip the symbols: a much smaller install, and no build paths in the APK. The full
# libmain.so stays in port/build-quest for reading crash traces.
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
cp "port/quest/assets/SSX Tricky env.txt" port/quest/assets/settings.ini "$PKG/assets/"

# Java: SDL's activity and ours
# javac's @file splits on spaces, so every path is quoted (and, on Windows,
# written as a Windows path).
find "$DEPS/SDL2-$SDL_VER/android-project/app/src/main/java" port/quest/java -name '*.java' > "$PKG/java_sources.txt"
JAVA_SRC_LIST="$PKG/java_sources_q.txt"
while IFS= read -r f; do printf '"%s"\n' "$(winpath "$f")"; done < "$PKG/java_sources.txt" > "$JAVA_SRC_LIST"
"$JBIN/javac" -nowarn -encoding UTF-8 --release 11 -classpath "$(winpath "$PLATFORM_JAR")" \
    -d "$(winpath "$PKG/classes")" @"$(winpath "$JAVA_SRC_LIST")"
# d8 is given one jar: loose inner-class files ($1.class) trip it up.
rm -f "$PKG/classes.jar"
"$JBIN/jar" cf "$(winpath "$PKG/classes.jar")" -C "$(winpath "$PKG/classes")" .
"$(exe "$BT/d8")" --release --min-api 29 --lib "$(winpath "$PLATFORM_JAR")" \
    --output "$(winpath "$PKG/dex")" "$(winpath "$PKG/classes.jar")"

# The app icon: the game's logo, cut from your disc by
# port/tools/make_app_icons.py into build/app-icons (never in the repo). Made
# here when the disc was given; without it the app keeps the plain icon.
# OT_RELEASE=1 (an APK to hand out): never use it, so nothing from the disc is in the APK.
ICONS="$ROOT/build/app-icons"
[ "${OT_RELEASE:-0}" = 1 ] && ICONS="$ROOT/build/no-app-icons-in-release"
if [ "${OT_RELEASE:-0}" != 1 ] && [ ! -d "$ICONS/res" ] && [ -n "$ISO" ]; then "$PY" port/tools/make_app_icons.py "$ISO" "$ICONS" || true; fi
MANIFEST="$ROOT/port/quest/AndroidManifest.xml"
RES_ZIP=()
if [ -d "$ICONS/res" ]; then
    "$(exe "$BT/aapt2")" compile --dir "$(winpath "$ICONS/res")" -o "$(winpath "$PKG/icons.zip")"
    sed 's|<application|<application android:icon="@mipmap/icon"|' "$MANIFEST" > "$PKG/AndroidManifest.xml"
    MANIFEST="$PKG/AndroidManifest.xml"
    RES_ZIP=("$(winpath "$PKG/icons.zip")")
fi
# A release build can set the app version from its tag; otherwise the manifest's is used.
VERSION=()
[ -n "${OT_VERSION_CODE:-}" ] && VERSION+=(--version-code "$OT_VERSION_CODE" --replace-version)
[ -n "${OT_VERSION_NAME:-}" ] && VERSION+=(--version-name "$OT_VERSION_NAME" --replace-version)
"$(exe "$BT/aapt2")" link -o "$(winpath "$PKG/base.apk")" \
    --manifest "$(winpath "$MANIFEST")" \
    -I "$(winpath "$PLATFORM_JAR")" -A "$(winpath "$PKG/assets")" \
    --min-sdk-version 29 --target-sdk-version 32 "${VERSION[@]}" "${RES_ZIP[@]}"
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
# Outside build/, so a clean build keeps it: an update signed with another key doesn't install.
KS="${OT_QUEST_KEYSTORE:-$HOME/.android/opentricky-quest.keystore}"
mkdir -p "$(dirname "$KS")"
if [ ! -f "$KS" ] && [ -f "$ROOT/build/quest-debug.keystore" ]; then
    cp "$ROOT/build/quest-debug.keystore" "$KS"            # keep the key the headset already has
fi
if [ ! -f "$KS" ]; then
    "$JBIN/keytool" -genkeypair -keystore "$(winpath "$KS")" -storepass android -keypass android \
        -alias opentricky -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=OpenTricky Quest debug" >/dev/null
fi
mkdir -p dist/quest
"$(exe "$BT/zipalign")" -f -p 4 "$(winpath "$PKG/base.apk")" "$(winpath "$PKG/aligned.apk")"
"$(exe "$BT/apksigner")" sign --ks "$(winpath "$KS")" --ks-pass pass:android --key-pass pass:android \
    --out "$(winpath "$ROOT/dist/quest/OpenTricky-Quest.apk")" "$(winpath "$PKG/aligned.apk")"
cp "port/quest/assets/SSX Tricky env.txt" dist/quest/ 2>/dev/null || true
echo
echo "Done: dist/quest/OpenTricky-Quest.apk"
echo "Install:  adb install -r dist/quest/OpenTricky-Quest.apk"
echo "Game:     adb push \"SSX Tricky (USA).iso\" /sdcard/Android/data/com.opentricky.quest/files/"
echo "          (your own disc image; not game_files, which holds only what the build needs)"
echo "See docs/quest/BUILDING.md."
