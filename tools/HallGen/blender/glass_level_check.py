"""The windows' glass glows no brighter than vanilla's clear glass (2026-11-29: the panes at p90 1.34, 4 to 7 times vanilla's, glared white on
Community Shaders with bloom and auto exposure). Every pane shape on the day glass (AGH2GlassDay_g), measured as the game multiplies it: diffuse by
glow by Emissive_Color by Emissive_Mult, over the texels its UVs cover, before the region's light. Vanilla's Solitude window (slgcwalwin01) measures
p90 0.68 the same way; its mean is lower because it takes in the lead, so the glass is held to the p90, not the mean.
    python glass_level_check.py <meshes dir> <build dir>        FAIL lines, exit 1; a gate that read no pane fails too"""
import glob, os, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw
A = os.path.join(os.environ["APPDATA"], "Blender Foundation", "Blender", "5.2", "scripts", "addons", "io_scene_nifly"); sys.path.insert(0, A)
from pyn.pynifly import NifFile
NifFile.Load(os.path.join(A, "pyn", "NiflyDLL.dll"))
TEXCONV = "C:/Games/steamapps/common/SkyrimVR/tools/texconv/texconv.exe"
P90_MAX = 0.70        # vanilla's clear glass, p90 0.68, and BC1's rounding
PEAK_MAX = 1.0        # past 1.0 a pane only clips or blooms
MD, BUILD = sys.argv[1], sys.argv[2]
tmp = tempfile.mkdtemp(); cache = {}
lum = lambda a: 0.2126 * a[..., 0] + 0.7152 * a[..., 1] + 0.0722 * a[..., 2]


def texture(rel):
    p = os.path.join(BUILD, rel.replace("\\", "/"))
    if p.lower() not in cache:
        if not os.path.isfile(p): return None
        subprocess.run([TEXCONV, "-nologo", "-y", "-ft", "png", "-m", "1", "-o", tmp, p], check=True, capture_output=True)
        png = os.path.join(tmp, os.path.splitext(os.path.basename(p))[0] + ".png")
        cache[p.lower()] = np.asarray(Image.open(png).convert("RGB"), np.float32) / 255
    return cache[p.lower()]


bad = n = 0
def fail(m):
    global bad; bad += 1; print("FAIL GLASS", m)


for f in sorted(glob.glob(os.path.join(MD, "*.nif"))):
    if b"AGH2GlassDay_g" not in open(f, "rb").read(): continue
    for s in NifFile(f).shapes:
        t = s.textures
        if "agh2glassday_g" not in t.get("Glow", "").lower(): continue
        where = f"{os.path.basename(f)}:{s.name}"
        g, d = texture(t["Glow"]), texture(t.get("Diffuse", ""))
        if g is None or d is None: fail(f"{where}: its diffuse or glow is not in the build ({t.get('Diffuse')}, {t['Glow']})"); continue
        H, W = g.shape[:2]; d = np.asarray(Image.fromarray((d * 255 + 0.5).astype(np.uint8)).resize((W, H)), np.float32) / 255
        mask = Image.new("L", (W, H), 0); dr = ImageDraw.Draw(mask)
        for tri in s.tris: dr.polygon([(s.uvs[i][0] * W, s.uvs[i][1] * H) for i in tri], fill=255)
        m = np.asarray(mask) > 0
        if not m.any(): fail(f"{where}: its UVs cover no texel of the glass"); continue
        pr = s.shader.properties
        e = lum(d * g * np.array(pr.Emissive_Color[:3], np.float32) * pr.Emissive_Mult)[m]
        p90, peak = np.percentile(e, 90), np.percentile(e, 99.9); n += 1
        print(f"{where}: mean {e.mean():.3f}, p90 {p90:.3f}, p99.9 {peak:.3f} over {m.sum()} texels")
        if p90 > P90_MAX: fail(f"{where}: p90 {p90:.3f} over vanilla's clear glass ({P90_MAX})")
        if peak >= PEAK_MAX: fail(f"{where}: p99.9 {peak:.3f} at or over {PEAK_MAX}: it clips, and glares under bloom")
if not n: fail(f"no pane on AGH2GlassDay_g read in {MD}: a gate that read nothing has passed nothing")
print(f"glass: {n} pane shapes measured, {bad} failures")
sys.exit(1 if bad else 0)
