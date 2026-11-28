"""The worldspace gate (2026-11-23): no worldspace record in the hall's plugin carries an offset table (OFST).

A worldspace's OFST lists where each of its exterior cells sits in the file that holds the record. The hall's plugin overrides
Tamriel for the outside doors' persistent cell and has no exterior cells, so any OFST in it is a copy of another plugin's table
(beta.1 carried Dragonborn.esm's: 26 offsets onto unrelated bytes of ours). A reader that seeks cells through it, as Community
Shaders 1.8's water cache does at data load, never finished: the game never reached the main menu. Read from the bytes as
written, after the NPC merge, by a parser of its own (not Mutagen, which wrote the table).
    python wrld_check.py <plugin.esp>
Exit 0: every worldspace record read, none with an offset table. 1: one has one, or the file could not be read to its end."""
import struct, sys, zlib


def subrecords(d):
    o, big = 0, None
    while o + 6 <= len(d):
        t, n = d[o:o+4], struct.unpack("<H", d[o+4:o+6])[0]
        if t == b"XXXX":
            big = struct.unpack("<I", d[o+6:o+10])[0]; o += 10; continue
        if big is not None: n, big = big, None
        yield t, d[o+6:o+6+n]
        o += 6 + n


def main(path):
    b = open(path, "rb").read()
    if b[:4] != b"TES4": sys.exit(f"wrld_check: {path} is not a plugin")
    off, groups, worlds, bad = 24 + struct.unpack("<I", b[4:8])[0], 0, 0, []

    def walk(o, end):
        nonlocal worlds
        while o < end:
            sig, size = b[o:o+4], struct.unpack("<I", b[o+4:o+8])[0]
            if sig == b"GRUP":
                if size < 24 or o + size > end: sys.exit(f"wrld_check: a group at {o} runs past its parent: the file cannot be read")
                walk(o + 24, o + size); o += size; continue
            if o + 24 + size > end: sys.exit(f"wrld_check: a record at {o} runs past its group: the file cannot be read")
            if sig == b"WRLD":
                flags, fid = struct.unpack("<II", b[o+8:o+16])
                d = b[o+24:o+24+size]
                if flags & 0x40000: d = zlib.decompress(d[4:])
                worlds += 1
                for t, v in subrecords(d):
                    if t == b"OFST" and v:
                        bad.append(f"{fid:08X}: OFST of {len(v) // 4} entries, {sum(1 for x in struct.unpack(f'<{len(v) // 4}I', v[:len(v) // 4 * 4]) if x)} not zero")
            o += 24 + size

    while off < len(b):
        if b[off:off+4] != b"GRUP": sys.exit(f"wrld_check: {path}: no group at {off}: the file cannot be read")
        size = struct.unpack("<I", b[off+4:off+8])[0]
        if size < 24 or off + size > len(b): sys.exit(f"wrld_check: {path}: the group at {off} runs past the file's end")
        if b[off+8:off+12] == b"WRLD": walk(off + 24, off + size)
        groups += 1; off += size
    if not groups: sys.exit(f"wrld_check: {path}: no groups read")
    print(f"wrld_check: {path}: {groups} top-level groups, {worlds} worldspace record(s), {len(bad)} with an offset table")
    for x in bad: print("  OFST", x)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
