/*
 * np_net -- in-room multiplayer: 2 to 6 copies of the game race each other.
 *
 * Plan, risks and history: docs/netplay/PLAN.md. Based on the OpenTrickyNX
 * "step 5" netplay (np_net.c / np_cmdlog.c, 127.0.0.1 only), ported to
 * Windows + Android/Quest, with LAN discovery and an optional relay.
 *
 * OFF BY DEFAULT. Without XBOX_NET none of the hooks below is handed out and
 * the game runs the original path untouched.
 *
 * ── How it plays
 *   Each device runs its own race. Each other player's rider takes one AI
 *   slot: that AI does not think; it gets the remote player's controller
 *   command for every tick (60/s) and, a few times a second, the remote
 *   rider's real position / velocity / orientation (a "snapshot") so it
 *   never drifts far even if the two copies of the game compute slightly
 *   different physics (x86 vs ARM floating point). The other AIs are local.
 *   The guests' track and roster are forced to the host's; the race seeds and
 *   RNG are copied at the countdown so the riders start in the same places.
 *   Guests talk only to the host, which passes their ticks on to the others.
 *   The host's countdown waits for every guest connected (XBOX_NET_WAIT at
 *   most, then starts with those ready). A guest that joins during a race
 *   waits on its loading screen and joins the host's next race. A player
 *   who drops (XBOX_NET_TIMEOUT) gets its rider back to the AI on every
 *   copy, and back from the AI if heard again.
 *   On Android a host holds a Wi-Fi multicast lock (JNI, np_net.c), so it
 *   hears LAN discovery; the manifest needs INTERNET, ACCESS_WIFI_STATE and
 *   CHANGE_WIFI_MULTICAST_STATE.
 *
 * ── Switch (environment variables, read once at start; on Android put them
 *    in "SSX Tricky env.txt")
 *   XBOX_NET unset / 0      OFF (default).
 *   XBOX_NET=host           host: listens on UDP 45210 (all interfaces) and
 *                           answers LAN discovery.
 *   XBOX_NET=host:PORT      same, another port.
 *   XBOX_NET=join           guest: finds the host on the Wi-Fi (broadcast to
 *                           255.255.255.255 and 127.0.0.1, port 45210).
 *   XBOX_NET=join:IP[:PORT] guest: connects to that address.
 *   XBOX_NET_RELAY=HOST[:PORT]  optional relay (port/tools/np_relay.py) for
 *                           play over the internet: both sides send to it,
 *                           it forwards between members of the same room.
 *   XBOX_NET_ROOM=word      room name on the relay (default "ssx").
 *   XBOX_NET_PLAYERS=6      (host) most players, 2..6 (riders in a race).
 *                           Through a relay: 2.
 *   XBOX_NET_SLOT=k         (host) roster index of the first guest's rider.
 *   XBOX_NET_HZ=20          state snapshots per second.
 *   XBOX_NET_TIMEOUT=3      seconds without a packet -> peer lost, the AI
 *                           drives that rider until it is heard again.
 *   XBOX_NET_WAIT=120       seconds to wait for the other player at load /
 *                           countdown; then solo for this race.
 *   XBOX_NET_EXTRAP=10      max age (ticks) of a snapshot applied late.
 *   XBOX_NET_PACE=1         neither copy runs more than 1 tick ahead of the
 *                           other (waits 100 ms at most per tick); 0 = off.
 *   XBOX_NET_TRACK=id       (host, test) track forced at load.
 *
 * ── Limits of this first version
 *   Up to 6 players (2 through a relay). A guest gets the character of the
 *   host's roster entry for its slot. Remote riders show as CPU in HUD and
 *   results. Pause is not shared. Collisions with remote riders are local
 *   guesses. Every copy must run the same protocol (NN_PROTO).
 */
#ifndef NP_NET_H
#define NP_NET_H

#include <stdint.h>

extern int g_np_net_on;

/* Reads the switch; opens the socket and the network thread if on. Call once
 * at start, before the title runs (the ICALL cache must not see the hooks
 * before this). */
void np_net_init(void);
/* The mode now: 0 off, 1 host, 2 join. */
int np_net_mode(void);
/* 1 when the last join was refused because the two copies differ (game
 * version, track pack, a setting), on the host and on the guest, until a
 * join succeeds or netplay restarts. The log says what differs. */
int np_net_refused(void);
/* Switches netplay on the game thread, between races (the title's
 * MULTIPLAYER item, np_menu.c): 0 off, 1 host, 2 join (the first host found
 * on the Wi-Fi). Stops the old mode, starts the new one and makes the
 * hooks take effect. Returns the mode now on (0 if the start failed). */
int np_net_set_mode(int mode);
/* recomp_lookup_manual(): the hooks, only when on (0 otherwise). */
void (*np_net_lookup(uint32_t xbox_va))(void);
/* Declares a setting that changes the race (an assist, a speed or AI change;
 * physics-ai.md). Every copy in a room must have the same value, or the host
 * refuses the guest at join (and at each race load). Value 0 = off, the same
 * as not declared. Up to 16 names, 19 chars. Call it whenever the value is
 * set, before the race loads; works whether netplay is on or not. Game
 * constants (speed caps, gravity, AI tables) are compared anyway; the
 * Single Event AI difficulty and the World Circuit tier are copied from the
 * host. Names in use (physics-ai.md 8.3): "assist autoland", "assist
 * stability", "assist speed", "assist boost", "ai rubber band" (0 default,
 * 1 off, 2 waits), "ai skill scale", "speed scale", "gravity scale" (x100),
 * "track pack" (np_net.c declares it itself: a checksum of the names).
 * Declare only what changes the game's simulation on every copy. Assists
 * that only shape one player's controls (the Quest air latch, touch or tilt
 * helpers) need no name: they change that player's command word before it is
 * sent, and the other copies replay that word, so players may differ. */
void np_net_setting(const char *name, uint32_t value);

#endif /* NP_NET_H */
