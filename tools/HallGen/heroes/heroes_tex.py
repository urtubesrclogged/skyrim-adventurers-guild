"""The Heroes of the Guild plaque's textures: Windhelm's kings' plaque (vanilla's whkings.dds, the plaque under Harald's
statue) with its inscription taken off and the Guild's roll carved in its place, and the carved pieces' atlas, which the
player's own entry is laid out from at run time (heroes_nif.py makes their meshes; AG's DLL places them, HeroesPlaque.cpp).

The plaque's own sheet: its face in the top 1640 rows (of 2048), its sides below. The plaque is stretched STR times
taller than Windhelm's, so the face is composed upright at 1640 * STR rows and squashed to 1640: the lettering stands
true on the mesh. The inscription is erased (the dark strokes over the stone, filled with the stone round them and the
grain of a letter-free band), the knot moved from the middle to under the title and made smaller, and the roll carved in
Cyrodiil (the font AG's pages use): the title, then per entry the name (large, bold), province and year, and the honor,
with a ruled lozenge between entries. The sixth entry is the player's and is not in the texture: its rule is.

Windhelm's face is 982 x 806 on its sheet, so on ours it is blown up about two times: its stone keeps only its large shapes
(the light and shade, the bevel, the broken edges) and takes its grain at full size from vanilla's Windhelm rough stone
(whstonerough2, from the same folder as whkings.dds), its cracks filled, at the strength of Windhelm's own grain.

The normal map is vanilla's, erased and moved the same way, its grain the rough stone's, with the carving's own normals
added (green down, the specular in alpha, as vanilla's).

The atlas (AGH2HeroesCarving): each piece carved as a decal over the stone: dark where the carving goes in, a pale lit
lip below, with alpha. Its colour and alpha are chosen so that, blended over the plaque's stone (whose mean grey is
measured here), the result is the stone multiplied by the same carving the texture's own letters have.

    python heroes_tex.py <whkings.dds> <whkings_n.dds> <font.otf> <out dir> [scale=1|2] [png=<preview dir>]
-> <out>/AGH2HeroesPlaque.dds, _n.dds, AGH2HeroesCarving.dds, _n.dds (2048; scale 2: 4096, the 4K pack's), and with scale 1
<out>/heroes_tex.json: the atlas' pieces and the entry's lines, in the upright canvas' pixels (heroes_nif.py turns them
into the plaque's frame)"""
import json, os, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as nd

KINGS, KINGS_N, FONT, OUT = sys.argv[1:5]
OPT = dict(a.split("=", 1) for a in sys.argv[5:] if "=" in a)
SCALE = int(OPT.get("scale", 1)); PNG = OPT.get("png")
TEXCONV = os.environ.get("TEXCONV") or "C:/Games/steamapps/common/SkyrimVR/tools/texconv/texconv.exe"
os.makedirs(OUT, exist_ok=True)
WORK = tempfile.mkdtemp(prefix="agheroes_")

# ---------------------------------------------------------------- the roll (approved 2026-12-13)
ROLL = [("VIBIA SALLUSTIA", "CYRODIIL", "4E 26", "GUARDIAN OF THE GOLD ROAD"),
        ("RELDAS OMAVEL", "MORROWIND", "4E 63", "BANE OF THE QUARRA"),
        ("KAZHIRA", "ELSWEYR", "4E 100", "CHAMPION OF THE MANE"),
        ("ISABEAU MERRAND", "HIGH ROCK", "4E 136", "SHIELD OF THE ILIAC BAY"),
        ("JAHRAD", "HAMMERFELL", "4E 173", "SWORD OF HEGATHE")]
TITLE = "HEROES OF THE GUILD"
SEP = "  \u2013  "                       # between province and year
PLAYER_PROVINCE = "SKYRIM"
HONORS = {"defender": "DEFENDER OF SKYRIM", "slayer": "DEFENDER OF SKYRIM AND SLAYER OF ALDUIN"}
NAME_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ'-"
DIGITS = "0123456789"
# the lines, in Windhelm's face pixels (982 wide): (size, weight, y of the line's middle); an entry's lines below its top
TOP, SLOT = 325, 142
NAME, DETAIL, HONOR = (48, 1.3, 0), (27, 0.45, 40), (26, 0.4, 67)
TITLE_L = (60, 1.1, 170)
DIAMOND_Y = 102                         # vanilla's diamond, over the title
RULE_DY, RULE_HW = 101, 85
MAXW = 1420                             # the widest a line may be (2K pixels); a longer one is set smaller

