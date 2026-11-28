"""Merge byte-identical vertices in the hall's generated meshes (the performance pass, 2026-11-23). Lossless: two vertices
merge only when their whole stored records are the same bytes (position, UV, normal, tangent, bitangent, colour: every
attribute the shape's vertex format holds), so every triangle still draws exactly what it drew.
Why: Blender's NIF export writes a vertex for every face corner, so the body came out at 118,131 vertices for 63,798
triangles, 41,000 of them copies of another; each copy is vertex work the GPU's cache cannot reuse. Vanilla's meshes and the
GPU guides alike index shared vertices once (meshoptimizer's remap; NifSkope 2.0's Remove Duplicate Vertices).

    python weld_nif.py <nif> [...]      rewrites each in place when something merges; prints what it did

Per shape (BSTriShape, BSMeshLODTriShape): the records the triangles use, each kept once in the order the triangles first
reach it, and the triangles pointed at them; vertices no triangle uses go too. Only those shapes' vertex count, data size,
vertex data and triangles change, and the header's sizes of their blocks; every other byte is copied. Refuses (exit 1,
file untouched) a NIF that is not SSE's (20.2.0.7, user 12, BS 100), a skinned shape, a shape with particle data, or any
shape type it does not know that carries geometry. Running it again changes nothing.
Before writing, its proof: every triangle, expanded to its three full records, is the same before and after, in the same
order; the triangle counts match; and the written file, read back by this parser, has every other block byte for byte.
"""
import struct, sys

SHAPES = ("BSTriShape", "BSMeshLODTriShape")
GEOMETRY = ("BSDynamicTriShape", "BSSubIndexTriShape", "NiTriShape", "NiTriStrips", "BSLODTriShape", "BSSegmentedTriShape")
NONE = 0xFFFFFFFF


class Refuse(Exception):
    pass


def read_nif(b):
    """the header's pieces and the blocks: (prefix up to the block sizes, sizes, rest of the header, blocks, footer)"""
    o = b.index(b"\n") + 1
    ver, endian, user, nblocks, bsver = struct.unpack_from("<IBIII", b, o)
    if (ver, endian, user, bsver) != (0x14020007, 1, 12, 100):
        raise Refuse(f"not an SSE NIF (version {ver:#x}, user {user}, BS {bsver})")
    o += 17
    for _ in range(3):                      # author, process script, export script (a byte's length each)
        o += 1 + b[o]
    (ntypes,) = struct.unpack_from("<H", b, o); o += 2
    types = []
    for _ in range(ntypes):
        (n,) = struct.unpack_from("<I", b, o); o += 4
        types.append(b[o:o + n].decode("latin1")); o += n
    idx = struct.unpack_from(f"<{nblocks}H", b, o); o += 2 * nblocks
    sizes_at = o
    sizes = list(struct.unpack_from(f"<{nblocks}I", b, o)); o += 4 * nblocks
    rest_at = o
    (nstr, _maxlen) = struct.unpack_from("<II", b, o); o += 8
    for _ in range(nstr):
        (n,) = struct.unpack_from("<I", b, o); o += 4 + n
    (ngroups,) = struct.unpack_from("<I", b, o); o += 4 + 4 * ngroups
    blocks = []
    for i in range(nblocks):
        blocks.append([types[idx[i] & 0x7FFF], b[o:o + sizes[i]]]); o += sizes[i]
    footer = b[o:]
    (nroots,) = struct.unpack_from("<I", footer, 0)
    if len(footer) != 4 + 4 * nroots:
        raise Refuse("the blocks do not end where the footer begins")
    return b[:sizes_at], b[rest_at:o - sum(sizes)], blocks, footer


def write_nif(prefix, rest, blocks, footer):
    return prefix + struct.pack(f"<{len(blocks)}I", *[len(d) for _, d in blocks]) + rest + b"".join(d for _, d in blocks) + footer


