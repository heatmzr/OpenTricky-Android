#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenTricky for Android TV -- the phone build's native code (OT_PHONE,
# port/build-android) packaged as a TV app: TvActivity, a leanback launcher
# entry and banner, landscape only, no touch controls, TV defaults.
# See docs/android-tv/.
#
#   port/android/tv/build_tv.sh ["path/to/SSX Tricky (USA).iso"]
#   TV_ABI=armeabi-v7a port/android/tv/build_tv.sh [...]    (Chromecast with Google TV)
#
# Same tools and variables as port/android/build_android.sh. 64-bit (the
# default): the native libraries come from port/build-android, or
# port/build-android-release with OT_RELEASE=1 (built here if
# missing or stale, by build_android.sh's own configure step). 32-bit
# (TV_ABI=armeabi-v7a, for 32-bit-only devices such as the Chromecast with
# Google TV): its own build folder, port/build-android-v7a, configured here.
# The activity sets OT_FORM=tv and OT_TOUCH=off before the game starts.
#
# Result: dist/android-tv/Tricky-Unbound-TV.apk (-32bit.apk for armeabi-v7a) (package com.opentricky.tv),
# signed with the same debug key as the phone APK. It contains code
# translated from your copy of the game: keep it to yourself, never share it.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$ROOT"
TV=port/android/tv

