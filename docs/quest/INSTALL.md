# Installing OpenTricky on Meta Quest

**Alpha.** 3D screen and chase views; first-person in progress. You need your own copy of
*SSX Tricky* (USA, original Xbox). No game files come with the app.

Alpha 1 was tested on Quest 3. Alpha 2 hasn't been tried in a headset yet.

## 1. Install the APK

Download `OpenTricky-Android-<version>-quest.apk` (for example `OpenTricky-Android-alpha.2-quest.apk`) from
[Releases](https://github.com/heatmzr/OpenTricky-Android/releases).

Turn on developer mode for your headset, once:

1. Signed in with the account your headset uses, create a free developer organization and verify your account.
   Without them, Developer Mode can't be turned on. [Meta's setup page](https://developers.meta.com/horizon/documentation/native/android/mobile-device-setup/)
   has the links and what Meta asks for.
2. In the Meta Horizon app on your phone: the headset icon → your headset → **Headset Settings** → **Developer Mode**.

Then connect the headset to a PC with a USB cable and allow USB debugging inside the headset.

- **SideQuest:** drag the APK onto SideQuest's window, or use "Install APK from folder".
- **adb** (from Android's [platform-tools](https://developer.android.com/tools/releases/platform-tools)):
  `adb install -r OpenTricky-Android-<version>-quest.apk`

The app shows up in the headset under **Library → Unknown sources**.

**Updating:** install the new APK the same way, over the old one. Don't uninstall first: that deletes your saves
and the disc image.

## 2. Copy your disc image

Start the app once, then quit it. That creates its folder on the headset:

```
Android/data/com.opentricky.quest/files/
```

Copy your disc image (`.iso` or `.xiso`; Alpha 1 finds only `.iso`) into that folder. With the headset plugged in, the PC shows it as a USB
drive (accept "Allow access to data" in the headset first). Or use adb:

```
adb push "SSX Tricky (USA).iso" /sdcard/Android/data/com.opentricky.quest/files/
```

The whole extracted disc also works, in a folder called `game` (with `default.xbe` and `data` inside). It is used
instead of the `.iso` when both are there, so it must be complete.

## 3. Play

Start the app from **Unknown sources**. The first start unpacks a few files and takes a little longer.

- **Controllers:** Touch controllers, or a Bluetooth pad paired with the headset.
- **Views:** the game starts on a **flat screen** in front of you. To change the view, hold **Menu**
  (left controller), push a stick, then let go of **Menu**: up for the flat screen, right for the
  **3D screen**, down for **chase** (behind the rider, in 3D), left for **first person** (in progress). Or hold **both sticks** in for one
  second to go to the next view.
- **Menus:** press **A** to skip the fly-over before a race. To leave the pause menu, choose
  **Continue**: **B** does not close it.
- **Recentre:** hold the Meta button on the right controller.
- **First person (POV)** is in progress and may not feel right yet. If you feel any discomfort, take
  the headset off, and use chase or the screen view.

Play standing or seated in a clear space. Don't jump or lean with the rider.

## Files and settings

Everything is in the app's folder:

| File | What it is |
|---|---|
| `*.iso` or `game/` | your disc |
| `settings.ini` | the same settings file as on PC (written on the first start) |
| `SSX Tricky env.txt` | advanced settings, read at start |
| `Saves/` | your saved games |
| `SSX Tricky.log` | what the game reports; include it when you report a problem |

Uninstalling the app deletes this folder, saves included. Copy `Saves/` somewhere first.

## More

- [Controls and how the Quest version maps them](CONTROLS.md)
- [Building it yourself](BUILDING.md)
