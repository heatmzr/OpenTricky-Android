# Custom riders

You can give the riders your own textures and colours, and change the shape of their models. The tools read everything from your own copy of the game; nothing of the game is shipped with them. They need Python 3 with numpy and Pillow.

## What works

| | What you get | How |
|---|---|---|
| **Re-skins** | Your own pictures on a rider: face, hair or hat, outfit, boots and goggles, board. The model, animation and stats stay the rider's. | A designs folder (below) |
| **Recolours** | A rider's outfit in other colours, or tinted towards one colour | `rider_designs.py recolour`, or `colours.txt` |
| **Looks to pick in the game** | Several sets of the above, chosen from a list in Options → Extras | [Custom Look](#custom-look-pick-a-look-in-the-game) |
| **Reshaped models** | A rider's meshes with their vertices moved (a different face shape, a bigger hat) | `mxf.py` and the rider files setting (below) |

Not possible yet: mixing outfits, and imported models with a different vertex count or skeleton.

## Textures: the designs folder

The game knows each texture by a key: FNV-1a 64 of its level-0 bytes, the same key the HD texture packs use. If the designs folder holds `<key>_<w>x<h>.png`, that picture is drawn instead. It can be any size, so a 256×256 head can become a 1024×1024 one. A line `<key> RRGGBB [percent]` in `colours.txt` in the same folder tints a texture instead.

| Build | Designs folder |
|---|---|
| Windows | `designs` beside `SSX Tricky.exe`, used when it exists. `XBOX_DESIGNS=<folder>` names another; `XBOX_DESIGNS=0` turns designs off |
| Quest | `Android/data/com.opentricky.quest/files/designs/` |
| Phone and tablet | `Android/data/com.opentricky.phone/files/designs/` |
| Chromecast / Google TV | `Android/data/com.opentricky.tv/files/designs/` |

### `port/tools/rider_designs.py`

The tool finds the keys for you, by rider and outfit:

```
python port/tools/rider_designs.py list     --disc "<your iso>"
python port/tools/rider_designs.py export   --disc "<your iso>" --rider eddie --outfit 1 --out eddie1
#   edit eddie1/suit.png (or head, helm, boot, bord) in any paint program
python port/tools/rider_designs.py recolour --from eddie1 --part suit --hue 140
python port/tools/rider_designs.py install  --from eddie1 --designs "<designs folder>"
python port/tools/rider_designs.py uninstall --from eddie1 --designs "<designs folder>"
```

`install` writes every part you changed, and makes the far-model copy from your edit. For Android builds, copy the installed PNGs to the device's designs folder, for example `adb push <folder>/. /sdcard/Android/data/<package>/files/designs/`.

The riders (`char/texxbx.big`): brodi, eddie, elise, jp, kaori, luther, mac, marisol, moby, psymon, seeiah and zoe each have outfits 1 to 6 and boards 1 to 12. The unlockables (anette, mallora, mmm) have fewer. The parts:

- `head`: one per rider. It holds half a face, with the midline at the left edge; the model mirrors it.
- `helm`: hair or hat, plus gloves; one per rider.
- `suit`: top and trousers; one per outfit.
- `boot`: boots and goggles; one per outfit.
- `bord`: one per board.

Each part's bank holds the colour picture (suits 512×512, the rest 256×256, the one you edit), its bump map (left alone), and a 128×128 copy for the far model (made from your edit).

## Models: `port/tools/mxf.py` and rider files

The rider models are `.mxf` files in `char/mdlxbx.big`; each rider's head is its own file (`<rider>_head.mxf`). `mxf.py` reads them and writes them back with moved vertices:

```
python port/tools/mxf.py list   --disc "<your iso>" [--model eddie_head]
python port/tools/mxf.py obj    --disc "<your iso>" --model eddie_head --out edit
#   move vertices in edit/<mesh>.obj (keep their count and order; no new faces)
python port/tools/mxf.py setpos --disc "<your iso>" --model eddie_head --objs edit --out eddie_head.mxf
python port/tools/mxf.py pack   --disc "<your iso>" --mxf eddie_head.mxf --out riders
```

- `setpos` recomputes the normals and keeps everything else: UVs, skin weights, expression morphs and bones.
- `pack` writes `riders/data/char/mdlxbx.big` with your models in place of the disc's. It stores them uncompressed, so the archive grows by about 120 KB per model.

Then start the game with `XBOX_RIDER_FILES=<path to riders>`, or `XBOX_RIDER_FILES=1` for a `riders` folder beside the game. With the setting on, any file under `data\char\` in that folder is used instead of the disc's copy; nothing outside `data\char\` is looked at. When it's unset (the default), nothing changes.

Archives packed by other tools in the same layout (a standard `.big` under the stock name) should work the same way.

Limits, from reading the game's loader:
- A model must keep the stock mesh names; a missing mesh is skipped without a message.
- Keep the same skeleton.
- Stay within the rider's memory, about 885 KB in a race. The game doesn't check it.

`port/tools/char_render.py` renders a head's OBJs with their textures through Blender's Python module (`bpy`), so you can look at an edit outside the game.

## Custom Look: pick a look in the game

A look is a folder with a name, holding pictures, changed models, or both. With at least one look in the looks folder, the game's Options → **Extras** has a **Custom look** row. It opens a list with *Original* and your looks. Picking a look the first time also switches looks on for the next starts (`CustomLook=1`).

```
looks/
  Blue Eddie/
    designs/                  pictures, as in the designs folder
    data/char/mdlxbx.big      changed models (optional), from mxf.py pack
```

| Build | Setting | Looks folder |
|---|---|---|
| Windows | none needed; `CustomLook=1` under `[Game]` in `settings.ini` is written for you | `looks` beside `SSX Tricky.exe` |
| Android | none needed; `CustomLook=1` is written to `settings.ini` for you | `looks` beside `SSX Tricky env.txt` |
| Any | `XBOX_CUSTOM_LOOK=0`: no looks, and no row | – |
| Any | `XBOX_CUSTOM_LOOK=<full path to a looks folder>` (on Android, a line in `SSX Tricky env.txt`) | the folder you name |

### Example: a blue Eddie

This makes a look from your own disc by turning the colours of Eddie's first outfit and board:

```
python port/tools/rider_designs.py export   --disc "<your iso>" --rider eddie --outfit 1 --out eddie1
python port/tools/rider_designs.py recolour --from eddie1 --part suit --hue 180
python port/tools/rider_designs.py recolour --from eddie1 --part bord --hue 120
python port/tools/rider_designs.py install  --from eddie1 --designs "looks/Blue Eddie/designs"
```

Put the `looks` folder beside the game, open Options (for example on the rider select), choose Extras, Custom look, then *Blue Eddie*. To draw your own instead, edit `eddie1/suit.png` in a paint program before `install`.

- Pictures show from the next time the game loads the rider: the next race. **Changed models need a restart**, also when you go back to *Original*: the game opens its model file once, at start.
- The game remembers the look in `looks/active.txt` and puts it on again at the next start.
- One look is on at a time. It changes every rider and outfit it holds pictures or models for, for all players.
- Where a look and the designs folder both hold a picture for the same texture, the look's is drawn.
- The list shows up to 15 looks. Use names of up to 31 plain letters, digits and spaces.
- Looks contain parts of the game's own pictures and models. Don't share a look made from exported game art.

Tested on Windows only.

## Credits

The `.mxf` layout comes from GlitcherOG's open-source SSX-Library (`FileHandlers/Models/SSXTricky/TrickyXboxMXF.cs`).
