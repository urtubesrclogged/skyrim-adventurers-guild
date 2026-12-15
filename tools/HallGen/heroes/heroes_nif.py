"""Headless Blender: the Heroes of the Guild plaque and the carved pieces of the player's entry, as Skyrim SE NIFs, and the
numbers AG's DLL lays the entry out by (HeroesPlaque.cpp).

The plaque: vanilla's Windhelm kings' plaque (whwallharald.nif's plaque, its front half, the part proud of the wall),
scaled to W x H and its UVs moved onto its own sheet (heroes_tex.py: the face in the top 1640 rows, the sides below), on
the opaque shader of the template the Guild Board uses (a Whiterun castle piece), and on its collision the plaque's own convex hull.
The pieces: one quad per letter of the name (A-Z, apostrophe, hyphen), per digit of the year, the line "SKYRIM - 4E "
and the two honors, on the carving atlas, on the moss decal shader the hall's wear decals use (Solitude's Bryling house:
DECAL, vertex alpha), blending. The plaque's face is not flat: it rises to a vertical ridge down its middle. A letter
is a flat quad the DLL turns to the side it stands on, lifted by the most the stone bulges past those two planes along its
line; the wide pieces (the line and the honors) are made to lie on the stone itself where the DLL sets them.

    blender -b --factory-startup -P heroes_nif.py -- <data root: holds meshes/...> <whwallharald.nif> <heroes_tex.json> <out: meshes/AdventurersGuild/Hall2/Heroes> <config json out>
Frame (as the Guild Board's): x right, the wall at y 0, the front toward -y, z up from the plaque's foot; the origin on the
wall plane at the foot's middle. A piece's origin is its pen on the baseline, in the stone's plane."""
import sys, os, math, json, bpy, bmesh, addon_utils
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree
addon_utils.enable("io_scene_nifly", default_set=True, persistent=True)
args = sys.argv[sys.argv.index("--") + 1:]
ROOT, PLAQUE, TEXJ, OUT, CFG = args[:5]
os.makedirs(OUT, exist_ok=True)
BS = chr(92); TEXP = "textures" + BS + "AdventurersGuild" + BS + "Hall2" + BS
T = json.load(open(TEXJ))
W, H = 120.0, 170.0                     # the plaque (approved: 118 x 168 measured on the mock-up's mesh)
WALL_X = 58.9                           # Windhelm's: the plaque's back, on its wall (its local x)
OFFSET = 0.12                           # a piece stands this far off the stone
# the pieces' fixed records (Hall2.cs OwnHeroes, the DLL by the same order): the name's letters, the digits, the line, the honors
ORDER = list(T["name_chars"]) + ["d" + c for c in "0123456789"] + ["prefix", "defender", "slayer"]
FIRST_ID = 0x7F50

for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)

# ---------------------------------------------------------------- the templates
bpy.ops.import_scene.pynifly(filepath=os.path.join(ROOT, "meshes", "architecture", "whiterun", "wrinteriors", "wrcastle", "wrintcastleroofflatstr01quad.nif"))
objs = list(bpy.data.objects)
root = next(o for o in objs if o.get("pynRoot"))
proto = next(o for o in objs if o.type == 'MESH' and o.get("pynBlockName") == "BSTriShape")
coll = next(o for o in objs if o.type == 'MESH' and o.name.startswith("bhk"))
bsx = next((o for o in objs if o.name.startswith("BSXFlags")), None)
opaque = proto.active_material; opaque.use_fake_user = True
before = set(bpy.data.objects)
bpy.ops.import_scene.pynifly(filepath=os.path.join(ROOT, "meshes", "architecture", "solitude", "sbryling house.nif"), import_collisions=False, import_animations=False)
moss_o = next(o for o in bpy.data.objects if o not in before and o.type == 'MESH' and o.active_material
              and "smoss01" in o.active_material.get("BSShaderTextureSet_Diffuse", "").lower())
moss = moss_o.active_material; moss.use_fake_user = True; moss_props = {k: moss_o[k] for k in moss_o.keys() if k != "pynNodeName"}
for o in [o for o in bpy.data.objects if o not in before]: bpy.data.objects.remove(o, do_unlink=True)


