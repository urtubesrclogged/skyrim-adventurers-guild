"""The gable heads' necks mapped back onto Whiterun's own neck carving, for the installer's "Your Textures" copy (package.py, before
retarget_nif.py points AGH2XNeck at wrdragoncarvings01): the neck's texture (textures/make_neck.py) is a picture of that carving
region, one half per hand, with the board's plait grown into it, so each neck UV has an exact place on the carving, the one
wrhousewind01's own neck uses, and the player's carving runs from the crossing into the head without a seam. Both axes of that
mapping reverse (a half turn in UV space), so the vertices' tangents and bitangents are negated with it and the normal map
keeps its relief. Only those bytes of the neck shapes change; every other byte of the file is the original's.
    python neck_uv.py <in .nif> <out .nif>
Exit 1 if the file has no neck shape, or a neck does not read as make_neck lays it out."""
import os, struct, sys
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "textures"))
from make_neck import NECK, CV_TOP, CV_LOW, HEAD_T

STEM = b"agh2xneck"


def parse(b):
    """the header's block types and sizes, then each block as (type, start, size)"""
    i = b.index(b"\n") + 1; i += 4 + 1 + 4                       # (version, endian, user version)
    nb = struct.unpack("<I", b[i:i + 4])[0]; i += 4; uv2 = struct.unpack("<I", b[i:i + 4])[0]; i += 4
    for _ in range(3): i += 1 + b[i]
    if uv2 >= 130: i += 1 + b[i]
    if uv2 >= 151: i += 1 + b[i]
    nt = struct.unpack("<H", b[i:i + 2])[0]; i += 2; T = []
    for _ in range(nt):
        l = struct.unpack("<I", b[i:i + 4])[0]; T.append(b[i + 4:i + 4 + l].decode("latin1")); i += 4 + l
    idx = list(struct.unpack(f"<{nb}H", b[i:i + 2 * nb])); i += 2 * nb
    sizes = list(struct.unpack(f"<{nb}I", b[i:i + 4 * nb])); i += 4 * nb
    ns, _ = struct.unpack("<II", b[i:i + 8]); i += 8
    for _ in range(ns):
        l = struct.unpack("<I", b[i:i + 4])[0]; i += 4 + l
    ng = struct.unpack("<I", b[i:i + 4])[0]; i += 4 + 4 * ng
    if uv2 != 100: sys.exit(f"NECKUV not a Skyrim SE mesh (user version 2 {uv2})")
    blocks, p = [], i
    for k in range(nb):
        blocks.append((T[idx[k] & 0x7FFF], p, sizes[k])); p += sizes[k]
    return blocks


def net_end(b, p):
    """past NiObjectNET: its name, extra data refs and controller"""
    return p + 8 + 4 * struct.unpack("<I", b[p + 4:p + 8])[0] + 4


def neck_shapes(b, blocks):
    """the BSTriShapes whose shader wears the neck's texture set"""
    sets = {k for k, (t, p, s) in enumerate(blocks) if t == "BSShaderTextureSet" and STEM in b[p:p + s].lower()}
    props = set()
    for k, (t, p, s) in enumerate(blocks):
        if t == "BSLightingShaderProperty":
            q = net_end(b, p + 4) + 4 + 4 + 8 + 8                  # (its shader type; flags 1 and 2, uv offset and scale)
            if struct.unpack("<i", b[q:q + 4])[0] in sets: props.add(k)
    out = []
    for k, (t, p, s) in enumerate(blocks):
        if t != "BSTriShape": continue
        q = net_end(b, p) + 4 + 12 + 36 + 4 + 4 + 16 + 4          # NiAVObject (flags, translation, rotation, scale, collision); bound, skin
        if struct.unpack("<i", b[q:q + 4])[0] not in props: continue
        q += 4 + 4                                                 # (shader, alpha)
        desc = struct.unpack("<Q", b[q:q + 8])[0]; q += 8
        ntri, nv = struct.unpack("<HH", b[q:q + 4]); q += 4
        ds = struct.unpack("<I", b[q:q + 4])[0]; q += 4
        vs = (desc & 0xF) * 4
        if ds != nv * vs + ntri * 6: sys.exit(f"NECKUV block {k}: data size {ds}, not {nv} vertices of {vs} and {ntri} triangles")
        out.append(dict(block=k, at=q, nv=nv, vs=vs, uv=((desc >> 8) & 0xF) * 4, nrm=((desc >> 16) & 0xF) * 4,
                        tan=((desc >> 20) & 0xF) * 4, flags=desc >> 44,
                        tris=np.frombuffer(b, "<u2", ntri * 3, q + nv * vs).reshape(-1, 3)))
    return sets, props, out


