<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 heatmzr -->
# Netplay: in-room multiplayer (plan)

Goal: people on different devices race each other in the same room: Quest,
Android phones and tablets, Android TV and Windows.
Status: first version, **off by default** (`XBOX_NET` unset).

## Chosen approach: hybrid "driven ghost"

Each device runs its own race. The other player's rider takes one AI slot,
and that AI does not think. It receives:

1. **The remote player's command word every tick** (60/s, 32 bits; the last 8
   are repeated in each packet so losses don't matter). The local physics
   moves the rider smoothly, with tricks and animation, as if a pad drove it.
2. **A state snapshot** 20 times a second, plus on every rider-event change
   and every tick while falling. It is 88 bytes: position, velocity,
   progress, orientation, heading, physics mode and event state. The copy is
   snapped onto it (extrapolated by velocity if late). So the two copies
   never drift more than a few ticks apart, whatever the physics does.

At load, the guest's track, mode, roster and seeds are forced to the host's.
At the countdown, both copies meet at a barrier and the RNG states are copied.
They meet again at GO, and "pacing" keeps neither copy more than 1 tick ahead.
The other riders are local AIs on each device; they will differ between
devices, and that doesn't matter.

This is the OpenTrickyNX upstream's "step 5" netplay. Upstream measured it on
two copies on one computer and it worked. Here it is ported to Android/Quest, with
LAN discovery and an optional relay added:
`port/src/netplay/np_net.{c,h}`.

### Why not lockstep or rollback

Lockstep or rollback needs every device to compute the exact same physics from
the same inputs. The evidence says it won't:

- **Even the same x86 build doesn't reproduce a race from commands alone.**
  The upstream ghost replay, which used recorded commands plus the same seeds,
  roster and RNG, needed state corrections to stay on track. Its
  documentation also lists what stays free: crowd, particles, RNG draws on
  other threads, and how many renders run per tick.
- The game timer catches up in bursts under load, so ticks don't line up with
  frames the same way on each device.
- ARM (Quest, phone, TV) and x86 (PC) differ in floating point (x87
  80-bit on the Xbox vs SSE/NEON, FMA contraction, libm).
- Rollback would also need save/restore of the whole game state, which
  nobody has mapped.

A cross-build determinism test isn't needed to choose: the chosen design
works whether or not the copies are deterministic.

### Without netplay: the game's own split screen

The game's 2-player split screen needs nothing from netplay. It needs two
pads on one device (PC or TV). On the TV that means two Bluetooth pads, since
the remote is only one player. On the PC, `XBOX_INPUT_PAD2=1` exists for
tests. **Still to check:** two
pads on the Chromecast reach the split screen and hold the frame rate.

## Transport

- UDP, port **45210**. One network thread, which never writes game memory.
- **LAN (default, no server):** the host listens; a guest with `XBOX_NET=join`
  broadcasts DISCOVER (and also sends it to 127.0.0.1). The first host that
  answers wins, and the pair then talks unicast. `join:IP` skips discovery.
