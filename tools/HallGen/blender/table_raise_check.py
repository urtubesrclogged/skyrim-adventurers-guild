"""table_raise_nif.py's check, by PyNifly's own reader (an independent read of what Blender wrote), against vanilla's table
(bench: UpperTableBench02, table: UpperTable01): the BSX flags, the sit markers (place, heading, animation type, entries) and the
shape's textures exactly vanilla's; the collision the same kind on the same layer with the same per-triangle materials; every vertex
of the benches (render and collision) where vanilla has it; every vertex of the table half at vanilla's height times K (bench: 63.3
over 57.9; table: 1), but the collision slab's top, which is the board's; at the diners the rim at 63.3 (table: vanilla's 58.03)
and the board at 56.48 times K; and over the board the collision on it (within 0.05), where a place setting comes to rest.
Fails on any difference.
    python table_raise_check.py <vanilla's nif> <our copy.nif> [bench|table]"""
import sys, os
sys.path.insert(0, os.path.join(os.environ["APPDATA"], "Blender Foundation", "Blender", "5.2", "scripts", "addons", "io_scene_nifly"))
from pyn.pynifly import NifFile
TOP0, TOP1, TABLE_Y = 57.9, 63.3, 65.0
SLAB0, BOARD0 = 58.07, 56.48                       # vanilla's collision slab's top, its board
RAISE = (sys.argv[3] if len(sys.argv) > 3 else "bench") == "bench"
K = TOP1 / TOP0 if RAISE else 1.0
RIM1 = TOP1 if RAISE else 58.03                    # the rim at the diners
BOARD1 = BOARD0 * K                                # (where the place settings stand: the tavern's TBT, the kitchen's TK)
van, ours = NifFile(sys.argv[1]), NifFile(sys.argv[2])
bad = []


def extras(n):
    g = {}
    for e in n.rootNode.extra_data():
        if e.blockname == "BSXFlags": g["bsx"] = e.properties.integerData
        if e.blockname == "BSFurnitureMarkerNode":
            g["seats"] = sorted((tuple(round(c, 2) for c in m.offset), round(m.heading, 4), m.animation_type, m.entry_points)
                                for m in e.furniture_markers)
    return g


def colls(n):
    """each collision object: its body's physics, its shape's kind and, in world units over the root, its vertices (the body's
    own translation added: vanilla's is a bhkRigidBodyT carrying one, PyNifly writes a bhkRigidBody with it in the vertices)"""
    out = []
    for nm, nd in n.nodes.items():
        co = nd.collision_object
        if not co: continue
        b = co.body; p = b.properties; sh = b.shape; ch = getattr(sh, "child", None)
        t = list(getattr(p, "translation", [0, 0, 0])[:3]) if b.blockname == "bhkRigidBodyT" else [0, 0, 0]
        phys = (p.collisionFilter_layer, p.motionSystem, p.qualityType, round(p.mass, 3), round(p.friction, 3), round(p.restitution, 3))
        V = [tuple((v[k] + t[k]) * HS for k in range(3)) for v in ch.vertices] if ch is not None else []
        out.append((phys, sh.blockname, ch and ch.blockname, V, list(ch.triangles) if ch is not None else [],
                    sorted(ch.material_ids) if ch is not None else []))
    return out


HS = 69.99125                                     # Havok's unit in game units (Skyrim SE: HAVOC_SCALE_FACTOR)
ev, eo = extras(van), extras(ours)
if ev != eo: bad.append(f"extras differ: vanilla {ev} ours {eo}")
cv, co_ = colls(van), colls(ours)
if len(cv) != 1 or len(co_) != 1: bad.append(f"collision objects: vanilla {len(cv)} ours {len(co_)}")
else:
    (vp, vs, vc, vv, vt, vm), (op, os_, oc, ov, ot, om) = cv[0], co_[0]
    if (vp, vs, vc) != (op, os_, oc): bad.append(f"collision kind or physics: vanilla {(vp, vs, vc)} ours {(op, os_, oc)}")
    if vm != om: bad.append(f"collision materials differ: {sorted(set(vm))} vs {sorted(set(om))}")
    if len(vt) != len(ot): bad.append(f"collision triangles: vanilla {len(vt)} ours {len(ot)}")
    want = [(v[0], v[1], (BOARD0 if abs(v[2] - SLAB0) < 0.05 else v[2]) * K if abs(v[1]) < TABLE_Y else v[2]) for v in vv]
    miss = [w for w in want if not any(max(abs(w[k] - g[k]) for k in range(3)) < 0.2 for g in ov)]
    if miss or len(ov) != len(want): bad.append(f"collision vertices: {len(miss)} of {len(want)} not where they should be (ours {len(ov)}): {[tuple(round(c, 1) for c in m) for m in miss[:4]]}")
    print(f"collision: {len(ov)} vertices, {len(ot)} triangles, table half's top {max(v[2] for v in ov if abs(v[1]) < TABLE_Y):.1f} (vanilla {max(v[2] for v in vv if abs(v[1]) < TABLE_Y):.1f})")

