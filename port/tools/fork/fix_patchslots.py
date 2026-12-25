#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Fork pass: the terrain's patch -> tessellation-slot table on the host, past 10,000 patches.

BoardMesh_DrawAttachedPatches (sub_000F8F10) keeps, for each patch of the
course (index = (patch - [r+0x9CC0]) / 720, the patch's place in the .xbd), the
tessellation-cache slot it sits in: a table of 10,000 u32 at r+0x64 (r the
renderer), cleared in sub_000F78E0. A course past 10,000 patches writes past
it into r+0x9CA4 (slot count), r+0x9CA8 (index buffer base), r+0x9CC0 (patch
array base) and crashes (docs/re/notes/engine-limits.md, "Past 10,000
patches"). The four places that touch it (every `x4 + 0x64` access in the
file was checked) go to a host table of 65,536 instead, while the switch is
on (port/src/patchslots.c, XBOX_PATCH_SLOTS=1); off, the title's own lines run:

    0x000F7976 (sub_000F78E0)  rep stosd clearing it  -> the host table is cleared too
    0x000F9000 (sub_000F8F10)  eax = [esi + edi*4 + 0x64]   -> ot_patch_slot_get(edi)
    0x000F9036                 [edx + eax*4 + 0x64] = 0     -> ot_patch_slot_set(eax, 0)
    0x000F9041                 [eax + edi*4 + 0x64] = esi   -> ot_patch_slot_set(edi, esi)

The values are guest slot pointers that only this code reads. Past 65,536 the
get answers 0 and the set is dropped (logged once): that patch is tessellated
again each time it is drawn instead of cached, never a write out of bounds.

    fix_patchslots.py GEN_DIR [--dry-run]
Idempotent. Stops if the code at any site changed shape.
"""
import glob, io, os, sys

TAG = "/* fork_patchslots */"
NL = "\n"
F_CLEAR = "void sub_000F78E0(void)" + NL + "{" + NL
F_DRAW = "void sub_000F8F10(void)" + NL + "{" + NL

CLEAR_OLD = ("    edi = esi + 0x64;" + NL +
             "    ecx = 0x2710;" + NL +
             "    eax = 0; /* xor self */" + NL +
             "    { uint32_t _i; for (_i = 0; _i < ecx; _i++) MEM32(edi + _i*4) = eax; }" + NL +
             "    edi += ecx * 4; ecx = 0; /* rep stosd */" + NL)
CLEAR_NEW = CLEAR_OLD + ("    if (g_fix_patchslots) ot_patch_slots_clear(); " + TAG +
                         " /* the host table too (the title's stays cleared, unused) */" + NL)

GET_OLD = ("    edi = edx;" + NL +
           "    eax = MEM32(esi + edi * 4 + 0x64);" + NL)
GET_NEW = ("    edi = edx;" + NL +
           "    eax = g_fix_patchslots ? ot_patch_slot_get(edi) : MEM32(esi + edi * 4 + 0x64); " + TAG + NL)

CLR1_OLD = ("    RECOMP_LOC(0x000F9036);" + NL +
            "    edx = MEM32(ebp + -8);" + NL +
            "    MEM32(edx + eax * 4 + 0x64) = 0;" + NL)
CLR1_NEW = ("    RECOMP_LOC(0x000F9036);" + NL +
            "    edx = MEM32(ebp + -8);" + NL +
            "    if (g_fix_patchslots) ot_patch_slot_set(eax, 0); else MEM32(edx + eax * 4 + 0x64) = 0; " + TAG + NL)

SET_OLD = ("    RECOMP_LOC(0x000F9041);" + NL +
           "    MEM32(esi + 4) = edi;" + NL +
           "    eax = MEM32(ebp + -8);" + NL +
           "    MEM32(eax + edi * 4 + 0x64) = esi;" + NL)
SET_NEW = ("    RECOMP_LOC(0x000F9041);" + NL +
           "    MEM32(esi + 4) = edi;" + NL +
           "    eax = MEM32(ebp + -8);" + NL +
           "    if (g_fix_patchslots) ot_patch_slot_set(edi, esi); else MEM32(eax + edi * 4 + 0x64) = esi; " + TAG + NL)

DECL = ("extern int g_fix_patchslots; " + TAG + NL +
        "extern uint32_t ot_patch_slot_get(uint32_t i); " + TAG + NL +
        "extern void ot_patch_slot_set(uint32_t i, uint32_t slot); " + TAG + NL +
        "extern void ot_patch_slots_clear(void); " + TAG + NL)

SITES = ((F_CLEAR, CLEAR_OLD, CLEAR_NEW, "0x000F7976"),
         (F_DRAW, GET_OLD, GET_NEW, "0x000F9000"),
         (F_DRAW, CLR1_OLD, CLR1_NEW, "0x000F9036"),
         (F_DRAW, SET_OLD, SET_NEW, "0x000F9041"))


def func_span(src, func):
    f0 = src.index(func)
    f1 = src.find(NL + "void sub_", f0 + len(func))
    return f0, (f1 if f1 >= 0 else len(src))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        sys.exit(__doc__)
    gen, dry = args[0], "--dry-run" in sys.argv
    total = done = 0
    for path in sorted(glob.glob(os.path.join(gen, "recomp_*.c"))):
        src = io.open(path, encoding="utf-8", newline="").read()
        if F_CLEAR not in src and F_DRAW not in src:
            continue
        if not (F_CLEAR in src and F_DRAW in src):
            sys.exit("fix_patchslots: %s: sub_000F78E0 and sub_000F8F10 not in the same file" % path)
        have = [new in src for _, _, new, _ in SITES]
        if all(have):
            done += 1
            print("%s: already done" % os.path.basename(path))
            continue
        if any(have):
            sys.exit("fix_patchslots: %s: some sites done, not all" % path)
        new_src = src
        for func, old, new, label in SITES:
            f0, f1 = func_span(new_src, func)
            body = new_src[f0:f1]
            if body.count(old) != 1:
                sys.exit("fix_patchslots: %s: the code at %s changed shape (%d matches in its function)"
                         % (path, label, body.count(old)))
            new_src = new_src[:f0] + body.replace(old, new) + new_src[f1:]
        if DECL not in new_src:
            first = new_src.index(NL + "void sub_")
            new_src = new_src[:first + 1] + DECL + new_src[first + 1:]
        total += 1
        print("%s: the patch slot table (0x000F7976, 0x000F9000, 0x000F9036, 0x000F9041) on the host"
              " behind XBOX_PATCH_SLOTS" % os.path.basename(path))
        if not dry:
            io.open(path, "w", encoding="utf-8", newline="").write(new_src)
    if total + done != 1:
        # SSX has exactly one file holding both: recomp_0006.c.
        sys.exit("fix_patchslots: expected 1 file, found %d" % (total + done))
    print("fix_patchslots: %d file%s" % (total + done, " (dry run)" if dry else ""))


if __name__ == "__main__":
    main()