- **3-6 players (star):** guests talk only to the host. The host gives each
  guest a player id and a roster slot, and passes each guest's ticks on to
  the other guests. The host's heartbeat (5/s) lists who is alive, so every
  copy knows when a player drops. Protocol 2 (2-player builds don't mix).
- **Internet (optional):** `XBOX_NET_RELAY=server:45210` with the same
  `XBOX_NET_ROOM` word on both. The relay (`port/tools/np_relay.py`, Python
  stdlib) forwards opaque packets between room members. It holds no game code
  or data.
- Bandwidth: about 3-6 KB/s each way (measured upstream at 20 Hz snapshots).

### No Wi-Fi, or Wi-Fi that blocks devices from seeing each other

Hotel and guest networks often isolate clients, and sometimes there is no
Wi-Fi at all. Options, best first:

1. **Phone hotspot (no code).** One phone (or the PC's Windows "Mobile
   hotspot") makes a hotspot and the other devices join it. That is an
   ordinary IP network, so discovery and UDP work unchanged, with no internet
   needed. Hotspots normally don't isolate clients. Recommended fallback.
2. **Wi-Fi Direct (later, if wanted).** Android has `WifiP2pManager` and
   Windows has a Wi-Fi Direct API. Once a group forms it is also an IP
   network, so only pairing is new code (Java side). Quest and Chromecast
   support is uncertain. It is more work than the hotspot for the same result.
3. **Bluetooth / BLE: not as the data link.** The bandwidth would do (about
   3-6 KB/s), but connection intervals add 7.5-30+ ms of latency and jitter.
   Support is uneven: BLE peripheral mode on Windows and Quest, and a single
   central device for 4-6 peers. Every platform would need its own transport.
   At most BLE could help with discovery.

## Settings (env vars; on Android in "SSX Tricky env.txt")

| variable | meaning |
|---|---|
| `XBOX_NET` | unset = off; `host`; `join` (LAN discovery); `join:IP[:port]` |
| `XBOX_NET_RELAY`, `XBOX_NET_ROOM` | internet play through the relay |
| `XBOX_NET_PLAYERS` (6) | host: most players, 2-6 (2 through a relay) |
| `XBOX_NET_HZ` (20), `XBOX_NET_TIMEOUT` (3 s), `XBOX_NET_WAIT` (120 s), `XBOX_NET_PACE` (1), `XBOX_NET_EXTRAP` (10), `XBOX_NET_SLOT`, `XBOX_NET_TRACK` | tuning / tests |
| `XBOX_NET_MENU` | `1` = the title's Multiplayer item (below); off by default while it is tested |

### The Multiplayer item on the title

With `XBOX_NET_MENU=1` the title screen has a third item under Start Game and
DVD Content: **Multiplayer: Off**. Selecting it (A on a pad, the trigger on a
Quest controller, OK on a TV remote, or a tap) switches it in place to
**Host**, then **Join**, then **Off** again. One player picks Host, the
others pick Join (the first host found on the same Wi-Fi), then everyone
picks Start Game as usual: the guests follow the host's track and wait at the
start gate. A choice that could not start shows "(failed)", and the reason is
in the log. `XBOX_NET` still works and sets the item's starting value.

The title was chosen because every player sees it first, on every device and
with every controller, right above Start Game, where the race begins.
Netplay switches on or off at once: no restart is needed.

## Risks and limits (v1)

- **Up to 6 players** (the race holds 6 riders); 2 through the relay.
- **Same race settings everywhere**: AI and
  global physics changes must be identical on every copy. At join the guest
  sends its settings; the host refuses a mismatch (both logs say which
  setting). At each race load the host's game constants (speed caps, gravity,
  AI tables) are compared again, and a mismatch makes the guest race solo.
  The Single Event AI difficulty `[0x1DECAC]` and the World Circuit tier
  `[0x1DECA4]` are copied from the host (21 constants/tables checked). Assist
  features declare their values with `np_net_setting(name, value)`; player
  assists count too, for fairness. Protocol 4. The game's version
  (`NN_GAME_VERSION`) is declared the same way, so copies from before 0.1.12,
  which calculate differently, are refused. The track pack (`XBOX_ALTTRACKS`
  and its lift settings) is declared, by name: two packs with the same name but
  different files are not noticed.
- **Not compared (Dec 21 reading):** small floating-point differences between
  ARM and x86. They can only move AI riders apart between copies; players are
  corrected by their owner's snapshots. On a TV, `OT_TV_THIN` turns itself off
  while netplay is on, and `OT_TV_CRT=1` (native sin/cos/floor) stays on: it
  matched the original in every call checked on the TV (161 million). Drawing,
  sound, frame-rate and control settings may differ freely.
- **Joining and dropping:** the host's countdown waits for every guest that is
  connected (up to `XBOX_NET_WAIT`, then it starts with those ready). A guest
  that joins during a race waits on its loading screen and joins the next
  race. A player who drops (3 s silent, or quits) is driven by the local AI
  on every copy until heard again; the race goes on. If the host drops, each
  guest finishes the race with AIs. After 10 s of silence a guest that found
  its host by discovery looks for any host again.
- **Known limits on real Wi-Fi (from reading the code, not yet measured):**
  - A connected guest that stays in the menus holds the host's countdown for
    up to 120 s (`XBOX_NET_WAIT`), with nothing on screen to say why.
  - After a player pauses or leaves the app for N seconds, the others run at
    about 10 ticks/s until that player has caught up (about 1.2 x N seconds).
  - Two hosts on one network: each guest takes the first that answers, so the
    group can split. Only one player should pick Host.
  - Discovery uses the limited broadcast address, which a computer with a VPN
    or several network adapters may send out on the wrong one, and a phone
    with mobile data on may not send over a Wi-Fi without internet. Use
    `join:IP`, or make that device the host.
  - After a refusal, and only with `XBOX_NET_MENU=1`, the first Start Game
    shows "Multiplayer: settings differ" on the title instead of starting;
    the next one starts the game. The refused player races alone; a host
    still races with the guests it accepted. With only `XBOX_NET` set, or if
    Start Game was chosen before the refusal, nothing is shown: see the log.
    Alpha 1 never shows it. Seen on Windows only.
  - Windows Firewall can block a Windows host without a message in the game:
    the guests then never find it. If Windows asks, allow the game on private
    networks.
- The guest takes the character of the host's roster entry for its slot.
  Which roster bytes pick the character and board: see Next steps, item 2.
- The remote rider shows as "CPU" in HUD and results; pause is not shared;
  collisions with the remote rider are local guesses (it may get bumped,
  then snapped back).
- The guest's game thread waits (up to 120 s) at load for the host to load
  the same race. Both players must start a race; the guest's track choice is
  overridden.
- **Android:** a host must hold a Wi-Fi multicast lock to hear LAN discovery.
  `np_net.c` now takes it itself through JNI (WifiManager.createMulticastLock,
  only when `XBOX_NET=host`), so no Java change is needed in any APK. Every
  manifest needs INTERNET, ACCESS_WIFI_STATE and CHANGE_WIFI_MULTICAST_STATE
  (Quest and phone/tablet have them; the TV manifest not yet). The phone APK
  also takes a lock in PhoneActivity.java; two locks are harmless. Without
  the lock a host still works if guests use `join:IP`. Untested on a device.
- Quest: same code; nothing VR-specific in v1.
- Use the same version on every device. Another protocol number is logged and
  ignored; another game version is refused.
- Shared code touched (additive, inert when off): `port/CMakeLists.txt`,
  `port/posix.cmake`, `port/src/main.c` (init), `port/src/recomp_manual.c`
  (lookup).

## Test

Several copies can run on one computer: start one with `XBOX_NET=host` and
the others with `XBOX_NET=join` (or `join:127.0.0.1`), each with scripted
presses that walk it to a race, for example
`XBOX_INPUT_AUTOPRESS=A@18+1.5x40`. Look for `[NET] countdown together` in
every log, and for the `summary` lines (snapshots applied, gap before
correction). The tests below used a small script that starts the copies,
takes screenshots and collects the logs; the `run/...` names are its
timestamped test-run folders.

### Results

**Dec 19, two Windows copies on one computer** (`run/20261219-052630`).
LAN discovery found the host at its LAN address. The roster, track and seeds
synced, the countdown and GO barriers met (GO within 22 ms), and both copies
raced over 100 s with no peer loss, at about 5.2-5.5 KB/s each way.

- Guest: commands arrived on time ("exact") for 99.8 % of ticks, and the
  host's copy was corrected by 0.2 units on average (about 5 mm; max 19).
- Host: this copy runs 1 tick ahead (pacing), so it never had the guest's
  tick-k command and replayed a stale one (a bug). Its corrections averaged
  24-40 units, with outliers up to 5759 at a respawn. The fix: use the newest
  command at or before tick k.
- **Re-test after the fix** (`run/` next folder, Dec 19 ~05:55): the host now
  has the guest's command 100 % of ticks (6000/6001). The average correction
  is 2.3 units (about 6 cm, max 172) on the host and 0.0 on the guest (max
  12). Pacing waits are about 1 ms per tick. Bandwidth is about 5.2 KB/s each
  way.
- Pacing waited about 6 ms on most host ticks: two copies on one 6-core
  PC. On separate devices this should mostly vanish.


**Dec 19-20, protocol 4, three and four Windows copies on one computer**
(a build with the 21 checked constants):

- **3 players** (`run/20261219-222621-n3`): both guests joined race 1 (slots
  5 and 4), countdown together with players 0x7, GO within 25 ms. 150 s of
  racing, no losses. Commands on time for 99.9-100 % of ticks on every copy;
  corrections averaged 1-4 units for most of the race. The host sends about
  22 KB/s (it forwards each guest's ticks to the other), guests about 5.5 KB/s.
- **4 players, late join and drop** (`run/20261219-233816-n4`): player 3,
  started 60 s in, was told "the host is racing (race 1): waiting on this
  screen for its next race" and stayed out of race 1, as designed. Player 2,
  closed at 110 s, was marked lost after 3 s on the host and on the other
  guest (tick 4020 / 4028), and the AI drove its rider for the rest of the
  race. The race went on with no stall (one pacing suspension).
- **Refused settings** (`run/20261220-001107-n3`, copy 2 with
  `XBOX_NET_TEST_SET=1`): the host logged "player 2 refused: settings differ:
  test = 0 here, 1 there"; that copy showed the refusal message and raced
  solo. The other guest raced with the host normally (players 0x3).
- **Late joiner in the next race** (`run/20261220-004255-n4`): the host
  and the first two guests quit race 1 from the pause menu at 110 s (START,
  DOWN x3, A, A) and went back in. The late joiner (started at 60 s) had waited
  on its loading screen. It got the race 2 roster after 37 s, all four counted
  down together (players 0xF), and race 2 ran 100 s with no losses and 100 %
  of commands on time. The first try stalled because the late copy's scripted
  presses ended on the pre-race tip screen ("A continue"); the host waited
  for it at the gate as designed (`run/20261220-003354-n4`). While a copy
  waits at a barrier its game thread is blocked, so the 30 s freeze watchdog
  writes a freeze report: harmless, but noisy.
- **Big corrections**: a log line now records each correction over
  1000 units (positions, physics mode, event state). In a 160 s 3-player race
  (`run/20261220-003757-n3`) and the race above, every one came during a
  crash (mode 5, event 19) or a respawn drop-in (event 13), and two different
  players hit one at the same spot on the course (about 59900, 128970,
  -126970) in separate runs. So they are respawn teleports: the owner's copy
  moves its rider to the respawn point, the other copies cannot repeat that
  exactly (the reset state and its catch-up distance are not in the
  snapshot), and the next snapshot, sent every tick in those states, puts the
  rider right in one step. The rider pops forward once, during the reset
  fade. The 56,000-unit spike of the first run was probably a crash tumble
  (below).
- **Take-off jump of ~30 km, fixed (Dec 20)**: seen 8 times in two 6-copy
  runs (`run/20261220-005420-n6`, `-005659-n6`), always on the first jump
  after the gate. The other copy kept the rider riding (event 3) while
  snapshots wrote crouch (14) raw, so the crouch state was never entered;
  then a snapshot wrote take-off (10) raw, and the take-off launched from
  that never-set crouch: the rider went ~3e6 cm away until a snapshot said
  "air". Fix in `nn_take`: riding, crouch, take-off, air and landing states
  change through the game's setters (0x021570 physics mode, 0x01E590 event
  state), so exits and enters run. Falls and resets (physics 4/5/6, events
  19/20/22) stay raw: through the setter, the crash tumble got worse.
  `XBOX_NET_RAWSTATE=1` restores the old raw write. After the fix: no
  take-off jump in four 6-copy runs and two long 3-player runs; the raw
  baseline on the same build reproduced it (`run/20261220-012307-n3`).
- **Guard**: a snapshot with a position over 1e7 cm, a speed over 1e5 cm/s,
  or a NaN is rejected (none seen). A correction over 500 m is applied but
  counted as a "blow-up", kept out of the gap stats, and logged with the
  last 8 ticks of both sides.
- **Crash tumble and respawn far away: fixed (Dec 20).** Root cause: writing R+0x170 does not
  move the rider's collision spheres (R+0x4A0); only
  `Rider_TranslateCollision` 0x0384C0 does. On a remote copy they drifted by
  every correction: up to 3.9e6 cm off in a 6-copy run with the old writes
  (`run/20261220-014333-n6`, `XBOX_NET_RAWSTATE=1`). A crash tumble starts
  its body at the spheres, so it started hundreds of metres away. Now
  `nn_take`:
  1. moves the spheres by each correction (0x0384C0), and during a tumble
     also the tumble body (vis+0x5D0);
  2. enters the crash (physics 5, event 19) through the setters, so the
     tumble body is built from spheres in place;
  3. starts a remote reset (event 22) through `Rider_RequestReset` 0x035450
     (fade timer from 0); a copy that did its own reset in the last 1.5 s
     keeps it and skips snapshots until the owner is out of it too.
     Get-up (6/20) stays raw: the tumble enters it by itself.
  Result (`run/20261220-014745-n6`, `-015023-n6`, `-015259-n3`): no
  blow-ups, gap averages 0.1-2 units with maxima mostly under 250, spheres
  130-200 cm from R+0x170 (one copy 1220), no 10 m+ gaps in crashes or
  respawns. The RequestReset path is tested below (Dec 20). Not done: sending Rider_Crash's contact block
  (step 2 of the fix): the remote tumble starts without the owner's
  impact spin.
- **Start-gate waits no longer write freeze reports**: netplay waits mark
  themselves as waits on purpose for the watchdog (`crashreport_hold`).
  Tested: the host waited 47.5 s at the gate for a late guest with no freeze
  report (`run/20261220-005934-n3`).
- **Different load-time constants are refused cleanly** (Dec 20,
  `run/20261220-064022-n3`): one guest's speed cap was poked from 105 to 5000
  (`XBOX_NET_TEST_MEM`). It logged "race settings differ ... speed cap 105"
  and raced solo; the host and the other guest counted down together and
  raced with normal gaps (avg 0.1-0.4 cm), no blow-ups.
- **Remote resets go through Rider_RequestReset** (Dec 20,
  `run/20261220-065713-n3`, `XBOX_NET_TEST_RESET` forced 5 resets of one
  rider): both other copies started the reset each time (kept own 0); spheres
  72-99 cm off at the reset, at most 187 cm (once 339) over the race. Each
  reset ends with one snap of 16-45 m about 48 ticks later: the copy is still
  in its fade when the owner's drop-in at the respawn point arrives. After a
  natural fall-out the copies picked a respawn 57 m from the owner's, also one
  snap. Small gaps afterwards.
- **No snap after a reset** (Dec 20, `run/20261220-082313-n3`): a copy's
  reset fade is now held (timer at 0.5 s, rider faded out) until the owner
  leaves its fade; then `Rider_PlaceAt` puts the rider at the owner's spot
  as a drop-in, and the collision spheres move with it. A fall only one copy
  saw ends after 0.8 s at the owner's position. 18 placements (5 forced
  resets and natural ones, 3 copies): no big corrections, no blow-ups,
  spheres at most 172 cm off.

