#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A trimmed copy of your own SSX Tricky (USA) disc for a device with little
storage (the Android TV build, docs/android-tv/): the "game" folder, without
the DVD extras' videos.

    trim_game.py "path/to/SSX Tricky (USA).iso" out/game [--keep-intro] [--keep-trickbook] [--no-pack]

Every file is copied as it is, except these videos, which become a stub of
their first ~1 second (the same EA MPC format: the header, the first video
and sound chunks, a corrected sound-chunk count and the end mark). Opened
from the Extras menu they play that second and end, back to the menu:

    the Extras menu's videos (the strings beside each other in default.xbe):
      evolve, charactr, tracks, tricks, music, audio  (making-of features)
      cv_<rider>                                     (rider videos)
      nbapromo, sled2pr                              (trailers)
    ssxintro   the intro movie at start and in the attract loop (kept with
               --keep-intro)

The Trick Book's rider pictures (video/tb/tb_<rider>.big, EA "C0FB" archives
of 30 .xss pictures, ~16 MB each) keep every entry, but all of a rider's
entries point at that rider's smallest picture: one still picture for every
trick, ~190 MB less in all (kept as they are with --keep-trickbook).

The three big sound archives (data/audio/speech.big, music.big, jukebox.big)
are then stored packed (port/tools/otpack.py: 64 KB deflate chunks, read
back byte for byte by port/src/ot_pack.c in a build with OT_PACKED_FILES),
~300 MB less; --no-pack keeps them as they are.

Kept: everything a race or menu loads -- the EA logo (eabig), the rider
ranking videos (rr_*), the jumbotron and
course videos (*.xss), all sound (music, jukebox, speech), models and
textures. Nothing here is a texture pack: none is copied.
"""
import os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import extract_iso as X  # noqa: E402  (port/tools/extract_iso.py: the disc reader)
import otpack  # noqa: E402  (port/tools/otpack.py: the packed sound archives)

EXTRAS = {"evolve.mpc", "charactr.mpc", "tracks.mpc", "tricks.mpc", "music.mpc",
          "audio.mpc", "nbapromo.mpc", "sled2pr.mpc"}
INTRO = "ssxintro.mpc"
PACKED = (("data", "audio", "speech.big"), ("data", "audio", "music.big"),
          ("data", "audio", "jukebox.big"))
STUB_VIDEO_CHUNKS = 30          # ~1 s of video (and the sound chunks between)


def is_stubbed(parts, keep_intro):
    if len(parts) != 3 or parts[0].lower() != "data" or parts[1].lower() != "video":
        return False
    n = parts[2].lower()
    return n in EXTRAS or (n.startswith("cv_") and n.endswith(".mpc")) or (n == INTRO and not keep_intro)


def is_packed(path):
    try:
        with open(path, "rb") as f:
            return f.read(len(otpack.MAGIC)) == otpack.MAGIC
    except OSError:
        return False


def is_trickbook(parts):
    return (len(parts) == 4 and parts[0].lower() == "data" and parts[1].lower() == "video"
            and parts[2].lower() == "tb" and parts[3].lower().startswith("tb_")
            and parts[3].lower().endswith(".big"))


def one_picture_c0fb(data):
    """A C0FB archive (be16 magic 0xC0FB, be16 header size, be16 count, then
    per entry be24 offset, be24 size, name NUL) with every entry pointing at
    the smallest one's data: same names and header, one picture of data."""
    if data[:2] != b"\xc0\xfb":
        return None
    hl, cnt = struct.unpack(">HH", data[2:6])
    p, ents = 6, []
    for _ in range(cnt):
        off = int.from_bytes(data[p:p + 3], "big")
        size = int.from_bytes(data[p + 3:p + 6], "big")
        end = data.index(b"\0", p + 6)
        ents.append((p, off, size))
        p = end + 1
    first = min(off for _, off, _ in ents)
    _, src, size = min(ents, key=lambda e: e[2])
    out = bytearray(data[:first])
    for at, _, _ in ents:
        out[at:at + 6] = first.to_bytes(3, "big") + size.to_bytes(3, "big")
    out += data[src:src + size]
    return bytes(out)


def samples_kept(buf):
    """Sum of the SCDl chunks' sample counts (their first 4 bytes)."""
    off, n = 0, 0
    while off + 8 <= len(buf):
        size = struct.unpack_from("<I", buf, off + 4)[0]
        if buf[off:off + 4] == b"SCDl":
            n += struct.unpack_from("<I", buf, off + 8)[0]
        off += max(size, 8)
    return n


