"""Builds the FOMOD archive from package.sh's staging folder (package.sh runs it; see there).

  1. The halls: build/hall (Riverwood's) copied whole to the staging folder's "full/Riverwood" and build/hall-solitude to
     "full/Solitude", less the build-only files (BUILD_ONLY). The checks below run on these whole halls.
  2. "00 Core" + each hall must not share a file; given a deployed folder (--deployed/--deployed2, optional: a release is built
     fresh from its commit and has none), together they must equal it, byte for byte (its meta.ini and docs/ aside). Anything only in the deployed folder (a file an earlier build left there)
     or only in the package, or different, refuses: the archive would not be what was tested.
  3. Privacy: every compiled script's header (.pex) names where, by whom and on which computer it was compiled; each gets neutral
     names. Then every file but images, audio and fonts is searched for this machine's paths and the words in PRIVATE_WORDS
     (local.env); any hit refuses.
  3b. The installer's "Vanilla/Default Textures" choice (vanilla_textures.json): each hall again, staged as "yours/<site>", its meshes that
     wear a texture with a vanilla original copied with that texture pointed back at the original (retarget_nif.py changes only the
     paths) and those textures left out, so the player's own replacers show on the hall. The gable heads' necks (AGH2XNeck, a
     picture of Whiterun's neck carving with the plait grown into it) are first mapped back onto that carving (neck_uv.py), so the
     player's carving runs from the crossing into the head. Refuses a hall texture the JSON names in
     neither list, an original the game's texture archives (SKYRIM_DATA) lack or of another aspect than ours, a copy still naming
     one of ours, and another kind of file naming one of the textures left out.
  4. The archive's hall folders, three layers each split the same way: what the two halls hold alike (the same path, the same
     bytes) once, and each hall's own beside it. The base, "01 Guild Hall Shared" with "02 Guild Hall Riverwood" and "03 Guild Hall
     Solitude": all of a hall but what the texture choice swaps (a hall's own: its plugin, layout, navmesh, the meshes shaped to
     its site). The hall's own look, "04/05/06 Guild Hall Textures ...": those meshes and their textures as built. "Your texture
     mods", "07/08/09 Your Textures ...": the retargeted copies of those meshes. Worked out from the files, so it follows whatever
     the halls hold; it refuses unless the base with either texture layer is that whole hall exactly (no file in two folders), and
     if any of the nine folders is empty (the installer names each).
  5. docs/ and fomod/ (info.xml with the version filled in), then the zip.
"""
import argparse, hashlib, json, os, re, shutil, struct, subprocess, sys, zipfile

BUILD_ONLY = re.compile(r"(\.esp\.unmerged$|(^|/)hall-owners\.json$)", re.I)
DOCS = [("docs/TRANSLATING.md", "TRANSLATING.md"), ("LICENSE", "LICENSE.txt"), ("EXCEPTIONS.md", "EXCEPTIONS.md"),
        ("CHANGELOG.md", "CHANGELOG.md"), ("docs/DOWNLOAD_README.txt", "README.txt"), ("ASSETS.md", "ASSETS.md"),
        ("THIRD_PARTY_NOTICES.md", "THIRD_PARTY_NOTICES.md")]
NOT_SCANNED = (".dds", ".png", ".jpg", ".jpeg", ".fuz", ".wav", ".xwm", ".lip", ".ttf", ".otf", ".woff", ".woff2")
SHARED = "01 Guild Hall Shared"
OWN = {"Riverwood": "02 Guild Hall Riverwood", "Solitude": "03 Guild Hall Solitude"}
LOOK = ("04 Guild Hall Textures Shared", {"Riverwood": "05 Guild Hall Textures Riverwood", "Solitude": "06 Guild Hall Textures Solitude"})
YOURS = ("07 Your Textures Shared", {"Riverwood": "08 Your Textures Riverwood", "Solitude": "09 Your Textures Solitude"})
# the hall folk's baked faces (tools/HallGen/npcs/bake_faces.sh): both sets, in every hall (either hall's people alike, the
# same records), side by side in one folder (each face named by its own record); AG's DLL picks at run time (Faces.cpp)
FACE_SETS = ("vanilla", "hph")
VANILLA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "vanilla_textures.json")
BS = "\\"
# a texture path in a mesh (a BSShaderTextureSet's strings), with or without its leading textures\
TEXREF = re.compile(rb"(?i)(?:textures[\\/])?adventurersguild[\\/][\w\\/ .-]*?\.dds|textures[\\/][\w\\/ .-]*?\.dds")


