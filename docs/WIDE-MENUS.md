# Wide menus: filling wide screens outside the race

The game was made for 4:3 TVs (with a 16:9 mode). In a race, OpenTricky already fills any screen shape. These options do the same for everything outside the race: the menus, loading screens and the scenes before and after a race. They are all **off by default**, so the game looks as it always has until you turn them on.

## Settings

All are in the `[Display]` section of the settings file (launcher: Display, "Wide screens"). An environment variable, where given, overrides the file.

| Setting | Values (default first) | Environment | What it does |
|---|---|---|---|
| `Menus` | `4:3`, `16:9`, `Wide` | `XBOX_WIDE_MENUS` | `Wide`: the menus' 3D fills the screen (Hor+: more at the sides, nothing stretched). Their text, lists and panels stay at 4:3 proportions in the centre. |
| `StagedShots` | `16:9`, `Wide` | `XBOX_WIDE_STAGED=1` | The start-gate line-up and the scene after the finish, on screens wider than 16:9. `16:9` shows them as the game framed them; `Wide` fills the screen. The fly-overs before the start gate follow `Menus` instead: they fill the screen with `Menus=Wide`. |
| `CinemaBars` | `original`, `zoom` | `XBOX_CINEMA_ZOOM=1` | The black bars that slide in at the start and end of a race. `zoom` keeps the picture full height the whole time and zooms in by up to 12.5% instead, so you see what the bars would have left visible. Works with any `Menus` setting. |
| `MenuZoomOut` | `1`, `1.25`, `1.5`, `1.75`, `2` | `XBOX_MENU_ZOOMOUT` | With `Menus=Wide`: how much wider the menus' 3D view is than the game's. Meant for curved screens, such as a VR headset's 180-degree screen, so the rider and course carousels spread around you. At `1.5` the course select shows its whole ring of five screens. It currently also widens the fly-overs, and the scenes that `StagedShots=Wide` fills. |
| `MenuSize` | `100`, `90`, `80`, `70` (%) | `XBOX_MENU_2D_SIZE` | With `Menus=Wide`: the size of the menus' text, lists and panels, about the centre. For curved screens, where at 100% they reach far to the sides. |
| `LoadingBars` | `original`, `wide` | `XBOX_LOADING_BARS=1` | With `Menus=Wide`: the loading screen's black title and "loading..." bars. `wide` carries them out to the sides of the screen, without their slanted right ends. |

## How it works

- **3D.** The game builds its menus as 3D scenes (`models/ssxfe.big`) seen through a camera, like a race. Its own 16:9 mode widens them through the renderer's x-scale, the same value the race uses. `Menus=Wide` gives an out-of-race image the screen's own x-scale, with the full Hor+ field of view and no camera back-off. `MenuZoomOut` multiplies the tangent of the view's half-angle, up to a 70-degree half-width. The menu cameras don't move.
- **2D.** Each 2D record of a menu is tagged as it is drawn. The renderer draws tagged records at 4:3 proportions about the centre of the screen. A record that covers the whole screen is either a fade or a picture:
  - a fade is stretched to the screen;
  - a picture is drawn at 4:3 in the centre, with black at the sides, unless a wide version of it is loaded (below).
- **Images drawn outside the menus' frame** (the boot card, loading cards, videos) are shown at 4:3 in the centre.

Source: `port/src/aspect.c` (x-scale, field of view, settings), `port/src/hud_anchor.c` (frame per image, 2D tags), `xboxrecomp/src/nv2a/nv2a_pgraph_d3d11.c` (drawing tagged records and pictures), `xboxrecomp/src/nv2a/nv2a_hdtex.c` (wide pictures).

### What stays at 4:3

| Overlay | Where | Why |
|---|---|---|
| Menu panels: the header bar with its title, stats, item lists, the help footer | every menu | They frame centred text, as in a 16:9 PC port. Stretching them would distort the text and the panel ends. |
| The black title and "loading..." bars | loading screen, unless `LoadingBars=wide` | They are plain black quads at fixed 4:3 positions, with small textured end caps, so wider art can't widen them. `LoadingBars=wide` moves the outer ends of the quads instead. |

## Wide pictures

A full-screen picture is one 4:3 texture. With `Menus=Wide` it is shown at 4:3 in the centre. You can give it a wider replacement through the HD texture pack mechanism, with a special category, `menuwide:<aspect>`:

```
# <key> <original w>x<h> <factors> <category> <file>
c456653e2b39aced 256x256 11 menuwide:2.1667 main_menu_backdrop_wide.dds
```

- `<aspect>` is the shape you drew the picture at (here 2340x1080, 19.5:9 = 2.1667). The picture is drawn at that shape about the centre of the screen. On a narrower screen its sides are cut off; on a wider one it has black at the sides. One file works on every screen.
- `menuwide` lines are read only when `Menus=Wide` is on. Otherwise the game's own picture is shown.
- `<w>x<h>` is the original texture's size; the DDS can be any size (uncompressed BGRA8 works everywhere).
- Factors `11`: the picture is drawn in the Xbox colour range.
- Give both keys of a texture when it has two (see below): the game may hold either.
- Put the DDS files and `hdtex_index.txt` in one folder and point `XBOX_HD_TEXTURES` at it. If you already use another HD pack, add the lines and files to that pack instead: the game reads one pack folder.

### The pictures

| Bank and texture | Picture | Shown | Keys (linear, swizzled) |
|---|---|---|---|
| `textures/fe_1.xsh` #3, 256x256 | orange streak backdrop, with black bars painted in | in the menus; the screen that uses it has not been confirmed | `c456653e2b39aced`, `60e2c089d46599d5` |
| `textures/load.xsh` #0, 512x512 | "SSX Director's Cut" title card | apparently never: no code loads it by number | `66ba9e75d3931b43`, `de788e84cc054a87` |
| `textures/splash.xsh` #0, 512x512 | "Basic controls" card with the Xbox pad | at boot on the Xbox; OpenTricky skips it (`ps2legend.c`), so a wide version has nowhere to show | `a6e7a9df880441ee`, `a25db8754589e372` |

The keys are FNV-1a 64 hashes of the texture's level-0 bytes as the game holds them. They are the same for every copy of the USA disc. The other front-end textures are atlases and small tiles, not full-screen pictures, so wider versions would not change what you see.

### Making your own

1. Export the pictures from your own disc:
   ```
   python port/tools/menu_art_export.py --disc <your .iso or extracted folder> --out <folder>
   ```
   For each texture of the menu banks it writes the picture as stored, the same picture at the 4:3 shape it is shown at (`*_4x3.png`), and `index.tsv` with its keys. Needs Python 3 with numpy and Pillow.
2. Start from the `_4x3` picture. Scale it to 1440x1080 and place it in the centre of a 2340x1080 canvas (or wider), then paint out the sides. Keep the centre 1440x1080 as the original: the menu panels sit on it.
3. Save as a DDS (uncompressed BGRA8) and write one index line per key, as above.
4. Turn on `Menus=Wide`, set `XBOX_HD_TEXTURES` to the folder and play.

The pictures come from your disc: keep them and anything you draw from them for your own use.

### Checking a pack

- `XBOX_HD_LOG=1` logs every replacement used (`[HDTEX] hit <key> ...`); `2` logs the textures without one too (`miss`).
- `XBOX_HD_SHOT_ON=<key>[:<ms>[:<n>]]` together with `XBOX_ALTTRACKS_SHOTS=<path prefix>` takes `n` screenshots (default 6), `ms` apart (default 500), from when that replacement is first used: `<prefix>hd_<key>_<i>.png`. It is a test aid, Windows only.

## Curved screens (VR)

On a 180-degree dome a flat image laid along the arc is stretched towards the edges (about 3.5 times at the edge of a 115-degree view). `port/src/quest/ot_dome_warp.c` redraws the game's image for the dome so that each direction shows what the game's camera sees in that direction:

- for a point at a fraction `s` (0..1) along the arc of `H` degrees, `theta = (s - 1/2) * H`;
- it samples the game's image at `u = 1/2 + 1/2 * tan(theta) / tan(H/2)`;
- and at `v = 1/2 + 1/2 * (2t - 1) / cos(theta)`, for a point at fraction `t` of the dome's height.

`H` is the game's current horizontal view angle (`aspect_view_hfov_rad()`). With `MenuZoomOut=1.5` the menus come out at true size in the centre of a 180-degree dome. `OT_XR_DOME_WARP=0` turns the warp off. Test: `port/quest/tests/dome_warp_test.c`.
