#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Fork pass: twice the draw items per frame, behind XBOX_DRAW_POOL=1 (port/src/drawpool.c).

The renderer's draw items (docs/re/notes/engine-limits.md): 0x60 records in two
frame buffers allocated together at 0x104C00 (0x4FB00 = 2 x 1,700 x 0x60) and
split at 0x104CA0 (+0x27D80), and 0xE0 constant blocks in an array of 4 sets x
1,700 at r+0x1A790, indexed (set * 0x6A4 + slot) * 0xE0 by the mesh-part queue
(0x1013D0, set [r+0x196010]) and the Grid-record queue (0x1017E0, set
[r+0x196008]). With the switch on, the same blocks are 2 sets x 3,400 and the
record buffers 3,400 each; off, the title's own expressions run (the else):

    0x00104C04 / 0x00104C1F (sub_00104C00)  0x4FB00 alloc and fill -> ot_drawpool_rec_bytes()
    0x00104CA0.. (sub_00104CA0)              second buffer +0x27D80  -> + half of it
    0x0010141F (sub_001013D0)               block offset            -> ot_drawpool_off(set, slot)
    0x001017E0.. (sub_001017E0)              block offset            -> ot_drawpool_off(set, slot)

The block array's init loop (0x10502F) walks all 6,800 blocks either way.

Always on, separately: 0x0FE657 (sub_000FE640) gives course vertex block k its
own data (ot_vblock_base) instead of block 0's, so a course can pass 65,536
vertices in several blocks. Retail courses have one block: unchanged.

    fix_drawpool.py GEN_DIR [--dry-run]
