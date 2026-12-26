"""Our copies of vanilla's upper-class tables, their collision on the board where the place settings stand.
Vanilla's UpperTable01 and UpperTableBench02 share one table: a board at 56.48 inside a rim at 58.03, its collision a slab whose top
is the rim's (58.07, its four top corners) and four corner-post boxes to 59.19. A setting laid on the board rests 1.6 over it once
Havok moves it (a hand or a body in VR: HIGGS, PLANCK), where every vanilla table that carries settings (FarmTable01, CommonTable01,
CommonTableTwoBenches, NobleTableLongBench01) has its collision on its board (within 0.02). Our copies take the slab's top down to
the board; the posts, the rim's render and everything else vanilla's.
  bench: the tavern's long tables, UpperTableBench02 (table and both benches in one), also raised to the height NPCs' table idles are
    made for (2026-12-20, arms and mugs hovering over the table on FUS and MGO): its top is 23.9 over its seats (57.9), where every
    vanilla table NPCs sit at with the lean-on-table idles (IsTable: FarmTableBench02 with FarmTable01, CommonTableTwoBenches,
    NobleTableLongBench01, the Dwemer four-seater) has its 29.2..29.8 (63.0..63.6); the idles (aobartable*, NPC Animation Remix's)
    rest the forearms at 62..67 and set a mug down at about 63. The table half alone (everything within TABLE_Y of the long axis:
    the benches start at 70, nothing lies between) stretched upward by K, so its top reaches 63.3 as NobleTableLongBench01's; legs,
    braces and board in proportion, the benches, their seats and the four sit markers exactly vanilla's; its collision the same way.
  table: the kitchen's prep table, UpperTable01, at vanilla's height (no one sits at it).
    blender -b -P table_raise_nif.py -- <data root (meshes/)> <out.nif> [bench|table]
Then table_raise_check.py reads it back with PyNifly and fails on any difference from what it should hold."""
import sys, os, bpy, addon_utils, mathutils
addon_utils.enable("io_scene_nifly", default_set=True, persistent=True)
args = sys.argv[sys.argv.index("--") + 1:]
root, dst = args[:2]; kind = args[2] if len(args) > 2 else "bench"
SRC, RAISE = {"bench": ("uppertablebench02.nif", True), "table": ("uppertable01.nif", False)}[kind]
TOP0, TOP1, TABLE_Y = 57.9, 63.3, 65.0              # vanilla's top, the raised top, the table half's reach from the long axis
SLAB0, BOARD0 = 58.07, 56.48                        # vanilla's collision slab's top, its board
K = TOP1 / TOP0 if RAISE else 1.0
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
bpy.ops.import_scene.pynifly(filepath=os.path.join(root, "meshes", "clutter", "upperclass", SRC))
moved, lowered = {}, 0
for o in bpy.data.objects:
    if o.type != 'MESH': continue
    coll = bool(o.get("pynCollisionBlockname"))
    M, Mi = o.matrix_world, o.matrix_world.inverted(); n_ = 0
    for v in o.data.vertices:
        w = M @ v.co
        if abs(w.y) < TABLE_Y:
            if coll and abs(w.z - SLAB0) < 0.05: w.z = BOARD0; lowered += 1
            w.z *= K; v.co = Mi @ w; n_ += 1
    o.data.update(); moved[o.name] = (n_, len(o.data.vertices))
if lowered != 4: sys.exit(f"the collision slab's top: {lowered} vertices at {SLAB0}, wanted its four corners")
top = next(o for o in bpy.data.objects if o.get("pynRoot"))
print("KIND", kind, "MOVED", moved, "K", round(K, 5), "SLAB TOP", lowered)
os.makedirs(os.path.dirname(dst), exist_ok=True)
bpy.ops.object.select_all(action='SELECT'); bpy.context.view_layer.objects.active = top
bpy.ops.export_scene.pynifly(filepath=dst)
print("EXPORTED", dst)