# ---------------------------------------------------------------- the sheets
X0, X1, Y0, Y1 = 1046, 2028, 14, 820    # the face on Windhelm's sheet (the plaque's front)
SY1 = 1701                              # its sides: rows 820..1701
TW = 2048 * SCALE; FH = 1640 * SCALE; STR = 1.733; CH = int(FH * STR)
K = TW / 982.0                          # Windhelm's face pixels to ours
SS = 2 if SCALE == 1 else 1             # the lettering drawn this much larger, then reduced


def read(p):
    """a DDS as stored, every channel (texconv to PNG)"""
    subprocess.run([TEXCONV, "-nologo", "-y", "-ft", "png", "-f", "R8G8B8A8_UNORM", "-o", WORK, p], check=True, capture_output=True)
    q = os.path.join(WORK, os.path.splitext(os.path.basename(p))[0] + ".png")
    return np.asarray(Image.open(q).convert("RGBA")).astype(np.float32) / 255.0


def write(a, name):
    png = os.path.join(WORK, name + ".png")
    Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA" if a.shape[2] == 4 else "RGB").save(png)
    subprocess.run([TEXCONV, "-nologo", "-y", "-f", "BC7_UNORM", "-m", "0", "-sepalpha", "-o", OUT, png], check=True, capture_output=True)
    if PNG:
        os.makedirs(PNG, exist_ok=True); Image.open(png).save(os.path.join(PNG, name + ".png"))


def resize(a, w, h):
    return np.stack([np.asarray(Image.fromarray(a[..., c]).resize((w, h), Image.BICUBIC)) for c in range(a.shape[2])], 2)


kings = read(KINGS)
if kings.shape[0] != 2048: kings = resize(kings, 2048, 2048)
kn = read(KINGS_N); kn = resize(kn, 2048, 2048)           # (vanilla's normal map is 1K: brought to the colour's frame)

# ---------------------------------------------------------------- the inscription off (the face, Windhelm's pixels)
q = kings[Y0:Y1, X0:X1, :3].copy(); qn = kn[Y0:Y1, X0:X1].copy()
L = q.mean(2) * 255; B = nd.gaussian_filter(L, 14)
H_, W_ = L.shape
# vanilla's inscription: the diamond over the name, HARALD (pale, raised), the reign line and the four lines of the body
TEXT = [(68, 142, 436, 528), (132, 238, 246, 724), (276, 362, 186, 806), (404, 656, 104, 896)]   # rows, columns
DIAMOND = (68, 142, 436, 528)
keep = np.zeros(L.shape, bool)
for (a_, b_, c_, e_) in TEXT: keep[a_:b_, c_:e_] = True
strokes = (np.abs(L - B) > 13) & keep                      # (dark strokes and the pale raised letters both)
mask = nd.binary_closing(nd.binary_dilation(strokes, iterations=4), iterations=3) & nd.binary_dilation(keep, iterations=6)
w8 = (~mask).astype(np.float32)
SHIFTS = [(0, 36), (0, -36), (0, 72), (0, -72), (28, 0), (-28, 0), (0, 108), (0, -108), (56, 36), (-56, -36), (0, 150), (0, -150), (0, 220), (0, -220),
          (130, 0), (-130, 0), (260, 0), (-260, 0), (300, 40), (-300, -40), (130, 220), (-130, -220), (260, 300), (-260, -300)]
src_of = np.full(L.shape, -1, np.int32); todo = mask.copy()
for k_, (sy_, sx_) in enumerate(SHIFTS):                   # for each stroke pixel, the nearest shift whose pixel is stone
    ok = todo & ~np.roll(mask, (-sy_, -sx_), (0, 1))
    src_of[ok] = k_; todo &= ~ok


