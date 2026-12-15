"""The 4K texture pack (build.sh --hall-4k): every texture the release ships that has a larger source, at that source's own size,
made by the same code and grades as the shipped set (make_materials.py's spec_set, built_set and board_colour, make_neck.py,
make_dressed.py, make_wainscot.py, board_textures.py), so it is the same look with more detail. A map whose source is no larger
than what ships is left out: the release's own stays in use. Our own art (the crest, paintings, banners, wear decals, windows, moss,
the Guild Board's atlas and notices, the leader board's paper, the guild card) is made at the size it ships and has no larger version.

    python make_4k_pack.py <sources> <shipped: .../textures/AdventurersGuild> <out: <pack>/textures/AdventurersGuild> [commit=<sha>] [heroes=<dir>]
    python make_4k_pack.py --stale <pack> <shipped: .../textures/AdventurersGuild>
    python make_4k_pack.py --check <pack>/textures/AdventurersGuild <shipped>   [commit=<sha>]  (the check alone, on a pack made)
The pack's record, <pack>/docs/Adventurers Guild/Hall 4K.json, names each texture it holds and the shipped file it was checked
against (md5). --stale compares that record with a build's textures (another site's hall, or a newer build, before a deploy):
exit 1, naming them, if any of the shipped files it stands in for has changed; exit 2 if the pack has no record.

<sources> holds two texture trees, laid out as the game's textures folder:
  ult/  Vanilla Remastered (Ultimate) (Nexus 138164): the Architecture and Clutter archives' BSAs, unpacked
  tnn/  The New Normal (Nexus 140662), "Everything All In One" 4.0.3
Only the files make_materials.py names are needed (a missing one is named, with the archive it comes from). heroes=<dir> holds
vanilla's whkings.dds and whkings_n.dds (Skyrim - Textures), which the Heroes plaque is made from.

A map whose shipped version was made from another source is left out (OTHER_SOURCE, with where it came from): a larger map from
these sources would be a different texture, not a larger one.

The check, on every map made (exit 1 if one fails): the release ships a texture of that name; the pack's is a whole power of two
larger on both sides; and shrunk to the shipped size (normals renormalised) it matches the shipped one, two ways:
  shift  the mean difference per channel, signed, at most 0.008: the grade did not move. (A drifted grade moved it 0.015-0.03;
         BC7 leaves up to 0.0025, and the shipped 2K were made with means that sat up to 0.0045 off, make_materials' grade: the
         plaster, 0.0060)
  noise  the mean of the differences' size, at most 0.03: the same picture. (BC7 alone leaves up to 0.02 on a busy normal map;
         a normal from another source is 0.035-0.08)"""
import hashlib, json, os, shutil, struct, subprocess, sys, tempfile
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_materials as mm

SHIFT, NOISE = 0.008, 0.03
OTHER_SOURCE = {   # shipped maps made from another source than SPEC/BUILT name, which has nothing larger
    "Hall2/AGH2HHColumn_n.dds": "Vanilla Remastered - The New Normal Edition (Nexus 153879), its 1K",
    "Hall2/AGH2HHCapital_n.dds": "Vanilla Remastered - The New Normal Edition (Nexus 153879), its 1K",
    "Hall2/AGH2XMetal_n.dds": "not The New Normal's nor Vanilla Remastered's own (vanilla's, upscaled: make_hall_textures.py)",
}
RECORD = os.path.join("docs", "Adventurers Guild", "Hall 4K.json")


def md5(p):
    with open(p, "rb") as f: return hashlib.md5(f.read()).hexdigest()


def stale(pack, shipped):
    rp = os.path.join(pack, RECORD)
    if not os.path.exists(rp): print(f"4K UNCHECKED: {pack} has no record ({RECORD}): made before build.sh --hall-4k"); sys.exit(2)
    rec = json.load(open(rp, encoding="utf-8"))
    bad = [rel for rel, m in rec["shipped"].items() if not os.path.exists(os.path.join(shipped, rel)) or md5(os.path.join(shipped, rel)) != m]
    if bad: print(f"4K STALE: {len(bad)} of the {len(rec['shipped'])} textures the pack stands in for changed since it was made ({rec.get('commit', '?')[:7]}):", *bad, sep="\n  "); sys.exit(1)
    print(f"4K CURRENT: the pack ({rec.get('commit', '?')[:7]}) matches all {len(rec['shipped'])} textures it stands in for")


def dims(p):
    """(width, height) from a DDS header"""
    with open(p, "rb") as f: b = f.read(20)
    h, w = struct.unpack("<II", b[12:20]); return w, h


