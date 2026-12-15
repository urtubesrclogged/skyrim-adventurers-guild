"""The hall's materials, palette C (an Isekai-style adventure guild in Skyrim, a balance of the two): limewash, near-black
timber, honey floors, warm stone, blue slate. Same names as make_hall_textures.py's AGH2*, so the NIFs need no change to take them.

  colour  Vanilla Remastered Ultimate (Nexus 138164, WaqasTopNotch), graded. 4K where it has 4K, else 2K
  normal  The New Normal 4.0.3 (Nexus 140662, Skytinerant), down to 2048 on the right sums: averaged as vectors, renormalised
  alpha   its alpha is nearly black (0.01-0.04), so without Community Shaders nothing would catch the light: specular comes from Ultimate's alpha, by SPEC's gain
Both authors allow asset use with credit, not in paid mods. Keep what this makes out of the public repository: they bar other sites.

    python make_materials.py <Ultimate textures dir> <New Normal textures dir> <out dir> [--4k|--built|--board] [name ...]
--4k: colour at the source's own size (only those with a 4K source). Without it, 2048.
--built: the built-in pieces' sets (the hall session's own copies of the bar kit, doors, fireplace, hatches and the wall iron, so they match on every install), by BUILT's sizes: a set's height, as the iron is two by one."""
import os, shutil, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageFilter

TEXCONV = "C:/Games/steamapps/common/SkyrimVR/tools/texconv/texconv.exe"
SOL, WR = "architecture/solitude/", "architecture/whiterun/"

DARK = dict(sat=0.35, tint=(0.66, 0.46, 0.31), bright=0.86, flat=0.3)          # near-black timber
# (2026-12-04) the plait band (wrtrims01's rows 285-440): its source is darker and redder than the carving's, so on DARK it read
# as a different wood beside the crossed heads (mean 0.138, 0.091, 0.056 against the carving's neck 0.172, 0.121, 0.080). DARK
# with the tint that lands its band on the carving's mean
DARK_TRIM = dict(DARK, tint=(0.822, 0.612, 0.443))
HONEY = dict(sat=0.7, tint=(1.3, 0.96, 0.62), bright=1.12)                     # the floors
WSTONE = dict(sat=0.45, tint=(1.14, 1.0, 0.84), bright=1.14, flat=0.3)         # warm sandstone
SPEC = [  # name, source, grade, specular gain
    ("AGH2Plaster", WR + "wrplasterint01", dict(flat=0.55, contrast=0.8, sat=0.25, tint=(1.1, 1.05, 0.95), bright=1.06), 0.6),   # (2026-11-02: 1.3 made it 0.90 where vanilla's Whiterun plaster is 0.73 and Solitude's stucco 0.53, under window lights of Lux's and vanilla's strength or less: white walls from 10:30 to 15:30)
    ("AGH2Beam", SOL + "swoodbeam01", DARK, 1.0), ("AGH2Beam2", SOL + "swoodbeam02", DARK, 1.0),
    ("AGH2Boards", WR + "wrfloorboards01", HONEY, 1.3), ("AGH2Planks2", SOL + "swoodfloor01", HONEY, 1.3),
    ("AGH2Blocks", WR + "wrstoneblocks01", WSTONE, 0.9), ("AGH2Trim", WR + "wrtrims01", dict(sat=0.6, tint=(1.1, 0.92, 0.7), bright=0.95), 1.0),
    ("AGH2Panel", WR + "wrcastlewoodpanel01", dict(sat=0.6, tint=(0.92, 0.62, 0.44), bright=0.8), 1.1),
    ("AGH2XStucco", SOL + "sstuccowall", dict(flat=0.7, contrast=0.7, sat=0.12, tint=(1.1, 1.05, 0.95), bright=1.3), 0.6),
    ("AGH2XWood", SOL + "swoodbeam01", DARK, 1.0), ("AGH2XPlanks", SOL + "swoodplanks01", DARK, 1.0),
    ("AGH2XStone", SOL + "sstonewall02", WSTONE, 0.9), ("AGH2XBase", SOL + "sstonebase01", WSTONE, 0.9), ("AGH2XTrim", SOL + "strims01", WSTONE, 0.9),
    ("AGH2XFloor", SOL + "sstonefloor01", WSTONE, 0.9), ("AGH2XSteps", SOL + "ssteps01", WSTONE, 0.9),
    # (colour only: its normal stays vanilla's, hall_nif's OWN; 2026-12-04 "less blue", from sat 0.9, tint (0.46, 0.6, 0.92), bright 0.95, at the same mean luminance)
    ("AGRoofSlate01", SOL + "sroofslate01", dict(sat=0.65, tint=(0.56, 0.65, 0.82), bright=0.878), None),
    # (2026-12-04, the outside's Nordic touches) the Hearthfire dragon finials on the end gables, the crossed bargeboard tips and the
    # plait band: Whiterun's carving, beam and trims, in the timber's own near-black (make_neck.py: the necks, from these two)
    ("AGH2XCarving", WR + "wrdragoncarvings01", DARK, 1.0), ("AGH2XWRBeam", WR + "wrwoodbeam01", DARK, 1.0), ("AGH2XWRTrim", WR + "wrtrims01", DARK_TRIM, 1.0),
    # (2026-11-03, the art audit: these three were still make_hall_textures' Real-ESRGAN set) ungraded, as they were; The New Normal has no
    # sdirt01, so the dirt's normal is Ultimate's own
    ("AGH2XMetal", SOL + "smetaldet01", {}, 1.0), ("AGH2XTile", SOL + "sdragontile01", {}, 0.9), ("AGH2XDirt", SOL + "sdirt01", {}, 0.9),
]
# --board: the Guild Board's sources (board/board_textures.py reads these four by name and crops them by pixel), as they stood on 2026-10-27
# when the board was approved: make_hall_textures' grades, on Ultimate's colour instead of Real-ESRGAN's, each matched to the old file's mean
# colour so the board keeps its look; their normals were vanilla's then and are copied over unchanged
BOARD = [("AGH2Beam", SOL + "swoodbeam01", dict(flat=0.4, tint=(1.16, 0.96, 0.84), bright=1.1)), ("AGH2Boards", WR + "wrfloorboards01", dict(bright=1.15)),
         ("AGH2Trim", WR + "wrtrims01", dict(bright=1.05)), ("AGH2XMetal", SOL + "smetaldet01", {})]