## Server: none needed

For now: same-Wi-Fi play only, with no server
and no internet play. LAN discovery plus direct UDP needs nothing outside
the room. The relay below is optional code already written, not a plan. If
internet play comes later, the order is STUN on a server for NAT
traversal first, then a relay (TURN-like) only for pairs that can't connect
directly.

Upstream OpenTricky's online beta (README) confirms the model: rooms of up to
6, other riders "shown where they are predicted to be", and an unchanged
offline simulation. Its known issue says a rider can look a little off its
path after a sudden change (jump, fall, hit). That fits pure prediction
without our extra snapshots on events and falls. Their client and servers
are not used here.

If a relay is ever wanted, whoever runs the server sets up the following
(a Linux machine reachable from the internet):

1. Python 3 (any recent version) on the Linux server.
2. Copy `np_relay.py` there, e.g. `/opt/ssx-relay/np_relay.py`.
3. Open **UDP 45210** inbound in the firewall / cloud security group.
4. A systemd service running `python3 /opt/ssx-relay/np_relay.py --port 45210`
   as an unprivileged user, restart on failure.
5. Give the server's name or IP; players set
   `XBOX_NET_RELAY=<server>:45210` and a shared `XBOX_NET_ROOM`.

Nothing has been deployed to the server.

## Next steps

1. Verify the two-copy test on Windows, then Windows plus the Android
   emulator (needs the INTERNET permission in the phone manifest).
2. Guest keeps its own character; show player names instead of CPU. The
   roster descriptor (`0x1DE900+i*0x98`)
   holds the look at +0x50..+0x7C and the name at +0x04; +0x7D < 0 means CPU,
   and it picks the class at creation. The cleanest fix is to send the
   guest's descriptor and copy it over its slot at load, keeping +0x7D.
3. Up to 6 players, late join, drop and settings handshake: tested Dec 19-20 with 3-4 Windows copies (Results). Late joiner in the next race, a k_mem mismatch and remote resets: tested Dec 20. The snap after a reset is fixed (Dec 20). Still to see: real devices.
4. Menu entry instead of env vars. Android multicast lock: done in np_net.c.
