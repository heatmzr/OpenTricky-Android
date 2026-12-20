#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""OpenTricky netplay relay (optional; only for play over the internet).

Forwards UDP packets between the copies of the game that registered in the
same room. It never reads or keeps game data: packets are opaque bytes.
Python 3 standard library only.

    python3 np_relay.py [--port 45210] [--bind 0.0.0.0]

Game side (both players):
    XBOX_NET=host            or   XBOX_NET=join
    XBOX_NET_RELAY=your.server:45210
    XBOX_NET_ROOM=somename   (same word on both; default "ssx")

Each copy sends a registration packet every second:
    uint32 magic 'IPRY' (0x59525049 LE), uint8 role (1 host, 2 guest),
    3 pad bytes, char room[24] (NUL padded).
Every other packet from a registered address goes to the other members of
its room. Members silent for 15 s are dropped; rooms hold at most 8.
"""
import argparse
import socket
import struct
import time

REG_MAGIC = 0x59525049
REG_SIZE = 32
TTL = 15.0
ROOM_MAX = 8


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=45210)
    ap.add_argument("--bind", default="0.0.0.0")
    a = ap.parse_args()

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((a.bind, a.port))
    s.settimeout(1.0)
    member = {}   # addr -> (room, role, last_seen)
    print(f"np_relay on {a.bind}:{a.port}", flush=True)
    last_sweep = time.monotonic()
    fwd = 0
    while True:
        try:
            data, addr = s.recvfrom(4096)
        except socket.timeout:
            data = None
        now = time.monotonic()
        if data is not None:
            if len(data) == REG_SIZE and struct.unpack_from("<I", data, 0)[0] == REG_MAGIC:
                role = data[4]
                room = data[8:32].split(b"\0", 1)[0].decode("ascii", "replace")[:23]
                same = [m for m, v in member.items() if v[0] == room and m != addr]
                if addr not in member and len(same) >= ROOM_MAX:
                    continue
                if addr not in member:
                    print(f"+ {addr[0]}:{addr[1]} room={room!r} role={'host' if role == 1 else 'guest'}", flush=True)
                member[addr] = (room, role, now)
            elif addr in member:
                room = member[addr][0]
                member[addr] = (room, member[addr][1], now)
                for m, v in member.items():
                    if m != addr and v[0] == room:
                        s.sendto(data, m)
                        fwd += 1
        if now - last_sweep > 5.0:
            last_sweep = now
            for m in [m for m, v in member.items() if now - v[2] > TTL]:
                print(f"- {m[0]}:{m[1]} room={member[m][0]!r} (silent)", flush=True)
                del member[m]


if __name__ == "__main__":
    main()
