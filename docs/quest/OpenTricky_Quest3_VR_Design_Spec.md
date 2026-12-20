# OpenTricky — Native Quest 3 VR Design Specification

**Revision:** 1.0 • **Date:** December 16, 2026 • **Status:** Proposed design, pending source audit and hardware testing

> A first-person, native standalone VR snowboarding experience. Preserve the responsiveness and arcade character of the existing gameplay while introducing tracked hands, natural body movement, configurable comfort, and a complete controller-based fallback. Physical movements communicate intent; the virtual character performs the stunt.

## 1. Scope and prior decisions

This document sets out the design for a native Meta Quest 3 version: the ARM64 port, input, the first-person camera and comfort. It is a technical planning document, not a claim that the features are already implemented.

| Item | Direction |
|---|---|
| Hardware | Meta Quest 3; Touch Plus controllers |
| Runtime | Native Android ARM64 application, using OpenXR |
| Proposed foundation | OpenTrickyNX ARM64 work, subject to repository audit |
| VR reference | DolphinXR for relevant camera and tracking techniques, not as the production runtime |
| Perspective | True stereoscopic first person, with a visible board and body |
| Gameplay | Preserve simulation behavior, timing, and existing action semantics where feasible |
| Simulation target | 60 Hz fixed gameplay updates; confirm actual tick rate in the selected branch |
| Display targets | 72 Hz initially, 90 Hz as the preferred performance target |
| Controls | Hybrid controller plus motion input, with fully seated/controller-only alternatives |
| Comfort | Independent camera stabilization and adjustable motion effects |
| Content | Use legitimately owned and authorized assets; respect project and asset licenses |

One early proposal was to eliminate an emulator or disc-image dependency at runtime. Treat this as an architectural goal, not permission to bypass ownership requirements or redistribute proprietary game data. Any asset import pipeline must retain the project's applicable ownership and licensing requirements. The published desktop project uses an owned Xbox disc image.

### Design principles

1. **Native VR, not a virtual television:** render both eyes with correct world scale, six-degree-of-freedom head tracking and independent controller poses.
2. **Intent rather than literal stunt reproduction:** no real jumping, spinning, flipping or aggressive physical movements should be required.
3. **No lost controls:** the controller-only preset must accommodate every supported gameplay action, including all four grab inputs and their combinations.
4. **Head is not steering:** looking around must not inadvertently turn the board.
5. **Comfort is not a difficulty setting:** camera choices do not alter physics, scoring, rotation speed, hitboxes or competitive outcomes.
6. **Gameplay is authoritative:** the virtual board's state determines available gameplay actions, not the player's physical posture.
7. **Ship in stages:** a stable, playable controller-only VR prototype is the baseline before experimental gestures.

## 2. Exact proposed Touch Plus mapping

### Physical control quick reference

| Left controller | Right controller |
|---|---|
| Thumbstick: steering, speed/brake, aerial lean, rail balance | Thumbstick: prewind, flips/spins, directional shove fallback, rail rotation |
| X: cancel crouch/jump preparation | A: hold to charge; release to jump |
| Y: hold to reset rider | B: boost / trick modifier |
| Grip: grab 1 (legacy L1) | Grip: grab 3 (legacy R1) |
| Index trigger: left shove arm / grab 2 (legacy L2) | Index trigger: right shove arm / grab 4 (legacy R2) |
| Stick click: cancel jump preparation | Stick click: immediate comfort pause |
| Menu: pause / game menu | Meta/system: headset system function, not a gameplay binding |

All assignments are configurable. The map is an initial ergonomic proposal, not a tested default.

### Controls by gameplay state