def erase(img):
    """the strokes filled: the stone round them (a weighted blur), with the fine grain of the stone just beside each
    stroke laid over it"""
    fill = np.zeros_like(img); got = np.zeros(img.shape[:2], bool)
    for sg in (16, 40, 100, 250):                          # (wider where the strokes were dense: no stone within reach)
        wt = nd.gaussian_filter(w8, sg); ok = (wt > 0.05) & ~got
        for c in range(img.shape[2]): fill[..., c][ok] = (nd.gaussian_filter(img[..., c] * w8, sg) / np.maximum(wt, 1e-6))[ok]
        got |= ok
    hp = img - np.stack([nd.gaussian_filter(img[..., c], 5) for c in range(img.shape[2])], 2)
    hf = np.zeros_like(img)
    for k_, (sy_, sx_) in enumerate(SHIFTS):
        sel_ = src_of == k_
        hf[sel_] = np.roll(hp, (-sy_, -sx_), (0, 1))[sel_]
    soft = nd.gaussian_filter(mask.astype(np.float32), 2)[..., None]
    return img * (1 - soft) + (fill + hf * 0.7) * soft


def even(img, flat=0.9, target=0.36):
    """the large stains in the inscription's field evened toward one grey and its grit softened, so the carving reads all
    down it (vanilla's plaque is dark and blotched); the bevelled border keeps its light and shade"""
    lum = img.mean(2)
    big = nd.gaussian_filter(lum, 40)
    yy, xx = np.mgrid[0:img.shape[0], 0:img.shape[1]]
    inside = np.clip(np.minimum.reduce([(xx - 60) / 60, (img.shape[1] - 60 - xx) / 60, (yy - 50) / 50, (img.shape[0] - 60 - yy) / 60]), 0, 1)
    detail = img - np.stack([nd.gaussian_filter(img[..., c], 6) for c in range(img.shape[2])], 2)
    return img + (flat * (target - big) * inside)[..., None]


# which way the normal map's green runs, read from vanilla's own dark letters (cut in: the surface falls into each stroke)
dark = (L < B - 13) & keep
hgt = -nd.gaussian_filter(dark.astype(np.float32), 2)
gy = np.gradient(hgt, axis=0); gx = np.gradient(hgt, axis=1)
sel = np.abs(gy) > 0.02
G_DOWN = float(np.mean((qn[..., 1][sel] - 0.5) * -gy[sel])) > 0   # (green holds -dh/drow: "down")
R_SIGN = 1.0 if float(np.mean((qn[..., 0][np.abs(gx) > 0.02] - 0.5) * -gx[np.abs(gx) > 0.02])) > 0 else -1.0
print("vanilla's normal map: green", "down" if G_DOWN else "up", "red", "+" if R_SIGN > 0 else "-", flush=True)

clean = even(erase(q)); cleann = erase(qn)
face = resize(clean, TW, FH); facen = resize(cleann, TW, FH)
# vanilla's diamond, over the title as it stood over Harald's name, at its own proportions (the face is squashed STR on the sheet)
a_, b_, c_, e_ = DIAMOND; dw, dh = int((e_ - c_) * K), int((b_ - a_) * K / STR)
dy = int((DIAMOND_Y - (b_ - a_) / 2) * K / STR); dx = (TW - dw) // 2
dsoft = resize(nd.gaussian_filter(mask[a_:b_, c_:e_].astype(np.float32), 3)[..., None], dw, dh)
for img, src in ((face, q), (facen, qn)):
    img[dy:dy + dh, dx:dx + dw] = img[dy:dy + dh, dx:dx + dw] * (1 - dsoft) + resize(src[a_:b_, c_:e_], dw, dh) * dsoft

# ---------------------------------------------------------------- the grain, at full size
ROUGH = os.path.join(os.path.dirname(KINGS), "whstonerough2.dds")
SPLIT = 8 * SCALE                                          # (the face's own detail finer than this is the upscale's blur)


def lowpass(img, sg):
    return np.stack([nd.gaussian_filter(img[..., c], sg) for c in range(img.shape[2])], 2)


