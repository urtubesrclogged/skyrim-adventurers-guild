"""The data root's meshes bake_clutter.py may open, one path a line, for the bake's cache key (build_hall.sh, mesh_cache.py hitset):
the template it builds on (the Bryling house), every baked piece's mesh, and every placed piece's (the books' face cull reads the
shelves and furniture near them). A superset: a piece the cull does not reach only costs a rebake when its mesh changes.
    python bake_inputs.py <hall2_interior.json> <data root>"""
import json, os, sys

src, root = sys.argv[1:3]
D = json.load(open(src))
rels = {"meshes/architecture/solitude/sbryling house.nif"}
rels |= {it["model"] for items in D.get("bake", {}).values() for it in items}
rels |= {pc["model"] for pc in D.get("pieces", []) if "markers" not in pc["model"]}
for r in sorted(rels):
    p = os.path.join(root, *r.split("/"))
    if os.path.isfile(p): print(p.replace("\\", "/"))