def main():
    if sys.argv[1] == "--stale": stale(*sys.argv[2:4]); return
    if sys.argv[1] == "--check": check(sys.argv[2], sys.argv[3], tempfile.mkdtemp(prefix="ag4k_"), dict(a.split("=", 1) for a in sys.argv[4:] if "=" in a)); return
    src, shipped, out = sys.argv[1:4]; opt = dict(a.split("=", 1) for a in sys.argv[4:] if "=" in a)
    ult, tnn = os.path.join(src, "ult"), os.path.join(src, "tnn")
    H2, OUT2 = os.path.join(shipped, "Hall2"), os.path.join(out, "Hall2")
    if os.path.isdir(out): shutil.rmtree(out)
    os.makedirs(OUT2); work = tempfile.mkdtemp(prefix="ag4k_")
    need = [os.path.join(ult, r[1] + s) for r in mm.SPEC + mm.BUILT for s in (".dds", "_n.dds")] + [os.path.join(ult, r[1] + ".dds") for r in mm.BOARD]
    need += [os.path.join(ult, r[5] + ".dds") for r in mm.BUILT if r[5]]
    missing = sorted({p for p in need if not os.path.exists(p)})
    if missing:
        print("4K MISSING SOURCES (Vanilla Remastered's Architecture and Clutter BSAs, unpacked into ult/):", *missing, sep="\n  "); sys.exit(1)
    h = lambda p: dims(p)[1]
    keep = lambda n: "Hall2/" + n + ".dds" not in OTHER_SOURCE
    for k, why in OTHER_SOURCE.items(): print(f"left out {k}: the shipped one is from {why}", flush=True)
    fresh = lambda: (shutil.rmtree(work, ignore_errors=True), os.makedirs(work, exist_ok=True))

    # ---- the hall's shell (SPEC) and built-in pieces (BUILT): each map at its source's size, where that is larger than what ships
    for row in mm.SPEC:
        name, s = row[0], row[1]
        size = h(os.path.join(ult, s + ".dds")); size = size if size > h(os.path.join(H2, name + ".dds")) else None
        nsize = None
        if row[3] is not None and keep(name + "_n"):
            tp = os.path.join(tnn, s + "_n.dds"); tp = tp if os.path.exists(tp) else os.path.join(ult, s + "_n.dds")
            nsize = h(tp) if h(tp) > h(os.path.join(H2, name + "_n.dds")) else None
        if size or nsize:
            mm.spec_set(row, ult, tnn, OUT2, work, size, nsize); print("made", name, size or "-", nsize or "-", flush=True); fresh()
    for row in mm.BUILT:
        name, s = row[0], row[1]
        size = h(os.path.join(ult, s + ".dds")); size = size if size > h(os.path.join(H2, name + ".dds")) else None
        nsize = h(os.path.join(tnn, s + "_n.dds")); nsize = nsize if nsize > h(os.path.join(H2, name + "_n.dds")) and keep(name + "_n") else None
        if size or nsize:
            mm.built_set(row, ult, tnn, OUT2, work, size, nsize); print("made", name, size or "-", nsize or "-", flush=True); fresh()

    # ---- made from those: the gable necks (the plaited trim and the carving), the basement's dressed stone (the blocks), the
    # tavern's panelling (the bar's colour; its normal has no larger source)
    py = lambda *a: subprocess.run([sys.executable, *a], check=True, capture_output=True, text=True)
    have = lambda *n: all(os.path.exists(os.path.join(OUT2, x + ".dds")) for x in n)
    if have("AGH2XWRTrim", "AGH2XWRTrim_n", "AGH2XCarving", "AGH2XCarving_n"):
        k = h(os.path.join(OUT2, "AGH2XWRTrim.dds")) // h(os.path.join(H2, "AGH2XWRTrim.dds"))
        py(os.path.join(HERE, "make_neck.py"), OUT2, OUT2, f"scale={k}"); print("made AGH2XNeck at", k, "x", flush=True)
    if have("AGH2Blocks", "AGH2Blocks_n"):
        py(os.path.join(HERE, "make_dressed.py"), OUT2, OUT2); print("made AGH2Dressed", flush=True)
    if have("AGH2Bar"):
        t = os.path.join(work, "bar"); os.makedirs(t)
        shutil.copy(os.path.join(OUT2, "AGH2Bar.dds"), t)
        w_, h_ = dims(os.path.join(OUT2, "AGH2Bar.dds"))   # (make_wainscot crops both maps by the colour's size: the shipped normal stretched to it)
        subprocess.run([mm.TEXCONV, "-nologo", "-y", "-w", str(w_), "-h", str(h_), "-f", "BC7_UNORM", "-m", "1", "-o", t, os.path.join(H2, "AGH2Bar_n.dds")], check=True, capture_output=True)
        py(os.path.join(HERE, "make_wainscot.py"), t, t)
        for n in ("AGH2Wainscot", "AGH2WainscotFrame"): shutil.copy(os.path.join(t, n + ".dds"), OUT2)
        print("made AGH2Wainscot, AGH2WainscotFrame", flush=True); fresh()

    # ---- the Guild Board's planks: the hall's floorboards in the board's grade (make_materials --board, board_textures.py)
    b = os.path.join(work, "board"); bo = os.path.join(work, "board_out"); os.makedirs(b); os.makedirs(bo)
    for row in mm.BOARD:
        if row[0] not in ("AGH2Beam", "AGH2Boards"): continue
        size = h(os.path.join(ult, row[1] + ".dds"))
        c, _ = mm.board_colour(row, ult, work, size); mm.write(c, row[0], "BC7_UNORM", b, work)
        shutil.copyfile(os.path.join(mm.OLD, row[0] + "_n.dds"), os.path.join(b, row[0] + "_n.dds"))
    py(os.path.join(HERE, "..", "board", "board_textures.py"), bo, os.path.join(work, "board_pv"), f"hall={b}", "woods=only")
    for n in ("AGBoardOak", "AGBoardOak_n", "AGBoardPlanks", "AGBoardPlanks_n"):
        if h(os.path.join(bo, n + ".dds")) > h(os.path.join(shipped, "Board", n + ".dds")):
            os.makedirs(os.path.join(out, "Board"), exist_ok=True); shutil.copy(os.path.join(bo, n + ".dds"), os.path.join(out, "Board"))
    print("made the board's woods", flush=True); fresh()

    # ---- the Heroes plaque (heroes/heroes_tex.py at scale 2, from vanilla's Windhelm plaque: its stone upscaled, the roll and
    # the carved pieces cut at 4K, the atlas laid out as the 2K one so the pieces' UVs serve both); heroes=<vanilla sources>
    if opt.get("heroes"):
        ho = os.path.join(work, "heroes"); hs = opt["heroes"]
        font = os.path.join(HERE, "..", "..", "..", "config", "PrismaUI", "views", "AdventurersGuild", "fonts", "Cyrodiil.otf")
        py(os.path.join(HERE, "..", "heroes", "heroes_tex.py"), os.path.join(hs, "whkings.dds"), os.path.join(hs, "whkings_n.dds"), font, ho, "scale=2")
        for n in ("AGH2HeroesPlaque", "AGH2HeroesPlaque_n", "AGH2HeroesCarving", "AGH2HeroesCarving_n"): shutil.copy(os.path.join(ho, n + ".dds"), OUT2)
        print("made the Heroes plaque", flush=True); fresh()

    check(out, shipped, work, opt)


