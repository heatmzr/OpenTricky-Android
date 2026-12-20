#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Export the full-screen menu pictures from your own disc, with their HD keys.

For drawing wide versions of them (docs/WIDE-MENUS.md). Reads the disc with
hdtex_index.py's reader, decodes every texture of the chosen banks and writes:
  <bank>_<index>_<w>x<h>_<format>.png   the texture as stored (square: the game
                                        stretches it to the 4:3 screen)
  <bank>_<index>_4x3.png                the same, at the shape it is shown
  index.tsv                             file, bank, index, size, format, and the
                                        key(s) an hdtex_index.txt line needs
                                        (linear, then swizzled for uncompressed
                                        textures: the game may hold either)

usage:
  python port/tools/menu_art_export.py --disc <iso or extracted folder> --out <folder>
         [--bank textures/fe_1.xsh --bank ...]
Default banks: textures/fe_1.xsh, load.xsh, splash.xsh, loading.xsh. Needs numpy and
Pillow. The pictures come from your disc: keep them for your own use.
"""
import argparse, os, sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hdtex_index as hx  # noqa: E402

DEFAULT_BANKS = ['textures/fe_1.xsh', 'textures/load.xsh', 'textures/splash.xsh', 'textures/loading.xsh']


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--disc', required=True, help='your disc image (.iso) or its extracted folder')
    ap.add_argument('--out', required=True, help='folder for the PNGs and index.tsv')
    ap.add_argument('--bank', action='append', help='bank path on the disc (default: the menu banks)')
    a = ap.parse_args()
    want = [b.lower() for b in (a.bank or DEFAULT_BANKS)]
    os.makedirs(a.out, exist_ok=True)
    rows, found = [], set()
    for bank, d in hx.banks(a.disc):
        low = bank.lower().replace('\\', '/')
        match = next((w for w in want if low == w or low.endswith('/' + w)), None)
        if not match:
            continue
        found.add(match)
        stem = os.path.splitext(os.path.basename(low))[0]
        for i, off, fmt, w, h in hx.entries(d):
            img = hx.decode(d, off, fmt, w, h)
            if img is None:
                print('%s #%d: format %02X not decoded, skipped' % (bank, i, fmt))
                continue
            name = '%s_%03d_%dx%d_%02X.png' % (stem, i, w, h, fmt)
            im = Image.fromarray(img.copy()).convert('RGBA')
            im.save(os.path.join(a.out, name))
            im.resize((h * 4 // 3, h), Image.LANCZOS).save(os.path.join(a.out, '%s_%03d_4x3.png' % (stem, i)))
            keys = ' '.join('%016x' % hx.fnv64(k) for k in hx.level0(d, off, fmt, w, h))
            rows.append('%s\t%s\t%d\t%dx%d\t%02X\t%s' % (name, stem, i, w, h, fmt, keys))
    with open(os.path.join(a.out, 'index.tsv'), 'w', encoding='utf-8') as f:
        f.write('file\tbank\tindex\tsize\tformat\tkeys (linear [swizzled])\n')
        f.write('\n'.join(rows) + '\n')
    for w in want:
        if w not in found:
            print('not on the disc: %s' % w)
    print('%d textures written to %s' % (len(rows), a.out))
    return 0 if rows else 1


if __name__ == '__main__':
    sys.exit(main())