sv, so = van.shapes, ours.shapes
if len(sv) != len(so): bad.append(f"shapes: vanilla {len(sv)} ours {len(so)}")
for a, b in zip(sv, so):
    if {k: v.lower() for k, v in a.textures.items() if v} != {k: v.lower() for k, v in b.textures.items() if v}: bad.append(f"textures differ on {a.name}")
    def world(s):
        t = s.transform; R = t.rotation; tr = t.translation; sc = t.scale
        return [tuple((R[i][0] * p[0] + R[i][1] * p[1] + R[i][2] * p[2]) * sc + tr[i] for i in range(3)) for p in s.verts]
    wa, wb = world(a), world(b)
    if len(wa) != len(wb): bad.append(f"{a.name}: vertices vanilla {len(wa)} ours {len(wb)}"); continue
    want = sorted((round(p[0], 2), round(p[1], 2), round(p[2] * K if abs(p[1]) < TABLE_Y else p[2], 2)) for p in wa)
    got = sorted((round(p[0], 2), round(p[1], 2), round(p[2], 2)) for p in wb)
    off = sum(1 for w, g in zip(want, got) if max(abs(w[k] - g[k]) for k in range(3)) > 0.03)
    if off: bad.append(f"{a.name}: {off} of {len(want)} vertices not where they should be")
    def surface(W, tris, x, y):          # the highest face over (x, y) in the table half (its board is a few big quads: no vertex inside)
        best = None
        for i, j, k in tris:
            A, B, C = W[i], W[j], W[k]
            d = (B[1] - C[1]) * (A[0] - C[0]) + (C[0] - B[0]) * (A[1] - C[1])
            if abs(d) < 1e-9: continue
            l1 = ((B[1] - C[1]) * (x - C[0]) + (C[0] - B[0]) * (y - C[1])) / d; l2 = ((C[1] - A[1]) * (x - C[0]) + (A[0] - C[0]) * (y - C[1])) / d
            if min(l1, l2, 1 - l1 - l2) < -1e-6: continue
            z = l1 * A[2] + l2 * B[2] + (1 - l1 - l2) * C[2]
            if z < 75 and (best is None or z > best): best = z
        return best
    # at each diner (the sit markers' x): the rim along the table's edge (y 52..53, where the idles' forearms and mug land, 34..39
    # ahead of the sitter at 92), what the other tables' tops (63.0..63.6) compare with; and the board inside it (where plates stand)
    T_a, T_b = list(a.tris), list(b.tris)
    rim = lambda W, T: [max(surface(W, T, x, s * y) or 0 for y in (52, 52.5, 53)) for x in (-36, 36) for s in (-1, 1)]
    board = lambda W, T: [surface(W, T, x, s * 40) for x in (-36, 36) for s in (-1, 1)]
    ra, rb, ba, bb = rim(wa, T_a), rim(wb, T_b), board(wa, T_a), board(wb, T_b)
    bench = max((p[2] for p in wb if abs(p[1]) >= TABLE_Y), default=None)
    print(f"render {b.name}: {len(wb)} vertices; at the diners the rim {[round(z, 2) for z in rb]} (vanilla {[round(z, 2) for z in ra]}), "
          f"the board {[round(z or 0, 2) for z in bb]} (vanilla {[round(z or 0, 2) for z in ba]}); the corner posts' caps "
          f"{max(p[2] for p in wb if abs(p[1]) < TABLE_Y):.2f}; the benches' top {bench if bench is None else round(bench, 2)}")
    if max(abs(z - RIM1) for z in rb) > 0.25: bad.append(f"the rim at the diners {rb}, wanted {RIM1}")
    if any(z is None or abs(z - BOARD1) > 0.1 for z in bb): bad.append(f"the board at the diners {bb}, wanted {BOARD1}")
# over the board (inside the rim, |x| 85, |y| 45), the collision on it: where a setting Havok has moved comes to rest
if len(co_) == 1:
    ov, ot = co_[0][3], co_[0][4]
    cb = [surface(ov, ot, x, y) for x in range(-85, 86, 17) for y in range(-45, 46, 15)]
    print(f"collision over the board: {min(z or 0 for z in cb):.2f}..{max(z or 0 for z in cb):.2f} (the board {BOARD1:.2f})")
    if any(z is None or abs(z - BOARD1) > 0.05 for z in cb): bad.append(f"the collision over the board {sorted(set(round(z or 0, 2) for z in cb))}, wanted {BOARD1:.2f}")
print("TABLE COPY", "OK" if not bad else "MISMATCH:\n  " + "\n  ".join(bad))
sys.exit(1 if bad else 0)
