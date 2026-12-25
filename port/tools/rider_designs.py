#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Custom riders: export a rider's textures from your disc, edit them, install
them as designs (docs/custom-riders.md, nv2a_designs.c).

The game draws a PNG from the designs folder instead of a texture when the
PNG is named by that texture's key (FNV-1a 64 of its level-0 bytes, the HD
packs' key). This tool finds the keys from the disc by rider and outfit name,
so nothing has to be played with export on first.

Each rider texture bank of char/texxbx.big holds three pictures:
  0  the colour picture (512x512 suits, 256x256 the rest): the one to edit
  1  its bump map (blue-purple): left alone
  2  a 128x128 colour picture for the far model: made from your edit
     (its own picture times the colour change of yours), unless you edit it
Boards (bord) hold 0 = colour, 1 = its far copy.

  python port/tools/rider_designs.py list --disc <iso>
  python port/tools/rider_designs.py export --disc <iso> --rider eddie --outfit 1 --out build/characters/eddie1
      writes <part>.png (head, helm = hair, suit, boot, bord) to edit, plus
      .orig/ and parts.json (keys); --outfit 0 = head and hair only
  python port/tools/rider_designs.py recolour --from build/characters/eddie1 --part suit --hue 120 [--sat 1.0] [--val 1.0]
      edits <part>.png in place: hue turned by degrees, saturation and value scaled
  python port/tools/rider_designs.py install --from build/characters/eddie1 --designs <designs folder>
      every part whose PNG differs from the original goes to the designs
      folder as <key>_<w>x<h>.png (its far copy too); --all installs all
  python port/tools/rider_designs.py uninstall --from build/characters/eddie1 --designs <designs folder>