| Input | Riding | Charging a jump | Airborne | Grinding |
|---|---|---|---|---|
| Left stick X | Steer left/right | Steer left/right | Lateral lean | Balance |
| Left stick Y | Forward: build speed; back: brake | Speed/brake | Fore/aft lean | Fore/aft balance if supported |
| Right stick X | Directional shove shortcut | Preload left/right spin | Spin left/right | Rotate board left/right |
| Right stick Y | Unassigned | Preload front/backflip | Flip forward/back | Unassigned |
| Right stick diagonals | Only horizontal shove component, if above threshold | Preload combined rotation | Off-axis rotation | Only horizontal rail component |
| A | Begin crouch/charge | Release to initiate jump | Unassigned | Begin charge; release to jump off rail |
| B | Boost | Boost | Tweak/Über modifier where allowed | Boost if supported by engine |
| X | Cancel active crouch | Cancel charge without jumping | Unassigned | Cancel charge |
| Y held | Reset rider | Reset rider | Reset rider | Reset rider |
| Left grip | Unassigned | Unassigned | Grab 1 | Unassigned |
| Left trigger | Arm left-hand shove | Unassigned | Grab 2 | Unassigned |
| Right grip | Unassigned | Unassigned | Grab 3 | Unassigned |
| Right trigger | Arm right-hand shove | Unassigned | Grab 4 | Unassigned |
| Left stick click | Cancel charge | Cancel charge | Unassigned | Cancel charge |
| Right stick click | Comfort pause | Comfort pause | Comfort pause | Comfort pause |
| Left Menu | Pause | Pause | Pause | Pause |
| Head pose | Look around | Look around | Look around | Look around |

The native game state and supported actions must be checked against the selected branch. Do not synthesize extra gameplay features just because a row in the table is proposed. In particular, verify rail boost and fore/aft rail balance.

**Menus:** either controller aims a pointer; index trigger selects; A confirms; B returns; either stick navigates lists; left Menu resumes/pauses. In menus, none of the racing actions should fire. System button handling stays with the operating system.

**Camera/rear-view:** physical head turning replaces most legacy camera controls. An optional rear-view action may be made remappable or accessible through a menu, but a forced 180° view is not the default. A held reset cannot be triggered from a single incidental Y press.

### OpenXR action binding reference

Use `/interaction_profiles/meta/touch_plus_controller` where supported, with `/interaction_profiles/oculus/touch_controller` as a compatible fallback. Bind semantic actions rather than hard-coding hardware polling.

| Semantic action | Component path, relative to hand |
|---|---|
| Left stick / right stick | `/input/thumbstick` (vector2) |
| Stick click | `/input/thumbstick/click` |
| Left face buttons | `/input/x/click`, `/input/y/click` |
| Right face buttons | `/input/a/click`, `/input/b/click` |
| Each grip | `/input/squeeze/value` |
| Each index trigger | `/input/trigger/value` |
| Left Menu | `/input/menu/click` |
| Hand tracking pose | `/input/grip/pose` |
| Menu ray pose | `/input/aim/pose` |
| Controller vibration | `/output/haptic` |

Use `/user/hand/left` and `/user/hand/right` as subaction paths. Verify the actual runtime interaction profile and available capabilities; don't depend on optional extensions or system-button access.

## 3. Motion input and player calibration

### Baseline sensing

The required tracking inputs are the headset pose and the two controller poses. Do not assume independently tracked feet, accurate hips, or full-body tracking. Inferred upper-body posture may help, but must not be a dependency. If a native body tracking extension is supported, add it as an optional capability behind the same motion interface.

Calibrate:

- Standing or seated posture and expected neutral headset height.
- Neutral controller positions and arm reach.
- Forward-facing or sideways stance (regular or goofy, if desired).
- Player-defined forward direction, independent from moment-to-moment head yaw.
- Comfortable crouch range and steering sensitivity.
- Dominant hand / mirrored bindings, with labels updated accordingly.

Use the gravity-aligned local tracking space for gesture measurements. Never compute real body displacement from a virtual vehicle transform that is itself rotating or accelerating.

### Steering

Left stick supplies accurate, reliable directional control. In a motion preset, use calibrated lateral head displacement and optional torso estimates to generate additional carving input. Head roll alone is not a reliable body lean signal and should not be the sole basis for steering.

