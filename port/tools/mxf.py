#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Read SSX Tricky's Xbox rider models (.mxf in char/mdlxbx.big) and export
them to OBJ (docs/custom-riders.md).

The layout follows the open-source SSX-Library by GlitcherOG
(FileHandlers/Models/SSXTricky/TrickyXboxMXF.cs, commit 2284c86): credit to it.

  file header (12 B): version[4], u16 models, u16 0x0C, u32 data offset
  model header (0x18C B) at 0x0C + i*0x18C: name[16], u32 offset (from the
    data offset), u32 size, then offsets inside the model's blob: bones +0x18,
    materials +0x20, IK +0x28, morphs +0x2C, weights +0x30, strips +0x34,
    vertices +0x3C, shadow +0x40, edges +0x44; counts (u16) from +0x172:
    unk1, unk2, bones, morphs, materials, IK, weights, strips, unk3,
    vertices, file id, shadow, edges
  material 32 B: 5 texture names of 4 chars, 3 floats
  bone 0x54 B: name[16], i16 parent file, i16 parent, i16 ?, i16 id, pos[3], rot[3], rot2[3], 6 floats
  strip group 16 B: u32 index list offset, u16 indices, u16 materials[5]
  vertex 0x40 B: pos[3] f, normal[3] f, tangent[3] f (each + a float), uv[2], u32, u32 weight index
  (the vertex block is stored twice; faces use the first)

  python port/tools/mxf.py list  --disc <iso> [--model eddie_head]
  python port/tools/mxf.py obj   --disc <iso> --model eddie_head --out <dir>
      one OBJ per mesh (<mesh>.obj, faces grouped by material texture name)
  python port/tools/mxf.py setpos --disc <iso> --model eddie_head --objs <dir> --out <file.mxf>
      the model with new vertex positions from <dir>/<mesh>.obj (edited exports:
      same vertex count and order); normals are recomputed, all else is kept
  python port/tools/mxf.py pack  --disc <iso> --mxf <file.mxf> [...] --out <folder>
      <folder>/data/char/mdlxbx.big with those models replaced (by file name),
      for the game's XBOX_RIDER_FILES=<folder> (port/src/riderfiles.c)
