<h1 align="center">Tricky Unbound</h1>

<p align="center">
  <b>SSX Tricky on your Android phone</b>, plus tablets, Android TV and Meta Quest (VR).<br>
  An unofficial fork based on <a href="https://github.com/GiZcesi/OpenTricky">OpenTricky</a> by GiZcesi.
</p>

> [!NOTE]
> **This is not the official OpenTricky.** It is made separately, and the OpenTricky team doesn't support it.
> For the PC game or online play, go to [OpenTricky](https://github.com/GiZcesi/OpenTricky) and ask there.
> For these Android and Quest apps, ask [here](#help-and-bugs).
> Before Alpha 2, this project was called OpenTricky-Android.

> [!WARNING]
> **Alpha.** This is early, work-in-progress code shared so that people can try it and help. Expect
> bugs. Based on OpenTricky 0.1.12. Its newer 0.1.13 changes only the Windows launcher, which these apps
> don't have; this project moves to it after Alpha 2.

> [!IMPORTANT]
> **You need your own game.** No disc image, music or video from the game is distributed: you need a
> disc image (`.iso` or `.xiso`; Alpha 1 finds only `.iso`) of ***SSX Tricky* for the original Xbox, USA release**.

## Get it

- **Download:** the APKs are on [Releases](https://github.com/heatmzr/Tricky-Unbound/releases). Each release
  lists their checksums and the commit they were built from. A release may not have an app for every device
  yet: then take the newest one that does. Then follow the guide for your device:
  [phone or tablet](docs/android/INSTALL.md), [Meta Quest](docs/quest/INSTALL.md) or
  [Android TV / Chromecast](docs/android-tv/INSTALL.md).
- **Or build it yourself** from the source here (guides below).

Please don't share your own builds: point people to the Releases page instead.

## Devices

| Device | State | Guide |
|---|---|---|
| **Android phone** (touch controls, or a pad such as a DualSense) | plays races, menus and saves | [Install](docs/android/INSTALL.md) · [touch controls](docs/android/TOUCH-CONTROLS.md) · [build](docs/android/BUILDING.md) |
| Android tablet | as the phone, with a tablet layout | [Install](docs/android/INSTALL.md) · [tablet notes](docs/android/TABLET.md) |
| Meta Quest | on a big flat screen; the 3D views are not checked in this version, please leave them off | [Install](docs/quest/INSTALL.md) · [controls](docs/quest/CONTROLS.md) · [build](docs/quest/BUILDING.md) |
| Android TV / Chromecast | runs on a Chromecast with Google TV at about 9–12 fps in races; speed work ongoing | [Install and build](docs/android-tv/INSTALL.md) |

This repo is for Android and Quest. For the PC game, use [OpenTricky](https://github.com/GiZcesi/OpenTricky);
for the Switch, use [OpenTrickyNX](https://github.com/DevCrashDay/OpenTrickyNX). The shared code still builds on
Windows, for development and the PC VR test bench ([docs/building.md](docs/building.md)), but there are
no PC or Switch releases here. [How the PC build differs from OpenTricky](docs/pc-differences.md).

### Phone: what you need

- arm64, Android 10 or later, OpenGL ES 3.2 (3.1 falls back), about 3 GB free for the game.
- Tested on a Snapdragon (Adreno) phone and the Android 14 emulator. Mali, Exynos and Tensor GPUs
  haven't been tested yet: reports welcome.
- Known issues: touch Ubers and flips are still being tuned; music mixing is fixed but untested in a race;
  custom tracks can show sky gaps on far slopes on Adreno.

## Features and progress

What this fork adds to OpenTricky. ✅ works · 🟡 works, still being tuned or tested · 🔧 in progress, off by default

| Feature | State | Notes |
|---|---|---|
| **Touch controls** | 🟡 | On-screen pad made for SSX: slide across grab buttons, drag-off to cancel a jump, a layout editor, an easy mode. Ubers and flips still being tuned. [Guide](docs/android/TOUCH-CONTROLS.md) |
| **Controllers on Android** | 🟡 | DualSense tested on a phone, with PS2 button pictures. Alpha 1 has no rumble from the game and sees only one pad; fixed in Alpha 2, not yet tried on a device. On Quest, Bluetooth controllers don't rumble yet. Other pads and two pads at once (each with its own rumble) not yet tested. |
| **Tap-to-select menus** | 🟡 | Tap menu items and swipe the carousels, in nearly every menu: Options, the Trick Book and its tutorial, name entry, outfits, boards, the rider's profile and the pause menu. A few screens still need the buttons, which stay visible there: save and load, the jukebox, results, points and the keyboard after a record. Tested on the Android emulator, and in part on a real phone. [Guide](docs/android/TAP-MENUS.md) |
| **Tablet layout** | 🟡 | The same app detects a tablet and uses a layout for holding it by its sides. Played on a Galaxy Tab S6 (60 fps in races); the latest control tweaks are not yet tried on it. [Guide](docs/android/TABLET.md) |
| **Play your own music** | 🔧 | In races, your music app keeps playing over the game: the game's own music steps aside, and its effects and voices are raised over your music, with a dip at "It's Tricky". In the menus your music is paused, unless you choose otherwise (Options → Extras → Music in menus). Fixed but not yet tested in a race on a real phone. [Guide](docs/android/MUSIC-MIXING.md) |
| **Extras in the game's Options** | 🟡 | A page in the game for this fork's switches: Santa hats, your own looks, the controls guide, tilt steering, a sharper picture, your music in the menus, the frame rate, and settings for mountain packs. It lists only what works on your device. Tested on Windows and the Android emulator; on a real phone only the sharper picture and the frame rate so far. |
| **Santa hats** | 🟡 | Every rider wears one in December. Looks only; Options → Extras turns them off or on all year. Off on a TV. |
| **Full-width menus** | 🟡 | The 3D scenes behind the menus fill wide screens; text and panels stay 4:3 in the centre. On by default on Quest, and on a new install on a phone or tablet (`Menus=Wide`). [Guide](docs/WIDE-MENUS.md) |
| **Meta Quest VR** | 🟡 | On Quest 3 with Touch controllers or a pad: the game on a big flat screen in front of you. It also has 3D views (a 3D screen, a chase camera, first person in progress), but they are **not checked in this version**: please [leave them off](docs/quest/INSTALL.md#3-play). [Guide](docs/quest/INSTALL.md), [controls](docs/quest/CONTROLS.md) |
| **Android TV / Chromecast** | 🟡 | Tested on a Chromecast with Google TV 4K (32-bit build): menus with the remote, races at about 9–12 fps and in slow motion. That was before Alpha 2, which has not been run on a TV yet. A Bluetooth pad and 2-player split screen are not yet tested there. [Guide](docs/android-tv/INSTALL.md) |
| **Local multiplayer** | 🔧 | Race each other on the same Wi-Fi, across devices. Off by default; so far tested only between Windows copies on one computer (up to 6 players), not yet on phones or Quest, and not available on TV. Use the same version on every device. [Plan](docs/netplay/PLAN.md) |
| **Load your own mountains** | 🟡 | Load track packs you built yourself, off by default (set in `settings.ini`). The game can list several packs. Works on Windows and Android; races on a pack are new. No tracks or pack-making tools are included. [Guide](docs/custom-tracks.md) |
| **Load your own riders** | 🟡 | Your own outfit textures and colours, and reshaped rider models (`XBOX_RIDER_FILES`, off by default), or a list of looks in the game's Options → Extras. Tested on Windows only; Quest, phone and TV not yet tested on a device. No custom riders are included. [Guide](docs/custom-riders.md) |
| **HD texture packs** | 🔧 | Runs on the Quest 3; on Android it loads within a tablet's memory limit in the emulator, not yet tested on real phones and tablets. [Guide](docs/android/TEXTURE-PACKS.md) |
| **Distance fog** | 🔧 | Softens the hard edge where the scenery stops being drawn. [Notes](docs/perf/README.md) |

## How it works

It isn't an emulator. The game's own Xbox code is translated to C on a computer, from a disc image, with
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp), then compiled into an app for Android. The parts that
stood in for the Xbox's graphics, sound and controllers on a PC run here on OpenGL ES, Android's sound and SDL,
and on OpenXR for the headset. The app reads the pictures, music and videos from your own disc image.

## Where it comes from

- [OpenTricky](https://github.com/GiZcesi/OpenTricky) by GiZcesi (GPL-3.0-only), which continues
  [SSX Tricky PC](https://github.com/MatiasRiveraC/SSX-Tricky-PC).
- [OpenTrickyNX](https://github.com/DevCrashDay/OpenTrickyNX), the Switch port this tree started from.
- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) (MIT; some files LGPL-2.1, derived from xemu).
- People are credited in [CONTRIBUTORS.md](CONTRIBUTORS.md).

OpenTricky's online play is closed source and isn't part of this tree. Builds from here play offline
or over the local network.

## Licence

The project as a whole is **GPL-3.0-only** ([LICENSE](LICENSE)), as OpenTricky is. Files written for
this fork are also available under **MIT** (marked `SPDX-License-Identifier: MIT`), so other projects can
reuse them. Third-party code keeps its own licence (`port/third_party/`, `xboxrecomp/`).

## Help and bugs

Open an [issue](https://github.com/heatmzr/Tricky-Unbound/issues) here. Say which device and which release you
have, and what happened. Please don't attach game files or builds. Please don't report problems with these apps to
OpenTricky: they are made here.

## Legal

- This is an unofficial fan project. It isn't affiliated with or endorsed by Electronic Arts, EA Canada, Microsoft,
  Meta or Google. *SSX* and *SSX Tricky* are trademarks of Electronic Arts. Other names belong to their owners.
- **No disc image, music or video from the game is distributed.**
- It is based on OpenTricky, but isn't part of it. The OpenTricky name and logo belong to the OpenTricky project.
