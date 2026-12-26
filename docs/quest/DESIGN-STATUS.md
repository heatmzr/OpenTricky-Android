# Quest 3 VR: what is built, what is approximated, what comes next

Status against [OpenTricky_Quest3_VR_Design_Spec.md](OpenTricky_Quest3_VR_Design_Spec.md).

## On a Quest 3 (2026-12-16, first device runs)

Confirmed on a Quest 3 (Android 14, Adreno, GLES 3.2):

- The game boots from the player's ISO in the app folder, plays the intro and reaches the menus with sound.
- The picture is the right way up, and both eyes show the virtual screen.
- The Touch controllers drive the menus.
- The display runs at **120 Hz with 120 fps** submitted (VrApi `FPS=120/120`, CPU/GPU levels 2-3). The game's 60 Hz frames are shown exactly twice each, with no judder.
- The GPU reads DXT (S3TC) natively (`[GLES] ... s3tc 1`): no texture decoding or ASTC conversion is needed.

Not yet confirmed:

- **A race.** Starting one crashed (fixed, see below). The fixed build has run for two minutes in the menus without a crash, but nobody has started a race on it yet.
- Colours: they look plausible on the Tokyo-style courses, but nobody has compared them with the PC version.
- The controller map in a race, comfort, and long-session heat and battery.

Fixed on device:

| Symptom | Cause | Fix |
|---|---|---|
| Crash at start (`UnsatisfiedLinkError HIDDeviceRegisterCallback`) | SDL's Java side calls HIDAPI natives even with HIDAPI off | `port/src/quest/ot_sdl_hid_off.c`: empty natives |
| ~200k shader errors, dark picture | `layout(origin_upper_left) in vec4 gl_FragCoord;` is desktop GL only | Blanked by `gles_shader_source` (`d3d8_gl_gles.c`). gl_FragCoord keeps the ES origin (bottom-left); screen-space effects that read `gl_FragCoord.y` may be mirrored (check on device). |
| Dark screen, `xrCreateSwapchain` -26 | The runtime offers 72 swapchain formats, and the 64-entry query got none | Count-then-fill query (`ot_xr.c`) |
| SIGSEGV in the driver on the first 3D draw | GLES has no `GL_BGRA` vertex arrays: the D3DCOLOR attribute was rejected, then read as a client pointer | `NV2A_VSH_IN_BGRA`: read as RGBA, swapped in the vertex shader. Plus a GLES guard that skips a draw whose attribute has no buffer (logged). |
| Crash loading a race (Garibaldi) | `OT_FAST_MEMCHECK` (unchecked stack accesses, copied from the Switch build). `sub_00012F60` walks a table in the 0x80000000 RAM alias through `esp + (table - stack)`, which only the checked path folds | Off by default on Android (`port/posix.cmake`) |

## Stage 1 (this build): native app, game on a virtual screen, controller adapter

This is deliberately a step short of the spec's first principle ("native VR, not a virtual television"). It gives a working native OpenXR session, input and safety plumbing to build the stereo camera on. It is spec §11's "smallest testable vertical slice".

- Native Android ARM64 `libmain.so` running the translated game. The XR session runs on its own thread at the headset's rate, separate from the game's 60 Hz.
- The game's frame sits on a world-locked quad, 2.8 m wide at 2.5 m (adjustable in `SSX Tricky env.txt`). The compositor re-projects it every display frame, so head motion stays smooth whatever the game's frame rate.
- Refresh rate: auto (`OT_XR_REFRESH=auto`): 120 Hz when the display offers it (it does on Quest 3), else 72 Hz. 120 shows each 60 Hz frame exactly twice. At 72 Hz, one frame in five is shown twice (judder).
- Focus loss (system menu, boundary, headset off) releases every input, presses Start once to pause, and requires each control to return to neutral before it acts again.
- Rumble from the game goes to both controllers' haptics.

## Controller map (spec §2) and where it differs

