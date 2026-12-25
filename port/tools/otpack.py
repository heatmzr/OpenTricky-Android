#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""Store a file compressed (losslessly) in chunks, for random-access reads by
port/src/ot_pack.c -- the Android TV build's audio (data/audio/*.big).

    otpack.py pack   IN OUT [--chunk 65536] [--lzma]   write OUT in the OTPK format
    otpack.py unpack IN OUT                   the original back
    otpack.py verify PACKED ORIGINAL          every byte the same?

Each chunk is raw deflate (level 9), or stored as is when deflate would not
make it smaller. Format: see ot_pack.h. Measured on the disc's audio, 64 KiB
chunks: speech.big -43%, music.big -17%, jukebox.big -17% (about 300 MB).
Every pack is checked against its original before it is kept.

--lzma: OTPK2, each chunk raw LZMA1 (preset 9e, lc 3 lp 0 pb 2), read by
port/src/ot_lzma.c. Smaller (256 KiB chunks: speech.big about -48%, music
-22%, jukebox -20%), but slower to unpack than deflate: about 6 MB/s of
music on a laptop core, so a chunk costs tens of milliseconds on a weak
device. Bigger chunks find the music's repeats (4 MiB: music -32%) at the
cost of a longer pause per chunk.
"""
import lzma, os, struct, sys, zlib

MAGIC = b"OTPK1\0\0\0"
LZ = {"lc": 3, "lp": 0, "pb": 2}
MAGIC2 = b"OTPK2" + bytes([(LZ["pb"] * 5 + LZ["lp"]) * 9 + LZ["lc"]]) + b"\0\0"


def _lzma_filters(chunk):
    return [dict(LZ, id=lzma.FILTER_LZMA1, preset=9 | lzma.PRESET_EXTREME, dict_size=max(chunk, 4096))]


def pack(src, dst, chunk=65536, use_lzma=False):
    size = os.path.getsize(src)
    n = (size + chunk - 1) // chunk
    head = len(MAGIC) + 16 + 8 * (n + 1)
    offs, pos = [], head
    tmp = dst + ".part"
    with open(src, "rb") as f, open(tmp, "wb") as o:
        o.write(b"\0" * head)
        for _ in range(n):
            raw = f.read(chunk)
            if use_lzma:
                z = lzma.compress(raw, format=lzma.FORMAT_RAW, filters=_lzma_filters(chunk))
            else:
                c = zlib.compressobj(9, zlib.DEFLATED, -15)
                z = c.compress(raw) + c.flush()
            data = z if len(z) < len(raw) else raw
            offs.append(pos)
            o.write(data)
            pos += len(data)
        offs.append(pos)
        o.seek(0)
        o.write((MAGIC2 if use_lzma else MAGIC) + struct.pack("<QII", size, chunk, n) + struct.pack("<%dQ" % (n + 1), *offs))
    if not verify(tmp, src, quiet=True):
        os.remove(tmp)
        sys.exit("otpack: %s did not read back the same: nothing written" % dst)
    os.replace(tmp, dst)
    print("%s: %d -> %d bytes (%.1f%% smaller), %d chunks of %d" %
          (os.path.basename(src), size, pos, 100.0 * (1 - pos / size) if size else 0, n, chunk))


def chunks(path):
    with open(path, "rb") as f:
        h = f.read(len(MAGIC) + 16)
        if h[:8] not in (MAGIC, MAGIC2):
            raise ValueError("not an OTPK file")
        size, chunk, n = struct.unpack("<QII", h[8:])
        lz = h[:8] == MAGIC2
        offs = struct.unpack("<%dQ" % (n + 1), f.read(8 * (n + 1)))
        for i in range(n):
            plain = chunk if i + 1 < n else size - chunk * (n - 1)
            f.seek(offs[i])
            data = f.read(offs[i + 1] - offs[i])
            if len(data) == plain:
                yield data
            elif lz:
                out = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=_lzma_filters(chunk)).decompress(data, plain)
                if len(out) != plain:
                    raise ValueError("short LZMA chunk %d" % i)
                yield out
            else:
                yield zlib.decompress(data, -15)


def unpack(src, dst):
    with open(dst, "wb") as o:
        for c in chunks(src):
            o.write(c)


def verify(packed, original, quiet=False):
    ok = True
    with open(original, "rb") as f:
        for c in chunks(packed):
            if f.read(len(c)) != c:
                ok = False
                break
        if ok and f.read(1):
            ok = False
    if not quiet:
        print("%s: %s" % (packed, "same" if ok else "DIFFERENT"))
    return ok


def main(a):
    if len(a) >= 3 and a[0] == "pack":
        chunk = int(a[a.index("--chunk") + 1]) if "--chunk" in a else 65536
        pack(a[1], a[2], chunk, "--lzma" in a)
    elif len(a) == 3 and a[0] == "unpack":
        unpack(a[1], a[2])
    elif len(a) == 3 and a[0] == "verify":
        sys.exit(0 if verify(a[1], a[2]) else 1)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