OLD = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "hall-private", "assets", "textures", "AdventurersGuild", "Hall2")


WALNUT = dict(sat=0.8, tint=(1.0, 0.8, 0.62), bright=0.92)                      # the bar: warm, a step lighter than the timber
IRONWOOD = dict(sat=0.55, tint=(0.82, 0.64, 0.5), bright=0.92)                  # doors: dark wood without browning their iron much
BUILT = [  # name, source, grade, specular gain, height, the set whose mean colour it must land on (the fireplace meets the shell's stone)
    ("AGH2Bar", "clutter/barset/bar01", WALNUT, 1.2, 2048, None),
    ("AGH2Door3", SOL + "sdoor03", IRONWOOD, 1.0, 2048, None), ("AGH2Door2", SOL + "sdoor02", IRONWOOD, 1.0, 2048, None),
    # (2026-11-19) the front and back doors, vanilla's Whiterun dragon door, as it looks: ungraded; its black
    # card behind the leaves wears Whiterun's wood beam
    ("AGH2DragonDoor", WR + "wrdoor01", {}, 1.0, 2048, None), ("AGH2DragonDoorBack", WR + "wrwoodbeam01", {}, 1.0, 1024, None),
    ("AGH2FireColumn", SOL + "sintcoloumn01", WSTONE, 0.9, 2048, WR + "wrstoneblocks01"), ("AGH2FireTop", SOL + "sintwalltop01", WSTONE, 0.9, 2048, WR + "wrstoneblocks01"),
    ("AGH2Farm", "architecture/farmhouse/farmhouse01", DARK, 1.0, 1024, None), ("AGH2Post", "architecture/farmhouse/woodpost02", DARK, 1.0, 1024, None),
    ("AGH2Sconce", "clutter/imperial/imperialwallsconce01", {}, 1.0, 1024, None),   # the iron of the torches, sconces and Imperial chandeliers, ungraded: vanilla's is 512 x 256, the torch's wood is 2K already
    # (2026-11-20, the secret room, ungraded as vanilla's) High Hrothgar's light pedestal (its column, its capital) and the Kilkreath
    # crystal's hands. (2026-12-06) The two pedestal normals that ship are not The New Normal 4.0.3's: they were made from Vanilla
    # Remastered - The New Normal Edition's (Nexus 153879, its "Skyrim Optimized" Part 2, 1K), so this with a 4.0.3 folder makes others
    ("AGH2HHColumn", "architecture/highhrothgar/hhcol01", {}, 1.0, 2048, None), ("AGH2HHCapital", "architecture/highhrothgar/hhwin01", {}, 1.0, 2048, None),
    ("AGH2Crystal", "clutter/dawnbreakerpedestal/crystalholders", {}, 1.0, 2048, None),
]