| Touch control | Sends | Spec row | Status |
|---|---|---|---|
| Left stick | Left stick | Steer, speed/brake, lean, rail balance | As spec |
| Right stick | Left stick while rotating, and always the right stick | Prewind, spins/flips, off-axis | **Approximated.** The game rotates with the left stick and the adapter cannot read rider state. "Rotating" means A held, within 1.5 s after A is released, or a grab held (`OT_VR_ROTATE=window`). `always` and `off` are available. |
| Right stick X on the ground | Right stick only | Directional shove shortcut | **Not done.** Which input shoves on the ground is not located. |
| A | A (Cross) | Hold to charge, release to jump | As spec |
| B | X (Square) | Boost / trick modifier | As spec (Square = boost/tweak, `ctlscheme.c`) |
| X | L3 | Cancel charge | As spec (L3 = AnticAbort) |
| Left stick click | L3 | Cancel charge | As spec |
| Y tap | Y (Triangle) | (spec: none) | **Added**: Triangle is the game's reverse view and menu key |
| Y held 600 ms | Back (Select) | Reset rider | **Unverified.** The game's reset input is not located; check on device. |
| Left grip / trigger | White (L1) / LT (L2) | Grab 1 / grab 2, left shove arm | Grabs as spec (all 15 combinations pass through). Shove arming is not done. |
| Right grip / trigger | Black (R1) / RT (R2) | Grab 3 / grab 4, right shove arm | As above |
| Left Menu | Start | Pause | As spec |
| Right stick click | Start (one press) | Comfort pause | **Approximated.** This is the game's pause, not a separate stable view (there is no artificial camera motion yet to stabilise). |
| Meta button | (system) | System | As spec |

Thresholds come from spec §5: deadzone 0.15 rescaled, grip/trigger 0.60 on / 0.40 off, reset hold 600 ms. All of them are in `SSX Tricky env.txt` (`OT_VR_*`).

Interaction profiles: `oculus/touch_controller`, plus `meta/touch_plus_controller` (the OpenXR 1.1 name) and `meta/touch_controller_plus` (the `XR_META_touch_controller_plus` extension name) when the runtime has them.

**Not in stage 1:** menu pointer, motion crouch/lean/shove gestures, calibration, handedness mirroring, state-dependent routing. These all need the rider-state fields that are not located yet (AUDIT #5).

## Stage 2 (built 2026-12-17, not yet tried in the headset): view modes in 3D

`OT_XR_MODE` in "SSX Tricky env.txt" picks the mode. **Hold both thumbsticks clicked for 1 second** to switch to the next mode in play. Right-stick click alone still pauses, on release.

| Mode | Race | Menus, pause, lesson text |
|---|---|---|
| `screen` | flat screen (stage 1) | flat screen |
| `screen3d` | the screen in 3D: the game's camera, each eye shifted (off-axis, converged at `OT_XR_CONVERGE` m) | the 3D screen |
| `chase` (default in the code; the app ships with `screen`) | **in the scene**: the game's chase camera, horizon levelled, your head tracked in it at life size, each eye's own field of view | the 3D screen |
| `pov` | **in the scene** at the rider's head (hips + `OT_XR_POV_HEAD`), facing where the chase camera faces, horizon level | the 3D screen |

How it works (`port/src/vr_stereo.c`, `port/src/quest/ot_xr.c`):

- **Two renders per tick, one tick.** The normal race render is the left eye. The right eye is fps_cap's extra render without a tick, done at once (as its DUP test). The cap's own extra renders and the interpolation are off in 3D, so both eyes show the same instant.
- **Per-eye camera.** The tick's view at `InGameState+0xB0` gets the eye's pose from `xrLocateViews`, put back bit-exact after the render. Horizon levelling flattens the camera's forward axis against the world's up. Up is found at run time from the camera, and logged as "world up".
- **Scale.** 100 units per metre: the game's units are centimetres, not inches. Measured 2026-12-17 from the game's own speed readout. The function at 0xC6D94 shows the length of the rider's velocity (rider `+0x180`, units a second) times 0.036 as km/h (= 3.6 / 100), or times 0.02237 as mph. The upstream race speed of about 30 units a tick gives 65 km/h, which fits; inches would give 164 km/h. The first headset run (at 39.4) therefore drew the world 2.54 times too big for the eyes, and its "rider bones span 3.15 m" is really 1.24 m (a crouched rider, board to head). `terrain_seams.c` (upstream) still says 39.4 for its blend band. Only the width of that band depends on it, so it is left alone.
- **Projection.** Matrix_BuildPerspectiveProjection (`0x17770D`) is already hooked. After the title builds a projection with a screen-like aspect (1.2-4), it is replaced by the eye's asymmetric frustum (in the scene) or given the off-axis shift (3D screen). Square ones (maps) are left alone.
- **Headset.** Frames are tagged by eye and pair. The XR thread shows the newest complete pair either as a projection layer (in the scene: each eye with the pose it was drawn from, so the compositor corrects head motion between game frames) or as two quads with left/right eye visibility (3D screen). With no complete pair for 4 presents (pause with the HUD fix, frame skip), the newest picture goes flat on the screen.
- **Eye of each picture, in stream order.** The game's draws are translated and presented later, on the pump thread. So the eye cannot be set on the game thread at render time. Each eye's render puts `NOP 0x5E000000 | n` in the push buffer, and its data goes in a ring at `n`. The pump picks the data up at the NOP, ahead of that frame's draws and present (`nv2a_pgraph_d3d11.c`, like pumplag's markers).
- **HUD in the scene.** In an eye drawn in the scene, every HUD-phase draw (pass tags, already on with HD textures) is scaled to `OT_XR_HUD_SCALE` (0.5) of the eye's view. It is centred where straight ahead of your head falls in that eye at `OT_XR_HUD_DIST` (2 m), so both eyes see it at 2 m, in front of you. It uses the existing per-draw HUD transform.
- **Checked:** the camera, projection, eye-tag and HUD code against a fake game memory on the PC (22 checks: identity, eye offset, 90° head turn, head motion, levelling, frustum edges, 3D-screen convergence, tags reaching the present, HUD scale, centre and disparity): all pass. **Not checked:** anything in the headset.

