#!/bin/bash
# Bakes the Guild Hall folk's faces, as every NPC mod ships its people's: a face mesh (FaceGeom .nif) and a tint (FaceTint .dds)
# per NPC with a face of its own, made by the Creation Kit (a face the game builds at run time is the dark-face case, 2026-12-18).
# Two sets: "vanilla", on the game's heads, for the people's own records, and "hph", on High Poly Head's (its heads, and our
# twins of our own parts), for their High Poly Head face records (npcgen), which AG's DLL makes their faces where High Poly Head
# is loaded (Faces.cpp). Each face's files are named by its own record, so the two sets ship side by side in one folder.
# build_hall.sh runs it on every build, after the NPC merge:
#   bash npcs/bake_faces.sh <merged hall plugin> <AdventurersGuild.esp>
# A set is baked again only when what it is made from changed (its stamp: the NPCs' face records, the hair meshes, High Poly
# Head's files for its set), then checked (check_faces.py) either way. Kept in tools/hall-private/npcs/facegen/<set> (they hold
# KS Hairdos', Beards of Power's and High Poly Head's geometry), from where deploy_hall.sh and the package take them.
# The Creation Kit runs unattended (-ExportFaceGenData:<plugin>, exits by itself; nothing to click) in the SE install CK_DIR,
# which must be closed. What it needs is laid into its Data folder for the bake and taken out after it, anything there before
# put back: the plugin (facebake's unlocalized copy), AdventurersGuild.esp, the hair, and for the hph set High Poly Head
# (HPH_DIR: its esm and bsa, used here only to bake, never shipped; KouLeifoh's permissions allow NPC mods made with it).
# Exits non-zero, with the stored sets untouched, if anything fails.
set -euo pipefail
here="$(cd "$(dirname "$0")" && { pwd -W 2>/dev/null || pwd; })"
source "$here/../env.sh"
esp="${1:?usage: bake_faces.sh <merged hall plugin> <AdventurersGuild.esp>}"; ag="${2:?usage: bake_faces.sh <merged hall plugin> <AdventurersGuild.esp>}"
ESP="$(basename "$esp")"
CK_DIR="${CK_DIR:-C:/Games/steamapps/common/Skyrim Special Edition}"
HPH_DIR="${HPH_DIR:?bake_faces: set HPH_DIR in local.env (the High Poly Head SE mod folder)}"
TEXCONV="${TEXCONV:-C:/Games/steamapps/common/SkyrimVR/tools/texconv/texconv.exe}"
hair="$HALL_PRIVATE/npcs/hair"; store="$HALL_PRIVATE/npcs/facegen"
for f in "$esp" "$ag" "$CK_DIR/CreationKit.exe" "$HPH_DIR/High Poly Head.esm" "$HPH_DIR/High Poly Head.bsa" "$TEXCONV" "$hair"; do [ -e "$f" ] || { echo "bake_faces: missing $f"; exit 1; }; done
source "$here/../status/hook.sh"; status_step "face bake"

mkdir -p "$here/build"
(cd "$here/facebake" && dotnet build -c Release -v q > "$here/build/facebake-build.log" 2>&1) || { grep -E " error " "$here/build/facebake-build.log" | sort -u; echo "bake_faces: facebake did not compile"; exit 1; }
tmp="$(mktemp -d)"; placed=(); saved="$tmp/saved"; mkdir -p "$saved"
D="$CK_DIR/Data"; OG="meshes/actors/character/FaceGenData/FaceGeom/$ESP"; OT="textures/actors/character/FaceGenData/FaceTint/$ESP"
# put the Creation Kit's folder back as it was: what was laid in taken out, anything it replaced restored, its output removed
restore() {
  local f
  for f in "${placed[@]:+${placed[@]}}"; do
    rm -f "${D:?}/$f"; [ -e "$saved/$f" ] && { mkdir -p "$(dirname "$D/$f")"; mv "$saved/$f" "$D/$f"; }
    local up; up="$(dirname "$f")"; while [ "$up" != . ] && rmdir "${D:?}/${up:?}" 2>/dev/null; do up="$(dirname "$up")"; done   # (the folders it emptied)
  done
  placed=()
  rm -rf "${D:?}/$OG" "${D:?}/$OT"
  [ -d "$saved/out" ] && { mkdir -p "$D/$(dirname "$OG")" "$D/$(dirname "$OT")"; [ -d "$saved/out/geom" ] && mv "$saved/out/geom" "$D/$OG"; [ -d "$saved/out/tint" ] && mv "$saved/out/tint" "$D/$OT"; rm -rf "$saved/out"; }
  true
}
trap 'status_end; restore; rm -rf "${tmp:?}"' EXIT

