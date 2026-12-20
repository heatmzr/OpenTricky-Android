# Contributing to OpenTricky for Android

Thanks for helping! Bug reports, tests on different phones and headsets, fixes and ideas are all welcome.

## Ground rules

- **No game content, ever.** Never commit, attach or link a disc image (ISO), the game's executable
  (`default.xbe`), game data, music, video, code generated from the game (`port/src/recomp/gen/`), or a
  built APK. Never ask for or offer these in issues or pull requests. Anything like that is removed.
- **The original game first.** With the "Original Xbox" preset, the game must look and play like the
  original. New visual or gameplay extras must be optional.
- **Test before you send.** Build from your own disc (see [docs/android/BUILDING.md](docs/android/BUILDING.md)
  or [docs/quest/BUILDING.md](docs/quest/BUILDING.md)) and play the part you changed. Say in the pull
  request what you tested, and on which device.
- **One change per pull request**, with a clear description. For a bug, link the issue.

## Bug reports

Say which device (model, Android version), which build (commit), what you did and what happened. Attach the
log (see the device's guide for where it is), but no game files.

## Licence of contributions

The project as a whole is licensed under the GNU General Public License v3.0 only (`GPL-3.0-only`), as
OpenTricky is. Files marked `SPDX-License-Identifier: MIT` are also available under MIT. Third-party code
(`port/third_party/`, `xboxrecomp/`) keeps its own licence.

By submitting a contribution you agree that it is licensed under the licence of the file you change
(`GPL-3.0-only`, or MIT for MIT-marked files and new files you mark MIT), and that you have the right to submit
it. You keep the copyright of your contribution.
