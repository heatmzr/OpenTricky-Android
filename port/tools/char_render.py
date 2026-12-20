# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Render a rider head (OBJ meshes from mxf.py + its textures) with Blender
as a Python module (bpy), for checking designs and head meshes outside the
game (docs/characters/PLAN.md).

  python char_render.py --objs <dir with Face3000.obj ...> --tex head=<png> [--tex helm=<png> ...]
         --out <png> [--views front,left,threequarter] [--size 512]
         [--cam <json: list of {"name", "matrix" (4x4 world camera), "lens_mm", "sensor_mm"}>]

Meshes used: Face3000, Head3000, Eyes3000, Goggles23000 (when present). Each
mesh's material is the texture its OBJ names (usemtl head/helm/boot/...);
textures not given are drawn grey. Views are around the head's own centre.
"""
import argparse, json, math, os, sys

import bpy
from mathutils import Matrix, Vector

MESHES = ('Face3000', 'Head3000', 'Eyes3000', 'Goggles23000')


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.light = 'FLAT'
    sc.display.shading.color_type = 'TEXTURE'
    sc.render.film_transparent = False
    sc.world = bpy.data.worlds.new('w')
    return sc


def material(name, path):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes.get('Principled BSDF')
    if path and os.path.exists(path):
        t = nt.nodes.new('ShaderNodeTexImage')
        t.image = bpy.data.images.load(path)
        nt.links.new(t.outputs['Color'], bsdf.inputs['Base Color'])
    return m


def load(objs, tex):
    mats = {}
    out = []
    for n in MESHES:
        p = os.path.join(objs, n + '.obj')
        if not os.path.exists(p):
            continue
        bpy.ops.wm.obj_import(filepath=p, forward_axis='Y', up_axis='Z')
        o = bpy.context.selected_objects[0]
        o.name = n
        for i, slot in enumerate(o.material_slots):
            key = slot.material.name.split('.')[0] if slot.material else 'none'
            if key not in mats:
                mats[key] = material(key, tex.get(key))
            o.material_slots[i].material = mats[key]
        out.append(o)
    return out


def bounds(objs):
    lo = Vector((1e9,) * 3); hi = Vector((-1e9,) * 3)
    for o in objs:
        for v in o.data.vertices:
            w = o.matrix_world @ v.co
            lo = Vector(map(min, lo, w)); hi = Vector(map(max, hi, w))
    return lo, hi


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument('--objs', required=True)
    ap.add_argument('--tex', action='append', default=[])
    ap.add_argument('--out', required=True)
    ap.add_argument('--views', default='front,threequarter,left')
    ap.add_argument('--size', type=int, default=512)
    ap.add_argument('--cam')
    a = ap.parse_args(argv)
    tex = {k: os.path.abspath(v) for k, v in (t.split('=', 1) for t in a.tex)}
    a.out = os.path.abspath(a.out)
    sc = reset()
    objs = load(a.objs, tex)
    lo, hi = bounds(objs)
    c = (lo + hi) / 2
    r = max(hi - lo) * 0.75
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    sc.collection.objects.link(cam)
    sc.camera = cam
    sc.render.resolution_x = sc.render.resolution_y = a.size
    print('bounds', tuple(round(x, 3) for x in lo), tuple(round(x, 3) for x in hi))
    shots = []
    if a.cam:
        for v in json.load(open(a.cam)):
            shots.append((v['name'], Matrix(v['matrix']), v.get('lens_mm', 50), v.get('sensor_mm', 36)))
    else:
        for name in a.views.split(','):
            az = {'front': 0, 'threequarter': 35, 'left': 90, 'right': -90, 'back': 180}[name]
            # the rider faces -Y in these files (checked on Mac's head); camera on that side
            d = Vector((math.sin(math.radians(az)), -math.cos(math.radians(az)), 0.0))
            pos = c + d * r * 4
            rot = (c - pos).to_track_quat('-Z', 'Y').to_matrix().to_4x4()
            shots.append((name, Matrix.Translation(pos) @ rot, 85, 36))
    base, ext = os.path.splitext(a.out)
    for name, m, lens, sensor in shots:
        cam.matrix_world = m
        cam.data.lens = lens
        cam.data.sensor_width = sensor
        sc.render.filepath = '%s_%s%s' % (base, name, ext or '.png')
        bpy.ops.render.render(write_still=True)
        print('wrote', sc.render.filepath)


if __name__ == '__main__':
    main()