Suggested merge rule: add a limited, filtered body-lean contribution to stick steering, allowing deliberate stick input to override it. Forward/back lean may be enabled separately for speed/braking. Keep head rotation free for surveying the course. Suppress optional lean input while airborne, during crashes, after tracking loss, or when the input source is ambiguous.

### Crouch and jump

Three modes:

| Mode | Charge | Launch |
|---|---|---|
| Controller (baseline) | Hold A | Release A |
| Motion (optional) | Lower headset within calibrated comfortable range | Straighten knees without leaving floor |
| Hybrid | Physically crouch or use A | Release the selected source; optionally require A release for motion crouch |

For the default hybrid preset, A is the authoritative charging source unless the player opts into motion charging. A simple per-charge owner lock prevents the physical release and button release from producing two launches. Maintain the underlying game's charge/timing semantics; experimental depth or upward-speed contributions require separate tuning and must not secretly change competitive rules.

State flow:

```mermaid
flowchart TD
    Ground[Grounded or grinding] -->|A pressed or motion charge starts| Prep[Charging]
    Prep -->|Right stick| Prep
    Prep -->|Valid release| Jump[Request jump]
    Prep -->|X / L3 / boundary / tracking loss| Cancel[Cancel and disarm]
    Jump -->|Engine confirms takeoff| Air[Airborne]
    Jump -->|Engine rejects takeoff| Ground
    Air -->|Engine confirms contact| Ground
    Cancel -->|Inputs return neutral| Ground
```

The act of physically jumping is not a required input and should not be rewarded. A player merely standing back up should be sufficient. Use hysteresis, filtering, dwell and a one-shot release event; ignore movement after cancellation until the source returns to neutral.

### Shoves

- While riding normally, hold an index trigger to arm a shove with that hand.
- A small outward extension can request a shove; do not require a punch or rapid full-arm swing.
- Determine the intended left/right direction from the calibrated gesture and the game's relative opponent positions.
- The game decides reach, contact, cooldown and effects. Do not let controller proximity bypass collision rules.
- Give a short vibration pulse only for meaningful contact.
- Right-stick horizontal input is the controller-only alternative while not charging.
- Do not retrigger merely because a stick or trigger stays held. Require a neutral/reset condition.
- Clear shove intent at takeoff, menu entry or tracking loss. A trigger already held for shoving must be released before it can act as a grab.

For safety, the motion should remain compact and seated-compatible. If a physical boundary warning occurs, prioritize pausing over recognizing any gesture.

### Airborne rotations

Use the right stick instead of attempting physical backflips or spins:

```
                Frontflip
                    ^
         Off-axis  /|\  Off-axis
                  / | \
    Spin left <-----+-----> Spin right
                  \ | /
         Off-axis  \|/  Off-axis
                    v
                 Backflip
```

- During charge, right-stick directions preload rotation independently of left-stick steering.
- In flight, directions request the matching game rotation action.
- Diagonals support combined/off-axis rotation where the game accepts it.
- Release the stick as required by the engine's landing and rotation logic.
- Experimental shoulder windup may serve as an optional preload contribution. Never require a player to turn their actual body through a full rotation or intentionally fall.
- The character's apparent rotation and the physical headset rotation remain independent.

### Board grabs and tricks

The four independent inputs are important: four binary inputs support 2^4 - 1 = 15 nonempty combinations.

| Grab input | Touch Plus binding |
|---|---|
| Legacy L1 | Left grip |
| Legacy L2 | Left index trigger |
| Legacy R1 | Right grip |
| Legacy R2 | Right index trigger |

Maintain all four simultaneously and preserve the engine's combo recognition. B requests the underlying trick modifier, including the appropriate Über action when available; do not invent a second scoring or eligibility system. Named trick tables should come from authorized game data and the selected implementation, not be reconstructed here.

**Classic mode:** all four inputs directly request their associated grab actions; character animation drives the pose. This is the precision/controller-only fallback.

