#!/bin/bash
# The Heroes of the Guild plaque's assets: its textures and the carving atlas (heroes_tex.py), the plaque's and the carved pieces'
# meshes (heroes_nif.py), into tools/hall-private/prebuilt (build_hall.sh lays them in the build and the data root), and the layout
# the DLL sets the player's entry by (config/SKSE/Plugins/AdventurersGuild/heroes.json, HeroesPlaque.cpp). Made from vanilla's
# Windhelm plaque, kept in tools/hall-private/heroes/src: whkings.dds, whkings_n.dds, the grain's whstonerough2.dds and
# whstonerough2_n.dds (Skyrim - Textures, architecture/windhelm) and whwallharald.nif (Skyrim - Meshes). The 4K pack makes its own textures (make_4k_pack.py heroes=).
#   bash tools/HallGen/heroes/make_heroes.sh [png]     (png: the textures' previews too, into tools/hall-private/heroes/png)
set -euo pipefail
HG="$(cd "$(dirname "$0")/.." && { pwd -W 2>/dev/null || pwd; })"; source "$HG/env.sh"
H="$HALL_PRIVATE/heroes"; SRC="$H/src"; C="$HALL_WORK/data-root"
PT="$HALL_PRIVATE/prebuilt/textures/AdventurersGuild/Hall2"; PM="$HALL_PRIVATE/prebuilt/meshes/AdventurersGuild/Hall2/Heroes"
CFG="$AG_ROOT/config/SKSE/Plugins/AdventurersGuild/heroes.json"; FONT="$AG_ROOT/config/PrismaUI/views/AdventurersGuild/fonts/Cyrodiil.otf"
for f in whkings.dds whkings_n.dds whstonerough2.dds whstonerough2_n.dds whwallharald.nif; do [ -f "$SRC/$f" ] || { echo "missing $SRC/$f"; exit 1; }; done
python "$HG/heroes/heroes_tex.py" "$SRC/whkings.dds" "$SRC/whkings_n.dds" "$FONT" "$H/out" ${1:+png="$H/png"}
cp "$H/out/"AGH2Heroes*.dds "$PT/"; cp "$H/out/"AGH2Heroes*.dds "$C/textures/adventurersguild/hall2/"
rm -rf "$PM"; mkdir -p "$PM"
"$BLENDER" -b --factory-startup --python-exit-code 1 -P "$HG/heroes/heroes_nif.py" -- "$C" "$SRC/whwallharald.nif" "$H/out/heroes_tex.json" "$PM" "$CFG" > "$H/heroes_nif.log" 2>&1 \
  || { grep -A8 Traceback "$H/heroes_nif.log" | head -20; echo "the meshes failed (log: $H/heroes_nif.log)"; exit 1; }
grep -E "^(PLAQUE|UV fit|line)" "$H/heroes_nif.log"
mkdir -p "$C/meshes/adventurersguild/hall2/heroes"; cp "$PM/"*.nif "$C/meshes/adventurersguild/hall2/heroes/"
echo "made $(ls "$PM" | wc -l) meshes into $PM, the layout into $CFG"