(cd "$here/facebake" && ./bin/Release/net9.0/facebake.exe "$esp" "$HPH_DIR/High Poly Head.esm" "$tmp/fb") || { echo "bake_faces: facebake failed"; exit 1; }
# each set's face files: the people's own IDs (vanilla), their face records' (hph)
declare -A ids=([vanilla]="$(python -c "import json,sys; print(' '.join(f['file'] for f in json.load(open(sys.argv[1]))))" "$tmp/fb/faces.json")"
  [hph]="$(python -c "import json,sys; print(' '.join(f['hphFile'] for f in json.load(open(sys.argv[1]))))" "$tmp/fb/faces.json")")

# the stamps: what each set is made from
tree() { (cd "$1" && find . -type f -print0 | sort -z | xargs -0 sha256sum) | sha256sum | cut -c1-64; }
recs="$(python -c "import json,sys; print(json.dumps([{k: v for k, v in f.items() if k not in ('hphFace', 'hphSwaps', 'hphFile')} for f in json.load(open(sys.argv[1]))], sort_keys=True))" "$tmp/fb/faces.json" | sha256sum | cut -c1-64)"
recsH="$(sha256sum "$tmp/fb/faces.json" | cut -c1-64)"
hairs="$(tree "$hair")"
hphs="$(sha256sum "$HPH_DIR/High Poly Head.esm" | cut -c1-64) $(stat -c %s "$HPH_DIR/High Poly Head.bsa") $(tree "$HPH_DIR/meshes")"
declare -A stamp=([vanilla]="$(echo "faces1 $recs $hairs" | sha256sum | cut -c1-64)" [hph]="$(echo "faces1 $recsH $hairs $hphs" | sha256sum | cut -c1-64)")
printf '%s %s\n' vanilla "${stamp[vanilla]}" hph "${stamp[hph]}" > "$tmp/stamps"