def remap(b, sh):
    """one neck shape's vertex data with its UVs on the carving and its tangent frame turned with them"""
    nv, vs = sh["nv"], sh["vs"]
    if sh["uv"] != 16 or not sh["flags"] & 0x10:
        sys.exit("NECKUV expected full-precision positions with a bitangent x after them, UVs at 16, and tangents")
    a = np.frombuffer(b, np.uint8, nv * vs, sh["at"]).reshape(nv, vs).copy()
    uv = a[:, 16:20].copy().view("<f2").astype(np.float64).reshape(nv, 2)
    # each triangle's half from where it lies on the texture (the export shifts UVs by whole tiles): the picture's top half
    # (NIF v, down, 0..0.5 of a tile) is make_neck's +x hand, the bottom its -x; U, V each corner's place in its half (V up)
    half = np.zeros(nv, int); U = np.full(nv, np.nan); V = np.full(nv, np.nan)
    for t in sh["tris"]:
        mu, mv = uv[t, 0].mean(), uv[t, 1].mean()
        base = np.floor(mv / 0.5) * 0.5; s = 1 if int(round(base / 0.5)) % 2 == 0 else -1
        u_ = uv[t, 0] - np.floor(mu); v_ = 1 - (uv[t, 1] - base) / 0.5
        for i, x, y in zip(t, u_, v_):
            if half[i] not in (0, s) or not (np.isnan(U[i]) or abs(U[i] - x) + abs(V[i] - y) < 1e-3):
                sys.exit(f"NECKUV block {sh['block']}: vertex {i} lies in two places on the neck's texture")
            half[i], U[i], V[i] = s, x, y
    if (half == 0).any(): sys.exit(f"NECKUV block {sh['block']}: a vertex in no triangle")
    if U.min() < -1e-3 or U.max() > 1 + 1e-3 or V.min() < -1e-3 or V.max() > 1 + 1e-3:
        sys.exit(f"NECKUV block {sh['block']}: UVs outside the neck's halves (u {U.min():.3f}..{U.max():.3f}, v {V.min():.3f}..{V.max():.3f})")
    u0 = np.where(half > 0, NECK[1][0], NECK[-1][0]); fall = np.where(half > 0, NECK[1][1], NECK[-1][1])
    cu = u0 - fall * HEAD_T * U; cv = 1 - (CV_LOW + V * (CV_TOP - CV_LOW))   # (make_neck's carving sample, in NIF's v down)
    a[:, 16:20] = np.stack([cu, cv], 1).astype("<f2").view(np.uint8).reshape(nv, 4)
    # the tangent frame: tangent (3 bytes at its offset), bitangent (x the float after the position, y the normal's 4th byte,
    # z the tangent's 4th) all negated; a byte b holds b / 127.5 - 1, so its negation is 255 - b
    a[:, 12:16] = (-a[:, 12:16].copy().view("<f4")).view(np.uint8)
    a[:, sh["nrm"] + 3] = 255 - a[:, sh["nrm"] + 3]
    a[:, sh["tan"]:sh["tan"] + 4] = 255 - a[:, sh["tan"]:sh["tan"] + 4]
    return a.tobytes(), half


def main():
    src, dst = sys.argv[1:3]
    b = open(src, "rb").read()
    sets, props, shapes = neck_shapes(b, parse(b))
    if not shapes: print(f"NECKUV {os.path.basename(src)}: no neck shape"); sys.exit(1)
    out = bytearray(b)
    for sh in shapes:
        nb_, half = remap(b, sh)
        out[sh["at"]:sh["at"] + len(nb_)] = nb_
        print(f"NECKUV {os.path.basename(src)} block {sh['block']}: {sh['nv']} vertices ({(half > 0).sum()} of the +x hand, {(half < 0).sum()} of the -x) on the carving")
    os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
    open(dst, "wb").write(bytes(out))


if __name__ == "__main__":
    main()
