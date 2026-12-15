"""Rebuild a mesh only when what it is made from changed (the build took too long). By content, never by date: the mesh's export, the script that builds it,
the arguments, and every file in the render root's own texture folder, whose hall_nif.py may read. A hit touches the mesh, so fresh_check.py passes it: the hash has just proved it belongs to this
export. A miss costs a rebuild; a false hit would be the stale mesh that kept the windows' outside from the game, so anything in doubt goes in the key.
(2026-11-23, "don't build the same thing twice") Every mesh built is kept in <keys dir>/store/, named by the key of what it was made from:
a mesh made from the same inputs before, by either hall's site, a --check or an earlier commit (an undo), is copied from there, not
built again. The key hashes each input file by its name and bytes, not its folder, so a --check's work folder and the build's share it.
A mesh's own key file (<name>.key, the key before the store, which hashed the folders too) still counts once: a mesh it proves current
goes into the store, so the meshes built before the store are not built again. Store entries no hit or build touched in 60 days go.
    python mesh_cache.py hit <keys dir> <out.nif> <texture dir> <inputs and arguments...>    exit 0: the mesh is current (copied in from the store if need be); 1: build it
    python mesh_cache.py put <keys dir> <out.nif> <texture dir> <inputs and arguments...>    after a good build
A step that makes several meshes in one run (bake_clutter.py, one per room) is kept as a set, its out a pattern (<dir>/AGHall2Bake*.nif):
the set's folder in the store holds every file the run made, and a hit restores each and deletes any file the pattern matches that the
set does not hold (a room that no longer has a bake keeps no old one).
    python mesh_cache.py hitset <keys dir> <dir/pattern> <texture dir> <inputs and arguments...>
    python mesh_cache.py putset <keys dir> <dir/pattern> <texture dir> <inputs and arguments...>"""
import glob, hashlib, os, shutil, sys, time
mode, keys, out, tex = sys.argv[1:5]; rest = sys.argv[5:]
KEEP_DAYS = 60


def add(h, p):
    with open(p, "rb") as f:
        while (b := f.read(1 << 20)): h.update(b)


def digest(p):
    h = hashlib.blake2b(digest_size=20); add(h, p); return h.hexdigest()


def texture_print(h):
    if os.environ.get("MESH_TEX_FP"):   # (build_hall.sh: the folder's print, by content, made once per build; hashing it for every mesh
        h.update(os.environ["MESH_TEX_FP"].encode())   # was most of the meshes' time when nothing had changed)
    else:
        for p in sorted(glob.glob(os.path.join(tex, "*"))):
            if os.path.isfile(p): h.update(os.path.basename(p).lower().encode()); add(h, p)


def key_of(by_name):
    """by_name: a file argument counts as its name and bytes (the store's key); else as the whole argument (the key before it)"""
    h = hashlib.blake2b(digest_size=20)
    for a in rest:
        if os.path.isfile(a):
            h.update((os.path.basename(a).lower() if by_name else a).encode()); add(h, a)
        else:
            h.update(a.encode())
    texture_print(h)
    return h.hexdigest()


def copy_checked(src, dst):
    """src to dst through a temporary file, refusing a copy whose bytes differ"""
    tmp = dst + ".part"
    shutil.copyfile(src, tmp)
    if digest(tmp) != digest(src):
        os.remove(tmp); sys.exit(f"mesh_cache: copying {src} to {dst} did not copy it")
    os.replace(tmp, dst)


def prune(store):
    now = time.time()
    for p in glob.glob(os.path.join(store, "*")):
        if p.endswith(".part"): continue   # (another job's copy in flight: it renames or removes it itself)
        try:
            if now - os.path.getmtime(p) > KEEP_DAYS * 86400:
                shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)
        except FileNotFoundError: pass     # (pruned by a job running beside this one)


key = key_of(True)
store = os.path.join(keys, "store")

if mode in ("hitset", "putset"):
    pat = os.path.basename(out); odir = os.path.dirname(out)
    sd = os.path.join(store, key + "." + pat.replace("*", "_") + ".set")    # (the pattern in the name: a set never meets a single mesh's key)
    have = {os.path.basename(p): p for p in glob.glob(out)}
    if mode == "putset":
        if not have: sys.exit(f"mesh_cache: nothing matches {out} to keep")
        tmp = sd + ".part"; shutil.rmtree(tmp, ignore_errors=True); os.makedirs(tmp)
        for n, p in have.items(): copy_checked(p, os.path.join(tmp, n))
        shutil.rmtree(sd, ignore_errors=True); os.replace(tmp, sd); prune(store); sys.exit(0)
    if not os.path.isdir(sd): sys.exit(1)
    kept = {n: os.path.join(sd, n) for n in os.listdir(sd)}
    for n, p in have.items():
        if n not in kept: os.remove(p)                              # (made by an earlier set, not this one)
    os.makedirs(odir, exist_ok=True)
    for n, s in kept.items():
        d = os.path.join(odir, n)
        if not (os.path.isfile(d) and digest(d) == digest(s)): copy_checked(s, d)
        os.utime(d)
    os.utime(sd); sys.exit(0)

stored = os.path.join(store, key + ".nif")
name = os.path.basename(out).lower(); os.makedirs(store, exist_ok=True); k = os.path.join(keys, name + ".key")

if mode == "put":
    copy_checked(out, stored)
    prune(store)
    open(k, "w").write(key_of(False) + "\n" + digest(out)); sys.exit(0)

if os.path.isfile(stored):
    if not (os.path.isfile(out) and digest(out) == digest(stored)):
        os.makedirs(os.path.dirname(out) or ".", exist_ok=True); copy_checked(stored, out)
    os.utime(out); os.utime(stored)
    sys.exit(0)
# a mesh built before the store, its key file proving it current: into the store
try:
    was, mesh = open(k).read().split()
    ok = os.path.isfile(out) and was == key_of(False) and digest(out) == mesh
except (OSError, ValueError): ok = False
if ok:
    copy_checked(out, stored); os.utime(out)
sys.exit(0 if ok else 1)