ck_running() { tasklist 2>/dev/null | grep -qi "^CreationKit.exe"; }
# lays <source> into the Creation Kit's Data folder at <path>, keeping what was there
lay() {
  local src="$1" rel="$2"
  if [ -e "$D/$rel" ]; then mkdir -p "$(dirname "$saved/$rel")"; mv "$D/$rel" "$saved/$rel"; fi
  mkdir -p "$(dirname "$D/$rel")"; cp "$src" "$D/$rel"; placed+=("$rel")
}
bake() {
  local set="$1" new="$tmp/new/$1" i n=0; local want=(${ids[$1]})
  ck_running && { echo "bake_faces: the Creation Kit is running; close it and build again"; return 1; }
  # its output folders for this plugin, empty: a face left from before must not pass for this bake's
  if [ -d "$D/$OG" ] || [ -d "$D/$OT" ]; then mkdir -p "$saved/out"; [ -d "$D/$OG" ] && mv "$D/$OG" "$saved/out/geom"; [ -d "$D/$OT" ] && mv "$D/$OT" "$saved/out/tint"; fi
  lay "$tmp/fb/$set/$ESP" "$ESP"
  lay "$ag" "AdventurersGuild.esp"
  # (the Creation Kit loads plugins no plugins.txt lists by file date: the master must be the older, or it loads after the hall)
  touch -d "2020-01-01" "$D/AdventurersGuild.esp"
  while IFS= read -r -d '' f; do lay "$hair/$f" "${f#./}"; done < <(cd "$hair" && find . -type f -print0)
  # High Poly Head: its plugin and archive, and its loose meshes (the game's hair refitted to its heads: our people wearing the
  # game's hair wear those where High Poly Head is installed, and a baked face holds its hair's mesh)
  if [ "$set" = hph ]; then
    lay "$HPH_DIR/High Poly Head.esm" "High Poly Head.esm"; lay "$HPH_DIR/High Poly Head.bsa" "High Poly Head.bsa"
    while IFS= read -r -d '' f; do lay "$HPH_DIR/$f" "${f#./}"; done < <(cd "$HPH_DIR" && find ./meshes -type f -print0)
  fi
  echo "bake_faces: $set: baking ${#want[@]} face(s) in the Creation Kit"
  local t0=$SECONDS
  # the plugin's name unquoted, as words: the Creation Kit reads the rest of its command line as the name, and does not know the
  # switch at all with a quote before it (a quoted name with spaces left it idle at its main window, nothing loaded)
  # shellcheck disable=SC2086
  (cd "$CK_DIR" && timeout 900 ./CreationKit.exe -ExportFaceGenData:$ESP) > "$tmp/ck_$set.log" 2>&1 || true
  ck_running && { taskkill //IM CreationKit.exe //F > /dev/null 2>&1 || true; echo "bake_faces: $set: the Creation Kit did not finish in 15 minutes (stopped)"; return 1; }
  local wrote; wrote="$(find "$D/meshes/actors/character/FaceGenData" "$D/textures/actors/character/FaceGenData" -type f -newer "$tmp/stamps" 2>/dev/null)"
  echo "bake_faces: $set: the Creation Kit wrote $(printf '%s' "$wrote" | grep -c . || true) face file(s)$( [ -n "$wrote" ] && printf ', in: %s' "$(printf '%s\n' "$wrote" | xargs -d '\n' -n1 dirname | sort -u | sed "s|^$D/||" | tr '\n' ';')")"
  mkdir -p "$new/$OG" "$new/$OT"
  for i in "${want[@]}"; do
    local nif tga
    nif="$(find "$D/$OG" -maxdepth 1 -iname "$i.nif" 2>/dev/null | head -1)"; tga="$(find "$D/$OT" -maxdepth 1 -iname "$i.tga" 2>/dev/null | head -1)"
    [ -n "$nif" ] && [ -n "$tga" ] || { echo "bake_faces: $set: the Creation Kit wrote no face for $i"; continue; }
    cp "$nif" "$new/$OG/$i.nif"
    # the tint as the game's own: 512x512 DXT5, 9 mips (the Creation Kit writes a .tga, the face mesh names the .dds)
    "$TEXCONV" -nologo -y -f DXT5 -m 9 -o "$(cygpath -w "$tmp/tga")" "$(cygpath -w "$tga")" > /dev/null || { echo "bake_faces: $set: texconv failed on $i"; continue; }
    mv "$tmp/tga/$(basename "${tga%.*}").dds" "$new/$OT/$i.dds"; n=$((n + 1))
  done
  echo "${stamp[$set]}" > "$new/stamp"
  restore
  echo "bake_faces: $set: $n of ${#want[@]} face(s) in $((SECONDS - t0))s"
  [ "$n" -eq "${#want[@]}" ]
}

mkdir -p "$tmp/tga" "$tmp/new"
# (2026-12-21) faces.txt, the installed set's name, is gone (the DLL picks at run time): out of a set stored before then
for set in vanilla hph; do rm -f "$store/$set/SKSE/Plugins/AdventurersGuild/Hall/faces.txt"; rmdir -p "$store/$set/SKSE/Plugins/AdventurersGuild/Hall" 2>/dev/null || true; done
baked=()
for set in vanilla hph; do
  if [ "$(cat "$store/$set/stamp" 2>/dev/null)" = "${stamp[$set]}" ]; then echo "bake_faces: $set: up to date"; continue; fi
  bake "$set" || { echo "bake_faces: $set: bake failed (stored sets untouched)"; exit 1; }
  baked+=("$set")
done
# the gate, on the new sets with the stored ones beside them, before anything replaces a stored set
mkdir -p "$tmp/check"
for set in vanilla hph; do
  if [ -d "$tmp/new/$set" ]; then ln -s "$tmp/new/$set" "$tmp/check/$set" 2>/dev/null || cp -r "$tmp/new/$set" "$tmp/check/$set"
  elif [ -d "$store/$set" ]; then cp -r "$store/$set" "$tmp/check/$set"; fi
done
python "$here/check_faces.py" "$tmp/check" "$tmp/fb/faces.json" "$tmp/stamps" || { echo "bake_faces: the faces' gate failed (stored sets untouched)"; exit 1; }
for set in "${baked[@]:+${baked[@]}}"; do mkdir -p "$store"; rm -rf "${store:?}/$set.old"; [ -d "$store/$set" ] && mv "$store/$set" "$store/$set.old"; mv "$tmp/new/$set" "$store/$set"; rm -rf "${store:?}/$set.old"; done
cp "$tmp/fb/faces.json" "$store/faces.json"
echo "bake_faces: OK (${baked[*]:-nothing} baked; $(echo "${ids[vanilla]}" | wc -w) NPC(s) in each set)"