Idempotent. Stops if the code at any site changed shape.
"""
import glob, io, os, sys

TAG = "/* fork_drawpool */"
NL = "\n"
F_ALLOC = "void sub_00104C00(void)" + NL + "{" + NL
F_INIT = "void sub_00104CA0(void)" + NL + "{" + NL
F_PART = "void sub_001013D0(void)" + NL + "{" + NL
F_GRID = "void sub_001017E0(void)" + NL + "{" + NL
F_VB = "void sub_000FE640(void)" + NL + "{" + NL

ALLOC_OLD = "    PUSH32(esp, 0x4FB00);" + NL
ALLOC_NEW = "    PUSH32(esp, ot_drawpool_on() ? ot_drawpool_rec_bytes() : 0x4FB00); " + TAG + NL

SPLIT_OLD = "    edx = edx + 0x27D80;" + NL
SPLIT_NEW = "    edx = edx + (ot_drawpool_on() ? ot_drawpool_rec_bytes() / 2u : 0x27D80); " + TAG + NL

PART_OLD = ("    eax = MEM32(ebx + 0x196010);" + NL +
            "    eax = (uint32_t)eax * (uint32_t)0x6A4;" + NL +
            "    eax = eax + ecx;" + NL +
            "    eax = (uint32_t)eax * (uint32_t)0xE0;" + NL)
PART_NEW = ("    eax = MEM32(ebx + 0x196010);" + NL +
            "    if (ot_drawpool_on()) eax = ot_drawpool_off(eax, ecx); else { " + TAG + NL +
            "    eax = (uint32_t)eax * (uint32_t)0x6A4;" + NL +
            "    eax = eax + ecx;" + NL +
            "    eax = (uint32_t)eax * (uint32_t)0xE0;" + NL +
            "    } " + TAG + NL)

GRID_OLD = ("    esi = MEM32(ebx + 0x1A788);" + NL +
            "    ecx = (uint32_t)ecx * (uint32_t)0x6A4;" + NL +
            "    ecx = ecx + esi;" + NL +
            "    ecx = (uint32_t)ecx * (uint32_t)0xE0;" + NL)
GRID_NEW = ("    esi = MEM32(ebx + 0x1A788);" + NL +
            "    if (ot_drawpool_on()) ecx = ot_drawpool_off(ecx, esi); else { " + TAG + NL +
            "    ecx = (uint32_t)ecx * (uint32_t)0x6A4;" + NL +
            "    ecx = ecx + esi;" + NL +
            "    ecx = (uint32_t)ecx * (uint32_t)0xE0;" + NL +
            "    } " + TAG + NL)

VB_OLD = ("    eax = MEM32(esi + 0x58);" + NL +
          "    eax = eax + 0xC;" + NL)
VB_NEW = ("    eax = ot_vblock_base(MEM32(esi + 0x58), ebx); " + TAG + " /* block ebx, not always block 0 */" + NL +
          "    eax = eax + 0xC;" + NL)

# 0x0FE64C / 0x0FE695: snapshot each model's block before the loop, match on it (courses with
# more than one block only; one block keeps the live compare)
SNAP_OLD = "    ebx = 0; /* xor self */" + NL
SNAP_NEW = SNAP_OLD + "    ot_vblock_snap(esi); " + TAG + NL
MATCH_OLD = "    if (CMP_NE(MEM32(ecx + 0x10), ebx)) goto loc_000FE69E; /* jne: not equal / not zero */" + NL
MATCH_NEW = "    if (!ot_vblock_match(esi, eax, ebx, MEM32(ecx + 0x10))) goto loc_000FE69E; " + TAG + NL

DECL = ("extern int ot_drawpool_on(void); " + TAG + NL +
        "extern uint32_t ot_drawpool_off(uint32_t set, uint32_t slot); " + TAG + NL +
        "extern uint32_t ot_drawpool_rec_bytes(void); " + TAG + NL +
        "extern uint32_t ot_vblock_base(uint32_t first, uint32_t k); " + TAG + NL +
        "extern unsigned ot_drawpool_items(void); " + TAG + NL +
        "extern void ot_vblock_snap(uint32_t file); " + TAG + NL +
        "extern int ot_vblock_match(uint32_t file, uint32_t i, uint32_t k, uint32_t live); " + TAG + NL)

# (function, old, new, expected count in the function, label)
# 0x104C40 stamps each record's draw function (0x1A2AB8) into 0xD48 = 2 x 1,700 records;
# with the pool on there are 2 x 3,400, and the unstamped half called garbage (ICALL-MISS).
STAMP_OLD = "    ecx = 0xD48;" + NL
STAMP_NEW = "    ecx = ot_drawpool_on() ? 2u * ot_drawpool_items() : 0xD48; " + TAG + NL
SITES = ((F_ALLOC, ALLOC_OLD, ALLOC_NEW, 2, "0x00104C04/0x00104C1F"),
         (F_ALLOC, STAMP_OLD, STAMP_NEW, 1, "0x00104C38 record stamp"),
         (F_INIT, SPLIT_OLD, SPLIT_NEW, 1, "0x00104CA0 split"),
         (F_PART, PART_OLD, PART_NEW, 1, "0x0010141F"),
         (F_GRID, GRID_OLD, GRID_NEW, 1, "0x001017E0 block"),
         (F_VB, VB_OLD, VB_NEW, 1, "0x000FE657 vertex block"),
         (F_VB, SNAP_OLD, SNAP_NEW, 1, "0x000FE64D model snapshot"),
         (F_VB, MATCH_OLD, MATCH_NEW, 1, "0x000FE695 model block match"))


def func_span(src, func):
    f0 = src.index(func)
    f1 = src.find(NL + "void sub_", f0 + len(func))
    return f0, (f1 if f1 >= 0 else len(src))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        sys.exit(__doc__)
    gen, dry = args[0], "--dry-run" in sys.argv
    funcs = set(f for f, _, _, _, _ in SITES)
    total = done = 0
    for path in sorted(glob.glob(os.path.join(gen, "recomp_*.c"))):
        src = io.open(path, encoding="utf-8", newline="").read()
        here = [f for f in funcs if f in src]
        if not here:
            continue
        if len(here) != len(funcs):
            sys.exit("fix_drawpool: %s: the functions are not in one file" % path)
        new_src, changed = src, 0
        for func, old, new, n, label in SITES:
            f0, f1 = func_span(new_src, func)
            body = new_src[f0:f1]
            if body.count(new) == n:
                continue
            if body.count(old) != n:
                sys.exit("fix_drawpool: %s: the code at %s changed shape (%d matches in its function, want %d)"
                         % (path, label, body.count(old), n))
            new_src = new_src[:f0] + body.replace(old, new) + new_src[f1:]
            changed += 1
        first = new_src.index(NL + "void sub_")
        for line in DECL.splitlines(True):
            if line not in new_src[:first + 1]:
                new_src = new_src[:first + 1] + line + new_src[first + 1:]
                first += len(line)
                changed += 1
        if not changed:
            done += 1
            print("%s: already done" % os.path.basename(path))
            continue
        total += 1
        print("%s: draw item records and blocks (0x104C00, 0x104CA0, 0x1013D0, 0x1017E0) behind XBOX_DRAW_POOL"
              % os.path.basename(path))
        if not dry:
            io.open(path, "w", encoding="utf-8", newline="").write(new_src)
    if total + done != 1:
        sys.exit("fix_drawpool: expected 1 file, found %d" % (total + done))
    print("fix_drawpool: %d file%s" % (total + done, " (dry run)" if dry else ""))


if __name__ == "__main__":
    main()