def textured(base, stem, blend=False):
    m = base.copy(); m.name = stem
    m["BSShaderTextureSet_Diffuse"] = TEXP + stem + ".dds"; m["BSShaderTextureSet_Normal"] = TEXP + stem + "_n.dds"
    for k in list(m.keys()):
        if k.startswith("BSShaderTextureSet_") and k not in ("BSShaderTextureSet_Diffuse", "BSShaderTextureSet_Normal"): m[k] = ""
    for n in m.node_tree.nodes:                       # (the exporter names the textures its image nodes hold, over the properties)
        if n.type == 'TEX_IMAGE' and n.image:
            sfx = "_n" if n.image.filepath.lower().endswith("_n.dds") else ""
            img = bpy.data.images.new(stem + sfx, 4, 4); img.source = 'FILE'
            img.filepath = os.path.join(ROOT, "textures", "AdventurersGuild", "Hall2", stem + sfx + ".dds")
            cs = n.image.colorspace_settings.name; n.image = img; img.colorspace_settings.name = cs
        if blend and "Alpha Blend" in n.inputs: n.inputs["Alpha Blend"].default_value = True
    return m


def obj(name, me, mat, props):
    me.materials.clear(); me.materials.append(mat)
    for p in me.polygons: p.use_smooth = True
    o = bpy.data.objects.new(name, me); root.users_collection[0].objects.link(o)
    for k, v in props.items(): o[k] = v
    o["pynNodeName"] = name; o.parent = root
    return o


def export(path, name, keep):
    for o in bpy.data.objects: o.select_set(o in keep or o is root)
    root["pynNodeName"] = name; root.name = name; bpy.context.view_layer.objects.active = root
    bpy.ops.export_scene.pynifly(filepath=path)
    print("EXPORTED", path, flush=True)


# ---------------------------------------------------------------- the plaque
before = set(bpy.data.objects)
bpy.ops.import_scene.pynifly(filepath=PLAQUE, import_collisions=False, import_animations=False)
src = next(o for o in bpy.data.objects if o not in before and o.type == 'MESH' and o.name.endswith(":3"))
M = src.matrix_world; uvd = src.data.uv_layers.active.data
V = [M @ v.co for v in src.data.vertices]
front = [p for p in src.data.polygons if all(V[i].x > 0 for i in p.vertices)]
ys = [V[i].y for p in front for i in p.vertices]; zs = [V[i].z for p in front for i in p.vertices]
LY0, LY1, LZ0, LZ1 = min(ys), max(ys), min(zs), max(zs)
SX, SZ = W / (LY1 - LY0), H / (LZ1 - LZ0); LYC = (LY0 + LY1) / 2
def place(v): return Vector(((v.y - LYC) * SX, -(v.x - WALL_X) * SX, (v.z - LZ0) * SZ))   # (depth at the width's scale)
def uv_own(uv):
    """Windhelm's sheet to the plaque's own (heroes_tex.py): the face to the top 1640 rows, the sides below"""
    px, py = uv[0] * 2048, (1 - uv[1]) * 2048
    nx = (px - 1046) / 982 * 2048
    ny = (py - 14) / 806 * 1640 if py <= 820 else 1640 + (py - 820) / 881 * 408
    return (nx / 2048, 1 - ny / 2048)
bm = bmesh.new(); uvl = bm.loops.layers.uv.new("UVMap"); vm = {}
for p in front:
    vs = []
    for i in p.vertices:
        if i not in vm: vm[i] = bm.verts.new(place(V[i]))
        vs.append(vm[i])
    try: f = bm.faces.new(vs)
    except ValueError: continue
    for l, li in zip(f.loops, p.loop_indices): l[uvl].uv = uv_own(uvd[li].uv)
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
for f in bm.faces:                                          # (outward: toward the front, or out of the sides)
    if f.normal.y > 0.5: f.normal_flip()
bmesh.ops.triangulate(bm, faces=bm.faces[:])
me = bpy.data.meshes.new("AGH2HeroesPlaque"); bm.to_mesh(me); bm.free()
plaque = obj("AGH2HeroesPlaque", me, textured(opaque, "AGH2HeroesPlaque"), {k: proto[k] for k in proto.keys() if k != "pynNodeName"})
pts = [v.co for v in me.vertices]
lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts))); hi = Vector((max(p.x for p in pts), 0.0, max(p.z for p in pts)))
# (2026-12-15: a box round the bounds filled the cut corners and stood up to 16 proud of the face as it falls back from its ridge)
# the collision is the stone's own hull, one convex shape: the plaque is convex, its back flat on the wall (within 1 of the stone)
cb = bmesh.new()
for p in pts: cb.verts.new(p)
bmesh.ops.convex_hull(cb, input=cb.verts[:])
for v in [v for v in cb.verts if not v.link_faces]: cb.verts.remove(v)
cb.to_mesh(coll.data); cb.free(); coll.matrix_world = Matrix.Identity(4)
coll.name = "bhkConvexVerticesShape"                                    # (PyNifly writes the shape its name says)
if len(coll.data.vertices) > 64: raise SystemExit(f"PLAQUE COLLISION: {len(coll.data.vertices)} hull points")
bpy.data.objects.remove(proto, do_unlink=True)
print("PLAQUE bounds", [round(c, 1) for c in lo], [round(c, 1) for c in hi], "scale", round(SX, 4), round(SZ, 4), flush=True)
export(os.path.join(OUT, "AGH2HeroesPlaque.nif"), "AGH2HeroesPlaque", [plaque, coll] + ([bsx] if bsx else []))
BOUNDS = {"AGH2HeroesPlaque": ([math.floor(c) for c in lo], [math.ceil(c) for c in hi])}