def read(path, work):
    """every channel as stored: texconv straight to PNG, no resize (WIC's resize spoils RGB where alpha is near 0)"""
    d = tempfile.mkdtemp(dir=work)
    subprocess.run([TEXCONV, "-nologo", "-y", "-ft", "png", "-f", "R8G8B8A8_UNORM", "-m", "1", "-o", d, path], check=True, capture_output=True)
    return np.asarray(Image.open(os.path.join(d, os.path.splitext(os.path.basename(path))[0] + ".png")).convert("RGBA")).astype(np.float32) / 255


def write(rgba, name, fmt, out, work):
    png = os.path.join(work, name + ".png"); Image.fromarray((np.clip(rgba, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA" if rgba.shape[2] == 4 else "RGB").save(png)
    subprocess.run([TEXCONV, "-nologo", "-y", "-f", fmt, "-m", "0", "-sepalpha", "-o", out, png], check=True, capture_output=True)


def grade(a, flat=0.0, contrast=1.0, sat=1.0, tint=(1, 1, 1), bright=1.0):
    """make_hall_textures' grade: large stains flattened (wrapped, so it still tiles), then graded"""
    # (the means per channel in float64 here and below: numpy sums a float32 column one value at a time, which at 4K (16.8M pixels) drifts
    # by up to 0.04 and shifted the 4K pack's stucco and plaster. At 2K it was at most 0.0045, a step in 255 (the plaster): the shipped
    # 2K, made before, are that close to what this makes now)
    h, w, _ = a.shape
    if flat > 0:
        big = Image.fromarray((np.tile(a, (3, 3, 1)) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(max(8, w // 24)))
        b = (np.asarray(big).astype(np.float32) / 255)[h:2 * h, w:2 * w]
        a = a - flat * (b - b.reshape(-1, 3).mean(0, dtype=np.float64))
    m = a.mean(); a = (a - m) * contrast + m
    lum = (a * [0.299, 0.587, 0.114]).sum(2, keepdims=True); a = lum + (a - lum) * sat
    return a * np.array(tint) * bright


def box(a, size):
    """down to size by halves, each a 2x2 average"""
    while a.shape[0] > size:
        h, w = a.shape[:2]
        a = (a[0:h:2, 0:w:2] + a[1:h:2, 0:w:2] + a[0:h:2, 1:w:2] + a[1:h:2, 1:w:2]) / 4
    return a


def fit(a, size):
    """colour or a channel to size: halves when it is larger; Lanczos when a source is smaller (a 1K normal stays calm)"""
    if a.shape[0] >= size: return box(a, size)
    u = (np.clip(a, 0, 1) * 65535).astype(np.uint16)
    wide = a.shape[1] * size // a.shape[0]
    ch = [np.asarray(Image.fromarray(u[..., k].astype(np.int32), "I").resize((wide, size), Image.BICUBIC), np.float32) / 65535 for k in range(a.shape[2])]
    return np.stack(ch, 2)


def normal(tnn, ult_alpha, gain, size):
    n = tnn[..., :3] * 2 - 1
    v = box(n, size) if n.shape[0] >= size else fit(tnn[..., :3], size) * 2 - 1
    L = np.maximum(np.linalg.norm(v, axis=2, keepdims=True), 1e-4)
    # the shorter the average, the rougher the patch: specular eased by it (Toksvig), which is what stops distant shimmer
    tok = np.clip(L, 0, 1) ** 2
    s = fit(ult_alpha[..., None], size)[..., 0] * gain * tok[..., 0]
    return np.dstack([(v / L + 1) / 2, np.clip(s, 0, 1)])


# (2026-12-14) a texture the hall tiles across open wall, every 256 units by its world position, that does not tile itself: its
# opposite edges meet in a hard line (Whiterun's plaster: a patch of fine crackle on its right edge stopped dead against smooth
# plaster beside the Heroes plaque, at y 768 on both of the hearth's side walls; its foot's rubble against its top band likewise).
# Vanilla's own meshes hide those edges at corners and trim; our flat walls cannot
SEAMLESS = {"AGH2Plaster"}
_SEAM = {}

def _blur(a, sigma):
    """a 2D gaussian blur that wraps round the edges (by FFT), as a tiling texture does"""
    fy, fx = np.fft.fftfreq(a.shape[0])[:, None], np.fft.fftfreq(a.shape[1])[None, :]
    return np.real(np.fft.ifft2(np.fft.fft2(a) * np.exp(-2 * (np.pi * sigma) ** 2 * (fx ** 2 + fy ** 2))))

def _cut(err, lo, hi):
    """the least-error path down err (rows) between columns lo and hi, a column a row, moving at most one a row"""
    e = err[:, lo:hi]; cum = e.copy()
    for r in range(1, len(e)):
        p = cum[r - 1]
        cum[r] += np.minimum(p, np.minimum(np.r_[np.inf, p[:-1]], np.r_[p[1:], np.inf]))
    path = np.empty(len(e), int); path[-1] = int(np.argmin(cum[-1]))
    for r in range(len(e) - 2, -1, -1):
        c = path[r + 1]; a_, b_ = max(c - 1, 0), min(c + 2, e.shape[1])
        path[r] = a_ + int(np.argmin(cum[r, a_:b_]))
    return path + lo

def _strip(a, b):
    """a mask over the middle columns: 1 between the least-error cuts either side of the middle (where b shows), 0 outside
    (where a shows); a and b are the same size, b continuous down the middle column and a across the edges"""
    n = a.shape[1]; c = n // 2
    d = _blur(((a - b) ** 2).sum(2), 2)
    left, right = _cut(d, c - n // 8, c - n // 48), _cut(d, c + n // 48 + 1, c + n // 8)
    cols = np.arange(n)[None, :]
    m = ((cols > left[:, None]) & (cols < right[:, None])).astype(np.float32)
    # (feathered across the cut by 1.5 of 1024: a hard step in one pixel would show as a line in the normal map's light)
    return np.clip(_blur(m, 1.5), 0, 1)

def seam_weights(name, rgb, n=1024):
    """the texture made to tile both ways, as weights over four copies of itself: as it is, moved half its width, half its height,
    and both. Moved half, its edges meet in the middle and its middle (which joins) lies along the edges; a strip of the unmoved
    copy covers the middle line, cut where the two differ least (Kwatra's graph cut, one seam at a time), first across, then down.
    Every map of the set takes the same weights at its own size, so the colour, the normal and the specular stay in register"""
    if name in _SEAM: return _SEAM[name]
    g = box(rgb, n) if rgb.shape[0] >= n else fit(rgb, n)
    ax = _strip(np.roll(g, n // 2, 1), g)
    x = (1 - ax[..., None]) * np.roll(g, n // 2, 1) + ax[..., None] * g
    ay = _strip(np.roll(x, n // 2, 0).transpose(1, 0, 2), x.transpose(1, 0, 2)).T
    ryx = np.roll(ax, n // 2, 0)
    _SEAM[name] = {(0, 0): ay * ax, (0, 1): ay * (1 - ax), (1, 0): (1 - ay) * ryx, (1, 1): (1 - ay) * (1 - ryx)}
    return _SEAM[name]

def seamless(a, w, is_normal=False):
    """a map (h x w x channels) laid over its half-moved copies by seam_weights' weights, resized to it; a normal's vectors
    renormalised"""
    h_, w_ = a.shape[:2]
    out = np.zeros_like(a)
    for (dy, dx), k in w.items():
        k = np.asarray(Image.fromarray(k.astype(np.float32), "F").resize((w_, h_), Image.BILINEAR))[..., None]
        out += k * np.roll(a, (dy * h_ // 2, dx * w_ // 2), (0, 1))
    if is_normal:
        v = out[..., :3] * 2 - 1; v /= np.maximum(np.linalg.norm(v, axis=2, keepdims=True), 1e-4); out[..., :3] = (v + 1) / 2
    return out


def main():
    a = sys.argv[1:]; big = "--4k" in a; built = "--built" in a; board = "--board" in a
    for f in ("--4k", "--built", "--board"):
        if f in a: a.remove(f)
    ult, tnn, out = a[:3]; only = set(a[3:]); os.makedirs(out, exist_ok=True); work = tempfile.mkdtemp()
    if board:
        for row in BOARD:
            name = row[0]
            if only and name not in only: continue
            c, k = board_colour(row, ult, work)
            write(c, name, "BC7_UNORM", out, work); shutil.copyfile(os.path.join(OLD, name + "_n.dds"), os.path.join(out, name + "_n.dds"))
            print("made", name, "matched by", k.round(3), flush=True); shutil.rmtree(work, ignore_errors=True); os.makedirs(work, exist_ok=True)
        return
    if built:
        for row in BUILT:
            if only and row[0] not in only: continue
            built_set(row, ult, tnn, out, work)
            print("made", row[0], row[4], flush=True); shutil.rmtree(work, ignore_errors=True); os.makedirs(work, exist_ok=True)
        return
    for row in SPEC:
        if only and row[0] not in only: continue
        u = read(os.path.join(ult, row[1] + ".dds"), work); size = u.shape[0] if big else 2048
        if big and size < 4096: continue
        spec_set(row, ult, tnn, out, work, size, None if big else 2048)
        print("made", row[0], size, flush=True); shutil.rmtree(work, ignore_errors=True); os.makedirs(work, exist_ok=True)


def board_colour(row, ult, work, size=2048):
    """one of BOARD's colours at size, matched to the old file's mean; and the factor it took"""
    name, src, g = row
    c = grade(box(read(os.path.join(ult, src + ".dds"), work)[..., :3], size), **g)
    old = read(os.path.join(OLD, name + ".dds"), work)[..., :3]
    k = old.reshape(-1, 3).mean(0, dtype=np.float64) / c.reshape(-1, 3).mean(0, dtype=np.float64)
    return c * k, k


def spec_set(row, ult, tnn, out, work, size=2048, nsize=2048):
    """one of SPEC's sets: its colour at size (height) and its normal at nsize; None makes neither (the 4K pack, make_4k_pack.py,
    makes each map at its own source's size)"""
    name, src, g, gain = row
    col = read(os.path.join(ult, src + ".dds"), work)[..., :3] if size or name in SEAMLESS else None
    w = seam_weights(name, col) if name in SEAMLESS else None
    if size: write(grade(box(seamless(col, w) if w else col, size), **g), name, "BC7_UNORM", out, work)
    if nsize and gain is not None:
        un = read(os.path.join(ult, src + "_n.dds"), work); tp = os.path.join(tnn, src + "_n.dds")
        t = read(tp, work) if os.path.exists(tp) else un                             # (no New Normal for it: Ultimate's own)
        if w: un, t = seamless(un, w, True), seamless(t, w, True)
        write(normal(t, un[..., 3], gain, nsize), name + "_n", "BC7_UNORM", out, work)


def built_set(row, ult, tnn, out, work, size=0, nsize=0):
    """one of BUILT's sets: its colour at size and its normal at nsize (0: the row's own size; None: not made)"""
    name, src, g, gain, own, like = row
    size = own if size == 0 else size; nsize = own if nsize == 0 else nsize
    if size:
        u = read(os.path.join(ult, src + ".dds"), work); c = grade(fit(u[..., :3], size), **g)
        if like:
            ref = grade(box(read(os.path.join(ult, like + ".dds"), work)[..., :3], 512), **g)
            c = c * ref.reshape(-1, 3).mean(0, dtype=np.float64) / c.reshape(-1, 3).mean(0, dtype=np.float64)
        cut = fit(u[..., 3:], size)
        if cut.min() < 0.5: c = np.dstack([c, cut])                                    # (a source whose alpha cuts: the Imperial chandelier's chains are alpha tested on the wall iron)
        write(c, name, "BC7_UNORM", out, work)
    if nsize:
        ua = read(os.path.join(ult, src + "_n.dds"), work)[..., 3]; t = read(os.path.join(tnn, src + "_n.dds"), work)
        write(normal(t, ua, gain, nsize), name + "_n", "BC7_UNORM", out, work)


if __name__ == "__main__":
    main()
