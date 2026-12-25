#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""The apps' own icon for release builds (OT_RELEASE=1): blue sky, a white
mountain and "SSX". Everything is drawn here from lines and curves: no font
file and nothing from the game's disc.

  python port/tools/make_plain_icon.py [folder]      (default port/android/icon/res)

Writes mipmap-*/icon.png (48 to 192 px, the whole picture) and, for Android's
round and rounded icons, an adaptive icon: plain_back.png (sky and mountain)
and plain_fore.png (the letters, inside the part no mask cuts off)."""
import math, os, sys
from PIL import Image, ImageDraw

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', 'android', 'icon', 'res')
SIZES = {'mdpi': 48, 'hdpi': 72, 'xhdpi': 96, 'xxhdpi': 144, 'xxxhdpi': 192}
SS = 8                                          # drawn this many times larger, then reduced
TOP, LOW, SNOW = (18, 66, 148), (62, 166, 246), (234, 240, 249)


def picture(n):
    """Sky and mountain, n x n."""
    im = Image.new('RGB', (n, n))
    d = ImageDraw.Draw(im)
    for y in range(n):
        t = y / (n - 1)
        d.line([(0, y), (n, y)], fill=tuple(round(a + (b - a) * t) for a, b in zip(TOP, LOW)))
    ridge = [(0, 0.98), (0.42, 0.57), (0.64, 0.76), (1, 0.42), (1, 1), (0, 1)]
    d.polygon([(x * n, y * n) for x, y in ridge], fill=SNOW)
    return im


def stroke(d, pts, w):
    """The curve through pts, w wide, as one solid outline."""
    one, two = [], []
    for i, (x, y) in enumerate(pts):
        (xa, ya), (xb, yb) = pts[max(i - 1, 0)], pts[min(i + 1, len(pts) - 1)]
        k = w / 2 / math.hypot(xb - xa, yb - ya)
        nx, ny = (ya - yb) * k, (xb - xa) * k
        one.append((x + nx, y + ny))
        two.append((x - nx, y - ny))
    d.polygon(one + two[::-1], fill=(255, 255, 255, 255))


def letters(im, cx, cy, h):
    """S S X, h high, centred on (cx, cy): strokes of one width."""
    d = ImageDraw.Draw(im)
    w, th, gap = 0.70 * h, 0.21 * h, 0.13 * h   # letter width, stroke, space between
    x0 = cx - (3 * w + 2 * gap) / 2
    y0 = cy - h / 2
    rx, ry = (w - th) / 2, (h - th) / 4         # the S's two half rings, middle of the stroke
    for k in range(2):
        mx = x0 + k * (w + gap) + w / 2
        up, lo = y0 + th / 2 + ry, y0 + h - th / 2 - ry
        a = [(mx + rx * math.cos(math.radians(t)), up + ry * math.sin(math.radians(t))) for t in range(-25, -271, -3)]
        b = [(mx + rx * math.cos(math.radians(t)), lo + ry * math.sin(math.radians(t))) for t in range(-87, 156, 3)]
        stroke(d, a + b, th)
    x = x0 + 2 * (w + gap)
    s = 0.25 * h                                # a slanted stroke's width along the line of type
    d.polygon([(x, y0), (x + s, y0), (x + w, y0 + h), (x + w - s, y0 + h)], fill=(255, 255, 255, 255))
    d.polygon([(x + w - s, y0), (x + w, y0), (x + s, y0 + h), (x, y0 + h)], fill=(255, 255, 255, 255))


def save(im, density, name, n):
    p = os.path.join(OUT, 'mipmap-' + density)
    os.makedirs(p, exist_ok=True)
    im.resize((n, n), Image.LANCZOS).save(os.path.join(p, name), optimize=True)


for density, n in SIZES.items():
    big = n * SS
    whole = picture(big)
    letters(whole, big * 0.5, big * 0.29, big * 0.33)
    save(whole, density, 'icon.png', n)
    # adaptive: 108 units for every 48, and only the middle circle of 66 is sure to show
    n2 = n * 108 // 48
    big = n2 * SS // 2
    save(picture(big), density, 'plain_back.png', n2)
    fore = Image.new('RGBA', (big, big), (255, 255, 255, 0))
    letters(fore, big * 0.5, big * 0.41, big * 0.19)
    save(fore, density, 'plain_fore.png', n2)
p = os.path.join(OUT, 'mipmap-anydpi-v26')
os.makedirs(p, exist_ok=True)
with open(os.path.join(p, 'icon.xml'), 'w', newline='\n') as f:
    f.write('<?xml version="1.0" encoding="utf-8"?>\n'
            '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
            '    <background android:drawable="@mipmap/plain_back" />\n'
            '    <foreground android:drawable="@mipmap/plain_fore" />\n'
            '</adaptive-icon>\n')
print('icons in', os.path.normpath(OUT))
