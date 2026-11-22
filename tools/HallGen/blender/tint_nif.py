"""A copy of a mesh with its glow retinted (own_copies.py: the ward's lit crystal and its halo, 2026-11-21). A lit shape
(BSLightingShaderProperty) takes the colour and strength as its emissive colour and multiple; an effect shape
(BSEffectShaderProperty) as its base colour and its scale. Shader type, flags and textures stay as they were.
    python tint_nif.py <src nif> <dst nif> <r> <g> <b> <strength>          exit 1 if no shape took the tint"""
import os, shutil, struct, sys
A = os.path.join(os.environ["APPDATA"], "Blender Foundation", "Blender", "5.2", "scripts", "addons", "io_scene_nifly")
sys.path.insert(0, A)
from pyn.pynifly import NifFile
NifFile.Load(os.path.join(A, "pyn", "NiflyDLL.dll"))
src, dst = sys.argv[1], sys.argv[2]; r, g, b, k = map(float, sys.argv[3:7])
os.makedirs(os.path.dirname(dst), exist_ok=True); shutil.copyfile(src, dst)
f = NifFile(dst); n = 0; raw = []
for s in f.shapes:
    sh = s.shader; pr = sh.properties
    if sh.blockname == "BSLightingShaderProperty":
        pr.Emissive_Color[0], pr.Emissive_Color[1], pr.Emissive_Color[2] = r, g, b; pr.Emissive_Mult = k
        sh.write_properties(); n += 1
    elif sh.blockname == "BSEffectShaderProperty":
        # (nifly cannot write an effect shader's block: its base colour, its scale and its soft falloff depth are six floats in a
        # row in the file, SSE's layout; found and rewritten there, and read back below)
        raw.append((struct.pack("<6f", *list(pr.baseColor), pr.baseColorScale, pr.softFalloffDepth),
                    struct.pack("<6f", r, g, b, pr.baseColor[3], k, pr.softFalloffDepth)))
f.save()
if raw:
    d = open(dst, "rb").read()
    for old, new in raw:
        if d.count(old) != 1: print(f"FAIL {os.path.basename(dst)}: an effect shader's colour found {d.count(old)} times, not once"); sys.exit(1)
        d = d.replace(old, new); n += 1
    open(dst, "wb").write(d)
# (read back from the written file: a tint that did not reach the file fails here, not in the headset)
back = NifFile(dst); ok = 0
for s in back.shapes:
    pr = s.shader.properties
    c = list(pr.Emissive_Color)[:3] if s.shader.blockname == "BSLightingShaderProperty" else list(pr.baseColor)[:3] if s.shader.blockname == "BSEffectShaderProperty" else None
    if c and all(abs(a - e) < 1e-3 for a, e in zip(c, (r, g, b))): ok += 1
print(f"TINT {os.path.basename(src)} -> {os.path.basename(dst)}: {n} shapes set, {ok} read back ({r}, {g}, {b}) x {k}")
sys.exit(0 if n and ok == n else 1)