Known limits of this first version:

- The HUD follows your head (head-locked at 2 m). Markers the game draws in 3D over riders are not moved.
- Chase and first person: a full-screen flash shows as a light box in the middle of the view, because the HUD's size
  applies to it too. Seen on the PC simulator in first person; not fixed yet.
- The eye picture uses the game's render size (1920x1080), stretched to the eye's roughly square field of view: more pixels across than down.
- The game culls for its own camera. Looking far to the side may show missing objects at the edges.
- Other perspective projections with a screen-like aspect (if any: reflections, shadows) also get the eye's. Watch for misplaced shadows.
- Split screen (two views) stays on the 3D screen.

What to try first, and what the log should say (`OT_XR_LOG=1`):

1. Start: `[XR] view mode chase`, `[VRSTEREO] 100.0 units per metre ...`.
2. Menus: depth on the screen where the menu draws 3D (rider select, the mountain). Text stays on the screen plane.
3. A race: around you, not on a screen. `[VRSTEREO] world up = ...` and `rider bones span ... m` (should be about 1.2-1.8 m). If the world looks tiny or huge, set `OT_XR_WORLD_SCALE`.
4. Pause: the screen comes back, flat or 3D.
5. Both sticks held 1 s: screen → screen3d → chase → pov.
6. Comfort: if the chase camera's turns feel bad, try screen3d.

## Stage 2 plan: true stereo first person (spec §4, phases 1-2)

The audit found the hooks this needs. Items 1-3 and a first version of 4 are now built (above); 5-7 are not.

