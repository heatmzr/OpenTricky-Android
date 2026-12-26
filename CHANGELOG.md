# Changelog

## Alpha 2 (android-alpha.2)

A test build of the phone app ran a full race, the menus and the pause menu on a real phone, driven by scripted
touches. How steering feels, tilt, rumble, a real controller and your own music are not yet tried on a phone in this
version. Tablet: emulator only. Quest and TV: not yet started on a device.

### New features

- **Extras in the game's Options:** switch Santa hats and your own looks; on phones and tablets also the controls guide,
  tilt steering, a sharper picture, your music in the menus and the frame rate; and with a mountain pack far mountains,
  more objects and races on the pack. Some take effect at the next start. Only what works on your device is listed. Your
  choice is kept in `settings.ini`; a line in `SSX Tricky env.txt` still wins.
- **Menus by tap, nearly everywhere (phone, tablet):** Options with its sliders, the Trick Book, name entry, outfit,
  board and Rider Profile screens, the pause menu and "continue" on the boxes before a race. In a race the pause menu shows the menu buttons instead of
  the race buttons. A step the game misses is made again.
- **Santa hats** on every rider in December, by the device's own date. In Options → Extras: *In December*,
  *Always* or *Never*. Looks only. Off on a TV unless you add `XBOX_XMAS_HATS=auto` to `SSX Tricky env.txt`.
- **Custom looks:** pick one of your own looks in Options → Extras. You make the
  looks yourself, from your own disc ([custom riders](docs/custom-riders.md)); none come with the app.
- **Custom mountains:** more than one pack in the picker, packs made of several routes, and races on a pack
  (off until you turn them on in Options → Extras → Mountain packs). None come with the app.
- **Far mountains** for packs that carry them, courses with more than 10,000 pieces of terrain, and room for twice
  as many objects. Far mountains and more objects are off by default: Options → Extras, or `XBOX_FAR_LAND=1` and
  `XBOX_DRAW_POOL=1`.
- **A short controls guide** on phones and tablets, in Options → Extras (off by default).
- **HD texture packs on phones:** a phone uses a pack by itself when you copy one into the `hd` folder
  ([guide](docs/android/TEXTURE-PACKS.md)); on a tablet it stays off until you turn it on. Not yet tried on a phone.
- **Knockdown** (`XBOX_KNOCKDOWN=1`, off by default): an experiment with the game's own cut mode. During the race, places go by
  knockdowns minus falls, but the screen doesn't show that count yet. The results keep the normal race order. Tried in one
  race on a PC, which ran to the end.
- Quest, off by default because they are not fully checked in a headset yet: a short controls guide (Options → Extras),
  pointing at the menus (`OT_VR_POINT=1`),
  also in the jukebox and on the name keyboards, and the controllers drawn with lettered buttons
  (`OT_VR_SHOW_PADS=1`).
- Local multiplayer (off by default): a setting for a guest to ride its own rider (`XBOX_NET_OWN=1` on the guest).
  Tested in one race between two copies on one PC. The guest has to start loading the race before the host, else it
  counts from the next race. A computer rider can be the same character as the guest.
- Multiplayer doesn't check which custom mountain each device picked. Race the built-in courses together.
- TV: the app also reads sound files packed smaller by hand with `otpack.py --lzma`. They are slower to unpack, and not
  yet tried on a TV; `trim_game.py` packs as before. The phone app says so if it is given a folder with packed sound.

A new install on a phone or tablet starts with the 3D scenes behind the menus filling the screen (the menus
themselves stay in the centre), and with the menu buttons hidden where you can tap
the items. If you update from Alpha 1 and never edited `settings.ini` or `SSX Tricky env.txt`, the app moves to
these defaults by itself and keeps the old files as copies. A file you did edit stays as it is.

### Fixes and changes

- Touch: one finger owns the stick, so a palm on the glass no longer takes over the steering.
- Music (phone, tablet): the game's music no longer comes up for a moment when your music app changes track; music you
  stopped yourself stays stopped; a call or leaving the game no longer leaves your music turned down. The game no
  longer starts audio you paused yourself: in the menus it asks Android for the sound and gives it back when the ride
  starts, so only the app that was playing goes on. If that app does not go on by itself, press play in it.
- The menus' on-screen buttons: a quick press is now long enough for every menu screen, and Back presses when the finger
  lifts. In a race nothing changes. Not yet tried on a device.
- The logs of the last five starts are kept (`SSX Tricky.log.1` to `.5`).
- `SantaHats` and `CustomLook` in `settings.ini` work.
- Custom mountains: a reset after *Restart* goes back to the course, not to the lift ridden last; and after you quit
  a ride and pick another lift, a reset no longer goes to a lift of the ride before.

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
- Tablet: with `OT_TOUCH_MENU_BUTTONS=auto`, the menus have their Back button again.
- Disc images named `.xiso` are found, also on a TV's USB drive.
- Phone, tablet and TV: a `game` folder without `data/fonts/title.ffn` gives way to a disc image beside it.
- Rumble: the game's rumble now reaches the controller, the phone's motor and the Quest controllers (not
  a Bluetooth controller on Quest), and a second controller is seen. In Alpha 1 neither worked. Not yet tried on a device.
- TV (32-bit): a full disc image can be read past 2 GB. In Alpha 1 the videos stored there could not be.
- Touch: very quick touches are no longer lost, also a quick flick from a held grab; two quick grabs in a row
  arrive one after the other; Back and a tap that skips a video work when the game runs slowly; a thumb that
  steers beats tilt; a finger held while the screen changes no longer taps the next menu.
- Phone and tablet: PAUSE in a race, and Back anywhere, stay pressed until the game has taken them. When a frame took longer than
  about an eighth of a second, a press could get lost: the pause menu or "Are you sure?" did not react.
- Phone and tablet: Back pauses, or goes back, also while a controller hides the touch controls. In the pause menu it
  now means "no": before, it could confirm Quit or Restart.
- Touch: where the thumb lifts decides whether a jump is cancelled; nothing stays pressed when the app is left.
- Touch: the trick tutorial's own menu (Trick Book, tutorial) takes taps and swipes and shows the menu's buttons;
  before, only the buttons worked there. New: tested on a PC only.
- Touch: on the name keyboard, a tap on the left half of a letter no longer types the letter before it.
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
