# How the PC build differs from OpenTricky

This fork is for Android and Quest, and it publishes no PC builds: to play on a PC, use
[OpenTricky](https://github.com/GiZcesi/OpenTricky). The shared code still builds on Windows, though, for development
and for testing VR without a headset. This page says what such a build does differently from **OpenTricky 0.1.12**, the
version this tree is based on. The compile check further down was made against 0.1.9.

## In short

- **The same:** the game itself. It is translated from your own disc by the same tools, and drawn by OpenTricky's
  Direct3D 11 renderer with OpenTricky's fixes and settings.
- **Two picture defaults differ:** movies fill the screen, and the race camera is a little further back on 16:10 screens (below).
- **Everything else this fork adds is off** until you choose it.
- **Missing:** OpenTricky's online play.

## On by default

| What | Difference | To get OpenTricky's behaviour |
|---|---|---|
| **Movies** | The intro and other movies are enlarged so that the black border the game draws round them is outside the picture. | `XBOX_VIDEO_FIT=original`. The launcher's Settings → Display → Movies → *Original* has no effect yet. The *Original Xbox* preset doesn't change this setting. |
| **Race camera between 4:3 and 16:9** (16:10, 3:2) | OpenTricky moves the camera in on these screens, which shows the rider about 11% bigger at 16:10. Here it stays at the game's own distance. Nothing changes at 4:3, 16:9 or wider. | No switch |
| **Designs folder** | If you put a folder named `designs` beside `SSX Tricky.exe`, its pictures replace rider textures ([custom riders](custom-riders.md)). Without the folder, nothing is read. | Remove the folder, or `XBOX_DESIGNS=0`. |

The log also has a few more lines, mostly about disc files that can't be read.

## Added, off by default

| Addition | Turn it on with | Where it is |
|---|---|---|
| **Full-width menus** ([guide](WIDE-MENUS.md)), with menu view angle, menu text size and loading bars | Display → Menus → *Wide*, then the settings beside it | `aspect.c`, `hud_anchor.c` |
| **Race intros across the whole screen**, instead of a 16:9 frame | Display → Race intros → *Wide* | `aspect.c`, `hud_anchor.c` |
| **No sliding black bars** at the start and end of a race | Display → Race intro bars → *Fill the screen* | `aspect.c` |
| **HUD kept near the centre** of a very wide screen | `XBOX_HUD_ZONE=16:9` | `hud_anchor.c` |
| **Distance fog** ([notes](perf/README.md)) | `XBOX_DIST_FOG=1` | `distfog.c` |
| **Your own tracks** ([guide](custom-tracks.md)) | `AltTracks` in `settings.ini` | `alttracks.c` |
| **Your own rider models** ([guide](custom-riders.md)) | `XBOX_RIDER_FILES=<folder>` | `riderfiles.c` |
| **Extras**, a sixth item in the game's Options: Santa hats, your own looks, phone and tablet switches, and a second page for track packs (far mountains, more objects, races, moving chairs) | Always there (`XBOX_EXTRAS=0`: the original Options) | `extras.c` |
| **Custom Look**: a list of your own looks ([guide](custom-riders.md#custom-look-pick-a-look-in-the-game)) | Options → Extras, with a look in the `looks` folder | `customlook.c` |
| **Local multiplayer** ([plan](netplay/PLAN.md)) | `XBOX_NET=host` or `XBOX_NET=join`; or `XBOX_NET_MENU=1` for a Multiplayer item on the title screen | `netplay/np_net.c`, `netplay/np_menu.c` |
| **Knockdown races**: the game's own unused knockdown rules in a Single Event race | `XBOX_KNOCKDOWN=1` | `knockdown.c` |
| **Spins and flips on the left stick** as well as the D-pad | `XBOX_CTL_STICK_TRICKS=1` | `ctlscheme.c` |
| **VR test bench**: the Quest's stereo views through a PC OpenXR runtime | Build with `-DOT_XR_PC=ON`, then set `OT_XR_MODE` | `vr_stereo.c`, `xrpc/ot_xr_d3d11.c` |

Three more are only for testing: `XBOX_MENU_FRAMES=1` (with full-width menus, the frame round each menu page reaches the
screen's edges), `XBOX_CONTROLS_CARD=1` (the game's Basic Controls card at boot) and `XBOX_RIDER_ARENA_EXTRA=<KB>`
(more memory for custom rider models).

The files are in `port/src/`. `tvthin.c` (speed-ups for Android TV) is compiled into the PC build too, and stays off.

## What a PC build from here lacks

- **Online play.** OpenTricky's online play isn't in its public source, so it can't be built from here or from
  OpenTricky's repository. Local multiplayer above is separate and doesn't connect to it.

The launcher is OpenTricky 0.1.12's, unchanged. It hasn't been built or tried from this tree yet, and its update check
looks at OpenTricky's releases, not this fork's.

## How the additions connect to the original code

- **Hooks.** The translated game calls many of its functions through a lookup, `recomp_lookup_manual()` in
  `port/src/recomp_manual.c`. OpenTricky uses it to put its own version of a function in place of the game's, and this
  fork's additions do the same. An addition that is off gives the lookup nothing, so the game's own function runs.
- **Existing files.** The wide-screen options extend OpenTricky's `aspect.c` and `hud_anchor.c`, the VR views need a
  second picture per frame from `fps_cap.c`, and the new settings are rows in `settings.c`.
- **Files read from the disc.** Track packs and rider models replace a file as the game reads it. The disc image isn't changed.
- **Renderer.** Movies are fitted in `d3d8_video_fit.c`, called from `d3d8_device.c`. Designs and wide menu pictures
  are swapped in when a texture is loaded, in `nv2a_pgraph_d3d11.c`.
- **Translation.** One extra pass, `port/tools/fork/fix_stack_access.py`, marks the game's stack accesses so that other
  platforms can make them faster. On Windows they compile to the same access as before.

## Feature by feature

For anyone who wants to take one feature, or leave one out. "Hook" is a lookup in `recomp_manual.c` plus, usually, a start-up
call in `main.c`. Every new source file also needs its line in `port/CMakeLists.txt` and, for Android, `port/posix.cmake`.
"Changes play" means riding, physics, opponents, scoring or timing. File names are in `port/src/` unless a path is given.

| Feature | Its own files | Places in OpenTricky's files | Switch (default) | Changes play | Also needs |
|---|---|---|---|---|---|
| Movies fill the screen | `xboxrecomp/src/d3d/d3d8_video_fit.*` | `d3d8_device.c` (present and movie draw), one settings row | `Videos` (**on**) | No | – |
| 16:10 camera | – | `aspect.c`: one condition | None (**on**) | No, the view only | – |
| Race intros, race intro bars | – | `aspect.c`, `hud_anchor.c`, `recomp_manual.c`, `launcher.c`, two settings rows | `StagedShots`, `CinemaBars` (off) | No | – |
| Full-width menus, view angle, text size, loading bars | – | `aspect.c`, `hud_anchor.c`, `launcher.c`, `nv2a_pgraph_d3d11.c`, `nv2a_hdtex.c`, settings rows | `Menus=Wide` (off) | No | The frame mode shared with Race intros |
| Menu frames (test) | – | `hud_anchor.c` | `XBOX_MENU_FRAMES` (off) | No | Full-width menus |
| HUD near the centre | – | `hud_anchor.c` | `XBOX_HUD_ZONE` (off) | No | – |
| Distance fog | `distfog.*` | Hook, placed before the draw-distance hook; `hook_chains.txt` | `XBOX_DIST_FOG` (off) | No | – |
| Your own rider textures | `xboxrecomp/src/nv2a/nv2a_designs.*` | `nv2a_pgraph_d3d11.c` (texture load), `main.c` | `designs` folder (off without it) | No | – |
| Your own rider models | `riderfiles.*` | Start-up call | `XBOX_RIDER_FILES` (off) | Not intended; not measured | The larger file hook (`kernel_file.c`, `xbox_file_hook.h`) |
| Extras in Options | `extras.*`, `fe_list.h` | Hooks on Options and the player-count screen, `launcher.c` (saves one line of `settings.ini`), six settings rows | `XBOX_EXTRAS` (on) | No | – |
| Custom Look | `customlook.*` | Hooks on the player-count screen, `nv2a_designs.*`, one settings row | `CustomLook` (off until a look is picked) | No, unless a look holds changed models: not measured | Extras in Options, your own rider textures and models |
| More rider model memory (test) | `riderarena.*` | Hook | `XBOX_RIDER_ARENA_EXTRA` (off) | No | – |
| Your own tracks | `alttracks.*` | Hook on the race tick, `launcher.c`, three settings rows | `AltTracks` (off) | **Yes**: another course | The larger file hook |
| Local multiplayer | `netplay/np_net.*` | Hook | `XBOX_NET` (off) | **Yes**: other players in the race | The lookup cache reset in `recomp_manual.c` |
| Multiplayer menu item | `netplay/np_menu.*` | Hook | `XBOX_NET_MENU` (off) | Only by starting a network race | Local multiplayer |
| Knockdown races | `knockdown.*` | Hook | `XBOX_KNOCKDOWN` (off) | **Yes**: other rules, harder hits | `np_net_mode()` from local multiplayer |
| Left stick for spins and flips | – | `ctlscheme.c` | `XBOX_CTL_STICK_TRICKS` (off on PC, **on for Android and Quest**) | **Yes**: controls | – |
| Android TV speed-ups | `tvthin.*` | Hook | `OT_TV_CRT`, `OT_TV_THIN` (off) | Not intended: opponents' poses and lighting are updated less often | `g_np_net_on` from local multiplayer |
| VR views | `vr_stereo.*`, `xrpc/` or `quest/` | `fps_cap.c` (second eye), `aspect.c` (projection), `nv2a_pgraph_d3d11.c` (eye marker, HUD) | Built in only with `OT_XR` (off on PC) | No, the view only | – |

The translated game has to be made again after adding or removing a hook; the build scripts do it.

On their own, against unchanged 0.1.9 source, `distfog.c`, `riderarena.c`, `ctlscheme.c` and `vr_stereo.c` compile as they
are. The others need only what the last column says. That is a compile check of single files: the features haven't been built
into separate games.

### Controls on Android and Quest

These are on by default there and make the controls differ from OpenTricky on a PC. None is active in a PC build.

| What | Where | To turn it off |
|---|---|---|
| The left stick does spins, flips and prewinds as well as the D-pad, **on real controllers too** (OpenTricky's layout uses the D-pad alone) | `ctlscheme.c` | `XBOX_CTL_STICK_TRICKS=0` |
| Bump latch: when a bump, not a jump, throws the rider up, a stick already held forward or back is ignored until it is centred, for half a second at most. Touch and Quest controllers only | `android/ot_touch.c`, `quest/ot_vr_input.c` | `OT_TOUCH_AIR_LATCH=0`, `OT_VR_AIR_LATCH=0` |
| The touch stick also presses the D-pad, steers from just past the game's dead zone, and sliding the thumb adds grab buttons | `android/ot_touch.c` | `OT_TOUCH_STICK_DPAD=0`, `OT_TOUCH_GAME_DEADZONE=0`; sliding has no switch |
| The Quest's right stick does spins and flips around a jump or grab | `quest/ot_vr_input.c` | `OT_VR_ROTATE=off` |
| Quest controllers: in the air a firm stick push also presses the D-pad, which they don't have; crouched, a slightly untidy push winds only the spin or flip it is nearest to | `quest/ot_vr_input.c` | `OT_VR_STICK_DPAD=0`, `OT_VR_WIND_GUARD=0` |

## How much code that is

Counted against OpenTricky 0.1.12, ignoring line endings and the translated game code:

| | Shared files changed | Lines | New files |
|---|---|---|---|
| Game side, `port/src/` | 19 of 72 | +1262 / −61 | 60 |
| Engine, `xboxrecomp/src/` | 42 of 125 | +3314 / −509 | 28 |

These totals cover every platform, and **much of it isn't this fork's work or isn't used on Windows**:

- About four in five of the lines added to the engine's shared files, and 20 of its 28 new files, are also in
  [OpenTrickyNX](https://github.com/DevCrashDay/OpenTrickyNX), the Switch port this tree started from. They are mainly
  its Linux and Switch support, with the OpenGL and Vulkan renderers.
- Local multiplayer was developed from OpenTrickyNX's prototype.
- Most new files on the game side are for Android, Quest, Linux or the Switch. A normal Windows build adds nine:
  `vr_stereo.c`, `distfog.c`, `tvthin.c`, `alttracks.c`, `riderfiles.c`, `riderarena.c`, `knockdown.c`,
  `netplay/np_net.c` and `netplay/np_menu.c` (about 4,700 lines).

To see the exact differences, compare this tree with OpenTricky's `v0.1.12` tag.