**Immersive mode:** use nearby virtual board anchor zones (nose, tail, toe edge, heel edge) to guide the player toward comfortable hand interactions. A grip and a deliberate reach identify candidate actions. Provide soft positional assistance, a clear highlight and haptics. Do not require the player to touch the real floor, reach behind the back, or assume extreme body poses. Calibrate the gesture-to-action mapping as a separate design task; it must never prevent access to the four direct input buttons. If gesture placement is ambiguous, prefer direct button input over guessing a trick.

The same input layer can later support two-handed grabs, wrist/board twist modifiers, and expressive tricks triggered with recognizable, compact hand gestures. Keep advanced gesture activation opt-in, and use the existing gameplay action eligibility rather than granting tricks merely because an animation can be shown.

### Grinding and landing

- Use the left stick for rail balance; optionally add calibrated body lean when safely grounded on a rail.
- Right-stick horizontal motion rotates the board where supported.
- A charges a jump off the rail.
- Optional arm extension supplies balance intent; not a requirement.
- Airborne landing alignment remains thumbstick-driven. Detect contact from the game state, not a real squat or stomp.
- Re-enable grounded lean only after contact and a short stable neutral condition, so a compensatory movement does not cause an immediate wipeout.

## 4. Camera, character body and motion comfort

### Independent transforms

Maintain separate transforms for:

1. **Authoritative rider/board:** gameplay position, orientation, speed, trick rotation.
2. **VR camera rig:** follows rider translation, with configurable filtered orientation.
3. **Physical headset pose:** late sampled relative to the tracking origin; full natural head tracking remains enabled.
4. **Rendered body:** game skeleton and board pose plus bounded VR arm/hand IK.

Conceptually:

```
world_eye_pose = stabilized_rig_world_pose * local_tracked_eye_pose
```

The rig must account for player-calibrated eye height and the render skeleton. Do not directly attach the eye camera to every animated head roll, flip or crash. Avoid double-applying tracked head motion or copying real head yaw into board rotation. Define yaw, pitch and roll reference frames explicitly, especially near inversion.

The older research described 21 world-space rider bone matrices and a first-person eye anchor. Verify count, coordinate conventions, transform order, skinning, units and animation timing in the actual native branch. The skeleton can supply board and body anchors; it does not magically provide real-world body tracking.

Visible character arms should follow tracked hand poses when sensible, with animation-driven fallbacks for impossible grabs and tricks. IK must have reach limits, avoid abrupt snapping, and keep controller motion separate from authoritative player collisions. Avoid clipping into the head; hide problematic head mesh portions from the local view where permitted by the renderer.

### Comfort settings

Use independent camera controls instead of one universal on/off setting.

| Preset | Carving bank | Artificial spin yaw | Artificial flip pitch/roll | Vignette |
|---|---|---|---|---|
| 1 — Maximum comfort | None | Stabilized | Stabilized | High/adaptive |
| 2 — Comfortable **(initial default)** | Low | Limited | Stabilized | Adaptive |
| 3 — Balanced | Moderate | Partial | Minimal | Medium/adaptive |
| 4 — Immersive | Increased | Increased/full, subject to testing | Partial | Optional |
| 5 — Extreme **(experimental)** | Full | Full | Full | Optional |

These names and relative values are starting points, not evidence of safety. Extreme testing begins seated and button-controlled only; don't enable unrestricted artificial inversions in standing motion gameplay without adequate validation.

Expose advanced sliders for:

- Bank contribution.
- Artificial yaw/spin contribution and maximum angular speed.
- Artificial flip pitch/roll contribution and maximum angular speed.
- Impact/collision camera shake (default zero).
- Peripheral vignette strength and dynamic response.
- Stabilization return speed.
- Optional stable horizon/reference marker.

A proposed dynamic comfort mode increases stabilization and peripheral vignetting when the virtual rider accelerates, spins rapidly, enters a flip or begins a crash. Do not apply artificial delays to real head tracking. Any fade or visual transition should preserve a clear sense of orientation; never cut the camera unexpectedly mid-stunt.