rough = read(ROUGH)[..., :3]; roughn = read(os.path.splitext(ROUGH)[0] + "_n.dds")
if roughn.shape[:2] != rough.shape[:2]: roughn = resize(roughn, rough.shape[1], rough.shape[0])   # (its normal map is 1K)
rl = rough.mean(2)
# its cracks: very dark, thin (gone in a closing 13 wide) and long and narrow, not its round pits; then grown a little along
# the dark and thin, which joins the hairline between them; filled from the stone beside them, as the inscription was
thin_ = rl - nd.grey_closing(rl, size=(13, 13))
dark_ = nd.binary_closing((thin_ < -0.2) & (rl < np.percentile(rl, 6)), iterations=2)
lab, n_ = nd.label(dark_, structure=np.ones((3, 3))); area_ = nd.sum(dark_, lab, range(1, n_ + 1))
crack = np.zeros_like(dark_)
for i_, sl in enumerate(nd.find_objects(lab)):
    h_, w_ = sl[0].stop - sl[0].start, sl[1].stop - sl[1].start
    if max(h_, w_) > 60 and area_[i_] / (h_ * w_) < 0.2: crack |= lab == i_ + 1
crack = nd.binary_dilation(crack, iterations=30, mask=thin_ < -0.07) | crack
crack = nd.binary_dilation(crack, iterations=3)
for img in (rough, roughn):
    todo = crack.copy()
    for sh in ((0, 64), (0, -64), (64, 0), (-64, 0), (0, 128), (0, -128), (128, 0), (-128, 0), (96, 96), (-96, -96)):
        src = np.roll(img, sh, (0, 1)); ok = todo & ~np.roll(crack, sh, (0, 1))
        img[ok] = src[ok]; todo &= ~ok
