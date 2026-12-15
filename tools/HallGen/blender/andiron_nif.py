"""The great hall hearth's andirons: vanilla's cauldron stand (clutter/common/cauldronstand.nif) cut in two below its top bar,
each half a wrought-iron post on its arched foot, at 0.85 of its size, with an iron knob on the post's head (a ball on the
stand's own Kettle01 iron); a collision of the iron's own shape (convex hulls of the post, the knob and the foot in sections,
as one triangle collision on the stand's own: static, a compressed mesh, as vanilla's), heavy metal, on the root of the hall's
template (the Whiterun castle piece the Guild Board uses). One NIF per side: L the half on the stand's -x side, R its +x side; each origin at the post's foot.
    blender -b -P andiron_nif.py -- <data root (meshes/)> <out.nif> <L|R>
Frame: the stand's own (its bar along x, so the posts stand in a row along x; the room the side they face, -y and +y alike)."""
import sys, os, bpy, bmesh, addon_utils
from mathutils import Matrix, Vector
addon_utils.enable("io_scene_nifly", default_set=True, persistent=True)
args = sys.argv[sys.argv.index("--") + 1:]
ROOT, DST, SIDE = args[0], args[1], args[2]
side = -1 if SIDE == "L" else 1
SC = 0.85                                 # (approved on the mock: the stand's size by the hearth's)
POST_X, FOOT_Z, TOP_Z = 49.5, -19.1, 104  # the stand's post (its x either side), its foot, below its top bar
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)

bpy.ops.import_scene.pynifly(filepath=os.path.join(ROOT, "meshes", "architecture", "whiterun", "wrinteriors", "wrcastle", "wrintcastleroofflatstr01quad.nif"))
objs = list(bpy.data.objects)
root = next(o for o in objs if o.get("pynRoot"))
proto = next(o for o in objs if o.type == 'MESH' and o.get("pynBlockName") == "BSTriShape")
coll = next(o for o in objs if o.type == 'MESH' and o.name.startswith("bhk"))
bsx = next((o for o in objs if o.name.startswith("BSXFlags")), None)
before = set(bpy.data.objects)
bpy.ops.import_scene.pynifly(filepath=os.path.join(ROOT, "meshes", "clutter", "common", "cauldronstand.nif"), import_collisions=False, import_animations=False)
stand = next(o for o in bpy.data.objects if o not in before and o.type == 'MESH')
for o in [o for o in bpy.data.objects if o not in before and o is not stand]: bpy.data.objects.remove(o, do_unlink=True)

M = Matrix.Scale(SC, 4) @ Matrix.Translation((-POST_X * side, 0, -FOOT_Z))
bm = bmesh.new(); bm.from_mesh(stand.data); bm.transform(stand.matrix_world)
bmesh.ops.delete(bm, geom=[f for f in bm.faces if not (f.calc_center_median().x * side > 30 and f.calc_center_median().z < TOP_Z)], context='FACES')
bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
bm.transform(M)
r = 4.2 * SC / 0.55                       # the knob, a ball on the post's head
uvl = bm.loops.layers.uv.active or bm.loops.layers.uv.new("UVMap")
geo = bmesh.ops.create_uvsphere(bm, u_segments=16, v_segments=10, radius=r, calc_uvs=True,
                                matrix=Matrix.Translation((0, 0, (TOP_Z - FOOT_Z) * SC + 0.6 * r)))
bm.to_mesh(stand.data); bm.free(); stand.matrix_world = Matrix.Identity(4)
name = "AGHall2Andiron" + SIDE
stand.parent = root; stand["pynNodeName"] = name; stand.name = name
pts = [v.co for v in stand.data.vertices]
lo = Vector([min(p[i] for p in pts) for i in range(3)]); hi = Vector([max(p[i] for p in pts) for i in range(3)])
# (2026-12-15: one box round the bounds filled the arch and the air beside the post, up to the knob) the collision follows the
# iron: a convex hull of each part's faces, by the face's centre: the post and the knob (|y| 6.6 or less, from 36 up), the foot
# in six sections a side along y (its arch rises from the floor at y 36 to the post's foot at 0)
tris = [[stand.data.vertices[i].co.copy() for i in f.vertices] for f in stand.data.polygons]
cen = lambda t: sum(t, Vector()) / len(t)
post_ = lambda c: abs(c.y) <= 6.6 and c.z >= 36
groups = [[p for t in tris if post_(cen(t)) and z0 <= cen(t).z < z1 for p in t] for z0, z1 in ((36, 104), (104, 1e9))]
EDGES = (0, 6, 12, 18, 24, 30, 1e9)
for s_ in (-1, 1):
    groups += [[p for t in tris if not post_(cen(t)) and a <= cen(t).y * s_ < b for p in t] for a, b in zip(EDGES, EDGES[1:])]
cb = bmesh.new()
for g in groups:
    if len(g) < 4: raise SystemExit(f"ANDIRON COLLISION: a part with {len(g)} points")
    hb = bmesh.new()
    for p in g: hb.verts.new(p)
    bmesh.ops.convex_hull(hb, input=hb.verts[:])
    for v in [v for v in hb.verts if not v.link_faces]: hb.verts.remove(v)
    me_ = bpy.data.meshes.new("hull"); hb.to_mesh(me_); hb.free(); cb.from_mesh(me_); bpy.data.meshes.remove(me_)
# the stand's own collision (a compressed mesh on a static body) takes the hulls, in the root's frame; the template's box goes
before = set(bpy.data.objects)
bpy.ops.import_scene.pynifly(filepath=os.path.join(ROOT, "meshes", "clutter", "common", "cauldronstand.nif"), import_animations=False)
new_ = [o for o in bpy.data.objects if o not in before]
scoll = next(o for o in new_ if o.type == 'MESH' and o.name.startswith("bhkCompressedMeshShape"))
for o in new_:
    if o is not scoll: bpy.data.objects.remove(o, do_unlink=True)
scoll.parent = None; scoll.matrix_world = Matrix.Identity(4)
cb.to_mesh(scoll.data); cb.free(); scoll.data.update()
for vg_ in list(scoll.vertex_groups): scoll.vertex_groups.remove(vg_)
scoll.pyn_collshape.bhkMaterial = "HEAVY_METAL"
con_ = [c for c in root.constraints if c.type == 'COPY_TRANSFORMS']
if len(con_) != 1: raise SystemExit(f"ANDIRON COLLISION: the template's root has {len(con_)} collision links")
con_[0].target = scoll
bpy.data.objects.remove(coll, do_unlink=True); coll = scoll
bpy.data.objects.remove(proto, do_unlink=True)
root["pynNodeName"] = name; root.name = name
for o in bpy.data.objects: o.select_set(o in (root, stand, coll, bsx))
bpy.context.view_layer.objects.active = root
os.makedirs(os.path.dirname(DST), exist_ok=True)
bpy.ops.export_scene.pynifly(filepath=DST)
print("EXPORTED", DST, "bounds", [round(c, 1) for c in lo], [round(c, 1) for c in hi], "collision tris", len(coll.data.polygons), "parts", len(groups), flush=True)