A stabilized POV may make some tricks harder to visually interpret. Consider a small board-orientation indicator and optional replay view **after** landing. An external view is a separate optional presentation mode, not the default first-person solution.

### Specific fall-risk mitigation

The central hazard: a real-world jump combined with a simulated frontflip may prompt the player to physically lean forward and tumble.

Design accordingly:

- No real jumping. Teach knee extension and small, controlled hand movement.
- Artificial flip pitch/roll stays stabilized in the default standing modes.
- Disable motion steering and windup recognition during virtual rotation.
- Keep tracked head movement natural even when virtual gravity/character orientation changes.
- Avoid simulated head impacts and uncontrolled tumbling on crashes.
- Right stick click pauses immediately into a stable view; left Menu provides a second pause path.
- Respect headset boundary and tracking state. Clear input and pause when tracking is unreliable, XR focus is lost or a safety boundary interrupts play.
- Do not build a feature that claims to detect imminent falls; headset/controller poses alone cannot reliably establish physical balance.
- Provide fully seated play and compact alternatives to large arm movements.

Meta identifies disorientation, impaired balance, nausea and dizziness as reasons to stop using the headset. Testing must stop immediately on those symptoms, a loss of balance, or a near-fall. No comfort percentage should be represented as a guarantee against cybersickness or injury.

## 5. Tuning starting points

These values are **unvalidated prototype parameters**, not engine constants or safety thresholds. Tune them from logs and controlled testing. User calibration must constrain them to comfortable movement.

| Parameter | Initial proposal |
|---|---|
| Stick radial deadzone | 0.15; rescale remaining travel |
| Digital directional entry / release | 0.55 / 0.35 axis magnitude |
| Grip & trigger activation / release | 0.60 / 0.40 analog values |
| Reset hold | 600 ms |
| Motion-crouch entry | ~10–15 cm below calibrated reference, or a smaller individually comfortable range |
| Motion-crouch exit | Above entry threshold with hysteresis; no physical jump |
| Gesture filtering | Short time-constant; start around 50–100 ms for body signals, not HMD rendering |
| Shove | Compact calibrated extension; one request per gesture; engine cooldown authoritative |
| Re-arm | Require neutral / released post-transition, then a fresh deliberate input |

Map stick directions consistently between runtime and game coordinate systems. Confirm polarity and handedness. Diagonal directions must not accidentally increase rotation strength beyond intended engine semantics.

## 6. Software architecture

```
OpenXR runtime
  |-- Headset stereo poses
  |-- Left/right grip and aim poses
  |-- Controller buttons, analogs and haptics
  +-- Optional tracked-body capability
         |
         v
VRInputManager
  Calibration -> Filtering -> Gesture recognizers
  Remapping -> Neutral/rearm gating -> Action generation
         |
         v
GameplayActionAdapter
  State-specific dispatch -> Engine input/action hooks
         |
         v
Authoritative 60 Hz simulation
  Rider state, grounded/rail state, tricks, scoring, collisions
         |
         +-----------------> Interpolated render snapshot
                               |
                               v
                     VRCameraRig + Body IK
                     ComfortController
                     Stereo rendering / OpenXR
```

### Suggested components and responsibilities

| Component | Responsibility |
|---|---|
| XRSession | Session lifecycle, spaces, swapchains, views, frame synchronization |
| XRActionBindings | OpenXR profiles, active action sets, device capabilities, haptic output |
| VRInputManager | Read action snapshots, remap inputs, debounce/edge detection |
| PlayerCalibration | Neutral stance, height, direction, gesture ranges, seated mode |
| MotionRecognizer | Optional crouch, lean, hand extension, windup; tracking confidence |
| GameplayActionAdapter | Map semantic VR commands into actual game input API/state |
| RiderPoseProvider | Access render skeleton, world transforms, board anchors |
| LocalBodyIK | Visual hand/arm placement with safe clamping and animations |
| VRCameraRig | Follow world translation; independent tracked-eye transforms |
| ComfortController | Stabilization, camera smoothing, vignette, pause transitions |
| VRSettings | Persist settings, reset defaults, per-profile remapping |
| VRDiagnostics | Frame timings, input and pose logs, state transitions, test telemetry |

