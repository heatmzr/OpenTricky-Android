<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 heatmzr -->
# Custom tracks (track packs)

The port can load a **track pack**: a folder of replacement game files that you build
yourself, from your own disc, for your own use. The disc and the installed game files
are never changed. Packs are not shipped with the port.

Untracked is the course a pack replaces. It keeps its place in the menus, and the pack's
files are loaded in place of its files.

## Switching it on

In `settings.ini` (hidden keys, not shown in the launcher):

```ini
[Game]
AltTracks=mypack          ; folder name: alttracks\mypack ("off" = the original tracks)
AltTracksLift=off         ; optional: a lift id from the pack (see below)
AltTracksLiftRide=0       ; optional: 1 = lift picker and lift-to-lift riding in Freeride
```

The same settings can also be given as environment variables: `XBOX_ALTTRACKS`,
`XBOX_ALTTRACKS_LIFT` and `XBOX_ALTTRACKS_LIFTRIDE`. `XBOX_ALTTRACKS_DIR` names a
pack folder somewhere else.

The folder name may contain only letters, digits, `-` and `_`. A relative pack folder is
looked up beside the game: next to the `.exe` on Windows, or in the app's files folder on
Android and the Quest.

## Pack layout

```
alttracks/<name>/
  data/...                       any file with the same path as on the disc is served from here
                                 e.g. data/models/untrack.big, data/camera/untracke.cml
  lifts/                         optional
    lifts.txt                    one line per lift (see below)
    descriptions.txt             optional: id<TAB>text for the lift picker's text box
    <lift id>/data/...           files for a run that starts at that lift's top
```

- With `AltTracksLift=<id>`, a file in `lifts/<id>/data/...` wins. Every other file falls
  back to the pack's own `data/...`, then to the disc.
- `lifts.txt`: lines starting with `#` are comments. Each other line has these fields,
  separated by spaces:

  `id bottom_x bottom_y bottom_z top_x top_y top_z heading [label]`

  Positions are in game centimetres and the heading is in radians. The label is what the
  menus show; the id is used when the label is missing.

## What happens without a pack

- `AltTracks=off` (the default): nothing is hooked, and the game runs as on the disc.
- `AltTracks` names a folder that doesn't exist, or a file the pack doesn't have: that
  file comes from the disc.
- `AltTracksLiftRide=1` with no `lifts/lifts.txt` in the pack: the lift picker stays off.

## Limits worth knowing

The game has fixed-size tables that it doesn't check. A course that goes past them
crashes or freezes. Keep a pack course within:

- 10,000 terrain patches;
- 4,000 models;
- 65,535 course vertices.

Per frame, the game draws at most 1,700 objects and 2,560 terrain patch nodes.