def shape_fields(d):
    """offsets in a BSTriShape block (SSE): where the vertex format starts; the vertex size, counts, and the data's span"""
    o = 4                                   # name
    (nx,) = struct.unpack_from("<I", d, o); o += 4 + 4 * nx    # extra data
    o += 4 + 4 + 52 + 4                     # controller, flags, transform, collision
    o += 16                                 # bounding sphere
    skin, _shader, _alpha = struct.unpack_from("<III", d, o); o += 12
    desc_at = o
    (desc,) = struct.unpack_from("<Q", d, o); o += 8
    ntri, nvert, dsize = struct.unpack_from("<HHI", d, o); o += 8
    vsize = (desc & 0xF) * 4
    if dsize and dsize != nvert * vsize + ntri * 6:
        raise Refuse(f"data size {dsize} is not {nvert} vertices of {vsize} and {ntri} triangles")
    return skin, desc_at, vsize, ntri, nvert, dsize, o


def weld_shape(d):
    """(new block, before, after) or None when nothing merges"""
    skin, desc_at, vsize, ntri, nvert, dsize, o = shape_fields(d)
    if not dsize:
        return None
    if skin != NONE:
        raise Refuse("a skinned shape")
    verts = [d[o + i * vsize:o + (i + 1) * vsize] for i in range(nvert)]
    t_at = o + nvert * vsize
    tris = struct.unpack_from(f"<{3 * ntri}H", d, t_at)
    after_tris = t_at + 6 * ntri
    (pdata,) = struct.unpack_from("<I", d, after_tris)
    if pdata:
        raise Refuse("a shape with particle data")
    new_of, kept = {}, []
    remap = []
    for i in tris:
        rec = verts[i]
        j = new_of.get(rec)
        if j is None:
            j = new_of[rec] = len(kept); kept.append(rec)
        remap.append(j)
    if len(kept) == nvert:
        return None
    # the proof: the same triangles, record for record, in the same order
    if [verts[i] for i in tris] != [kept[j] for j in remap] or len(remap) != 3 * ntri:
        raise Refuse("the welded triangles do not draw what the original drew")
    nd = (d[:desc_at + 8] + struct.pack("<HHI", ntri, len(kept), len(kept) * vsize + ntri * 6)
          + b"".join(kept) + struct.pack(f"<{3 * ntri}H", *remap) + d[after_tris:])
    return nd, nvert, len(kept)


def weld(path):
    b = open(path, "rb").read()
    prefix, rest, blocks, footer = read_nif(b)
    changed = []
    for blk in blocks:
        if blk[0] in GEOMETRY:
            raise Refuse(f"a {blk[0]}, which this does not weld")
        if blk[0] in SHAPES:
            r = weld_shape(blk[1])
            if r:
                changed.append((blk, r[1], r[2])); blk.append(blk[1]); blk[1] = r[0]
    if not changed:
        return f"{path}: nothing to merge"
    out = write_nif(prefix, rest, [(t, d) for t, d, *_ in blocks], footer)
    # read back: every block the same bytes as meant, the welded ones as built
    p2, r2, b2, f2 = read_nif(out)
    if (p2, r2, f2) != (prefix, rest, footer) or [d for _, d in b2] != [blk[1] for blk in blocks]:
        raise Refuse("the written file does not read back as built")
    for t, d, *orig in blocks:
        if orig:   # a welded shape: the same triangles, record for record, as the original block's
            _, _, vs, nt, nv, _, o = shape_fields(d); _, _, vs0, nt0, nv0, _, o0 = shape_fields(orig[0])
            tw = struct.unpack_from(f"<{3 * nt}H", d, o + nv * vs); t0 = struct.unpack_from(f"<{3 * nt0}H", orig[0], o0 + nv0 * vs0)
            if nt != nt0 or [d[o + i * vs:o + (i + 1) * vs] for i in tw] != [orig[0][o0 + i * vs0:o0 + (i + 1) * vs0] for i in t0]:
                raise Refuse("a welded shape does not read back drawing what it drew")
    open(path, "wb").write(out)
    before = sum(c[1] for c in changed); after = sum(c[2] for c in changed)
    return f"{path}: {len(changed)} shape(s) welded, {before} vertices -> {after} ({before - after} fewer), triangles unchanged"


def main():
    bad = 0
    for p in sys.argv[1:]:
        try:
            print(weld(p))
        except Refuse as e:
            print(f"REFUSED {p}: {e}"); bad += 1
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