def check(out, shipped, work, opt):
    """every map in the pack against the shipped one (the module's docstring); then the record, beside textures/"""
    bad, n, total, rec = [], 0, 0, {}
    fresh = lambda: (shutil.rmtree(work, ignore_errors=True), os.makedirs(work, exist_ok=True))
    for root, _, files in os.walk(out):
        for f in sorted(files):
            p = os.path.join(root, f); rel = os.path.relpath(p, out); sp = os.path.join(shipped, rel); n += 1; total += os.path.getsize(p)
            if not os.path.exists(sp): bad.append(f"{rel}: the release ships no texture of that name"); continue
            (pw, ph), (sw, sh) = dims(p), dims(sp); rec[rel.replace(os.sep, "/")] = md5(sp)
            if pw % sw or ph % sh or pw // sw != ph // sh or pw // sw < 2 or (pw // sw) & (pw // sw - 1):
                bad.append(f"{rel}: {pw}x{ph} is not a whole power of two over the shipped {sw}x{sh}"); continue
            a, s_ = mm.read(p, work), mm.read(sp, work)
            a = mm.box(a, sh)
            if f.endswith("_n.dds"):   # (a normal shrunk is shorter: back to unit length, as make_materials makes its own)
                v = a[..., :3] * 2 - 1; a[..., :3] = (v / np.maximum(np.linalg.norm(v, axis=2, keepdims=True), 1e-4) + 1) / 2
            d = (a - s_).reshape(-1, 4); n_ch = 3 if s_[..., 3].min() > 0.99 and a[..., 3].min() > 0.99 else 4
            shift = np.abs(d.mean(0, dtype=np.float64))[:n_ch].max(); noise = np.abs(d).mean(0, dtype=np.float64)[:n_ch].max()
            print(f"4K {rel:42s} {sw}x{sh} -> {pw}x{ph}  shrunk back: shift {shift:.4f}, noise {noise:.4f}", flush=True)
            if shift > SHIFT or noise > NOISE:
                bad.append(f"{rel}: shrunk to the shipped size, shift {shift:.4f} (at most {SHIFT}), noise {noise:.4f} (at most {NOISE})")
            fresh()
    if bad: print("4K CHECK FAILED:", *bad, sep="\n  "); sys.exit(1)
    pack = os.path.dirname(os.path.dirname(os.path.abspath(out)))
    os.makedirs(os.path.dirname(os.path.join(pack, RECORD)), exist_ok=True)
    with open(os.path.join(pack, RECORD), "w", encoding="utf-8") as f:
        json.dump({"commit": opt.get("commit", ""), "shipped": rec}, f, indent=1, sort_keys=True)
    print(f"4K PACK OK: {n} textures, {total / 2**20:.0f} MB, each larger than the release's and matching it shrunk back")


if __name__ == "__main__":
    main()
