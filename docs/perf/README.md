<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 heatmzr -->
# Render distance and performance (perf)

Scope: render distance and per-frame object counts, mainly for big, open custom tracks.
Status: first pass, 2026-12-20. Numbers marked *pending* are not measured yet.

## 1. What limits the view in SSX Tricky

All addresses are Xbox; details in `docs/re/notes/engine-limits.md` (sections 1-6 and "perf questions") and
`trackinfo-sky.md`. Units are centimetres.

| What | Value (Original) | Where | Notes |
|---|---|---|---|
| Visible cells | radius 30,000 (one player), 20,000 (split) → a **square** of (2k+1)² cells of 100 m | TrackInfo +0x60/+0x64, read by 0xDE230 | Trees and models pop at this square's edge. The list holds 162 cells, no bound check. |
| Far plane | 30,000 × [0x1C0834] (1.0) | 0xFFB50 | Radial cut. |
| Fine terrain distance | [0x1BD160] = 10,000 | per-track setup 0xFD3E0 | Patches farther out are coarse. |
| Model LOD | **none** | 0x1013D0 reads LOD0 only | LOD1/2 offsets are PS2 leftovers. |
| Per-instance distance or frustum test | **none** | 0xF6DD0 | Instances are culled per sub-cell (1/16 of a cell) only. |
| Fog | exponential, density 1e-5 clear (more in weather); start/end fixed | VS constants c2/c3, uploaded by 0xFCF90 every frame | 74 % of a colour left at 300 m, so the edge shows as a hard line. Density > 2e-5 = "heavy weather" mode (no sky dome, clear to fog colour). |
| Draw items per frame | 1,700 (no bound check) | 0x1013D0 | 1 per model object: a tree = trunk + leaves = 2. |
| Terrain patch nodes per frame | 2,560 (no bound check) | 0xFF260 | |
| Patches per course | 10,000 | 0xF8F10 slot table | Big custom tracks come close to it. |
| Pushbuffer | 2 MB per frame | 0x16B0C0 | |

The port already has `DrawDistance` = Original / Far (×1.5) / Max (×2) (`port/src/drawdist.c`). It scales the
radius, far plane and fine terrain distance, caps the radius to keep the cell list under 162, and in Far / Max
guards the item and node pools (it drops an item or patch rather than overflowing).

## 2. How the later SSX games did it

From ssx3-ontour-ideas (SSX 3 PS2 decomp, MIT) and ssx2012 (guesses only, no public source):

- SSX 3 has **no model LOD and no impostors**. Its long views come from distance-tessellated Bezier terrain
  (most ground at the cheapest level), section streaming, octree + occluder culling, and a **screen-space depth
  fog** that hides the far edge. Far clip is 300-400 m, like Tricky.
- Its forests are instanced meshes with alpha-tested cut-outs; dense-looking forests are most likely clump models.
- SSX (2012): guessed heavy distance haze plus far low-detail terrain.

So the SSX way is: fog ramp to hide the edge, clumped trees, coarse far terrain. Not a longer clip.

## 3. Baselines

*pending* (see section 6 for how they are taken).

## 4. Top three changes, ranked by gain per effort

*draft*

1. **Distance fog that follows the draw radius** (`XBOX_DIST_FOG`, built, off by default). Hides the hard edge
   at any draw distance; costs nothing per frame (two float writes around the frame render).
2. **Longer view on big custom tracks: Far / Max with the guards** (exists). Needs measuring on each device class.
3. **One item per tree** (course data: trunk + leaves merged into one model object, or 10-tree clumps, which
   a custom track pack can build). Halves the item count per tree, so more trees fit under the 1,700 pool.

After the freeze (shared code): raise the item and node pools (port hook on Grid_AllocBuffers 0x104A50),
the 10,000-patch slot table, and the pushbuffer.

## 5. Options built

### XBOX_DIST_FOG (distance fog)

*pending measurement*

## 6. How to measure

- Windows: run uncapped (`XBOX_FPS_CAP=0`, `XBOX_SYNC=off`) so the frame time shows the real cost, with
  `XBOX_PERF=1`, `XBOX_PERF_CSV=<file>` and `XBOX_DRAW_DISTANCE_LOG=1` (draw items and patch nodes per frame),
  and summarise the CSV as p50/p95/p99 of frame, tick, render, pushbuffer, present, GPU and draws. (The local
  dev scripts that drive this are not part of the repository.)
- Quest: `XBOX_PERF=1`, `XBOX_PERF_CSV=files/perf.csv`.