The designs folder: "designs" beside SSX Tricky.exe on Windows,
Android/data/<package>/files/designs on Quest, phone and TV.
Needs numpy and Pillow. Your exports come from your own disc: keep them to
yourself.
"""
import argparse, colorsys, json, os, re, shutil, sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hdtex_index as H  # noqa: E402  (the disc reader)

BANK = re.compile(r'char/texxbx\.big:data/char/([a-z]+?)(\d*)_(suit|boot|head|helm|bord)\.xsh$')


def rider_banks(disc):
    for b, d in H.banks(disc):
        m = BANK.search(b)
        if m:
            yield m.group(1), int(m.group(2) or 0), m.group(3), b, d


def cmd_list(a):
    found = {}
    for r, n, part, b, d in rider_banks(a.disc):
        found.setdefault(r, {}).setdefault(part, set()).add(n)
    for r in sorted(found):
        p = found[r]
        print('%-8s outfits %s, boards %s' % (r, ','.join(map(str, sorted(p.get('suit', [])))),
                                              ','.join(map(str, sorted(p.get('bord', []))))))


def pic(d, off, fmt, w, h):
    a = H.decode(d, off, fmt, w, h)
    return None if a is None else np.ascontiguousarray(a)


def cmd_export(a):
    os.makedirs(os.path.join(a.out, '.orig'), exist_ok=True)
    parts = {}
    for r, n, part, b, d in rider_banks(a.disc):
        if r != a.rider:
            continue
        if part == 'bord':
            if n != (a.board or a.outfit):
                continue
        elif part in ('suit', 'boot') and (a.outfit == 0 or n != a.outfit):
            continue
        es = list(H.entries(d))
        if not es:
            continue
        main = es[0]
        far = es[-1] if len(es) >= 2 and es[-1][3] < main[3] else None
        name = part
        ent = {'bank': b}
        for role, e in (('main', main), ('far', far)):
            if e is None:
                continue
            i, off, fmt, w, h = e
            img = pic(d, off, fmt, w, h)
            keys = H.level0(d, off, fmt, w, h)
            if img is None or not keys:
                continue
            ent[role] = {'index': i, 'w': w, 'h': h, 'keys': ['%016x' % H.fnv64(k) for k in keys]}
            fn = name + ('' if role == 'main' else '_far') + '.png'
            Image.fromarray(img).save(os.path.join(a.out, '.orig', fn))
            if role == 'main' or not os.path.exists(os.path.join(a.out, fn)):
                if not os.path.exists(os.path.join(a.out, fn)):
                    Image.fromarray(img).save(os.path.join(a.out, fn))
        parts[name] = ent
    if not parts:
        sys.exit('no textures for rider %r outfit %d (see: list)' % (a.rider, a.outfit))
    with open(os.path.join(a.out, 'parts.json'), 'w') as f:
        json.dump({'rider': a.rider, 'outfit': a.outfit, 'parts': parts}, f, indent=1)
    # the far copies are made from the edits: keep only the main pictures to edit
    for p in parts:
        far = os.path.join(a.out, p + '_far.png')
        if os.path.exists(far) and same(far, os.path.join(a.out, '.orig', p + '_far.png')):
            os.remove(far)
    print('%s: %s' % (a.out, ', '.join(sorted(parts))))


def load(p):
    return np.asarray(Image.open(p).convert('RGBA'), np.uint8)


def same(p, q):
    x, y = load(p), load(q)
    return x.shape == y.shape and np.array_equal(x, y)


def cmd_recolour(a):
    p = os.path.join(a.src, a.part + '.png')
    img = load(p).astype(np.float32) / 255
    rgb = img[..., :3]
    mx, mn = rgb.max(-1), rgb.min(-1)
    # HSV, vectorised
    v = mx
    s = np.where(mx > 0, (mx - mn) / np.maximum(mx, 1e-6), 0)
    d = np.maximum(mx - mn, 1e-6)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    h = np.where(mx == r, (g - b) / d % 6, np.where(mx == g, (b - r) / d + 2, (r - g) / d + 4)) / 6
    h = (h + a.hue / 360.0) % 1
    s = np.clip(s * a.sat, 0, 1)
    v = np.clip(v * a.val, 0, 1)
    i = np.floor(h * 6).astype(int) % 6
    f = h * 6 - np.floor(h * 6)
    pp, q, t = v * (1 - s), v * (1 - s * f), v * (1 - s * (1 - f))
    out = np.choose(i[..., None].repeat(3, -1),
                    [np.stack(c, -1) for c in ((v, t, pp), (q, v, pp), (pp, v, t), (pp, q, v), (t, pp, v), (v, pp, q))])
    img[..., :3] = out
    Image.fromarray((img * 255 + 0.5).astype(np.uint8)).save(p)
    print('%s: hue %+g, saturation x%g, value x%g' % (p, a.hue, a.sat, a.val))


def fit(img, like):
    """img at the size of like (an edit may be larger than the original)."""
    if img.shape[:2] == like.shape[:2]:
        return img
    return np.asarray(Image.fromarray(img).resize((like.shape[1], like.shape[0]), Image.BOX), np.uint8)


def far_from(edit, orig_main, orig_far, whole=False):
    """The far copy: its own picture times the colour change of the edit, texel
    by texel, or (whole: a head, whose far picture has another layout) the
    change of the average colour."""
    fh, fw = orig_far.shape[:2]
    if whole:
        e, o = edit[..., :3].reshape(-1, 3).astype(np.float32), orig_main[..., :3].reshape(-1, 3).astype(np.float32)
        out = orig_far.astype(np.float32)
        out[..., :3] = np.clip(out[..., :3] * ((e.mean(0) + 4) / (o.mean(0) + 4)), 0, 255)
        return (out + 0.5).astype(np.uint8)
    small = lambda x: np.asarray(Image.fromarray(x).resize((fw, fh), Image.BOX), np.float32)
    e, o, f = small(edit), small(orig_main), orig_far.astype(np.float32)
    ratio = (e[..., :3] + 4) / (o[..., :3] + 4)
    out = f.copy()
    out[..., :3] = np.clip(f[..., :3] * ratio, 0, 255)
    return (out + 0.5).astype(np.uint8)


def targets(a):
    with open(os.path.join(a.src, 'parts.json')) as f:
        meta = json.load(f)
    for part, ent in meta['parts'].items():
        main = os.path.join(a.src, part + '.png')
        orig = os.path.join(a.src, '.orig', part + '.png')
        if 'main' not in ent or not os.path.exists(main):
            continue
        changed = not same(main, orig)
        yield part, ent, main, orig, changed


def cmd_install(a):
    os.makedirs(a.designs, exist_ok=True)
    n = 0
    for part, ent, main, orig, changed in targets(a):
        if not changed and not a.all:
            continue
        edit = load(main)
        for k in ent['main']['keys']:
            Image.fromarray(edit).save(os.path.join(a.designs, '%s_%dx%d.png' % (k, ent['main']['w'], ent['main']['h'])))
            n += 1
        if 'far' in ent:
            mine = os.path.join(a.src, part + '_far.png')
            ofar = load(os.path.join(a.src, '.orig', part + '_far.png'))
            far = load(mine) if os.path.exists(mine) else far_from(fit(edit, load(orig)), load(orig), ofar, whole=part == 'head')
            for k in ent['far']['keys']:
                Image.fromarray(far).save(os.path.join(a.designs, '%s_%dx%d.png' % (k, ent['far']['w'], ent['far']['h'])))
                n += 1
        print('installed', part)
    print('%d file(s) in %s' % (n, a.designs))


def cmd_uninstall(a):
    n = 0
    for part, ent, main, orig, changed in targets(a):
        for role in ('main', 'far'):
            for k in ent.get(role, {}).get('keys', []):
                p = os.path.join(a.designs, '%s_%dx%d.png' % (k, ent[role]['w'], ent[role]['h']))
                if os.path.exists(p):
                    os.remove(p)
                    n += 1
    print('%d file(s) removed from %s' % (n, a.designs))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('list'); p.add_argument('--disc', required=True); p.set_defaults(fn=cmd_list)
    p = sub.add_parser('export'); p.add_argument('--disc', required=True); p.add_argument('--rider', required=True)
    p.add_argument('--outfit', type=int, default=1); p.add_argument('--board', type=int, default=0)
    p.add_argument('--out', required=True); p.set_defaults(fn=cmd_export)
    p = sub.add_parser('recolour'); p.add_argument('--from', dest='src', required=True)
    p.add_argument('--part', required=True); p.add_argument('--hue', type=float, default=0)
    p.add_argument('--sat', type=float, default=1); p.add_argument('--val', type=float, default=1)
    p.set_defaults(fn=cmd_recolour)
    for nm, fn in (('install', cmd_install), ('uninstall', cmd_uninstall)):
        p = sub.add_parser(nm); p.add_argument('--from', dest='src', required=True)
        p.add_argument('--designs', required=True); p.add_argument('--all', action='store_true')
        p.set_defaults(fn=fn)
    a = ap.parse_args()
    a.fn(a)


if __name__ == '__main__':
    main()