"""
import argparse, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hdtex_index as H  # noqa: E402  (disc reader, RefPack)

HDR = 0x18C


def big_bytes(disc):
    for p, rd in H.disc_files(disc):
        if p.lower() == 'char/mdlxbx.big':
            return rd()
    raise FileNotFoundError('char/mdlxbx.big')


def big_entries(d):
    """[(name, offset, size)] of a C0FB archive."""
    n = struct.unpack_from('>H', d, 4)[0]; q = 6; out = []
    for _ in range(n):
        off = int.from_bytes(d[q:q + 3], 'big'); size = int.from_bytes(d[q + 3:q + 6], 'big'); q += 6
        e = d.index(b'\0', q); out.append((d[q:e].decode('latin1'), off, size)); q = e + 1
    return out


def refpack_store(d):
    """A RefPack (10FB) stream of literal blocks only: valid for the game's decoder, not smaller."""
    n = len(d)
    o = bytearray(b'\x10\xfb' + n.to_bytes(3, 'big')) if n < (1 << 24) else bytearray(b'\x90\xfb' + n.to_bytes(4, 'big'))
    i = 0
    while n - i >= 4:
        k = min(112, (n - i) & ~3)
        o.append(0xE0 + (k - 4) // 4); o += d[i:i + k]; i += k
    o.append(0xFC + (n - i)); o += d[i:]
    return bytes(o)


def pack_big(d, repl, align=128):
    """C0FB archive d with entries replaced: repl = {base name without .mxf: uncompressed bytes}."""
    ents = big_entries(d)
    datas = []
    for nm, off, size in ents:
        b = os.path.basename(nm)[:-4]
        datas.append(refpack_store(repl[b]) if b in repl else d[off:off + size])
    names = b''.join(nm.encode('latin1') + b'\0' for nm, _, _ in ents)
    hlen = 6 + 6 * len(ents) + len(names)
    o = max((hlen + align - 1) // align * align, ents[0][1])
    offs = []
    for b in datas:
        offs.append(o); o = (o + len(b) + align - 1) // align * align
    assert o < (1 << 24), 'archive past 16 MB: 3-byte offsets'
    out = bytearray(offs[-1] + len(datas[-1]))
    hdr = bytearray(b'\xc0\xfb' + struct.pack('>HH', hlen - 4, len(ents)))
    for (nm, _, _), oo, b in zip(ents, offs, datas):
        hdr += oo.to_bytes(3, 'big') + len(b).to_bytes(3, 'big') + nm.encode('latin1') + b'\0'
    out[:len(hdr)] = hdr
    for oo, b in zip(offs, datas):
        out[oo:oo + len(b)] = b
    return bytes(out)


def read_obj_positions(path):
    return [tuple(float(x) for x in l.split()[1:4]) for l in open(path) if l.startswith('v ')]


def mdl_files(disc):
    """(name, bytes) of every .mxf in char/mdlxbx.big."""
    for p, rd in H.disc_files(disc):
        if p.lower() != 'char/mdlxbx.big':
            continue
        d = rd()
        n = struct.unpack_from('>H', d, 4)[0]; q = 6
        for _ in range(n):
            off = int.from_bytes(d[q:q + 3], 'big'); size = int.from_bytes(d[q + 3:q + 6], 'big'); q += 6
            e = d.index(b'\0', q); nm = d[q:e].decode('latin1'); q = e + 1
            blob = d[off:off + size]
            yield os.path.basename(nm)[:-4], (H.refpack(blob) if len(blob) > 2 and blob[1] == 0xFB else blob)


def cstr(b):
    return b.split(b'\0', 1)[0].decode('latin1')


def parse(d):
    """List of meshes: dict(name, verts[(pos, nrm, uv, widx)], strips[(indices, mats)], materials, bones)."""
    nmod, = struct.unpack_from('<H', d, 4)
    base, = struct.unpack_from('<I', d, 8)
    out = []
    for i in range(nmod):
        h = 0x0C + i * HDR
        name = cstr(d[h:h + 16])
        moff, msize = struct.unpack_from('<II', d, h + 0x10)
        o = dict(zip(('bones', 'bones2', 'mats', 'bones3', 'ik', 'morph', 'weight', 'strip', 'unk0', 'vert', 'shadow', 'edge'),
                     struct.unpack_from('<12I', d, h + 0x18)))
        c = dict(zip(('unk1', 'unk2', 'bones', 'morphs', 'mats', 'ik', 'weights', 'strips', 'unk3', 'verts', 'fileid', 'shadow', 'edges'),
                     struct.unpack_from('<13h', d, h + 0x172)))
        b = d[base + moff: base + moff + msize]
        mats = []
        for k in range(c['mats']):
            p = o['mats'] + k * 32
            names = [b[p + 4 * j:p + 4 * j + 4] for j in range(5)]
            mats.append([n.decode('latin1') if n[0] not in (0, 0x20) else '' for n in names])
        bones = []
        for k in range(c['bones']):
            p = o['bones'] + k * 0x54
            bones.append((cstr(b[p:p + 16]),) + struct.unpack_from('<4h3f', b, p + 16))
        verts = []
        for k in range(c['verts']):
            p = o['vert'] + k * 0x40
            pos = struct.unpack_from('<3f', b, p)
            nrm = struct.unpack_from('<3f', b, p + 0x10)
            uv = struct.unpack_from('<2f', b, p + 0x30)
            widx, = struct.unpack_from('<I', b, p + 0x3C)
            verts.append((pos, nrm, uv, widx))
        strips = []
        for k in range(c['strips']):
            p = o['strip'] + k * 16
            ioff, nidx = struct.unpack_from('<IH', b, p)
            m = struct.unpack_from('<5H', b, p + 6)
            strips.append((list(struct.unpack_from('<%dH' % nidx, b, ioff)), m))
        out.append(dict(name=name, verts=verts, strips=strips, mats=mats, bones=bones, counts=c, offs=o,
                        blob_at=base + moff, blob_size=msize, header_at=h))
    return out


def tris(strip):
    """Triangles of one strip, alternating winding; degenerate ones dropped."""
    for k in range(2, len(strip)):
        a, b2, c = strip[k - 2], strip[k - 1], strip[k]
        if a == b2 or b2 == c or a == c:
            continue
        yield (a, b2, c) if k % 2 == 0 else (b2, a, c)


def write_obj(m, path):
    with open(path, 'w') as f:
        f.write('# %s: %d vertices, %d strips\n' % (m['name'], len(m['verts']), len(m['strips'])))
        for pos, nrm, uv, w in m['verts']:
            f.write('v %.6f %.6f %.6f\n' % pos)
        for pos, nrm, uv, w in m['verts']:
            f.write('vt %.6f %.6f\n' % (uv[0], 1 - uv[1]))
        for pos, nrm, uv, w in m['verts']:
            f.write('vn %.6f %.6f %.6f\n' % nrm)
        for idx, mats in m['strips']:
            tex = m['mats'][mats[0]][0] if mats[0] < len(m['mats']) else '?'
            f.write('usemtl %s\n' % (tex or 'none'))
            for t in tris(idx):
                f.write('f %s\n' % ' '.join('%d/%d/%d' % (v + 1, v + 1, v + 1) for v in t))


def patch_positions(d, mesh, positions):
    """d (bytes of an .mxf) with mesh's vertex positions replaced, in both
    vertex copies, and its normals recomputed from its strips (area-weighted).
    Topology, UVs, weights and morphs stay. Returns new bytes, same size."""
    import numpy as np
    out = bytearray(d)
    for m in parse(d):
        if m['name'] != mesh:
            continue
        n = len(m['verts'])
        assert len(positions) == n, (mesh, len(positions), n)
        if not n:
            return bytes(out)
        P = np.asarray(positions, np.float64)
        N = np.zeros_like(P)
        for idx, _ in m['strips']:
            for a, b, c in tris(idx):
                fn = np.cross(P[b] - P[a], P[c] - P[a])
                N[a] += fn; N[b] += fn; N[c] += fn
        old = np.asarray([v[1] for v in m['verts']], np.float64)
        ln = np.linalg.norm(N, axis=1)
        N = np.where(ln[:, None] > 1e-9, N / np.maximum(ln, 1e-9)[:, None], old)
        # keep the file's facing convention: flip if most normals point the other way
        if (np.einsum('ij,ij->i', N, old) < 0).mean() > 0.5:
            N = -N
        base = m['blob_at'] + m['offs']['vert']
        for copy in (0, 1):
            for k in range(n):
                q = base + (copy * n + k) * 0x40
                struct.pack_into('<3f', out, q, *P[k])
                struct.pack_into('<3f', out, q + 0x10, *N[k])
        return bytes(out)
    raise KeyError(mesh)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('cmd', choices=('list', 'obj', 'setpos', 'pack'))
    ap.add_argument('--disc', required=True)
    ap.add_argument('--model', help='e.g. eddie_head')
    ap.add_argument('--out')
    ap.add_argument('--objs', help='setpos: folder of <mesh>.obj')
    ap.add_argument('--mxf', nargs='+', help='pack: replacement models (<model>.mxf)')
    a = ap.parse_args()
    if a.cmd == 'pack':
        repl = {os.path.basename(f)[:-4]: open(f, 'rb').read() for f in a.mxf}
        d = big_bytes(a.disc)
        known = {os.path.basename(nm)[:-4] for nm, _, _ in big_entries(d)}
        for b in repl:
            if b not in known:
                sys.exit('%s: not a model in char/mdlxbx.big' % b)
        dst = os.path.join(a.out, 'data', 'char', 'mdlxbx.big')
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst, 'wb').write(pack_big(d, repl))
        print('%s: %d model(s) replaced; XBOX_RIDER_FILES=%s' % (dst, len(repl), os.path.abspath(a.out)))
        return
    for nm, d in mdl_files(a.disc):
        if a.model and nm != a.model:
            continue
        ms = parse(d)
        if a.cmd == 'list':
            print(nm)
            for m in ms:
                c = m['counts']
                texs = sorted({t for mt in m['mats'] for t in mt if t})
                print('  %-16s verts %5d strips %3d mats %2d bones %2d morphs %2d weights %3d  tex %s'
                      % (m['name'], c['verts'], c['strips'], c['mats'], c['bones'], c['morphs'], c['weights'], ' '.join(texs)))
        elif a.cmd == 'setpos':
            for m in ms:
                f = os.path.join(a.objs, m['name'] + '.obj')
                if m["verts"] and os.path.exists(f):
                    pos = read_obj_positions(f)
                    if len(pos) != len(m['verts']):
                        sys.exit('%s: %d vertices, the model has %d (keep the order and count)' % (f, len(pos), len(m['verts'])))
                    d = patch_positions(d, m['name'], pos)
                    print('  %s: %d vertices' % (m['name'], len(pos)))
            open(a.out, 'wb').write(d)
            print('%s.mxf -> %s' % (nm, a.out))
        else:
            os.makedirs(a.out, exist_ok=True)
            for m in ms:
                write_obj(m, os.path.join(a.out, m['name'] + '.obj'))
            print('%s: %d meshes to %s' % (nm, len(ms), a.out))


if __name__ == '__main__':
    main()