def texrefs(p):
    out = set()
    for m in TEXREF.finditer(open(p, "rb").read()):
        t = m.group().decode("latin1").lower().replace("/", BS)
        out.add(t if t.startswith("textures" + BS) else "textures" + BS + t)
    return out


def vanilla_map():
    """vanilla_textures.json: (our texture path -> its original's, the names of ours that have none)"""
    vt = json.load(open(VANILLA, encoding="utf-8"))
    rmap = {}
    for k, v in vt["originals"].items():
        for s in ("", "_n"):
            rmap[("textures" + BS + "adventurersguild" + BS + "hall2" + BS + k + s + ".dds").lower()] = "textures" + BS + v.replace("/", BS) + s + ".dds"
    return rmap, {k.lower() for k in vt["originals"]}, {k.lower() for k in vt["ours"]}


def dds_aspect(b):
    h, w = struct.unpack("<II", b[12:20])
    return w / h


def split(riv, sol, shared_top, own_tops):
    """the two halls' files alike once (the same path, the same bytes), each hall's own beside them"""
    same = {k for k in riv.keys() & sol.keys() if digest(riv[k]) == digest(sol[k])}
    return {shared_top: {k: riv[k] for k in same},
            own_tops["Riverwood"]: {k: p for k, p in riv.items() if k not in same},
            own_tops["Solitude"]: {k: p for k, p in sol.items() if k not in same}}


def files(root):
    out = {}
    for dp, _, fs in os.walk(root):
        for f in fs:
            p = os.path.join(dp, f)
            out[os.path.relpath(p, root).replace("\\", "/")] = p
    return out


def digest(p):
    h = hashlib.blake2b(digest_size=16)
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.digest()


def scrub_pex(path):
    """A Skyrim .pex (big-endian): magic, version, game, compile time, then three strings of a 16-bit length (source, user,
    computer). They become the script's own file name, "author" and "build"."""
    d = open(path, "rb").read()
    if d[:4] != bytes.fromhex("fa57c0de"):
        sys.exit(f"{path}: not a Skyrim .pex")
    pos = 16
    for _ in range(3):
        (k,) = struct.unpack(">H", d[pos:pos + 2])
        pos += 2 + k
    name = os.path.basename(path)[:-4].encode() + b".psc"
    head = b"".join(struct.pack(">H", len(x)) + x for x in (name, b"author", b"build"))
    open(path, "wb").write(d[:16] + head + d[pos:])