Names are suggested boundaries, not presumed files or symbols already present in OpenTrickyNX. Inspect source before introducing wrappers or duplicate systems.

### Semantic action contract

Use a single authoritative snapshot for game-lifecycle and input decisions. Suggested conceptual fields:

```text
VRInputSnapshot:
  timestamp
  trackingValid / xrFocused / controllerActive[2]
  headPose / controllerPose[2]
  steering2D / rotation2D
  boostOrTrickModifier
  chargePressed / chargeReleased / cancelCharge
  resetRequested / pauseRequested / comfortPauseRequested
  grabMask (4 independent bits)
  shoveRequested[2]
  optionalLean2D / optionalCrouchIntent

GameState:
  grounded / chargeActive / airborne / grinding
  crashed / paused
  riderTransform / boardTransform
  rotationEligibility / trickEligibility
```

Do not overload the same event both as a shove and a grab. Route events using the authoritative game state, and apply them through the existing engine action paths. Gate new gestures on tracking confidence. If input for an action becomes invalid, release it; never repeat stale commands. Input edges arriving between gameplay ticks must be retained long enough to be consumed exactly once.

### State-transition rules

| Transition | Required behavior |
|---|---|
| Ground -> Charge | Lock charge source; right stick switches from shove to preload; require fresh deflection if stick was held |
| Charge -> Air | Send release once; enable trick actions on confirmed takeoff; clear shove arm and require trigger neutrality |
| Ground -> Air without charge | Recognize engine takeoff regardless of physical pose; same shove reset |
| Air -> Ground/Rail | Clear grab and aerial modifier state; release pending aerial commands; re-enable steering after valid neutral posture |
| Any -> Crash | Suppress motion gestures; keep camera stable; allow reset and pause |
| Any -> Menu/Focus loss | Release all gameplay actions and cancel pending gestures without generating jump |
| Tracking lost / controller disconnected | Stop stale actions; pause safely; require fresh valid poses and neutral controls |
| Resume | Reset timing/gesture history; no buffered jump, shove, boost or spin |

On any cancellation, distinguish cancellation from release-to-jump. If the underlying adapter only exposes release, inspect how the existing cancel path works before implementing it.

## 7. Render and performance targets

- Preserve fixed gameplay cadence (60 Hz proposed, 16.67 ms per tick). Do not run physics once per rendered eye or scale simulation with headset refresh rate.
- Interpolate render transforms between gameplay snapshots; sample current tracked head and hand poses for each displayed frame. Use OpenXR predicted display timing appropriately.
- Initial 72 Hz budget: 13.89 ms per display frame.
- Preferred 90 Hz budget: 11.11 ms per display frame.
- Verify actual CPU/GPU limits with on-device profiling, measured frame times and thermal behavior. Do not claim a target is achieved merely because the application requests it.
- Prefer a supported native stereo rendering path, ideally efficient multiview where the renderer supports it. Audit graphics backend and Android build compatibility first.
- Measure the cost of skinning, IK, shadows, particles, effects, duplicated draw calls and post-processing. Offer quality tiers without changing physics or input latency.
- Minimize unnecessary allocations and CPU readbacks on the render path.
- Keep interface and HUD readable at a comfortable virtual distance; include optional board attitude and trick state cues rather than clutter.
- Haptics should be short and bounded for edging, grab contact, trick/boost activation and impacts; offer strength adjustment and disable.

## 8. Presets and accessibility

