# Changelog

## Alpha 2 (android-alpha.2)

Now built on OpenTricky 0.1.12 (Alpha 1 was on 0.1.7), plus fixes after two outside reviews. Installs over
Alpha 1 and keeps your saves.

- **New name: Tricky Unbound.** Before Alpha 2, this project was called OpenTricky-Android. It is the same app, now with that name under its icon (before: *SSX Tricky (OpenTricky)*): saves, game files and folders stay where they are.
- **An app icon of its own** on phone, tablet and Quest (before: Android's standard one), drawn for this project. The
  TV app has the same one.
- OpenTricky's changes from 0.1.8 to 0.1.12 that reach these apps: for example, a trick's points fly to the score
  evenly on wide screens, and trick names are a little smaller so that their lines don't touch. Its launcher, its
  online play and its controller changes are for Windows and aren't in these apps.
- OpenTricky 0.1.12's console-exact maths also runs on ARM.
- Quest: **play on the flat screen**, where the game starts. The 3D views have not been checked in a headset in this version.
- Quest: the race pauses when the headset comes off or the system menu opens. Not yet tried in a headset.
- Quest: no button presses by themselves after about 25 days without a headset restart.
- Quest: tilt-grab and tilt-brake work on their own (both are off by default).
- Tablet: with `OT_TOUCH_MENU_BUTTONS=auto` (not the default), the menus have their Back button again.
- Disc images named `.xiso` are found, also on a TV's USB drive.
- Phone, tablet and TV: a `game` folder without `data/fonts/title.ffn` gives way to a disc image beside it.
- Rumble: the game's rumble now reaches the controller, the phone's motor and the Quest controllers (not
  a Bluetooth controller on Quest), and a second controller is seen. In Alpha 1 neither worked. Not yet tried on a device.
- TV (32-bit): a full disc image can be read past 2 GB. In Alpha 1 the videos stored there could not be.
- Touch: very quick touches are no longer lost, also a quick flick from a held grab; two quick grabs in a row
  arrive one after the other; Back and a tap that skips a video work when the game runs slowly; a thumb that
  steers beats tilt; a finger held while the screen changes no longer taps the next menu.
- Phone and tablet: Back pauses, or goes back, also while a controller hides the touch controls. In the pause menu it
  now means "no": before, it could confirm Quit or Restart.
- Touch: where the thumb lifts decides whether a jump is cancelled; nothing stays pressed when the app is left.
- Touch: a tap on a menu's left or right arrow while the page still slides in no longer counts as "choose".
- Touch: if the phone switches off while it saves your button layout, you keep the old layout or get the new one, never
  an empty file. Not yet tried on a device.
- Quest: a Bluetooth controller stays in use after the pause when the headset comes off, and the Quest
  controllers no longer rumble while you play on it. Bluetooth controllers don't rumble on Quest yet.
- Quest: the headset's own entry for the Touch controllers no longer takes player 1's place, which could make a
  Bluetooth controller player 2. Not yet tried in a headset.
- Quest controllers: a slightly untidy spin no longer turns into a flip as well, and a spin or flip started in the
  air keeps going. What you still hold when the view picker closes no longer reaches the game. Not yet tried in a
  headset in this version.
- Local multiplayer (off by default): Alpha 1 and Alpha 2 refuse to race each other, because they calculate
  differently and would drift apart. With the title's Multiplayer item on (`XBOX_NET_MENU=1`), Alpha 2 then
  shows "Multiplayer: settings differ" when you choose Start Game; choose it again to play without that player.
  Alpha 1 shows nothing and races alone. Tested between two Windows copies of a development build with the same
  check; not yet with Alpha 1 itself, nor on a phone or Quest. Multiplayer is not available on TV in Alpha 2.
- TV: a half-copied `game` folder no longer hides a disc image on a USB drive.
- An update replaces every bundled file that changed, and a full disk no longer leaves half a file.
- The licence texts of the code in the apps are inside them, in `assets/LICENSES.txt`.
- Building it yourself: a changed translation tool now translates the game again.
- Smaller apps: they no longer carry debugging data or folder names from the PC they were built on
  (`OT_RELEASE=1` in the build scripts).
- Known issue: the *Movies* setting has no effect. Movies always fill the screen, also with `Videos=original`.
- The README says plainly that this is an unofficial fork, and how it works. Wrong lines in the README and the
  guides were corrected.

## Guides (2026-12-23)

Corrections after an outside review. No change to the game; the Alpha 1 APKs stay as they are.

- Phone: copy your disc image, not the build's own `game_files` folder, which is not the whole game.
- "Less space" needs `--no-pack` on phones, tablets and 64-bit TV builds.
- Alpha 1 finds only disc images whose name ends in `.iso`: rename a `.xiso` file.
- Quest: the game starts on a flat screen, not in chase view. The build keeps its signing key outside `build/`.
- Install guides linked from the README, and a bug form for phones, tablets, TV and Quest.

## Alpha 1 (android-alpha.1, 2026-12-20)

First release with a ready-made APK for Android phones and tablets, built from this tag. Bring your
own disc image; see [docs/android/INSTALL.md](docs/android/INSTALL.md). The code is the same as Preview 1.
Android TV (32-bit) and Meta Quest APKs were added the same day. Android shows these apps as version 0.1.3;
that label is wrong. They are Alpha 1, built on OpenTricky 0.1.7 plus one fix from 0.1.9.

## Preview 1 (2026-12-20)

First public preview of OpenTricky for Android: Android phone, tablet and TV builds, and Meta Quest
(VR), from one source tree built on OpenTricky. Work in progress; see the README for what works.

The history of the code this started from is in the OpenTricky and OpenTrickyNX repositories.
