"""The hall's load doors, our copies of vanilla's animated doors (own_copies.py, plans/DOORS.md, 2026-11-19): each a real load door that
must open as vanilla's does, so its copy keeps vanilla's structure: the same shapes, the same nodes carrying collision, a controller on
its root with vanilla's sequences (Open, Close). Compared with vanilla's own mesh, not with a list of numbers.
    python door_nif_check.py <meshes/AdventurersGuild/Hall2> <clean Data root>        a gate that read no door fails too"""
import os, sys
A = os.path.join(os.environ["APPDATA"], "Blender Foundation", "Blender", "5.2", "scripts", "addons", "io_scene_nifly"); sys.path.insert(0, A)
from pyn.pynifly import NifFile
NifFile.Load(os.path.join(A, "pyn", "NiflyDLL.dll"))
DOORS = {"AGH2Cwrdragondoor01.nif": "architecture/whiterun/wrdragondoor01.nif",              # the front and back doors
         "AGH2Cshouseintdoor02load.nif": "architecture/solitude/doors/shouseintdoor02load.nif"}   # the basement's pair
def shape(p):
    n = NifFile(p); r = n.rootNode; c = getattr(r, "controller", None)
    seqs = sorted(c.sequences.keys()) if c is not None and hasattr(c, "sequences") else []
    return (sorted(s.name for s in n.shapes), sorted(k for k, v in n.nodes.items() if getattr(v, "collision_object", None)), seqs)
bad = read = 0
for f, v in DOORS.items():
    ours, theirs = shape(os.path.join(sys.argv[1], f)), shape(os.path.join(sys.argv[2], "meshes", *v.split("/"))); read += 1
    print("DOOR", f, len(ours[0]), "shapes,", len(ours[1]), "nodes with collision, sequences", ours[2])
    if ours != theirs or not {"Open", "Close"} <= set(ours[2]):
        bad += 1; print("  FAIL DOOR", f, "differs from vanilla's", v, ":", theirs)
if not read: print("FAIL DOOR: read no door"); bad += 1
sys.exit(1 if bad else 0)
