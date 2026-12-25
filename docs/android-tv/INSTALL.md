<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 heatmzr -->

# Tricky Unbound on Android TV and the Chromecast with Google TV: install

You need your own copy of the game: a disc image of *SSX Tricky* for the original Xbox, USA release.
Never share or upload the game files. Please don't share your own builds either: point people to the
[Releases page](https://github.com/heatmzr/Tricky-Unbound/releases) instead.

## Install a release

You need:
- a **Chromecast with Google TV** (the release APK is the 32-bit build it needs; other Android TV
  devices need 32-bit app support, and none has been tried), Android 10 or later;
- a disc image (`.iso` or `.xiso`; Alpha 1 finds only `.iso`) of your own *SSX Tricky* Xbox disc, USA
  release; no game files come with the app;
- a computer on the same network with **adb** (Android's
  [platform-tools](https://developer.android.com/tools/releases/platform-tools)), **Python 3**,
  and on Windows **[Git Bash](https://git-scm.com/downloads)** for one step;
- a **Bluetooth controller** (Xbox or DualSense) for races; the remote works in menus.

1. Download `Tricky-Unbound-<version>-tv.apk` (for example `Tricky-Unbound-alpha.2-tv.apk`) from
   [Releases](https://github.com/heatmzr/Tricky-Unbound/releases), and the source code of the same
   release. Unzip it: the commands in step 4 run from the unzipped folder.
2. Turn on wireless debugging and connect adb: section 1 below.
3. Install it: `adb -s <tv-address>:<port> install -r Tricky-Unbound-<version>-tv.apk`. Start it once
   from the apps row (it says the disc is missing), then press Home.
4. Make the game folder and copy it to the TV: sections 2 and 3 below (skip the `adb install` there). The
   Chromecast has too little room for the 3 GB disc image itself; the trimmed folder is about 1.1 GB. On an
   Android TV device with room to spare, copying the `.iso` into
   `/sdcard/Android/data/com.opentricky.tv/files/` works too:
   `adb -s <tv-address>:<port> push "SSX Tricky (USA).iso" /sdcard/Android/data/com.opentricky.tv/files/`
5. Pair the controller (section 4), keep the TV awake, and start **Tricky Unbound**.

**Updating from an older release:** connect adb (section 1), then only the install command in step 3. The game
folder and your saves stay on the TV. An APK signed with a different key (for
example one you built yourself) does not install over it: uninstalling first deletes the saves
and the game folder. Only one of the two can be on a TV: they are the same app to Android.
After an update from Alpha 1, the app is called **Tricky Unbound** instead of *SSX Tricky (OpenTricky)* in the apps row.

Expect about 9-12 frames per second in races on a Chromecast with Google TV (measured before Alpha 2), and races
that run in slow motion: about 84 % of real speed on one course. Alpha 2 itself has not been run on a TV yet. Problems:
see [Help and bugs](../../README.md#help-and-bugs) in the README, and give your device model;
please don't attach game files or builds.

## Build it yourself

### What you need

The same as the phone build ([docs/android/BUILDING.md](../android/BUILDING.md), "What you need"):

- a bash shell (Git Bash or MSYS2 on Windows, or any shell on Linux);
- the **Android SDK**, with NDK 27.2, CMake 3.22.1, build-tools 36 or later and platform `android-34`
  inside it;
- a **JDK**, 17 or later;
- **Python 3** with `pip install capstone numpy pillow`, and **objdump** on the `PATH` (part of binutils; in MSYS2:
  `pacman -S mingw-w64-ucrt-x86_64-binutils`, then `export PATH=/c/msys64/ucrt64/bin:$PATH`);
- **your own disc image** (`.iso`);
- about **1 GB of free disk space** (2 GB for both the 64- and the 32-bit builds), and **internet on the
  first build**, which downloads SDL 2.32.10.

### Building

Set `ANDROID_SDK`; the NDK, CMake, build-tools and platform are then found inside it.
`ANDROID_NDK`, `ANDROID_CMAKE`, `ANDROID_BUILD_TOOLS` and `ANDROID_PLATFORM_JAR` pick others. `JAVA_HOME`
picks the JDK (else the `javac` on the `PATH`); `PYTHON` picks the Python (default `python3`).

The **Chromecast with Google TV** runs 32-bit apps only, so it needs the 32-bit build:

```bash
export ANDROID_SDK="$HOME/Android/Sdk"
TV_ABI=armeabi-v7a bash port/android/tv/build_tv.sh "/path/to/SSX Tricky (USA).iso"
```

Result: `dist/android-tv/Tricky-Unbound-TV-32bit.apk`. For a 64-bit Android TV device (Google TV Streamer,
NVIDIA Shield and others), leave out `TV_ABI=armeabi-v7a`; the result is `dist/android-tv/Tricky-Unbound-TV.apk`.
Both are the package `com.opentricky.tv`, beside the phone and Quest apps.

On the first build, give the disc image. The script copies `default.xbe` from it into `game_files/` and
translates the game into C (`port/src/recomp/gen/`, about 50 MB, a few minutes). `gen/` is made
automatically when it is empty. The first compile takes much longer, often half an hour or more; later
builds compile only what changed and need no `.iso` argument. The 32-bit build also makes the phone's
64-bit APK on its first run (it shares that step); that is harmless.

**Signing key.** The APK is signed with `~/.android/opentricky-android.keystore`, made on the first build
(`OT_ANDROID_KEYSTORE` names another). Back it up: an update signed with a different key does not install
over the old app, and uninstalling deletes your saves.

## 1. Turn on wireless debugging (once)

1. *Settings → System → About*: select *Android TV OS build* 7 times ("You are now a developer").
2. *Settings → System → Developer options*: turn on *USB debugging*, then *Wireless debugging*.
3. In *Wireless debugging*, choose *Pair device with pairing code*. The TV shows an address, a port and a code.

On the PC (same network), with the numbers the TV shows:

```powershell
adb pair <tv-address>:<pairing-port> <code>
```

```powershell
adb connect <tv-address>:<port>
```

The connect port is the one on the *Wireless debugging* page, not the pairing one. It changes whenever the TV
turns wireless debugging back on (for example after it has slept); `adb mdns services` lists the current one.
The first install may show a Google Play Protect prompt on the TV: approve it there.

## 2. Make the game folder (once)

The Chromecast has about 4 GB of storage, much of it taken by the system. `trim_game.py` makes a game folder
of about 1.1 GB from the disc's 3.0: the DVD extras' videos and the intro movie become 1-second stubs, the
Trick Book stills shrink, and the speech, music and jukebox are packed into compressed archives that the game
reads directly (no quality is lost: the same sounds, losslessly compressed).

```powershell
python port/android/tv/trim_game.py "path\to\SSX Tricky (USA).iso" build/tv-game/game
```

On Windows, `py` may be the name instead of `python`.

**64-bit build** (`Tricky-Unbound-TV.apk`, built without `TV_ABI`): add `--no-pack` to that command. That build cannot
read the packed archives; its folder is about 300 MB larger. The release APK is the 32-bit build, which reads them.

The app's update needs room for the old and the new copy at once, about 250 MB free beyond the game folder.

## 3. Install and copy the game

```powershell
adb -s <tv-address>:<port> install -r "dist/android-tv/Tricky-Unbound-TV-32bit.apk"
```

Start it once from the apps row (it says the disc is missing), press Home, then copy the folder. Android
does not let adb create folders inside another app's folder, so make them first (Git Bash, from the
unzipped source folder or your clone):

```bash
D=/sdcard/Android/data/com.opentricky.tv/files
S=<tv-address>:<port>
MSYS_NO_PATHCONV=1 adb -s $S shell "mkdir -p $(cd build/tv-game && find game -type d | sed "s|^|$D/|" | tr '\n' ' ')"
MSYS_NO_PATHCONV=1 adb -s $S push build/tv-game/game $D/
MSYS_NO_PATHCONV=1 adb -s $S shell chmod -R a+rwX $D/game
```

About 5-10 minutes over Wi-Fi.

**Disc image on a USB drive instead.** With a USB-C hub, the app also finds an `.iso` or `.xiso` (Alpha 1: only `.iso`) in its folder on a USB
drive (`Android/data/com.opentricky.tv/files/` on the drive, made when the app first sees the drive), so the
TV's own storage then holds only the app. A complete `game` folder on the TV is used first: delete it
if you want the drive instead. An obviously incomplete one gives way by itself (not in Alpha 1).

## 4. Controller

*Settings → Remotes & Accessories → Pair accessory*, then put the controller in pairing mode:
Xbox: hold the pair button on top; DualSense: hold Create + PS until the light flashes.

| | Controller | Remote |
|---|---|---|
| Menus | as on an Xbox | D-pad; OK = A / ✕; hold OK = Start; Back = B / ○ |
| Races | everything | not meant for it |

With a DualSense, set `ButtonStyle=ps2` in `settings.ini` for matching pictures.

## Settings and logs

Both are in `/sdcard/Android/data/com.opentricky.tv/files/`. To change one:

```powershell
adb -s <tv-address>:<port> pull "/sdcard/Android/data/com.opentricky.tv/files/settings.ini"
```

Edit it, then `adb push` it back. Defaults: 1280x720 picture (scaled to the TV), 16:9, the game's 16:9 menus,
no HD textures. For speed checks, `XBOX_SHOW_FPS=1` and `XBOX_PERF=1` in `SSX Tricky env.txt`; the log is
`SSX Tricky.log` there.

Keep the TV's screen on while the game starts: with the TV asleep or on its screensaver, Android gives the
game no screen and it waits at a black screen.

To remove the app, copy your saves to the PC first, because removing it deletes them and the game files:

```powershell
adb -s <tv-address>:<port> pull /sdcard/Android/data/com.opentricky.tv/files/Saves
```

```powershell
adb -s <tv-address>:<port> uninstall com.opentricky.tv
```

## Status

**Alpha 2 has not been run on a TV yet.** Earlier 32-bit builds of this code, on a Chromecast with Google TV 4K:
they install, the remote works in menus, and races run at about 9-12 frames per second and in slow motion (about
84 % of real speed on Garibaldi, measured on a later test build). Never tried on a TV: a Bluetooth controller,
two-player split screen, a disc image on a USB drive, and any other TV device. Local multiplayer can't work in
the TV app: it has no network permission. Speed work continues; see [FEASIBILITY.md](FEASIBILITY.md).
