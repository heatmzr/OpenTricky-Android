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

With a pack on, the game's Options → Extras → **Mountain packs** switches races on the pack, moving chairs,
far mountains and more objects, from the next start. A line set as below wins over that choice.
The others have no key in `settings.ini`. Set them as environment variables, or on Android and
the Quest as lines in `SSX Tricky env.txt`:

| Variable | Default | What it does |
|---|---|---|
| `XBOX_ALTTRACKS_PACKS=<file>` | `alttracks/packs.txt` | The list of further packs for the picker ([below](#several-packs-packstxt)) |
| `XBOX_ALTTRACKS_RACE=1` | off | Races and Showoff on a pack ([below](#races-on-a-pack)); also Options → Extras → Mountain packs |
| `XBOX_ALTTRACKS_CHAIRS=1` | off | Moving lift chairs ([below](#moving-lift-chairs)); also Options → Extras → Mountain packs |
| `XBOX_ALTTRACKS_CHAIRS_SPEED=<m/s>` | 2.5 | Their speed, above 0 and below 20 |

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
  menus show; the id is used when the label is missing. Ids and labels can have up to 31
  characters.
- A lift without its own `lifts/<id>/data/models/untrack.big` is left out.
- `descriptions.txt`: id, a tab, then the text, at most about 250 characters per line in
  all. Use plain English letters: accented ones come out wrong.

## Freeride with `AltTracksLiftRide=1`

- After *Setup Character* comes a **SELECT MOUNTAIN** screen: *Built-in tracks* (nothing is
  replaced), or a pack.
- For a pack with lifts, the venue screen then lists the lifts and *Whole Mtn* (the pack's
  own run). It has ten places, so use nine lifts at most.
- Ride to within 8 m of a lift's bottom station and you start again at the top of that lift.
- After a lift ride, a reset takes you back to the top of the lift you rode last. *Restart*,
  or a new pick in the menus, begins a new ride: resets are then the game's own again.

## Several packs: `packs.txt`

The picker can show up to three packs: the one named by `AltTracks`, and up to two more from
`alttracks/packs.txt` beside the game. One line per pack: the folder, a tab, then the name
to show.

```
# folder<TAB>name
pinehill	Pine Hill
eastbowl	East Bowl
```

- A folder is looked up beside `packs.txt`, so these two are `alttracks/pinehill` and
  `alttracks/eastbowl`. A full path works too.
- Without a name, the folder's name is shown. Names can have up to 31 characters.
- The `AltTracks` pack is always first and needs no line of its own.
- `packs.txt` is only read with `AltTracksLiftRide=1`. The packs in it need no lifts.
- A folder without a course file in it is left out; the log says so.

## Route packs

A route pack holds several complete courses, one per folder, and no `data` folder of its own:

```
alttracks/eastbowl/
  1-ridge/
    data/models/untrack.big      a whole course; its race line starts where this route starts
    title.txt                    optional: one line, the name in the menu
    description.txt              optional: one line, the text box
  2-creek/
    data/models/untrack.big
```

- It needs `AltTracksLiftRide=1`. The venue screen lists the routes by folder name, up to
  nine; the places left over are the disc's own Untracked.
- Without `title.txt`, the folder's name is shown. Folder names and titles can have up to 31
  characters, a description up to 255.
- Routes have no lifts, so there is no riding from lift to lift.

## Races on a pack

The game offers Untracked in Freeride only. With **Races on the pack** in Options → Extras → Mountain packs (from the next
start), or `XBOX_ALTTRACKS_RACE=1`, it can also be
picked in the race and Showoff modes while a pack is the chosen mountain. That is the
`AltTracks` pack at first, then the one you last picked under SELECT MOUNTAIN. After
*Built-in tracks*, Untracked is closed there again.

- A race uses the pack's own run (`data/...`), not a lift's: `AltTracksLift` and a lift picked
  in Freeride have no effect there. In a route pack it is the first route.
- The course file needs what the mode uses: a race line with a finish, six start places and
  the paths of the other riders (`.aip`), and for Showoff its own path file (`.sop`).
- **Your times are saved as records for Untracked**, in your normal save.

## Moving lift chairs

With the moving chairs on in **Options → Extras → Mountain packs** (from the next start), or `XBOX_ALTTRACKS_CHAIRS=1`, the chairs
that a pack has placed along its lifts move. This
works in every mode, with or without lift riding.

- Only copies of the game's own chair (the one on Snowdream) are recognised, up to 2,048.
- Place them along two cables per lift, 0.5 to 8 m apart. On each cable, leave 5 to 300 m
  between one chair and the next, with even gaps. The two sides move in opposite directions.
- Turn each chair so that it faces along its cable.
- It is for looks only: what you can bump into stays where the pack put the chair.

## What happens without a pack

- `AltTracks=off` (the default): nothing is hooked, and the game runs as on the disc.
- `AltTracks` names a folder that doesn't exist, or a file the pack doesn't have: that
  file comes from the disc.
- `AltTracksLiftRide=1` with no `lifts/lifts.txt` in the pack: the lift picker stays off,
  unless it is a route pack or `packs.txt` names another pack.

## Limits worth knowing

The game has fixed-size tables that it doesn't check. A course that goes past them
crashes or freezes. Keep a pack course within:

- 65,536 terrain patches (above 10,000, the port switches to a larger table by itself), if
  the course still fits in the game's memory;
- 4,000 models;
- 65,535 course vertices.

Per frame, the game draws at most 1,700 objects (3,400 with **More objects** in Options → Extras → Mountain packs, or `XBOX_DRAW_POOL=1`) and 2,560
terrain patch nodes.