def set_sample_count(buf, n):
    """The SCHl header's "PT" tag 0x85 (samples in the stream): the player
    waits out that many, so it must match what is kept, or the picture
    freezes for the original length."""
    i = buf.find(b"SCHl")
    if i < 0 or buf[i + 8:i + 10] != b"PT":
        return
    end = i + struct.unpack_from("<I", buf, i + 4)[0]
    p = i + 12
    while p < end:
        tag = buf[p]
        p += 1
        if tag in (0xFC, 0xFD, 0xFE):   # sub-header marks, no length
            continue
        if tag == 0xFF:
            break
        ln = buf[p]
        p += 1
        if tag == 0x85:
            buf[p:p + ln] = n.to_bytes(ln, "big")
            return
        p += ln


def stub_mpc(data):
    """First STUB_VIDEO_CHUNKS MPCh chunks, the SCxl sound chunks among them,
    SCCl patched to the SCDl count kept, then SCEl."""
    out, off, video, sounds, sccl_at = bytearray(), 0, 0, 0, -1
    while off + 8 <= len(data):
        tag = data[off:off + 4]
        size = struct.unpack_from("<I", data, off + 4)[0]
        if size < 8 or off + size > len(data):
            raise ValueError("bad chunk at %d" % off)
        if tag == b"SCEl":
            break
        if tag == b"MPCh":
            if video == STUB_VIDEO_CHUNKS:
                break
            video += 1
        elif tag == b"SCDl":
            sounds += 1
        elif tag == b"SCCl":
            sccl_at = len(out)
        out += data[off:off + size]
        off += size
    if sccl_at >= 0:
        struct.pack_into("<I", out, sccl_at + 8, sounds)
    set_sample_count(out, samples_kept(out))
    out += b"SCEl" + struct.pack("<I", 8)
    return bytes(out)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    keep_intro = "--keep-intro" in sys.argv
    keep_tb = "--keep-trickbook" in sys.argv
    pack = "--no-pack" not in sys.argv
    if len(args) != 2:
        sys.exit(__doc__)
    iso, out = args
    with open(iso, "rb") as f:
        base = X.find_partition(f)
        if base is None:
            sys.exit("%s: not an Xbox disc image" % iso)
        f.seek(base + 32 * X.SECTOR + len(X.MAGIC))
        root = struct.unpack("<II", f.read(8))
        files, todo = [], [((), root)]
        while todo:
            parts, (sector, size) = todo.pop()
            for name, (start, length, is_dir) in sorted(X.read_dir(f, base, sector, size, True).items()):
                if is_dir:
                    todo.append((parts + (name,), (start, length)))
                else:
                    files.append((parts + (name,), start, length))
        if not any(p == ("default.xbe",) for p, _, _ in files):
            sys.exit("%s: default.xbe not found -- is this SSX Tricky (USA) for Xbox?" % iso)
        before = after = 0
        for parts, start, length in files:
            dst = os.path.join(out, *parts)
            before += length
            if is_stubbed(parts, keep_intro):
                f.seek(base + start * X.SECTOR)
                head = f.read(min(length, 8 << 20))
                stub = stub_mpc(head)
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                with open(dst, "wb") as g:
                    g.write(stub)
                after += len(stub)
                print("   stub  %-26s %8.1f MB -> %5d KB" % ("/".join(parts), length / 1e6, len(stub) >> 10), flush=True)
            elif is_trickbook(parts) and not keep_tb:
                f.seek(base + start * X.SECTOR)
                small = one_picture_c0fb(f.read(length))
                if small is None:
                    sys.exit("%s: not a C0FB archive" % "/".join(parts))
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                with open(dst, "wb") as g:
                    g.write(small)
                after += len(small)
                print("   still %-26s %8.1f MB -> %5d KB" % ("/".join(parts), length / 1e6, len(small) >> 10), flush=True)
            elif pack and parts in PACKED and is_packed(dst):
                after += os.path.getsize(dst)          # packed on an earlier run
            else:
                if not (os.path.isfile(dst) and os.path.getsize(dst) == length):
                    X.copy_file(f, iso, base, start, length, dst)
                after += length
        if pack:
            for parts in PACKED:
                dst = os.path.join(out, *parts)
                if os.path.isfile(dst) and not is_packed(dst):
                    was = os.path.getsize(dst)
                    otpack.pack(dst, dst + ".otpk")     # checked before it is kept
                    os.replace(dst + ".otpk", dst)
                    after -= was - os.path.getsize(dst)
        print("   %d files: %.1f MB -> %.1f MB" % (len(files), before / 1e6, after / 1e6))


if __name__ == "__main__":
    main()