1. **Per-eye camera, real geometry.** The game's camera is a view matrix at `InGameState+0xB0+i*0x80`, `+0xC0` (row-vector, rows 0-2 rotation, row 3 `-c*R`, determinant −1). `fps_cap.c` already overwrites it before each render and restores it afterwards (frame interpolation). Per eye, write `view' = view * T(-eye_offset) * R(head)^-1`, with eye pose from `xrLocateViews`, converted into game units and the game's mirrored basis. This is the "override the view with the eye pose" approach every shipped VR conversion uses, rather than clip-space shifting.
2. **Both eyes from the same tick.** `fps_cap` can already call the InGameState render (`0xAB610`) without a tick (dt = 0). Render left, then right, from one tick into two targets (an `XrCompositionLayerProjection` swapchain each). Prior art warns against alternating eyes per frame.
3. **Projection.** `+0x100` / `+0x104` hold the game's projection parameters. Set them from each eye's `XrFovf`; Quest's per-eye FOV is asymmetric, so check whether two parameters can express it or whether the projection is built elsewhere.
4. **First-person rig.** The eye anchor is one of the 21 world-space bones at rider `+0x48B0` (head bone not identified yet: log the bones and find it on device). Follow translation and yaw with the comfort presets of spec §4, and never apply head yaw to steering.
5. **HUD.** The 19 OverlayManager panels are drawn in the same render (`fps_cap.c`). Draw them once into a separate head-locked or world-locked quad layer, not per eye.
6. **Culling.** Widen the game's frustum or draw distance for the head's extra field of view (`drawdist.c` already scales draw distance).
7. **Menus, FMV and loading** stay on the stage-1 screen: keep submitting frames throughout.

Rider state for state-dependent input (spec §6) is a separate reverse-engineering task: grounded, rail, airborne, crash, trick eligibility. Start from `race_ptr()` and the rider block at `+0x170`.

## Stage 2+ plan: in the scene, not in front of a screen

The goal is to feel on the mountain, not to watch a TV. In order of dependency:

1. **Stereo from one tick** (items 1-3 above).
2. **Head tracking into the game camera.** The view matrix at `+0xC0` is rebuilt per eye from the eye pose each display frame. The world stays put when you look around, and the camera itself still follows the rider.
3. **World scale.** Done: 100 units per metre, from the speed readout (see Scale above). `OT_XR_WORLD_SCALE` still makes you bigger or smaller.
4. **Camera choice.** The game's chase camera (default) or first person from the head bone (item 4 above). Comfort options: horizon lock (strip the camera's roll and pitch), a vignette during fast turns and spins, and a recentre snap on a button. Never apply head yaw to steering.
5. **HUD and 2D.** HUD, menu text and FMV draw to a separate quad layer at a readable distance. Draws are already tagged 2D or 3D (PASS-TAGS, HUD pass), so the split is per draw.
6. **Menus with real 3D scenes** get stereo too: rider select, board and outfit views, and the course picker mountain. These use the same per-eye view override, applied to the menu render (`0x7CBD0`) camera instead of InGameState's. Flat menus (2D backgrounds, text, FMV) stay on the screen layer, slightly in front of any 3D behind them. Which menu screens draw 3D geometry, and where their camera lives, still has to be measured screen by screen (log the draws' depth use per screen).

## VR handling of events, scenery and outfits (the 0.1.7 content)

- **Events and missions** (race, showoff, the 0.1.7 time setting and event lists) are game logic. They run unchanged in VR. Their text and timers are HUD and go on the HUD layer (item 5).
- **Scenery** changes with the 0.1.7 time and weather settings (`Weather=ps2`, `SnowLook=ps2`). These are textures, fog and particle draws in the 3D pass, so stereo covers them. Particles (snow, fireworks) are camera-facing sprites drawn once per eye from the same tick, so they look consistent between eyes.
- **Outfits and boards**: designs (DESIGNS.md) change the textures, so they show in stereo with no extra work. In first person the rider's own body is mostly out of view, so outfits matter most in the chase camera, the menus and replays.

## Renderer notes for the GLES port

- Shader text is translated from GLSL 330 to ES 320 by a header swap. Generated shaders that use implicit int↔float conversions would fail on ES. The log prints the first 6 failures (`[GL] ... shader failed`); fix them in the generators (`nv2a_psh.c`, `d3d8_gl_vsh.c`).
- SMAA, soft shadows and the post chain are off, as on the Switch.
- Lens-flare visibility is approximate (ES has no sample counts).
- sRGB: the XR copy decodes the game's sRGB values before an sRGB swapchain re-encodes them. The runtime picks `GL_SRGB8_ALPHA8` (0x8c43). The device's first impression is "plausible"; compare against the PC side by side.
- 0.1.7 features that need the Windows presenter are reported as off on GL (`d3d8_gl_compat017.c`): bloom, post effects, temporal AA, Veil lights, lightmap smoothing, screenshots (F12), and PlayStation pads.

### First headset try of stage 2 (2026-12-17): failed, and what the other ports do

Tried in chase view: the two eyes did not overlap at all (very uncomfortable), the picture kept jumping between 3D and flat, menus stayed flat, and first person sat behind the rider. The headset is back on the flat screen (`OT_XR_MODE=screen`) until the eye pictures are checked from files, with nobody wearing it.

Read since, in the source of the ports (`_ref/`, not part of the build):

| Question | DolphinXR | GTA SA Quest | Vice City VR | Here, before | Here, now |
|---|---|---|---|---|---|
| Which picture is which eye | Pose stamped at the frame copy, in command order (`StampXFBPose`) | Each eye rendered into its own texture; left and right from the same sequence number | Each eye its own target | Eye marker in the command stream, applied at the marker | Applied after the previous frame's present (it was labelling the frame before) |
| Head position | Relative to a home point between the eyes | Eye = head ± half IPD | Relative to the eyes' centre at start | The tracking origin (could be a metre off) | Relative to home, limited to 0.5 m. Home is taken again when the headset recentres (Meta button held: `XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING`). For the 10 pairs while the space moves, home follows the head, so there is no jolt. Log: `view recentred (N)`. Checked on the PC. |
| Frustum | Each eye's own (asymmetric) | One symmetric frustum, described as such to the compositor | Symmetric render, remapped to each eye's frustum at the end | Each eye's own | Same; to be checked from the dumped pictures |
| Pose given to the compositor | The one rendered with | The one rendered with | The one rendered with | The one rendered with | Same |

New diagnostics: `OT_XR_DUMP=300` writes both eyes of every 300th pair (up to 6) as `xrdump_<k>_L.ppm` / `_R.ppm` beside the game, with their tags in the log. `OT_XR_SWAP_EYES=1` swaps the pictures. Every fallback from 3D to flat is logged.

Next try, only after the dumped pictures show the same scene a few pixels apart: the 3D screen first, then chase for a few seconds.

### First person and the rider's stance (design notes, 2026-12-17)

A snowboarder rides sideways. The hips and shoulders face across the board (toe side), the head is turned toward the direction of travel, over the front shoulder, and the arms are held out to the sides or forward for balance. The player sits or stands facing forward. So in first person:

| Point | What it means here | Status |
|---|---|---|
| **Where you look** | Down the slope, like the rider's head, not where the body faces. The view's forward is the chase camera's (the direction of travel), levelled; never the hips' or chest's direction. | Done that way (`move_view`: forward from the camera, eye at the head bone) |
| **Regular, goofy, switch** | Left or right foot forward, or riding backwards (fakie / switch): the body faces the other side and the head turns over the other shoulder. The direction of travel still holds, so the view needs nothing more. What you see of your own body changes side. | Covered by the above; check in the headset |
| **Your own head and hair** | The eye sits inside the rider's head: the hood, hair, goggles and face would fill the view or flicker at the near plane. Other ports hide the head mesh in first person. | **Built, not tried in the headset.** The head bone is bone 5, read from the game's own model files on 2026-12-18. `data/char/mdlxbx.big` holds one `<rider>_body.mxf` and one `<rider>_head.mxf` per rider. The body file lists 19 bones in order: hips, lower_back, upper_back, neck, head, l_clav, l_bicep, l_forearm, l_hand, r_clav, r_bicep, r_forearm, r_hand, l_thigh, l_calf, l_foot, r_thigh, r_calf, r_foot. The pose has 21 matrices: 0 the root, 1-19 these bones, 20 the board. That fits fps_cap.c's feet at 16 and 19 and board at 20; its "hips 14" is really the left thigh. The bone lengths there are in centimetres (thigh 38.6, shin 45.7, upper arm 30.6, forearm 24.6), a second proof of the scale. The head joint is the skull's base, 8 cm above the neck's, so the eyes sit 8 cm above it and 10 cm in front. `OT_XR_POV_HEAD_BONE` (5) can override this; -1 learns it instead. The old learning (the highest of bones 0-13 over the board while riding on the ground, rider `+0x454 == 2`, `+0x458 == 3`) now runs only as a check and logs `highest bone while riding = N (the head is 5)`. The head is shrunk to a thousandth around its origin for each first-person render, so the face, hood, hair and goggles skinned to it collapse to a point under the eye. Written back exactly after the render, like the leg smoothing in `fps_cap.c`, which shows the render draws the rider from these matrices. `OT_XR_POV_HIDE_HEAD=0` turns it off.  Backed up by a near plane pushed out to `OT_XR_POV_NEAR` (0.15 m) in first person only. Nothing nearer the eyes than that is drawn, so neither the inside of the head nor any neck or collar vertices shared with the head bone show. The log gives the game's own near plane once (`the game's near plane ...`). To check: the neck should not stretch into view; the rider's shadow loses its head in first person (fine). |
| **Looking down** | You should see your body turned sideways under you, the board across your view, feet on it: that is what sells it. | Comes for free once the head is hidden |
| **Arms** | Out to the sides for balance: they show at the edges of your view; in grabs they reach the board. Like seeing your own body in Vice City VR's first person. Optional later: Touch hands drive grabs (reach for the nose or tail), as an adaptive control. | Later (needs the rider state, CONTROLS.md section 6) |
| **Lean and roll** | The rider leans hard into turns and rolls in flips. By default the view stays level (horizon lock, like Vice City VR's bikes) and doesn't turn with the body in flips and spins. | Level: done. Body-carried choices: see the next row |
| **Feeling the body move (`OT_XR_POV_BODY`)** | Embodiment needs the view to move with the rider in spins and flips, while your own head still turns freely on top, as if your neck were fixed to the rider's shoulders. Mid-flip, turning your head left can be looking at the sky. | **Built 2026-12-18, not tried in the headset.** Your head's turn is applied on a base, and the setting picks the base. 0: level, facing where the game camera faces. 1: the rider's upper body's turns and spins, horizon level. 2: exact, with spins, flips and rolls. The base comes from the upper back (bone 3), not the head, because the game's animations turn the rider's head and your head does the looking. Stance: a rider's chest faces across the slope. While riding on the ground (`+0x454 == 2`, `+0x458 == 3`) the code keeps the level view's axes in the upper back's frame, following in about half a second, so looking ahead still looks down the hill. That also covers regular, goofy, and landing switch. In the air, in tricks and in falls that stance is frozen, so the body's motion turns the view. No knowledge of the bone's own axes is needed. Setting 1 takes its facing from the shoulder line made level, not from the chest: in a flip the chest passes straight up and over, which would snap the view 180°. PC checks: riding sideways looks down the hill; a 180 spin in the air looks back (1 and 2); a flip leaves 1 level, also 135° in, while 2 looks at the ground; in 2, mid-flip with your head turned 90° you look level and sideways. To try in the headset, carefully: 2 is the most intense thing in this port. Try 1 first, seated. **3 (lean), the default since 2026-12-20, bench only:** the level view tipped by half the board's tilt (slope = pitch, carve edge = roll) while riding on the ground, smoothed 250 ms, at most 45°/s, capped at 20° (`OT_XR_POV_LEAN_GAIN`, `_MS`, `_RATE`, `_MAX`). In the air, on rails and in falls it goes back to level within about 0.3 s, so flips and spins never turn the view. PC bench (Meta XR Simulator, scripted carving, 20 windows of 300 pairs): roll and pitch within ±20°, mean step 0.06-0.36° per pair, largest step 1.6°. Same run with 2: roll through ±180° in flips, steps to 28.7° per pair. With 1: always level. Your head's roll and pitch add on top (`OT_XR_TEST_HEAD`, bench). |
| **Comfort vignette (`OT_XR_VIGNETTE`, 0.6)** | Vection (the eyes seeing a turn the inner ear doesn't feel) is the main cause of VR sickness. Darkening the edges of the view while the game turns you is the standard fix. | **Built 2026-12-18, not tried in the headset.** Once a pair, `vr_stereo.c` measures how fast the base of the view turns: the game camera in chase view, or the body in `OT_XR_POV_BODY` 1 / 2. Your own head turns don't count. Turns from 30°/s darken the edges, reaching the full amount (0.6) at 180°/s. A jump of over 60° in one pair is a camera cut, not a turn. The vignette comes in within a few pairs and fades over about a second. `ot_xr.c` darkens each eye's picture outside a circle around where that eye looks straight ahead, from its own off-centre field of view, in the shader that copies the pictures to the headset. Scene pictures only, never the menus or the 3D screen. Checked: the turn-speed logic on the PC (none while still, on while turning at about 200°/s, gone a second later); the shader with the NDK's glslc. `OT_XR_VIGNETTE=0` turns it off. |
| **Height** | The head is about 1.5-1.7 m over the board when standing, lower when crouched. The learnt head bone follows the rider's crouch, which is right. | The 3.15 m was the wrong scale: at the measured 100 units per metre that span is 1.24 m, a crouched rider. Check `highest bone while riding = ... the head bone N m` in the next log (expect about 1.1-1.6 m) |
