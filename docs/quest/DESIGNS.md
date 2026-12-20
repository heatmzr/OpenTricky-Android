# Your designs: outfits, boards and colours on Quest

The PC OpenTricky 0.1.7 has a Workshop (custom outfits, boards and colours). Its source is not published: only the changelog mentions it. This port does the same job with the texture cache instead. You replace or recolour the **pictures** the game draws. You cannot mix pieces from different outfits (for example one outfit's top with another's trousers), because that needs the Workshop's model code.

Code: `xboxrecomp/src/nv2a/nv2a_designs.c`. It is off unless the designs folder has something in it.

## Where the files go

On the headset: `Android/data/com.opentricky.quest/files/designs/`. The game creates the folder at start. Use `adb push`, or the headset's file manager over USB.

| File in `designs/` | Effect |
|---|---|
| `<key>.png` or `<key>_<w>x<h>.png` | Drawn instead of that texture. It can be any size up to 4096. Its alpha is kept. |
| `colours.txt` | One line per texture: `<key> RRGGBB [percent]`. The texture is recoloured towards `RRGGBB` and keeps its shading. `percent` is 0 to 100, and 100 is the default. This works on a design PNG or on the game's own picture. |

`<key>` is 16 hex digits: the same key the HD texture packs use (FNV-1a 64 of the texture's level-0 bytes).

## Finding a texture's key

1. In `SSX Tricky env.txt`, remove the `#` from `XBOX_DESIGNS_EXPORT=1`.
2. Play the screens you want to change: the rider select, the rider's outfits, a race with that rider.
3. Every texture the game loaded is now in `designs/export/<key>_<w>x<h>.png`, written once each. The newest files are from the last screens you played.
4. Copy one to `designs/`, edit it, and start the game again. Put the `#` back to stop exporting.

The game loads a rider's textures with the race, so a change shows from the next race or menu that loads it.

## Limits

- Pictures only. Shapes, pieces and stats do not change.
- A texture the game shares between riders or boards changes everywhere it is used.
- Export writes PNGs while you play. It costs some time per new texture, so turn it off afterwards.
- Your designs and exports come from your own disc. Don't share packs made from exported game art.