| Feature | Seated/controller | Hybrid VR | Motion VR |
|---|---|---|---|
| Stick steering and braking | Primary | Primary + optional lean | Optional fallback |
| Jump A hold/release | Primary | Primary | Optional fallback |
| Motion crouch | Off | Optional | On |
| Motion shoves | Optional | On | On |
| Right-stick shove | On | On | On |
| Direct four-button grabs | On | On | On |
| Assisted board reach | Optional | Optional | Optional |
| Stick flips/spins | On | On | On |
| Shoulder windup | Off | Optional | Experimental |
| Physical jumping or inversion | Never required | Never required | Never required |
| Artificial full flip | Experimental seated only | Off by default | Stabilized |
| Quick comfort pause | Always | Always | Always |

Recommended initial default: **Hybrid VR with physical crouch and lean opt-in**, controller-based jump and steering, compact armed shoves, direct grabs, and Comfortable camera preset. Every independent feature can be toggled and remapped. A handedness option may mirror controls, but must clearly show which grab actions move to which fingers.

Use an in-headset control diagram showing both controllers and current assignments by state. Provide a low-motion tutorial explaining the jump release mechanic, right-stick rotation, B modifier, four grab inputs, reset and comfort pause. A calibration tutorial should never tell players to attempt a real jump.

## 9. Testing and acceptance criteria

### Development phases

| Phase | Deliverable | Exit criteria |
|---|---|---|
| 0. Source audit | Confirm ARM64 build, renderer, input hooks, game state, skeleton and content pipeline | Document verified symbols/paths and unresolved dependencies; avoid speculative rewrites |
| 1. Native XR smoke test | Standalone app with correctly positioned stereo view | Head movement updates naturally; correct world scale; no double transforms |
| 2. Controller-only vertical slice | Stable first-person riding with steering, braking, charge/release, rotate, grabs, boost, reset and pause | Test all four grab inputs and 15 masks; benchmark timing against baseline |
| 3. Grounded motion | Calibrated lean and armed shove; optional crouch | Looking around does not steer; no unintended shoves or duplicate jumps |
| 4. Body and hands | Render body/board correctly; local hand IK and optional grab zones | No head clipping or unreachable mandatory gestures; classic mode remains playable |
| 5. Comfort and recovery | Stabilized camera, presets/sliders, crash protection, tracking/focus recovery | Quick pause works in every state; no stuck inputs or forced inversions in standing defaults |
| 6. Optimization and playtesting | Device profiling, tutorial, settings persistence, remapping | Stable measured refresh target, documented comfort results, known issues tracked |

### Test scenarios

Use isolated, original or authorized test environments; do not depend on recreating any proprietary level.

1. Straight acceleration and braking.
2. Gentle plus aggressive curves, with deliberate head turning independent of steering.
3. Small and larger virtual jumps without real jumping.
4. Charge cancellation, double-source arbitration, and unplanned takeoff.
5. Spins in each direction, pitch flips and diagonal/off-axis rotations.
6. All 15 nonempty grab masks, transitions between them, B modifier and release timing.
7. Rail entry, rotation, balance and jump-off.
8. Controlled shove when opponent is present, absent or out of bounds; avoid false trigger transitions at takeoff.
9. Landing from rotation with involuntary lean filtered; crash and reset.
10. System menu, pause, focus loss, controller disconnect, headset tracking loss, boundary events and resume.
11. Seated gameplay, altered handedness, forward/sideways stance, varied calibrated mobility and controller remapping.
12. Long-session frame pacing, thermal behavior and battery consumption.

### Comfort testing protocol

- Begin seated, controller-only, level horizon, low motion, no camera shake.
- Introduce one motion category at a time; do not combine a new physical gesture with a new camera effect at the same time.
- Evaluate carving, acceleration, translation, spins, flips, impact and recovery separately at graduated settings.
- Keep trials short; obtain feedback after each. Observe unexpected physical compensation or instability without trying to infer a medical diagnosis from tracking.
- Only progress to standing after successful lower-motion tests, in a cleared area with a responsible observer during research testing.
- Keep extreme mode seated in early tests. Stop immediately for discomfort, instability or symptoms; never encourage participants to push through them.
- Record settings, headset refresh rate, frame time, tracking validity, unintended inputs, discomfort rating, participant comments, and any near-fall as a stopping event.
- Retain only necessary telemetry; obtain consent if testing other people. A failed or uncomfortable trial is valuable evidence, not something to dismiss.

