"""Stops the build on links in a written plugin that the game's own plugins never have:
  - an item's sound or inventory art written empty (a zero FormID) instead of left out;
  - a package's target or place that is a reference of this plugin and not persistent;
  - a package's target or place that is a reference of Skyrim.esm not listed in VANILLA_OK: left over from the package
    ours was copied from.
Usage: python check_plugin_links.py <plugin> [<plugin> ...]   exit 1 on any of them, or on a plugin it could not read
"""
import struct
import sys
import zlib

ITEMS = {"BOOK", "MISC", "WEAP", "ARMO", "AMMO", "ALCH", "INGR", "KEYM", "SLGM", "SCRL", "APPA"}
LINKS = {"YNAM": "pick-up sound", "ZNAM": "put-down sound"}
VANILLA_OK = {0x0162A4}   # RiverwoodMapMarker: Steady Hands' walk home


def records(b, at, end):
    while at < end:
        sig, size = b[at:at + 4], struct.unpack_from("<I", b, at + 4)[0]
        if sig == b"GRUP":
            yield from records(b, at + 24, at + size)
            at += size
            continue
        flags, form = struct.unpack_from("<II", b, at + 8)
        body = b[at + 24:at + 24 + size]
        yield sig.decode("latin1"), form, flags, zlib.decompress(body[4:]) if flags & 0x40000 else body
        at += 24 + size


def subrecords(d):
    at, big = 0, None
    while at < len(d):
        sig, size = d[at:at + 4].decode("latin1"), struct.unpack_from("<H", d, at + 4)[0]
        at += 6
        if sig == "XXXX":
            big = struct.unpack_from("<I", d, at)[0]
            at += size
            continue
        if big is not None:
            size, big = big, None
        yield sig, d[at:at + size]
        at += size


def check(path):
    b = open(path, "rb").read()
    recs = list(records(b, 0, len(b)))
    if not recs or recs[0][0] != "TES4" or len(recs) < 2:
        return ["read no records"], ""
    masters = [x[:-1].decode("latin1") for s, x in subrecords(recs[0][3]) if s == "MAST"]
    refs = {form: flags for sig, form, flags, _ in recs if sig in ("REFR", "ACHR")}
    bad, items, targets = [], 0, 0
    for sig, form, _, d in recs:
        if sig not in ITEMS and sig != "PACK":
            continue
        subs = list(subrecords(d))
        name = next((x[:-1].decode("latin1") for s, x in subs if s == "EDID"), "")
        who = f"{sig} {form:08X} {name}"
        if sig in ITEMS:
            items += 1
            links = {**LINKS, "INAM": "inventory art"} if sig == "BOOK" else LINKS
            bad += [f"{who}: an empty {links[s]}" for s, x in subs if s in links and x == bytes(4)]
            continue
        for s, x in subs:
            if s not in ("PTDA", "PLDT"):
                continue
            kind, ref = struct.unpack_from("<iI", x)
            if kind != 0:   # 0: a reference; the others name a base, an alias, a cell ...
                continue
            targets += 1
            what = "target" if s == "PTDA" else "place"
            own = ref >> 24
            if ref in refs:
                if not refs[ref] & 0x400:
                    bad.append(f"{who}: its {what} {ref:08X} is not persistent")
            elif own >= len(masters):
                bad.append(f"{who}: its {what} {ref:08X} is not in the plugin")
            elif masters[own] == "Skyrim.esm" and ref not in VANILLA_OK and ref != 0x14:
                bad.append(f"{who}: its {what} is Skyrim.esm's {ref:06X}, left over from the package it copies")
    return bad, f"{items} items, {targets} package targets and places"


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: check_plugin_links.py <plugin> ...")
    failed = False
    for path in sys.argv[1:]:
        bad, read = check(path)
        failed |= bool(bad)
        print(f"plugin links: {path.replace(chr(92), '/').rsplit('/', 1)[-1]}: " + (f"{len(bad)} BAD" if bad else f"ok ({read})"))
        for line in bad:
            print("   " + line)
    sys.exit(1 if failed else 0)