# squashed STR as the face is, so it stands true on the mesh (its slopes up and down flattened by the same)
# (tiled before it is resized, so the resize runs across the joins and leaves no seam at them)
reps = (-(-FH * STR // (rough.shape[0] * SCALE)) + 1, -(-TW // (rough.shape[1] * SCALE)))
reps = (int(reps[0]), int(reps[1]))
rh_ = int(round(rough.shape[0] * reps[0] * SCALE / STR)); rw_ = rough.shape[1] * reps[1] * SCALE
rough = resize(np.tile(rough, (*reps, 1)), rw_, rh_)[:FH, :TW]; roughn = resize(np.tile(roughn, (*reps, 1)), rw_, rh_)[:FH, :TW]
# the grain's strength: Windhelm's own, measured on its plain stone (no inscription) at the same split, in its own pixels
plain = ~nd.binary_dilation(keep, iterations=20)
plain[:40] = plain[-40:] = False; plain[:, :40] = plain[:, -40:] = False
vg = (L / 255.0 - nd.gaussian_filter(L / 255.0, SPLIT / K))[plain].std()
rg = rough.mean(2) - nd.gaussian_filter(rough.mean(2), SPLIT)
grain = rg * (0.75 * vg / max(rg.std(), 1e-6))   # (a little under it: the small lines must read through it)
gn = roughn[..., :3] - lowpass(roughn[..., :3], SPLIT); gn[..., 1] /= STR
# over the face's field, not its rim (the bevel and the broken edge keep Windhelm's own)
yy, xx = np.mgrid[0:FH, 0:TW]; m_ = 70 * K
field = np.clip(np.minimum.reduce([(xx - m_) / m_, (TW - m_ - xx) / m_, (yy - m_) / m_, (FH - m_ - yy) / m_]), 0, 1)
field = nd.gaussian_filter(field, 10 * SCALE)[..., None]
face_low = lowpass(face, SPLIT); facen_low = lowpass(facen[..., :3], SPLIT)   # (the grain goes on below, with the lettering)
print("grain: Windhelm's", round(float(vg), 4), "cracks filled", int(crack.sum()), "px", flush=True)

# ---------------------------------------------------------------- the lettering, upright
fonts = {}
def font(size):
    if size not in fonts: fonts[size] = ImageFont.truetype(FONT, size)
    return fonts[size]
def fit(t, size):
    """the size a line is set at: its own, or smaller until it is no wider than MAXW"""
    s = size * K
    while font(int(s)).getlength(t) > MAXW * SCALE and s > 10: s -= SCALE   # (in 2K steps: the 4K sets each line as the 2K does)
    return s

im = Image.new("L", (TW * SS, CH * SS), 0); d = ImageDraw.Draw(im); CX = TW / 2
def text(t, spec, y):
    size, weight, _ = spec; s = fit(t, size)
    d.text((CX * SS, y * K * SS), t, fill=255, font=font(int(s * SS)), anchor="mm", stroke_width=int(weight * K * SS), stroke_fill=255)
def rule(y):
    cx, cy, hw = CX * SS, y * K * SS, RULE_HW * K * SS; th = 2.4 * K * SS; r = 7 * K * SS
    d.rectangle((cx - hw, cy - th, cx - r * 1.9, cy + th), fill=255); d.rectangle((cx + r * 1.9, cy - th, cx + hw, cy + th), fill=255)
    d.polygon([(cx - r, cy), (cx, cy - r), (cx + r, cy), (cx, cy + r)], fill=255)
text(TITLE, TITLE_L, TITLE_L[2])
for i, (nm, prov, yr, hon) in enumerate(ROLL):
    y = TOP + i * SLOT
    text(nm, NAME, y + NAME[2]); text(prov + SEP + yr, DETAIL, y + DETAIL[2]); text(hon, HONOR, y + HONOR[2])
    rule(y + RULE_DY)                                      # (the last one stands over the player's entry)
m = np.asarray(im.resize((TW, FH), Image.LANCZOS)).astype(np.float32) / 255.0

# the grain laid on, quieter under the lettering and over the player's entry (its pieces are carved over the stone as it is
# here, and its small lines must read as the roll's do)
quiet = nd.binary_dilation(m > 0.2, iterations=6 * SCALE)
y6 = TOP + len(ROLL) * SLOT
quiet[int((y6 - 25) * K / STR):int((y6 + HONOR[2] + 25) * K / STR), int(CX - MAXW * SCALE / 2):int(CX + MAXW * SCALE / 2)] = True
quiet = (1 - 0.6 * nd.gaussian_filter(quiet.astype(np.float32), 12 * SCALE))[..., None]
face = face * (1 - field) + (face_low + grain[..., None] * quiet) * field
fv = facen.copy(); fv[..., :3] = facen_low + gn * quiet
facen = facen * (1 - field) + fv * field
v_ = facen[..., :3] * 2 - 1; v_ /= np.maximum(np.linalg.norm(v_, axis=2, keepdims=True), 1e-4); facen[..., :3] = v_ * 0.5 + 0.5
MEAN = float(face.mean())                                  # the stone's grey, for the decal's blend
ROLL_PX = 5 * SCALE


def carve(m, roll):
    """the carving's factor on the stone: in where the letters are, shaded under their top edges, lit on their bottom lips"""
    up = np.roll(m, -roll, 0); dn = np.roll(m, roll, 0)
    return 1 - 0.82 * m - np.clip(m - dn, 0, 1) * 0.35 + np.clip(m - up, 0, 1) * 0.5


def carve_n(m, depth):
    """the carving's normals, tangent space (the convention vanilla's map was read to have)"""
    h = -nd.gaussian_filter(m, 1.2 * SCALE) * depth
    nx = -np.gradient(h, axis=1) * R_SIGN; ny = -np.gradient(h, axis=0) * (1 if G_DOWN else -1)
    return nx, ny


def add_normals(base, nx, ny):
    v = base[..., :3] * 2 - 1
    v = v + np.stack([nx, ny, np.zeros_like(nx)], 2)
    v = v / np.maximum(np.linalg.norm(v, axis=2, keepdims=True), 1e-4)
    out = base.copy(); out[..., :3] = v * 0.5 + 0.5
    return out


face = face * carve(m, ROLL_PX)[..., None]
nx, ny = carve_n(m, 6.0)
facen = add_normals(facen, nx, ny)

sheet = np.zeros((TW, TW, 3), np.float32); sheetn = np.zeros((TW, TW, 4), np.float32)
sheet[:FH] = face; sheetn[:FH] = facen
sheet[FH:] = resize(kings[820:SY1, X0:X1, :3], TW, TW - FH); sheetn[FH:] = resize(kn[820:SY1, X0:X1], TW, TW - FH)
write(sheet, "AGH2HeroesPlaque"); write(sheetn, "AGH2HeroesPlaque_n")

# ---------------------------------------------------------------- the carved pieces (the player's entry)
# each piece drawn upright at the size its line is set at, left on its pen, on its baseline; packed in rows
AS = 2048 * SCALE; PAD = 14 * SCALE
pieces = [(c, NAME, c) for c in NAME_CHARS] + [(c, DETAIL, "d" + c) for c in DIGITS] + [(PLAYER_PROVINCE + SEP + "4E ", DETAIL, "prefix")]
pieces += [(t, HONOR, k) for k, t in HONORS.items()]
atlas = np.zeros((AS, AS), np.float32); x, y, rowh = PAD, PAD, 0; meta = {}
for t, spec, key in pieces:
    size, weight, _ = spec
    s = size * K if key not in HONORS else fit(t, size)
    f = font(int(s * SS)); sw = int(weight * K * SS)
    l_, t_, r_, b_ = f.getbbox(t, anchor="ls", stroke_width=sw)
    # (a cell's size in 2K pixels, then scaled: the 4K atlas is the 2K one's layout exactly, so the pieces' UVs serve both)
    w = (int((r_ - l_) / 2) + 28) * SCALE; h = (int((b_ - t_) / 2) + 28) * SCALE   # (drawn at 4K pixels either way)
    if x + w > AS: x, y, rowh = PAD, y + rowh + PAD, 0
    if y + h > AS: raise SystemExit("the atlas is full")
    g = Image.new("L", (w * SS, h * SS), 0)
    ImageDraw.Draw(g).text((PAD * SS - l_, PAD * SS - t_), t, fill=255, font=f, anchor="ls", stroke_width=sw, stroke_fill=255)
    atlas[y:y + h, x:x + w] = np.asarray(g.resize((w, h), Image.LANCZOS)).astype(np.float32) / 255.0
    pen = (x + PAD - l_ / SS, y + PAD - t_ / SS)           # the pen's place (on the baseline) in the atlas
    meta[key] = {"text": t, "cell": [x, y, x + w, y + h], "pen": list(pen), "adv": font(int(s)).getlength(t) / SCALE,
                 "size": s / SCALE}
    x += w + PAD; rowh = max(rowh, h)
kk = carve(atlas, int(round(ROLL_PX * STR)))               # (upright here: the texture's roll is in its squashed rows)
dark_ = np.clip(1 - kk, 0, 1); lit_ = np.clip((kk - 1) * MEAN / max(1e-3, 1 - MEAN), 0, 1)
col = np.where(kk >= 1, 1.0, 0.0)
rgba = np.stack([col, col, col, np.maximum(dark_, lit_)], 2)
write(rgba, "AGH2HeroesCarving")
nx, ny = carve_n(atlas, 6.0)
flat = np.zeros((AS, AS, 4), np.float32); flat[..., :3] = (0.5, 0.5, 1.0); flat[..., 3] = float(kn[Y0:Y1, X0:X1, 3].mean())
write(add_normals(flat, nx, ny), "AGH2HeroesCarving_n")

if SCALE == 1:
    # the entry's lines: each line's middle (as the texture's lines are drawn, anchored "mm") and the baseline that gives
    y6 = TOP + len(ROLL) * SLOT; lines = {}
    for nm, spec, sample in (("name", NAME, "A"), ("detail", DETAIL, "S"), ("honor", HONOR, "D")):
        size, weight, dy = spec; f = font(int(size * K)); sw = int(weight * K)
        mid = (y6 + dy) * K
        base = mid + (f.getbbox(sample, anchor="mm", stroke_width=sw)[1] - f.getbbox(sample, anchor="ls", stroke_width=sw)[1])
        lines[nm] = {"mid": mid, "baseline": base}
    meta["space"] = {"adv": font(int(NAME[0] * K)).getlength(" ")}
    json.dump({"canvas": [TW, CH], "face_rows": FH, "stretch": STR, "centre_x": CX, "maxw": MAXW, "atlas": AS,
               "stone_mean": MEAN, "lines": lines, "pieces": meta, "name_chars": NAME_CHARS},
              open(os.path.join(OUT, "heroes_tex.json"), "w"), indent=1)
print("made", "4K" if SCALE == 2 else "2K", "into", OUT, "stone mean", round(MEAN, 3), flush=True)
