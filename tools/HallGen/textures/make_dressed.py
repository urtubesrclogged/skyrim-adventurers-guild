"""Dressed stone (the basement's secret door, its frame): the walls' own blocks, AGH2Blocks, a step darker, so the frame reads as
the same stone, cut and set apart from the wall round it. The darkening is in linear light (the render it was chosen from:
the blocks' colour times 0.62, 0.60, 0.58), stored back in sRGB. Its normal is the blocks' own, copied.
    python make_dressed.py <dir holding AGH2Blocks.dds and AGH2Blocks_n.dds> <out dir>"""
import os, shutil, subprocess, sys, tempfile
import numpy as np
from PIL import Image
TEXCONV = "C:/Games/steamapps/common/SkyrimVR/tools/texconv/texconv.exe"
SRC, OUT = sys.argv[1], sys.argv[2]; os.makedirs(OUT, exist_ok=True); work = tempfile.mkdtemp()
MUL = np.array([0.62, 0.60, 0.58], np.float32)
subprocess.run([TEXCONV, "-nologo", "-y", "-ft", "png", "-f", "R8G8B8A8_UNORM", "-m", "1", "-o", work, os.path.join(SRC, "AGH2Blocks.dds")], check=True, capture_output=True)
a = np.asarray(Image.open(os.path.join(work, "AGH2Blocks.png")).convert("RGBA")).astype(np.float32) / 255
s = a[..., :3]
lin = np.where(s <= 0.04045, s / 12.92, ((s + 0.055) / 1.055) ** 2.4) * MUL
a[..., :3] = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * np.power(np.maximum(lin, 0), 1 / 2.4) - 0.055)
png = os.path.join(work, "AGH2Dressed.png"); Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA").save(png)
subprocess.run([TEXCONV, "-nologo", "-y", "-f", "BC7_UNORM", "-m", "0", "-sepalpha", "-o", OUT, png], check=True, capture_output=True)
shutil.copyfile(os.path.join(SRC, "AGH2Blocks_n.dds"), os.path.join(OUT, "AGH2Dressed_n.dds"))
print("made AGH2Dressed from AGH2Blocks", a.shape, "mean", a[..., :3].reshape(-1, 3).mean(0).round(3))
