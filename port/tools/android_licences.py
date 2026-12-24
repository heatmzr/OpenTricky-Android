#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Writes LICENSES.txt, the licence texts that go into an Android, TV or Quest app.

    python port/tools/android_licences.py <out file> <SDL2 source folder> [OpenXR loader folder]

Only what those apps are built with. Stops if a text is missing.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

HEAD = """OpenTricky for Android - licences
=================================

SSX Tricky is a trademark of Electronic Arts. This is a fan project, not affiliated with or endorsed by EA.
It needs your own copy of the game.

Source code: https://github.com/heatmzr/OpenTricky-Android (the tag of the same release)

"""


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    out, sdl = sys.argv[1], sys.argv[2]
    parts = [
        ("OpenTricky, OpenTrickyNX and this fork (GPL-3.0-only)", os.path.join(ROOT, "LICENSE")),
        ("xboxrecomp (MIT)", os.path.join(ROOT, "xboxrecomp", "LICENSE")),
        ("Parts of xboxrecomp adapted from xemu (LGPL-2.1-or-later)",
         os.path.join(ROOT, "xboxrecomp", "LICENSE-LGPL-2.1.txt")),
        ("miniz (MIT)", os.path.join(ROOT, "port", "third_party", "miniz", "LICENSE")),
        ("SDL 2 (zlib)", os.path.join(sdl, "LICENSE.txt")),
        ("HIDAPI, in SDL 2 (used under its BSD licence)", os.path.join(sdl, "src", "hidapi", "LICENSE-bsd.txt")),
    ]
    if len(sys.argv) == 4:
        parts.append(("Khronos OpenXR loader (Apache-2.0)", os.path.join(sys.argv[3], "META-INF", "LICENSE")))
    parts.append(("Button pictures by JulioCacko (CC0)",
                  os.path.join(ROOT, "port", "assets", "btnicons", "juliocacko", "License.txt")))
    text = HEAD + "In this file:\n" + "".join("  - %s\n" % n for n, _ in parts)
    for name, path in parts:
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                body = f.read().replace("\r\n", "\n").strip()
        except OSError as e:
            sys.exit("android_licences.py: %s: %s" % (name, e))
        if len(body) < 200:
            sys.exit("android_licences.py: %s: %s is almost empty" % (name, path))
        text += "\n\n%s\n%s\n%s\n\n%s\n" % ("=" * 78, name, "=" * 78, body)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


if __name__ == "__main__":
    main()