# ---------------------------------------------------------------- the sheet's canvas on the plaque
# the face's UVs (its own sheet) against where they lie: x from u, z from v (each a straight fit over the face's corners)
fu, fx, fv, fz = [], [], [], []
for p in plaque.data.polygons:
    if p.normal.y > -0.8: continue
    for li in p.loop_indices:
        u, v = plaque.data.uv_layers.active.data[li].uv; c = plaque.data.vertices[plaque.data.loops[li].vertex_index].co
        if v < 1 - 1640 / 2048: continue
        fu.append(u); fx.append(c.x); fv.append(v); fz.append(c.z)
def lsq(a, b):
    n = len(a); ma, mb = sum(a) / n, sum(b) / n
    k = sum((x - ma) * (y - mb) for x, y in zip(a, b)) / sum((x - ma) ** 2 for x in a)
    r = max(abs(mb + k * (x - ma) - y) for x, y in zip(a, b))
    return k, mb - k * ma, r
ax, bx, rx = lsq(fu, fx); az, bz, rz = lsq(fv, fz)
print("UV fit: x = %.3f u + %.3f (worst %.2f), z = %.3f v + %.3f (worst %.2f)" % (ax, bx, rx, az, bz, rz), flush=True)
if rx > 1.5 or rz > 1.5: raise SystemExit("the face's UVs do not lie straight on it: the layout cannot be placed")
TW, CH = T["canvas"]; STR = T["stretch"]; FR = T["face_rows"]
def cx_(x): return ax * (x / TW) + bx                       # canvas x (upright, its pixels) to the plaque's x
def cz_(y): return az * (1 - (y / STR) / TW) + bz           # canvas y to z (its row on the sheet: y / STR)
UX = ax / TW                                                 # plaque units per canvas pixel, across
UZ = abs(az) / (STR * TW)                                     # and up (the canvas is upright: the stretch undone)
print("units per canvas pixel: across %.4f, up %.4f" % (UX, UZ), flush=True)

# ---------------------------------------------------------------- the face's ridge, line by line
tree = BVHTree.FromObject(plaque, bpy.context.evaluated_depsgraph_get())
def depth(x, z):
    hit = tree.ray_cast(Vector((x, -100.0, z)), Vector((0, 1, 0)), 200.0)
    if hit[0] is None: raise SystemExit(f"no stone at x {x:.1f}, z {z:.1f}")
    return hit[0].y
XC = cx_(T["centre_x"]); MAXW = T["maxw"] * UX
lines = {}
for nm, ln in T["lines"].items():
    z = cz_(ln["baseline"]); zm = cz_(ln["mid"])
    xs = [XC - MAXW / 2 + MAXW * i / 80 for i in range(81)]
    ds = [depth(x, zm) for x in xs]
    k = min(range(len(ds)), key=lambda i: ds[i]); xr = xs[k]
    left = [(x, d) for x, d in zip(xs, ds) if x < xr - 4]; right = [(x, d) for x, d in zip(xs, ds) if x > xr + 4]
    sl, il, rl = lsq([x for x, _ in left], [d for _, d in left]); sr, ir, rr = lsq([x for x, _ in right], [d for _, d in right])
    xr = (ir - il) / (sl - sr); yr = sl * xr + il               # where the two sides meet
    print(f"line {nm}: baseline z {z:.2f}, ridge x {xr:.2f} at y {yr:.2f}, slopes {sl:.4f} / {sr:.4f} (worst {max(rl, rr):.2f})", flush=True)
    if max(rl, rr) > 0.25: raise SystemExit(f"line {nm}: the face is not two planes there")
    # (toward its foot the face bulges a little past the two planes: a letter is lifted by the most it does over its line)
    size = T["pieces"]["A" if nm == "name" else "d0" if nm == "detail" else "defender"]["size"]
    zs_ = [z - 0.3 * size * UZ + 1.3 * size * UZ * j / 8 for j in range(9)]
    lift = max(0.0, max(((sl if x < xr else sr) * (x - xr) + yr) - depth(x, zz) for x in xs for zz in zs_))
    print(f"   lift {lift:.2f}", flush=True)
    lines[nm] = {"z": round(z, 3), "ridge_x": round(xr, 3), "ridge_y": round(yr, 3), "slope_left": round(sl, 5), "slope_right": round(sr, 5),
                 "lift": round(lift, 3)}

