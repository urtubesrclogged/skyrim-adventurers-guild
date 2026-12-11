"""The crossed bargeboards' necks (guildhall_gen's crossed_board): one texture for the length of each neck, from the crossing
(the board's plait, AGH2XWRTrim's rows 285-440, in step with the board below it) to where the carved head starts (Whiterun's
own neck carving, AGH2XCarving, where wrhousewind01 maps it), the one growing out of the other along the neck: a height
blend (the deeper of the two carvings gives way first), so no line is drawn where one ends.

    python make_neck.py <dir with AGH2XWRTrim, AGH2XCarving (+ _n)> <out dir> [scale=2]
scale: each side that many times the 2K set's (the 4K pack, make_4k_pack.py, from its 4K trim and carving).

Its top half is the neck of the board rising towards +x in wrhousewind01 (the head on its +x side), its bottom half the other:
vanilla maps the two a little apart (u 0.447 and 0.456 at the crossing). Across each half: v 0 the board's lower edge, 1 its
upper; along: u 0 the crossing, 1 the head (48 of vanilla's units up its neck, 35.2 of ours). The installer's "Your Textures"
copy maps each neck back onto that carving instead (blender/neck_uv.py), so these constants are its too."""
import os, sys, tempfile
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_materials as mm

W, H = 1024, 512                       # each half: along the neck, across it
KV0, KV1 = 1 - 440 / 512, 1 - 285 / 512   # the plait's rows on the trim sheet (guildhall_gen's KNOT), v up
LU = 48 * (22 / 30) * (KV1 - KV0) / 22    # the plait's u over the neck: the board's own rate (square texels across its 22)
NECK = {1: (0.447, 0.00425), -1: (0.456, 0.00418)}   # vanilla's neck carving: u at the crossing, its fall per unit up the neck
HEAD_T = 48                               # and the head starts this far up it (the neck's u 1)
CV_TOP, CV_LOW = 0.037, 0.170             # and v at its upper and lower edges (the same along it)


def sample(img, u, v):
    """bilinear, u wrapping, v clamped; u, v in Blender's convention (v up)"""
    h, w = img.shape[:2]
    x = (u % 1.0) * w - 0.5; y = np.clip((1 - v) * h - 0.5, 0, h - 1)
    x0 = np.floor(x).astype(int); y0 = np.floor(y).astype(int); fx = (x - x0)[..., None]; fy = (y - y0)[..., None]
    x0 %= w; x1 = (x0 + 1) % w; y1 = np.minimum(y0 + 1, h - 1)
    return (img[y0, x0] * (1 - fx) * (1 - fy) + img[y0, x1] * fx * (1 - fy) + img[y1, x0] * (1 - fx) * fy + img[y1, x1] * fx * fy)


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def half(sv, tr, trn, ca, can):
    U, V = np.meshgrid((np.arange(W) + 0.5) / W, 1 - (np.arange(H) + 0.5) / H)
    pu, pv = U * LU, KV0 + V * (KV1 - KV0)
    u0, fall = NECK[sv]; cu, cv = u0 - fall * HEAD_T * U, CV_LOW + V * (CV_TOP - CV_LOW)
    pc, pn = sample(tr, pu, pv), sample(trn, pu, pv)
    cc, cn = sample(ca, cu, cv), sample(can, cu, cv)
    lum = lambda a: (a[..., :3] * [0.299, 0.587, 0.114]).sum(-1)
    hp, hc = lum(pc), lum(cc)
    hp = (hp - hp.mean()) / hp.std(); hc = (hc - hc.mean()) / hc.std()   # height: the carvings' light raised work against their dark grooves
    d = (2 * smooth(0.08, 0.92, U) - 1) * 1.6 + (hc - hp) * 0.35
    w = smooth(-0.3, 0.3, d)
    w = np.where(U < 0.04, 0, np.where(U > 0.96, 1, w))[..., None]          # (pure plait at the crossing, pure carving at the head)
    col = pc[..., :3] * (1 - w) + cc[..., :3] * w
    n = (pn[..., :3] * 2 - 1) * (1 - w) + (cn[..., :3] * 2 - 1) * w
    n = n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-4)
    nrm = np.dstack([(n + 1) / 2, pn[..., 3:] * (1 - w) + cn[..., 3:] * w])
    return col, nrm


def main():
    global W, H
    src, out = sys.argv[1:3]; work = tempfile.mkdtemp(); os.makedirs(out, exist_ok=True)
    k = int(dict(a.split("=", 1) for a in sys.argv[3:] if "=" in a).get("scale", 1)); W, H = W * k, H * k
    rd = lambda n: mm.read(os.path.join(src, n + ".dds"), work)
    tr, trn, ca, can = rd("AGH2XWRTrim"), rd("AGH2XWRTrim_n"), rd("AGH2XCarving"), rd("AGH2XCarving_n")
    (c1, n1), (c2, n2) = half(1, tr, trn, ca, can), half(-1, tr, trn, ca, can)
    mm.write(np.concatenate([c1, c2], 0), "AGH2XNeck", "BC7_UNORM", out, work)
    mm.write(np.concatenate([n1, n2], 0), "AGH2XNeck_n", "BC7_UNORM", out, work)
    print("made AGH2XNeck", W, "x", 2 * H)


if __name__ == "__main__":
    main()