### Functional invariants

- No physical jump or flip is required to finish gameplay tasks.
- Controller-only players can access all core gameplay actions and all four grab inputs.
- Real head pose never changes authoritative steering by itself.
- No canceled charge produces a jump.
- No physical button hold becomes an unintended shove or grab because of a state change.
- Pause/focus loss never leaves boost, rotation, crouch or grab latched.
- Comfort preset changes do not affect physics, scoring or game simulation rate.
- All performance claims are backed by real on-device measurements.

## 10. Open source-audit questions

Before implementation, answer these with actual repository evidence:

- What is the exact OpenTrickyNX revision and license? Which portions are native ARM64 already?
- What Android/graphics changes are needed for Quest? Can the existing renderer present to OpenXR swapchains?
- Where is the authoritative game update? Is its timing actually 60 Hz?
- Where are controller input states read? Can separate steering, prewind, grabs and shove actions be injected cleanly without conflicting with the original controller adapter?
- What defines grounded, rail, charge, airborne, crash, trick eligibility and boost states?
- Does reset, cancel-charge, speed/braking and reverse-view behave as assumed in each configuration?
- Does the current branch support all four independent grab inputs? Confirm the mapping and modifiers.
- Are there 21 rider world-space bone matrices in the current branch? Which correspond to eye/body/arms and board anchors?
- How are world units, handedness, quaternion/matrix conventions and interpolation defined?
- How can owned asset import be supported legally without redistributing the original content?
- Which OpenXR extensions and rendering techniques are actually available on target devices?
- What is the minimum change set for a working first-person prototype before motion-control additions?

If facts disagree with this design, correct the adapter or the specification based on verified source behavior. Avoid rewriting whole subsystems merely to make the proposed names fit.

## 11. Implementation handoff

This is a specification for a VR input/camera integration and an incremental prototype. Start with a read-only source audit. Produce an evidence table of actual files, symbols, input semantics and verified engine states; mark unknowns instead of inventing them. Implement the smallest testable vertical slice first. New features must preserve working controls, and any deviation from the input table should be explicitly documented.

Prioritize: native standalone session -> first-person stereo rig -> controller-only interaction -> complete four-input trick adapter -> safety pause and tracking recovery -> optional motion gestures -> body IK -> comfort experimentation and optimization.

Do not change the gameplay state, physics, assets, scoring or content merely to implement presentation comfort. Do not claim native builds, full trick compatibility, performance targets, or motion safety until they are demonstrated.

## References and provenance

- Early design notes: proposed OpenTrickyNX ARM64 foundation, DolphinXR camera reference, eye anchor, reported 21 bone matrices, 60 Hz simulation and 72/90 Hz display targets. These are historical design notes and have not been re-audited.
- Later design notes: hybrid control mapping, physical shove input, first-person comfort levels, fall risk, state-dependent bindings, and controller-independent camera.
- [OpenTricky published controls](https://opentricky.com/controls) — documented combinations, boost/modifier, directional rotation and cancel input.
- [OpenTricky installation guide](https://opentricky.com/install) — published desktop content ownership/import requirements.
- [OpenXR specification](https://registry.khronos.org/OpenXR/specs/1.1-khr/html/xrspec.html) — interaction profiles, controller action paths, reference spaces and action system.
- [Meta Quest 3 health and safety warnings](https://www.meta.com/legal/health-and-safety-warnings/) — physical safety and discomfort guidance.
- Related earlier Quest input projects: release inputs on focus loss and disconnect, neutral re-arming, remapping, explicit device capabilities. Incorporated as implementation requirements, not as proof of current native port support.

**Limitations:** No repository audit, compilation, controller testing, body-tracking verification, benchmark or human-subject comfort evaluation was performed for this specification. The controller layout, gesture thresholds, presets and component names are proposed engineering decisions.
