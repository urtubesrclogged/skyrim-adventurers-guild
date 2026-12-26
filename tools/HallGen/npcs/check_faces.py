"""The gate on the hall folk's baked faces (bake_faces.sh runs it after a bake, and on every build).
    python check_faces.py <facegen root> <faces.json> <stamps file>
<facegen root> holds a folder per set (vanilla, hph), each laid out as it deploys:
    meshes/actors/character/FaceGenData/FaceGeom/<plugin>/<id>.nif, textures/actors/character/FaceGenData/FaceTint/<plugin>/<id>.dds,
    and stamp (what it was baked from). The vanilla set's files are named by the people's own IDs, the hph set's by their High
    Poly Head face records' (hphFile), and the two ship in one folder: no file may be in both.
<faces.json> is facebake's for this build: the NPCs that have a face of their own. <stamps file> holds a line per set,
"<set> <stamp>", the stamp this build's records and meshes give (bake_faces.sh): a set baked from anything else is stale.
Fails (exit 1) on: a set or a face missing, a stale set, a file no NPC owns, a tint that is not 512x512 DXT5 with mips, a face
mesh that does not read (PyNifly, the independent parser) or names another NPC's tint, and a High Poly Head face that is not
High Poly Head's head (no more vertices than the vanilla face). Prints how much it read, so a gate that read nothing says so."""
import json, os, struct, sys

PLUGIN = "AdventurersGuild - Guild Hall.esp"
SETS = ("vanilla", "hph")
P = os.environ.get("PYNIFLY", r"C:/Games/steamapps/common/SkyrimVR/tools/pynifly/io_scene_nifly")
sys.path.insert(0, P)
from pyn.pynifly import NifFile  # noqa: E402
NifFile.Load(os.path.join(P, "pyn", "NiflyDLL.dll"))

root, faces_json, stamps_file = sys.argv[1:4]
faces = json.load(open(faces_json, encoding="utf-8"))
stamps = dict(l.split(None, 1) for l in open(stamps_file, encoding="utf-8").read().splitlines() if l.strip())
geom = f"meshes/actors/character/FaceGenData/FaceGeom/{PLUGIN}"
tint = f"textures/actors/character/FaceGenData/FaceTint/{PLUGIN}"
fails, read, verts = [], 0, {}


def dds_ok(p):
    h = open(p, "rb").read(128)
    if h[:4] != b"DDS ": return "not a DDS"
    height, width, mips, four = struct.unpack_from("<I", h, 12)[0], struct.unpack_from("<I", h, 16)[0], struct.unpack_from("<I", h, 28)[0], h[84:88]
    return None if (width, height, four) == (512, 512, b"DXT5") and mips > 1 else f"{width}x{height} {four} {mips} mips (want 512x512 DXT5 with mips)"


for s in SETS:
    d = os.path.join(root, s)
    if not os.path.isdir(d): fails.append(f"{s}: no set at {d}"); continue
    st = open(os.path.join(d, "stamp"), encoding="utf-8").read().strip() if os.path.exists(os.path.join(d, "stamp")) else ""
    if st != stamps.get(s, "").strip(): fails.append(f"{s}: stale (baked from {st[:12] or 'nothing'}, this build's records and meshes are {stamps.get(s, '?')[:12]}): bake_faces.sh bakes it again")
    key = "file" if s == "vanilla" else "hphFile"
    want = {f"{geom}/{f[key]}.nif".lower() for f in faces} | {f"{tint}/{f[key]}.dds".lower() for f in faces} | {"stamp"}
    have = {os.path.relpath(os.path.join(a, n), d).replace("\\", "/").lower() for a, _, ns in os.walk(d) for n in ns}
    for x in sorted(have - want): fails.append(f"{s}: {x} belongs to no NPC with a face of its own")
    for f in faces:
        nif, dds = os.path.join(d, geom, f[key] + ".nif"), os.path.join(d, tint, f[key] + ".dds")
        if not os.path.exists(nif) or not os.path.exists(dds): fails.append(f"{s}: {f['ed']} ({f[key]}) has no {'face mesh' if not os.path.exists(nif) else 'tint'}"); continue
        if (e := dds_ok(dds)): fails.append(f"{s}: {f['ed']} tint: {e}")
        try:
            n = NifFile(nif)
            shapes = list(n.shapes)
        except Exception as ex:
            fails.append(f"{s}: {f['ed']} face mesh does not read: {ex}"); continue
        read += 1
        # the head: the shape that carries the tint; it must name this NPC's own
        tinted = [sh for sh in shapes if any("facetint" in str(t).lower() for t in (sh.textures.values() if isinstance(sh.textures, dict) else sh.textures))]
        if len(tinted) != 1: fails.append(f"{s}: {f['ed']} face mesh has {len(tinted)} shapes with a tint (want 1)"); continue
        names = [str(t).lower().replace("/", "\\") for t in (tinted[0].textures.values() if isinstance(tinted[0].textures, dict) else tinted[0].textures)]
        if not any(t.endswith(f"\\{PLUGIN.lower()}\\{f[key].lower()}.dds") for t in names if "facetint" in t): fails.append(f"{s}: {f['ed']} face mesh names another tint: {names}")
        verts[(s, f["file"])] = (len(tinted[0].verts), len(shapes))
if (both := {f["file"].lower() for f in faces} & {f["hphFile"].lower() for f in faces}): fails.append(f"both sets name a face {sorted(both)}: they ship in one folder")
for f in faces:
    v, h = verts.get(("vanilla", f["file"])), verts.get(("hph", f["file"]))
    if v and h and h[0] <= v[0]: fails.append(f"hph: {f['ed']} head has {h[0]} vertices, the vanilla one {v[0]}: not High Poly Head's head")

print(f"check_faces: {len(faces)} NPC(s), {len(SETS)} sets, {read} face meshes read")
for x in fails: print("FAIL", x)
print(f"check_faces: {'OK' if not fails else f'{len(fails)} failure(s)'}")
sys.exit(1 if fails or read != len(faces) * len(SETS) else 0)