def main():
    a = argparse.ArgumentParser()
    for k in ("stage", "hall", "hall2", "faces", "src", "fomod", "label", "version", "out"):
        a.add_argument("--" + k, required=True)
    for k in ("deployed", "deployed2"):                    # (optional: a test install's folder to compare with, byte for byte)
        a.add_argument("--" + k)
    a = a.parse_args()
    core_dir = os.path.join(a.stage, "00 Core")
    HALLS = [("full/Riverwood", a.hall, a.deployed, "Riverwood"), ("full/Solitude", a.hall2, a.deployed2, "Solitude")]

    # 1. the halls
    core = files(core_dir)
    if not core:
        sys.exit("REFUSED - the core staged nothing")
    halls = {}
    for top, src, _, site in HALLS:
        skipped = 0
        for rel, p in files(src).items():
            if BUILD_ONLY.search(rel):
                skipped += 1
                continue
            dst = os.path.join(a.stage, top, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(p, dst)
        nf = 0
        for set_ in FACE_SETS:
            got = {rel: p for rel, p in files(os.path.join(a.faces, set_)).items() if rel != "stamp"}
            if not got:
                sys.exit(f"REFUSED - no {set_} faces in {a.faces}")
            for rel, p in got.items():
                dst = os.path.join(a.stage, top, rel)
                if os.path.exists(dst):
                    sys.exit(f"REFUSED - the {set_} faces' {rel} is already in the {site} hall")
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                shutil.copy2(p, dst)
                nf += 1
        halls[top] = files(os.path.join(a.stage, top))
        if not halls[top]:
            sys.exit(f"REFUSED - the {site} hall staged nothing")
        print(f"staged: the {site} hall {len(halls[top])} files, {nf} of them the faces ({skipped} build-only files left out)")
    print(f"staged: core {len(core)} files")

    # 2. against what was tested: the core with each hall, against that site's deployed folder
    bad = []
    for top, _, deployed, site in HALLS:
        hall = halls[top]
        shared = sorted(set(k.lower() for k in core) & set(k.lower() for k in hall))
        bad += [f"in both the core and the {site} hall: {k}" for k in shared]
        if not deployed: continue                          # (a release built fresh from its commit: nothing deployed to compare with)
        dep = {k: p for k, p in files(deployed).items() if k != "meta.ini" and not k.lower().startswith("docs/")}
        pkg_ = {**core, **hall}
        dl, pl = {k.lower(): k for k in dep}, {k.lower(): k for k in pkg_}
        bad += [f"{site}: deployed, not in the package (left by an earlier build?): {dl[k]}" for k in sorted(set(dl) - set(pl))]
        bad += [f"{site}: in the package, not deployed: {pl[k]}" for k in sorted(set(pl) - set(dl))]
        differ = [pl[k] for k in sorted(set(pl) & set(dl)) if digest(pkg_[pl[k]]) != digest(dep[dl[k]])]
        bad += [f"{site}: differs from the deployed file: {k}" for k in differ]
    pkg = {**core, **{f"{top}/{k}": p for top, h in halls.items() for k, p in h.items()}}
    if bad:
        report = os.path.join(a.stage, "mismatch.txt")
        open(report, "w", encoding="utf-8").write("\n".join(bad) + "\n")
        print(f"REFUSED - the package would not be what is deployed in {a.deployed} / {a.deployed2} ({len(bad)}; all in {report}):", *bad[:40], sep="\n  ")
        if len(bad) > 40:
            print(f"  ... and {len(bad) - 40} more")
        sys.exit(1)
    print(f"matches the deployed folders: the core with each hall, {len(pkg)} files, byte for byte" if a.deployed else
          f"the core and each hall share no file: {len(pkg)} files (built from the commit, compared with no deployed folder)")

    # 3. privacy
    pex = [p for k, p in pkg.items() if k.lower().endswith(".pex")]
    for p in pex:
        scrub_pex(p)
    words = [w.strip() for w in os.environ.get("PRIVATE_WORDS", "").split(",") if w.strip()]
    if not words:
        sys.exit("REFUSED - PRIVATE_WORDS is not set in local.env: the private-word search cannot run")
    # a drive path needs a folder and a name after it (X:\folder\...): the shorter X:\abc turns up by chance in meshes' vertex data
    leak = re.compile(rb"\b[A-Za-z]:[/\\][A-Za-z0-9_ .()-]{2,}[/\\][ -~]{2,}|/c/Users|FUS v5|Librum|"
                      + b"|".join(rb"\b" + re.escape(w.encode()) + rb"\b" for w in words), re.I)
    hits, scanned = [], 0
    for k, p in sorted(pkg.items()):
        if k.lower().endswith(NOT_SCANNED):
            continue
        scanned += 1
        m = leak.search(open(p, "rb").read())
        if m:
            hits.append(f"{k} (at byte {m.start()})")
    if hits:
        print(f"REFUSED - {len(hits)} file(s) name this machine or a private word:", *hits[:40], sep="\n  ")
        sys.exit(1)
    print(f"privacy: {len(pex)} compiled scripts given neutral headers; {scanned} files searched, nothing private")

    # 3b. "Vanilla/Default Textures": each hall with its meshes' textures pointed back at their vanilla originals (after 3: copies of the
    # whole halls, whose scripts' headers are neutral now)
    rmap, originals, ours = vanilla_map()
    retarget = os.path.join(a.src, "tools", "HallGen", "blender", "retarget_nif.py")
    neck_uv = os.path.join(a.src, "tools", "HallGen", "blender", "neck_uv.py")
    NECK = "textures" + BS + "adventurersguild" + BS + "hall2" + BS + "agh2xneck.dds"
    data = os.environ.get("SKYRIM_DATA")
    if not data or not os.path.isdir(data):
        sys.exit("REFUSED - SKYRIM_DATA (local.env) is not the game's Data folder: the vanilla originals cannot be checked")
    sys.path.insert(0, os.path.dirname(retarget))
    import bsa                                             # (tools/HallGen/blender/bsa.py: read-only)
    vanilla = {}
    for p in sorted(os.listdir(data)):
        if re.match(r"(?i)skyrim - textures\d*\.bsa$", p):
            f, ver, cd, emb, ix = bsa.read_index(os.path.join(data, p))
            vanilla.update({k: (f, ver, cd, emb, v) for k, v in ix.items()})
    if not vanilla:
        sys.exit(f"REFUSED - no Skyrim - Textures*.bsa read in {data}")
    mf = os.path.join(a.stage, "vanilla_textures.map.json")
    json.dump(rmap, open(mf, "w", encoding="utf-8"))
    bad, swapped, checked = [], {}, set()
    for top, _, _, site in HALLS:
        hall = halls[top]
        refs = {k: texrefs(p) for k, p in hall.items() if k.lower().endswith(".nif")}
        for k, rs in refs.items():
            for t in rs:
                if not t.startswith("textures" + BS + "adventurersguild" + BS):
                    continue
                name = re.sub(r"_n$", "", os.path.basename(t)[:-4])
                if name not in originals and name not in ours:
                    bad.append(f"{site}: {k} wears {t}, which vanilla_textures.json names neither an original's copy nor ours")
                if t in rmap and t not in checked:     # (the original is in the game's archives, of our copy's aspect)
                    checked.add(t)
                    o = vanilla.get(rmap[t].lower())
                    mine = next((p for r, p in hall.items() if r.replace("/", BS).lower() == t), None)
                    if o is None:
                        bad.append(f"{rmap[t]} (the original of {t}) is in none of the game's texture archives")
                    elif mine is None:
                        bad.append(f"{site}: {k} wears {t}, which the hall does not hold")
                    elif abs(dds_aspect(bsa.extract(*o[:4], *o[4])[:20]) - dds_aspect(open(mine, "rb").read(20))) > 1e-6:
                        bad.append(f"{t} and its original {rmap[t]} are not the same shape: the mesh's UVs fit one of them")
        swap = {k for k, rs in refs.items() if rs & rmap.keys()}
        gone = {k for k in hall if k.replace("/", BS).lower() in rmap}
        # (a texture left out must be named by none of the hall's other files: the plugin, its scripts and data)
        names = [t.split(BS, 1)[1].encode() for t in rmap if any(r.replace("/", BS).lower() == t for r in gone)]
        for k, p in hall.items():
            if not k.lower().endswith(NOT_SCANNED + (".nif",)) and names:
                b = open(p, "rb").read().lower()
                bad += [f"{site}: {k} names {n.decode()}, a texture the 'Vanilla/Default Textures' choice leaves out" for n in names if n in b.replace(b"/", b"\\")]
        out = os.path.join(a.stage, "yours", site)
        for k, p in hall.items():
            if k in gone:
                continue
            dst = os.path.join(out, k)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if k in swap:
                if NECK in refs[k] and NECK in rmap:          # (the necks onto the carving first; only their UV and tangent bytes)
                    n_ = subprocess.run([sys.executable, neck_uv, p, dst + ".neck"], capture_output=True, text=True)
                    if n_.returncode:
                        bad.append(f"{site}: {k}'s necks did not map onto the carving: {(n_.stdout + n_.stderr).strip()[-200:]}")
                        continue
                    r = subprocess.run([sys.executable, retarget, dst + ".neck", dst, mf], capture_output=True, text=True)
                    os.unlink(dst + ".neck")
                else:
                    r = subprocess.run([sys.executable, retarget, p, dst, mf], capture_output=True, text=True)
                after = texrefs(dst)
                if r.returncode or after & rmap.keys() or after != {rmap.get(t, t) for t in refs[k]}:
                    bad.append(f"{site}: {k} did not retarget cleanly: {(r.stdout + r.stderr).strip()[-200:]}; still ours: {sorted(after & rmap.keys())[:3]}")
                m = leak.search(open(dst, "rb").read())
                if m:
                    bad.append(f"{site}: the retargeted {k} names this machine or a private word (at byte {m.start()})")
            else:
                try:
                    os.link(p, dst)                        # (the same file: a link saves copying the hall a third time)
                except OSError:
                    shutil.copy2(p, dst)
        swapped[site] = (swap, gone)
    if bad:
        print(f"REFUSED - the 'Vanilla/Default Textures' halls ({len(bad)}):", *bad[:40], sep="\n  ")
        sys.exit(1)
    yours = {site: files(os.path.join(a.stage, "yours", site)) for site in ("Riverwood", "Solitude")}
    print(f"your texture mods: {len(checked)} textures pointed at their vanilla originals (each in the game's archives, of the same aspect); "
          + "; ".join(f"{s}: {len(swapped[s][0])} meshes retargeted, {len(swapped[s][1])} textures left out" for s in ("Riverwood", "Solitude")))

    # 4. the archive's hall folders: three layers, each the two halls' files alike once and each hall's own beside them
    riv, sol = halls["full/Riverwood"], halls["full/Solitude"]
    swaps = {"Riverwood": swapped["Riverwood"][0] | swapped["Riverwood"][1], "Solitude": swapped["Solitude"][0] | swapped["Solitude"][1]}
    layer = {"base": {s: {k: p for k, p in h.items() if k not in swaps[s]} for s, h in (("Riverwood", riv), ("Solitude", sol))},
             "look": {s: {k: p for k, p in h.items() if k in swaps[s]} for s, h in (("Riverwood", riv), ("Solitude", sol))},
             "yours": {s: {k: p for k, p in yours[s].items() if k in swapped[s][0]} for s in ("Riverwood", "Solitude")}}
    folders = {}
    for name, (shared_top, own_tops) in (("base", (SHARED, OWN)), ("look", LOOK), ("yours", YOURS)):
        folders.update(split(layer[name]["Riverwood"], layer[name]["Solitude"], shared_top, own_tops))
    for top, fs in folders.items():
        for k, p in fs.items():
            dst = os.path.join(a.stage, top, k)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(p, dst)
    bad = [f"{top}: empty (the installer names it)" for top in folders if not files(os.path.join(a.stage, top))]
    for site in ("Riverwood", "Solitude"):
        for what, whole, tops in (("the hall's own look", halls["full/" + site], (LOOK[0], LOOK[1][site])),
                                  ("your texture mods", yours[site], (YOURS[0], YOURS[1][site]))):
            parts = [files(os.path.join(a.stage, t)) for t in (SHARED, OWN[site]) + tops]
            seen = {}
            for t, fs in zip((SHARED, OWN[site]) + tops, parts):
                for k in fs:
                    if k.lower() in seen:
                        bad.append(f"{site}, {what}: {k} in {seen[k.lower()]} and in {t}")
                    seen[k.lower()] = t
            got = {k: p for fs in parts for k, p in fs.items()}
            if set(got) != set(whole):
                bad.append(f"{site}, {what}: its folders are not the whole hall: {len(set(got) - set(whole))} extra, {len(set(whole) - set(got))} missing")
            else:
                bad += [f"{site}, {what}: differs from the whole hall: {k}" for k in sorted(whole) if digest(got[k]) != digest(whole[k])]
    if bad:
        print(f"REFUSED - the hall folders do not make up the halls ({len(bad)}):", *bad[:40], sep="\n  ")
        sys.exit(1)
    size = lambda fs: sum(os.path.getsize(p) for p in fs.values()) / 1e6
    print("halls: " + "; ".join(f"{top} {len(fs)} files ({size(fs):.1f} MB)" for top, fs in folders.items())
          + "; the base with either texture layer is that whole hall, byte for byte")

    # 5. docs, the installer, the archive
    docs = os.path.join(a.stage, "docs")
    os.makedirs(docs, exist_ok=True)
    for src, name in DOCS:
        shutil.copy2(os.path.join(a.src, src), os.path.join(docs, name))
    fom = os.path.join(a.stage, "fomod")
    os.makedirs(fom, exist_ok=True)
    for f in ("info.xml", "ModuleConfig.xml"):
        t = open(os.path.join(a.fomod, f), encoding="utf-8").read()
        t = t.replace("@VERSION@", a.label).replace("@MACHINE_VERSION@", a.version)
        open(os.path.join(fom, f), "w", encoding="utf-8", newline="\r\n").write(t)
    if os.path.isdir(os.path.join(a.fomod, "images")):     # (the installer's preview images, one per choice: ModuleConfig.xml names them)
        shutil.copytree(os.path.join(a.fomod, "images"), os.path.join(fom, "images"), dirs_exist_ok=True)
    n = 0
    tmp = a.out + ".part"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for top in ("fomod", "00 Core", *folders, "docs"):
            for k, p in sorted(files(os.path.join(a.stage, top)).items()):
                z.write(p, f"{top}/{k}")
                n += 1
    os.replace(tmp, a.out)
    print(f"{a.out}: {n} files, {os.path.getsize(a.out) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