# ---------------------------------------------------------------- the pieces
carving = textured(moss, "AGH2HeroesCarving", blend=True)
AS = T["atlas"]; P = T["pieces"]
def adv(key): return P[key]["adv"] * UX
def piece(key):
    """the piece's quad (its cell in the atlas), from its pen on the baseline: flat, or (a wide piece) a grid lying on the
    stone where the DLL sets it"""
    c = P[key]["cell"]; pen = P[key]["pen"]
    x0, x1 = (c[0] - pen[0]) * UX, (c[2] - pen[0]) * UX
    z0, z1 = (pen[1] - c[3]) * UZ, (pen[1] - c[1]) * UZ
    conform = None
    if key in ("prefix", "defender", "slayer"):
        # a wide piece crosses the ridge: it is made to lie on the stone where the DLL sets it (its pen at the line's middle
        # less half the line; the line's year taken as 201), its origin level with the ridge
        ln = lines["detail" if key == "prefix" else "honor"]
        total = adv(key) + (sum(adv("d" + ch) for ch in "201") if key == "prefix" else 0.0)
        conform = (XC - total / 2, ln)
    n_ = max(1, int((x1 - x0) / 1.5)) if conform else 1; m_ = 4 if conform else 1
    bm = bmesh.new(); uvl = bm.loops.layers.uv.new("UVMap")
    cl = bm.loops.layers.float_color.new("VERTEX_COLOR"); al = bm.loops.layers.float_color.new("VERTEX_ALPHA")
    def yv(x, z):
        if conform is None: return 0.0
        pen_x, ln = conform
        return depth(pen_x + x, ln["z"] + z) - ln["ridge_y"]
    def uvat(x, z): return ((pen[0] + x / UX) / AS, 1 - (pen[1] - z / UZ) / AS)
    grid = {}
    for i in range(n_ + 1):
        for j in range(m_ + 1):
            x, z = x0 + (x1 - x0) * i / n_, z0 + (z1 - z0) * j / m_
            grid[i, j] = (bm.verts.new((x, yv(x, z), z)), x, z)
    for i in range(n_):
        for j in range(m_):
            cs = [grid[i, j], grid[i + 1, j], grid[i + 1, j + 1], grid[i, j + 1]]   # (right then up: facing -y)
            f = bm.faces.new([c[0] for c in cs])
            for l, c in zip(f.loops, cs):
                l[uvl].uv = uvat(c[1], c[2]); l[cl] = (1, 1, 1, 1); l[al] = (1, 1, 1, 1)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    name = "AGH2Heroes" + ("Glyph" + ("Apos" if key == "'" else "Hyphen" if key == "-" else key.upper()) if key in T["name_chars"]
                           else "Digit" + key[1] if len(key) == 2 and key[0] == "d" else key.capitalize())
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = obj(name, me, carving, moss_props)
    pts = [v.co for v in me.vertices]
    BOUNDS[name] = ([math.floor(min(p[i] for p in pts)) for i in range(3)], [math.ceil(max(p[i] for p in pts)) for i in range(3)])
    return name, o

if bsx: bpy.data.objects.remove(bsx, do_unlink=True)
bpy.data.objects.remove(coll, do_unlink=True); bpy.data.objects.remove(plaque, do_unlink=True)
out_pieces = {}
for i, key in enumerate(ORDER):
    name, o = piece(key)
    export(os.path.join(OUT, name + ".nif"), name, [o])
    out_pieces[key] = {"id": FIRST_ID + i, "model": name, "adv": round(adv(key), 4)}
    bpy.data.objects.remove(o, do_unlink=True)

out_pieces["space"] = {"adv": round(adv("space"), 4)}
json.dump({"_comment": "Made by tools/HallGen/heroes/heroes_nif.py: the Heroes plaque's frame (x right, front -y, z up from its foot) and the carved pieces the player's entry is laid out from (HeroesPlaque.cpp). Do not edit by hand.",
           "centre_x": round(XC, 3), "max_width": round(MAXW, 3), "offset": OFFSET, "lines": lines,
           "pieces": out_pieces, "bounds": BOUNDS},
          open(CFG, "w"), indent=1)
print("CONFIG", CFG, flush=True)