ON_WINDOWS=0
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) ON_WINDOWS=1 ;; esac
winpath() { if [ "$ON_WINDOWS" = 1 ]; then cygpath -m "$1"; else printf '%s' "$1"; fi; }
newest() { ls -1d "$1"/*/ 2>/dev/null | sort -V | tail -1 | sed 's:/$::'; }
exe() { if [ "$ON_WINDOWS" = 1 ] && [ -f "$1.exe" ]; then printf '%s.exe' "$1"; elif [ "$ON_WINDOWS" = 1 ] && [ -f "$1.bat" ]; then printf '%s.bat' "$1"; else printf '%s' "$1"; fi; }

# TV_ABI=armeabi-v7a TV_BUILD=port/build-android-v7a: the 32-bit build (Chromecast GTV is 32-bit only)
# TV_DEBUGGABLE=1: a debuggable app, for profiling with simpleperf (test builds only)
# OT_VERSION_CODE, OT_VERSION_NAME: instead of the manifest's (every release: code + 1,
# Android refuses an update with a lower one)
# OT_RELEASE=1: an APK to hand out: only the repository's icon and banner, and
# no folder names of this PC in the code (checked before packaging)
ABI="${TV_ABI:-arm64-v8a}"
BUILD="${TV_BUILD:-port/build-android}"
# build_android.sh compiles a release (OT_RELEASE=1) in a folder of its own
[ "${OT_RELEASE:-0}" = 1 ] && BUILD="${TV_BUILD:-port/build-android-release}"
[ "$ABI" = armeabi-v7a ] && BUILD="${TV_BUILD:-port/build-android-v7a}"
echo "== [1/4] native code ($BUILD)"
APK_NAME="Tricky-Unbound-TV$([ "$ABI" = armeabi-v7a ] && echo -32bit || true).apk"
if [ "$ABI" = armeabi-v7a ] && [ "${TV_PACKAGE_ONLY:-0}" != 1 ]; then
    : "${ANDROID_SDK:?set ANDROID_SDK to your Android SDK}"
    NDK="${ANDROID_NDK:-$(newest "$ANDROID_SDK/ndk")}"
    CM="${ANDROID_CMAKE:-$(newest "$ANDROID_SDK/cmake")}"
    PY="${PYTHON:-python3}"
    SDL_SRC="$ROOT/build/quest-deps/SDL2-2.32.10"
    # the translated game and SDL2 exactly as the phone build makes them (and
    # its 64-bit phone APK on the way, harmless): only when one is missing
    if [ -n "${1:-}" ] || [ -z "$(ls -A port/src/recomp/gen 2>/dev/null)" ] || [ ! -f "$SDL_SRC/CMakeLists.txt" ]; then
        bash port/android/build_android.sh "$@"
    fi
    if [ ! -f "$BUILD/build.ninja" ]; then
        "$(exe "$CM/bin/cmake")" -S port -B "$BUILD" -G Ninja \
            -DCMAKE_MAKE_PROGRAM="$(winpath "$(exe "$CM/bin/ninja")")" \
            -DCMAKE_TOOLCHAIN_FILE="$(winpath "$NDK")/build/cmake/android.toolchain.cmake" \
            -DANDROID_ABI=armeabi-v7a -DANDROID_ARM_NEON=ON -DANDROID_ARM_MODE=arm \
            -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static \
            -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" \
            -DOT_PHONE=ON -DOT_SDL2_SOURCE="$(winpath "$SDL_SRC")"
    fi
    # Packed sound archives (port/src/ot_pack.c; trim_game.py packs them).
    # The x86 registers of the translated code are thread-locals: on 32-bit ARM
    # every access would be a __tls_get_addr call (a fifth of the game thread on
    # a Chromecast). XBOX_GUEST_GTLS_SLOT keeps them in one struct reached
    # through bionic's app TLS slot instead (xboxrecomp/src/kernel/xbox_guest_regs.h).
    PATHMAP=""
    [ "${OT_RELEASE:-0}" = 1 ] && PATHMAP=" \"-ffile-prefix-map=$(winpath "$ROOT")=.\" \"-ffile-prefix-map=$(winpath "$NDK")=ndk\""
    "$(exe "$CM/bin/cmake")" -S port -B "$BUILD" -DOT_PACKED_FILES=ON \
        -DCMAKE_C_FLAGS="-ftls-model=local-dynamic -DXBOX_GUEST_GTLS_SLOT=1 -include ../../xboxrecomp/src/kernel/xbox_guest_regs.h$PATHMAP" \
        -DCMAKE_CXX_FLAGS="-ftls-model=local-dynamic$PATHMAP" >/dev/null
elif { [ ! -f "$BUILD/build.ninja" ] || [ -n "${1:-}" ]; } && [ "${TV_PACKAGE_ONLY:-0}" != 1 ]; then
    # configure (and translate, if needed) exactly as the phone build does;
    # it also writes the phone APK, which is harmless
    bash port/android/build_android.sh "$@"
fi
: "${ANDROID_SDK:?set ANDROID_SDK to your Android SDK}"
ANDROID_CMAKE="${ANDROID_CMAKE:-$(newest "$ANDROID_SDK/cmake")}"
BT="${ANDROID_BUILD_TOOLS:-$(newest "$ANDROID_SDK/build-tools")}"
PLATFORM_JAR="${ANDROID_PLATFORM_JAR:-$(newest "$ANDROID_SDK/platforms")/android.jar}"
CMAKE="$(exe "$ANDROID_CMAKE/bin/cmake")"
PY="${PYTHON:-python3}"
if [ -z "${JAVA_HOME:-}" ] || [ ! -x "$JAVA_HOME/bin/javac" ] && [ ! -x "$JAVA_HOME/bin/javac.exe" ]; then
    JC="$(command -v javac || true)"
    [ -n "$JC" ] || { echo "no JDK: set JAVA_HOME"; exit 1; }
    JAVA_HOME="$(cd "$(dirname "$JC")/.." && pwd)"
fi
JBIN="$(cygpath -u "$JAVA_HOME" 2>/dev/null || echo "$JAVA_HOME")/bin"
# TV_PACKAGE_ONLY=1: repackage the libraries already in the build folder
if [ "${TV_PACKAGE_ONLY:-0}" != 1 ]; then
    # also when the phone script wasn't needed above: the source may be newer
    PYTHON="$PY" bash port/tools/gen_update.sh
    "$CMAKE" --build "$BUILD" -j "${PHONE_JOBS:-4}"
fi

echo "== [2/4] resources (banner, icon)"
PKG="$ROOT/build/android-tv-apk"
rm -rf "$PKG"
mkdir -p "$PKG/assets/res" "$PKG/lib/$ABI" "$PKG/classes" "$PKG/dex" "$PKG/flat"
# The game's own logo when build/app-icons exists (port/tools/make_app_icons.py,
# made from your disc: it stays in build/, never in the repository); else
# the drawn ones: the banner in port/android/tv/res, the icon in
# port/android/icon/res (port/tools/make_plain_icon.py).
ICONS="$ROOT/build/app-icons"
[ "${OT_RELEASE:-0}" = 1 ] && ICONS="$ROOT/build/no-app-icons-in-release"
if [ -f "$ICONS/banner_320x180.png" ] && [ -d "$ICONS/res" ]; then
    cp -r "$ICONS/res" "$PKG/res"
    mkdir -p "$PKG/res/drawable-xhdpi"
    cp "$ICONS/banner_320x180.png" "$PKG/res/drawable-xhdpi/banner.png"
    echo "   icon and banner: the game's logo (build/app-icons)"
else
    cp -r "$ROOT/$TV/res" "$PKG/res"
    cp -r "$ROOT/port/android/icon/res/." "$PKG/res/"
    echo "   icon and banner: the drawn ones (no build/app-icons)"
fi
"$(exe "$BT/aapt2")" compile --dir "$(winpath "$PKG/res")" -o "$(winpath "$PKG/res.zip")"

echo "== [3/4] packaging"
cp "$BUILD/libmain.so" "$PKG/lib/$ABI/"
cp "$(find "$BUILD/SDL2" -name libSDL2.so | head -1)" "$PKG/lib/$ABI/"
# Strip the symbols (libmain 112 -> 38 MB on the 32-bit build): the TV is short
# of storage, and the libraries are unpacked on the device as well.
for s in "${ANDROID_NDK:-$(newest "$ANDROID_SDK/ndk")}"/toolchains/llvm/prebuilt/*/bin/llvm-strip*; do
    [ -f "$s" ] || continue
    for so in "$PKG/lib/$ABI/"*.so; do "$s" --strip-unneeded "$so"; done
    echo "   stripped: $(du -sm "$PKG/lib/$ABI" | cut -f1) MB of libraries"
    break
done
( cd "$BUILD/romfs/res" && ls -1 ) > "$PKG/assets/res_list.txt"
cp "$BUILD/romfs/res/"* "$PKG/assets/res/"
# the TV's own first-run files (no tablet/ folder: OT_FORM=tv)
cp "$TV/assets/SSX Tricky env.txt" "$TV/assets/settings.ini" "$PKG/assets/"
"$PY" "$(winpath "$ROOT/port/tools/android_licences.py")" "$(winpath "$PKG/assets/LICENSES.txt")" "$(winpath "$ROOT/build/quest-deps/SDL2-2.32.10")"

SDL_JAVA="$ROOT/build/quest-deps/SDL2-2.32.10/android-project/app/src/main/java"
find "$SDL_JAVA" port/android/java "$TV/java" -name '*.java' > "$PKG/java_sources.txt"
JAVA_SRC_LIST="$PKG/java_sources_q.txt"
while IFS= read -r f; do printf '"%s"\n' "$(winpath "$f")"; done < "$PKG/java_sources.txt" > "$JAVA_SRC_LIST"
"$JBIN/javac" -nowarn -encoding UTF-8 --release 11 -classpath "$(winpath "$PLATFORM_JAR")" \
    -d "$(winpath "$PKG/classes")" @"$(winpath "$JAVA_SRC_LIST")"
"$JBIN/jar" cf "$(winpath "$PKG/classes.jar")" -C "$(winpath "$PKG/classes")" .
"$(exe "$BT/d8")" --release --min-api 29 --lib "$(winpath "$PLATFORM_JAR")" \
    --output "$(winpath "$PKG/dex")" "$(winpath "$PKG/classes.jar")"

if [ "${OT_RELEASE:-0}" = 1 ]; then
    # any Windows folder but the game's own D:\data\ (the disc), this repository, the home folder
    if LC_ALL=C grep -aohiE '\b[A-Z]:[/\][A-Z0-9_. -]{2,60}[/\]' "$PKG/lib/$ABI/"*.so | { grep -vxF 'D:\data\' || true; } | sort | uniq -c | grep . \
       || LC_ALL=C grep -aohF -e "$ROOT/" -e "$HOME/" "$PKG/lib/$ABI/"*.so | sort | uniq -c | grep .; then
        echo "OT_RELEASE=1: the libraries hold the folder names above: build in a fresh $BUILD"; exit 1
    fi
fi
"$(exe "$BT/aapt2")" link -o "$(winpath "$PKG/base.apk")" \
    --manifest "$(winpath "$ROOT/$TV/AndroidManifest.xml")" \
    -I "$(winpath "$PLATFORM_JAR")" -A "$(winpath "$PKG/assets")" \
    --min-sdk-version 29 --target-sdk-version 32 ${TV_DEBUGGABLE:+--debug-mode} \
    ${OT_VERSION_CODE:+--version-code "$OT_VERSION_CODE"} ${OT_VERSION_NAME:+--version-name "$OT_VERSION_NAME"} \
    --replace-version \
    "$(winpath "$PKG/res.zip")"
"$PY" - "$PKG/base.apk" "$PKG" "$ABI" <<'EOF'
import os, sys, zipfile
apk, pkg, abi = sys.argv[1], sys.argv[2], sys.argv[3]
with zipfile.ZipFile(apk, "a", zipfile.ZIP_DEFLATED) as z:
    z.write(os.path.join(pkg, "dex", "classes.dex"), "classes.dex")
    libdir = os.path.join(pkg, "lib", abi)
    for n in sorted(os.listdir(libdir)):
        z.write(os.path.join(libdir, n), "lib/" + abi + "/" + n)
EOF

echo "== [4/4] signing"
KS="${OT_ANDROID_KEYSTORE:-$HOME/.android/opentricky-android.keystore}"
if [ ! -f "$KS" ]; then
    mkdir -p "$(dirname "$KS")"
    "$JBIN/keytool" -genkeypair -keystore "$(winpath "$KS")" -storepass android -keypass android \
        -alias opentricky -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=OpenTricky Phone debug" >/dev/null
fi
mkdir -p dist/android-tv
"$(exe "$BT/zipalign")" -f -p 4 "$(winpath "$PKG/base.apk")" "$(winpath "$PKG/aligned.apk")"
"$(exe "$BT/apksigner")" sign --ks "$(winpath "$KS")" --ks-pass pass:android --key-pass pass:android \
    --out "$(winpath "$ROOT/dist/android-tv/$APK_NAME")" "$(winpath "$PKG/aligned.apk")"
rm -f "$ROOT/dist/android-tv/$APK_NAME.idsig"
cp "$TV/assets/SSX Tricky env.txt" dist/android-tv/
echo
echo "Done: dist/android-tv/$APK_NAME"
echo "Install and game files: docs/android-tv/INSTALL.md"
