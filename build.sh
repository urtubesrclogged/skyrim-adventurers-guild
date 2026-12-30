#!/usr/bin/env bash
# Builds Adventurers Guild with its Guild Hall and deploys them to the test installs: one command, the same for every session.
#   bash build.sh [--package] [--hall-4k] [--no-deploy] [--ag-only | --hall-only] [--force] [<install> ...]   build the newest commit, deploy
#   bash build.sh --check [<file> ...]                                                          build and gate only, no lock
#   AG_BUILD_REF=<branch> bash build.sh [...]   the newest commit of that branch instead of this checkout's, e.g. a feature kept off
#              v2.0.0 for testing; built, gated and deployed the same way. The next plain build deploys this checkout's again.
# (no install: every one in HALL_INSTALLS, local.env)
#   --package  the release too, in the same build: everything built fresh plus the Solitude hall, every gate, then package.sh's zip
#              and installer check from that one commit, then the deploy.
#   --hall-4k  the hall's 4K texture pack too (off by default): every hall texture that has a larger source, made at that size by
#              tools/HallGen/textures/make_4k_pack.py from ${HALL_4K_SRC:-build/hall-work/materials/4k-src} into build/hall-work/hall-4k,
#              and checked against what this build ships. Made again only when its sources or scripts changed, or the hall's own
#              textures did. Deployed to each install's "<mod folder> - Hall 4K" folder (left enabled or disabled as it is); with
#              --package, zipped beside the release as "Adventurers Guild <label> - Hall 4K Textures.zip". Every hall deploy, with or
#              without it, says when an install's 4K folder no longer matches the hall's textures.
#   --check    the newest commit, plus the named files as they are in this checkout (uncommitted work), built and run through every
#              gate in this session's own folder (build/check-<AG_SESSION>): no lock, nothing deployed, the shared build untouched.
#              Only with a stated reason, AG_CHECK_REASON="...": another session's build is running (validate without waiting for it),
#              or a hall change (meshes, placement) that only the gates can validate. Without one it stops and asks whether the
#              check is needed; the reason goes on the shared status page.
# The build (not --check):
#   1. One build at a time. A plain build.sh while a deploying build runs does not start another: that build ends only once the
#      installs have the newest commit, so this one's is in it. Other calls wait for the lock (tools/HallGen/lock.sh).
#   2. Builds the last COMMIT, never the working tree: build/build-src is a second checkout of this repository, moved to HEAD, with
#      the ignored inputs (voice sources, tools/hall-private, the textures made from the game's files, local.env...) linked in from
#      here. Uncommitted edits never reach it.
#   3. Builds only what changed since its last good build: AG (build.ps1) if AG's committed files or its ignored inputs changed; the
#      hall (tools/HallGen/build_hall.sh: export, meshes, plugin, every gate) if the hall's did, or AG's plugin did (the hall masters
#      it). --force builds both.
#   4. Deploys to each install as soon as its own game is closed (MO2 locks its files while it runs), AG (deploy.sh) then the hall
#      (deploy_hall.sh), checks each against the build, and stamps the install on the status page.
#   5. A commit (or a change to the ignored inputs) made while it ran is built and deployed before it ends.
# A failed build or gate stops before anything is deployed. Set AG_SESSION to name yourself on the status page.
set -uo pipefail
R="$(cd "$(dirname "${BASH_SOURCE[0]}")" && { pwd -W 2>/dev/null || pwd; })"; source "$R/tools/HallGen/env.sh"
deploy=1; ag=1; hall=1; force=0; pkg=0; check=0; h4k=0; args=()
for a in "$@"; do case "$a" in --no-deploy) deploy=0 ;; --ag-only) hall=0 ;; --hall-only) ag=0 ;; --force) force=1 ;; --package) pkg=1; force=1 ;; --hall-4k) h4k=1 ;;
  --check) check=1; deploy=0; force=1 ;; -*) echo "unknown option $a"; exit 2 ;; *) args+=("$a") ;; esac; done
[ $h4k -eq 1 ] && { [ $hall -eq 0 ] || [ $check -eq 1 ]; } && { echo "build.sh: --hall-4k is made from the hall's build; not with --ag-only or --check" >&2; exit 2; }
[ $pkg -eq 1 ] && { [ $ag -eq 0 ] || [ $hall -eq 0 ] || [ $check -eq 1 ]; } && { echo "build.sh: --package builds everything; not with --ag-only, --hall-only or --check" >&2; exit 2; }
# the branch built: this checkout's HEAD, or AG_BUILD_REF's newest commit (not with --check, which adds this checkout's files, or --package)
REF="${AG_BUILD_REF:-HEAD}"
if [ "$REF" != HEAD ]; then
  { [ $check -eq 1 ] || [ $pkg -eq 1 ]; } && { echo "build.sh: AG_BUILD_REF is not for --check or --package" >&2; exit 2; }
  git -C "$R" rev-parse --verify --quiet "$REF^{commit}" > /dev/null || { echo "build.sh: AG_BUILD_REF=$REF is not a branch or commit here" >&2; exit 2; }
fi
tip() { git -C "$R" rev-parse "$@" "$REF^{commit}"; }
# a --check costs 5-10 minutes for nothing a build would not give: it needs a stated reason, and
# the reason is shown with the session's name on the status page
if [ $check -eq 1 ]; then
  if [ -z "${AG_CHECK_REASON:-}" ]; then
    cat >&2 <<'EOT'
build.sh --check: no AG_CHECK_REASON given.

Is this --check build needed? If not, you should reconsider whether you should continue working on the task at hand
or ask for permission to build and deploy.

A --check is only for: another session's build is running (validate without waiting for it), or a hall change
(meshes, placement) that only the gates can validate. Looking at a record or a result before committing is not a
reason: the build makes the same thing. If it is needed: AG_CHECK_REASON="<which, and why>" bash build.sh --check ...
EOT
    exit 2
  fi
  HALL_STATUS_DIR="$R/build/status" python "$R/tools/HallGen/status/status.py" event "check reason" ok "$AG_CHECK_REASON" > /dev/null 2>&1 || true
fi
# (2026-11-17) test builds and deploys are the Riverwood hall's; another site's hall (sites.json) is built only for the release, never deployed
if [ "$HALL_SITE" != riverwood ] && { [ "${AG_PACKAGE_BUILD:-}" != 1 ] || [ $deploy -eq 1 ]; }; then
  echo "build.sh: HALL_SITE=$HALL_SITE is built only for the release (--package), never deployed" >&2; exit 2
fi
targets=(); paths=()
if [ $check -eq 1 ]; then
  for p in "${args[@]+"${args[@]}"}"; do [ -f "$R/$p" ] || { echo "--check: $p is not a file in this checkout"; exit 2; }; paths+=("$p"); done
else
  targets=("${args[@]+"${args[@]}"}"); [ ${#targets[@]} -eq 0 ] && targets=("${INSTALL_NAMES[@]}")
  for t in "${targets[@]}"; do [ -n "${INSTALL_DIR[$t]:-}" ] || { echo "$t: not an install in HALL_INSTALLS"; exit 2; }; done
fi
w() { cygpath -w "$1"; }
if [ $check -eq 1 ]; then
  # (2026-11-18) the gates without the build's lock: this session's own snapshot, work folder and status, the shared work folder's
  # inputs copied in (the extracted data root, the ID ledger, the gates' baseline, the materials, the caches; only what changed after
  # the first time)
  me="$(printf %s "${AG_SESSION:-$(basename "$PWD")}" | tr -c 'A-Za-z0-9_-' '_')"; CK="$R/build/check-$me"
  export HALL_STATUS_DIR="$CK/status" HALL_BUILD="$CK/hall" HALL_WORK="$CK/work" HALL_PRIVATE="$R/tools/hall-private"
  S="$CK/src"; mkdir -p "$HALL_WORK" "$HALL_STATUS_DIR"
  echo "== check in $CK"
  for d in data-root ledger gates-base materials gate-cache meshkeys dotnet; do
    [ -d "$R/build/hall-work/$d" ] || continue
    MSYS2_ARG_CONV_EXCL='*' robocopy "$(w "$R/build/hall-work/$d")" "$(w "$HALL_WORK/$d")" /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 > /dev/null; [ $? -lt 8 ] || { echo "CHECK STOPPED: copying $d"; exit 1; }
  done
else
  export HALL_STATUS_DIR="$R/build/status" HALL_BUILD="$R/build/hall$([ "${HALL_SITE:-riverwood}" != riverwood ] && echo "-$HALL_SITE")" HALL_WORK="$R/build/hall-work" HALL_PRIVATE="$R/tools/hall-private"
  S="$R/build/build-src"   # (its ignored folders are junctions into this checkout: never delete it with rm -r, which would follow them; git worktree remove)
  source "$R/tools/HallGen/lock.sh"
  if [ $# -eq 0 ] && [ "$REF" = HEAD ] && h_="$(build_running)"; then
    echo "== a build is already running ($h_): it builds and deploys the newest commit before it ends, so this one's is in it"; exit 0
  fi
  build_lock "build.sh $*$([ "$REF" != HEAD ] && echo " AG_BUILD_REF=$REF")"
  # (2026-11-18: a stopped build's gates ran on and failed the next build against its fresh export) what is left of an earlier build,
  # anything running from the build's snapshot or on its export, is stopped before this one starts
  [ "${AG_PACKAGE_BUILD:-}" = 1 ] || powershell -NoProfile -ExecutionPolicy Bypass -File "$(w "$R/tools/HallGen/leftovers.ps1")" "$(echo "$S/" | tr 'A-Z' 'a-z')" "$(echo "$HALL_WORK/export" | tr 'A-Z' 'a-z')"
fi
ST() { python "$R/tools/HallGen/status/status.py" "$@" > /dev/null 2>&1 || true; }
source "$R/tools/HallGen/status/hook.sh"; status_step "build.sh" "${*:-everything}$([ "$REF" != HEAD ] && echo " ($REF)")"
if [ $check -eq 1 ]; then trap 'status_end' EXIT; else trap 'status_end; build_unlock' EXIT; fi
L="$HALL_WORK/logs"; mkdir -p "$L"

# ---- the ignored inputs, by a fingerprint of their names, sizes and times
fp() { python - "$@" <<'PY'
import hashlib, os, sys
h = hashlib.blake2b(digest_size=12)
for d in sys.argv[1:]:
    if os.path.isfile(d): s = os.stat(d); h.update(f"{os.path.basename(d)}|{s.st_size}|{int(s.st_mtime)}".encode()); continue
    for root, dirs, files in os.walk(d):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(root, f); s = os.stat(p); h.update(f"{os.path.relpath(p, d)}|{s.st_size}|{int(s.st_mtime)}".encode())
print(h.hexdigest())
PY
}
state() { python -c "import json,sys; print(json.load(open(sys.argv[1])).get('built', {}).get(sys.argv[2], ''))" "$HALL_STATUS_DIR/state.json" "$1" 2>/dev/null; }
AG_IN=("$R/config/Sound" "$R/config/textures" "$R/config/PrismaUI/views/AdventurersGuild/tex/skin" "$R/config/PrismaUI/views/AdventurersGuild/tex/chest")
# (of the NPCs' build folder only what the merge takes in: the voices and the compiled scripts; the build writes the rest there (its
# *_lines.json too, npcgen's own), and fingerprinting those rebuilt the hall every time)
HALL_IN=("$HALL_PRIVATE/prebuilt" "$HALL_PRIVATE/papyrus" "$HALL_PRIVATE/npcs/hair" "$HALL_PRIVATE/site" "$HALL_PRIVATE/assets" "$R/tools/HallGen/npcs/build/Sound" "$R/tools/HallGen/npcs/build/Scripts")
moved() { [ "$(tip)" != "$commit" ] || [ "$(fp "${AG_IN[@]}")" != "$ag_fp" ] || [ "$(fp "${HALL_IN[@]}")" != "$hall_fp" ]; }

# ---- build (and deploy) the newest commit, again while the checkout moves on, at most 5 times
for pass in 1 2 3 4 5; do
commit="$(tip)"; short="${commit:0:7}"
echo "== building $short $([ "$REF" != HEAD ] && echo "($REF) ")$(git -C "$R" log -1 --format=%s "$commit" | cut -c1-80)"
n="$(git -C "$R" status --porcelain --untracked-files=no | wc -l)"
if [ $check -eq 1 ]; then echo "   with ${#paths[@]} file(s) from this checkout: ${paths[*]:-none}"
elif [ "$n" -gt 0 ] && [ "$REF" = HEAD ]; then echo "   ($n changed files in this checkout are not committed: they are not in this build)"; fi

# the snapshot: a checkout of the commit, its ignored inputs linked in from here
if [ ! -e "$S/.git" ]; then git -C "$R" worktree add --detach "$S" "$commit" > "$L/build-src.log" 2>&1 || { tail -3 "$L/build-src.log"; echo "BUILD STOPPED: the snapshot checkout"; exit 1; }
else git -C "$S" checkout --detach --force "$commit" > "$L/build-src.log" 2>&1 || { tail -3 "$L/build-src.log"; echo "BUILD STOPPED: the snapshot checkout"; exit 1; }; git -C "$S" clean -fdq; fi
while IFS= read -r p; do
  p="${p%/}"; case "$p" in build|build/*|src/plugin/build|*__pycache__*|*/bin|*/obj) continue ;; esac
  if [ -d "$R/$p" ]; then [ -e "$S/$p" ] || { mkdir -p "$(dirname "$S/$p")"; powershell -NoProfile -Command "New-Item -ItemType Junction -Path '$(w "$S/$p")' -Target '$(w "$R/$p")' | Out-Null"; }
  else mkdir -p "$(dirname "$S/$p")"; cp -p "$R/$p" "$S/$p"; fi
done < <(git -C "$R" ls-files --others --ignored --exclude-standard --directory)
# (2026-11-14, package.sh's check) the core's voices: this checkout has no voice pipeline, and its build/Sound (the 2.0 set, brought in
# from the main checkout's voice work) is what deploy.sh ships. Skipped with the rest of build/ above, the snapshot had none, so every
# deploy left the installs' voices alone and they kept a 1.6 set (23 2.0 lines silent, 371 older takes).
[ -d "$R/build/Sound" ] && [ ! -e "$S/build/Sound" ] && { mkdir -p "$S/build"; powershell -NoProfile -Command "New-Item -ItemType Junction -Path '$(w "$S/build/Sound")' -Target '$(w "$R/build/Sound")' | Out-Null"; }
for p in "${paths[@]+"${paths[@]}"}"; do mkdir -p "$(dirname "$S/$p")"; cp -p "$R/$p" "$S/$p"; done   # (--check: the named files as they are here)

ag_fp="$(fp "${AG_IN[@]}")"; hall_fp="$(fp "${HALL_IN[@]}")"
changed() {   # changed <part> <fingerprint> <paths...>: 0 if that part must be built
  local was; was="$(state "$1")"; { [ $force -eq 1 ] || [ -z "$was" ]; } && return 0
  [ "$(state "$1_fp")" = "$2" ] || return 0
  shift 2; ! git -C "$R" diff --quiet "$was" "$commit" -- "$@"
}
do_ag=0; do_hall=0
# (2026-11-17) each site's hall its own part: a hall built for one site is never taken as up to date for another
HP=hall; [ "$HALL_SITE" != riverwood ] && HP="hall_$HALL_SITE"
[ $ag -eq 1 ] && changed ag "$ag_fp" . ':!tools/HallGen' ':!src/hall' && do_ag=1
if [ $do_ag -eq 1 ]; then
  echo "== AG: building"
  powershell -NoProfile -ExecutionPolicy Bypass -File "$S/build.ps1" > "$L/ag_build.log" 2>&1 || { tail -5 "$L/ag_build.log"; echo "BUILD STOPPED: AG's build (log: $L/ag_build.log)"; exit 1; }
  # xEdit's own error check on the plugin as it ships (local.env's XEDIT_CHECK; build_hall.sh runs it on the hall's)
  if [ -n "${XEDIT_CHECK:-}" ]; then
    bash "$XEDIT_CHECK" "$S/build/esp/loc/AdventurersGuild.esp" > "$L/ag_xedit.log" 2>&1 || { head -20 "$L/ag_xedit.log"; echo "BUILD STOPPED: xEdit's error check (log: $L/ag_xedit.log)"; exit 1; }
    cat "$L/ag_xedit.log"
  else echo "   xEdit's error check NOT RUN: XEDIT_CHECK is not set (local.env)"; fi
  ST built ag="$commit" ag_fp="$ag_fp" root="$S"
elif [ $ag -eq 1 ]; then echo "== AG: unchanged since $(state ag | cut -c1-7)"; fi
# the translation file is generated into a tracked path, which the snapshot's checkout above resets to the committed copy: made again
# on every pass, AG built or not, so deploy.sh never ships a committed copy older than the keys in the code
if [ $ag -eq 1 ] && [ -f "$S/tools/make_translations.py" ]; then
  python "$S/tools/make_translations.py" > "$L/lang.log" 2>&1 || { tail -5 "$L/lang.log"; echo "BUILD STOPPED: the translation file (log: $L/lang.log)"; exit 1; }
fi
agesp="$S/build/esp/AdventurersGuild.esp"; agesp_h="$(md5sum "$agesp" 2>/dev/null | cut -c1-32)"
if [ $hall -eq 1 ]; then
  { changed "$HP" "$hall_fp" tools/HallGen src/hall src/papyrus config/dialogue.json || [ "$(state ${HP}_agesp)" != "$agesp_h" ]; } && do_hall=1
fi
if [ $do_hall -eq 1 ]; then
  echo "== hall ($HALL_SITE): building"
  bash "$S/tools/HallGen/build_hall.sh" | tee "$L/hall_build.out" | grep -E "^(EXPORT|-- |BUILD|listed ok|OPEN|NEW FAILURES|  )" | cut -c1-170
  [ "${PIPESTATUS[0]}" -eq 0 ] || { echo "BUILD STOPPED: the hall's build or a gate (log: $L/hall_build.out)"; exit 1; }
  ST built "$HP=$commit" "${HP}_fp=$hall_fp" "${HP}_agesp=$agesp_h" root="$S"
elif [ $hall -eq 1 ]; then echo "== hall ($HALL_SITE): unchanged since $(state $HP | cut -c1-7)"; fi
[ $check -eq 1 ] && { echo "CHECK OK: $short with ${paths[*]:-no other files}: built, every gate passed, nothing deployed"; exit 0; }
[ $deploy -eq 1 ] && [ "$pass" -lt 5 ] && moved && { echo "== $(tip --short) came in while building: building it before deploying"; continue; }
# ---- (--hall-4k) the hall's 4K texture pack, checked against this build's textures; made again only if its inputs or those changed
K4="$HALL_WORK/hall-4k"; K4PY="$S/tools/HallGen/textures/make_4k_pack.py"; K4REC="docs/Adventurers Guild/Hall 4K.json"
if [ $h4k -eq 1 ]; then
  k4src="${HALL_4K_SRC:-$HALL_WORK/materials/4k-src}"; [ -d "$k4src/ult" ] || { echo "BUILD STOPPED: no 4K sources in $k4src (HALL_4K_SRC)"; exit 1; }
  k4_fp="$(fp "$k4src")"
  if changed hall4k "$k4_fp" tools/HallGen/textures tools/HallGen/board/board_textures.py tools/HallGen/heroes/heroes_tex.py \
     || ! python "$K4PY" --stale "$K4" "$HALL_BUILD/textures/AdventurersGuild" > "$L/hall4k_stale.log" 2>&1; then
    echo "== hall 4K: making the pack"
    rm -rf "$K4.new"
    python "$K4PY" "$k4src" "$HALL_BUILD/textures/AdventurersGuild" "$K4.new/textures/AdventurersGuild" commit="$commit" heroes="$HALL_PRIVATE/heroes/src" > "$L/hall4k.log" 2>&1 \
      || { tail -12 "$L/hall4k.log"; rm -rf "$K4.new"; echo "BUILD STOPPED: the 4K pack (log: $L/hall4k.log)"; exit 1; }
    rm -rf "$K4"; mv "$K4.new" "$K4"; ST built hall4k="$commit" hall4k_fp="$k4_fp"
    echo "   $(tail -1 "$L/hall4k.log")"
  else echo "== hall 4K: unchanged since $(state hall4k | cut -c1-7), and it matches this build's textures"; fi
  # (its stamp: the version and commit it goes with, rewritten every build; the pack itself is what the record says)
  num_="$(sed -n 's/^project(AdventurersGuild VERSION \([0-9.]*\).*/\1/p' "$S/src/plugin/CMakeLists.txt")"
  pre_="$(sed -n 's/^set(AG_VERSION_LABEL "\(.*\)")$/\1/p' "$S/src/plugin/CMakeLists.txt")"
  sed "s/{label}/$num_$pre_/; s/{commit}/$short/" "$S/packaging/hall-4k.txt" > "$K4/docs/Adventurers Guild/Hall 4K Textures.txt"
fi
if [ $pkg -eq 1 ]; then   # (the release from this build's commit: the Solitude hall, then package.sh's staging, zip and installer check)
  echo "== hall (solitude): building for the release"
  env -u HALL_BUILD HALL_SITE=solitude AG_PACKAGE_BUILD=1 bash "$R/build.sh" --no-deploy --force --hall-only | sed 's/^/   /' || { echo "BUILD STOPPED: the Solitude hall's build or a gate (nothing deployed, nothing packaged)"; exit 1; }
  AG_PACKAGE_SKIP_BUILD=1 AG_HALL4K_DIR="$([ $h4k -eq 1 ] && echo "$K4")" bash "$R/package.sh" || { echo "BUILD STOPPED: packaging (nothing deployed)"; exit 1; }
  pkg=0   # (a pass after this one, for a commit come in meanwhile, deploys it without another release)
fi
[ $deploy -eq 1 ] || { echo "BUILT $short (not deployed)"; exit 0; }

# ---- deploy: each install as soon as its own game is closed
ESP="AdventurersGuild - Guild Hall.esp"; parts="$([ $ag -eq 1 ] && echo ag)$([ $ag -eq 1 ] && [ $hall -eq 1 ] && echo +)$([ $hall -eq 1 ] && echo hall)$([ $h4k -eq 1 ] && echo +4k)"
pending=("${targets[@]}"); said=()
for round in $(seq 1 960); do
  left=()
  for t in "${pending[@]}"; do
    d="${INSTALL_DIR[$t]}"
    if game_running "$t"; then left+=("$t"); [[ " ${said[*]:-} " == *" $t "* ]] || { echo "$t: ${INSTALL_EXE[$t]} is running; deploying there once it closes"; said+=("$t"); }; continue; fi
    if [ $ag -eq 1 ]; then
      AG_MOD_DIR="$d" AG_DEPLOY_EXE="${INSTALL_EXE[$t]}" bash "$S/deploy.sh" > "$L/ag_deploy_$t.log" 2>&1 || { tail -3 "$L/ag_deploy_$t.log"; echo "DEPLOY STOPPED: AG's deploy to $t"; exit 1; }
      cmp -s "$S/src/plugin/build/AdventurersGuild.dll" "$d/SKSE/Plugins/AdventurersGuild.dll" && cmp -s "$S/build/esp/loc/AdventurersGuild.esp" "$d/AdventurersGuild.esp" \
        || { echo "DEPLOY STOPPED: $t's AG files differ from the build after its deploy"; exit 1; }
    fi
    if [ $hall -eq 1 ]; then
      out="$(bash "$S/tools/HallGen/deploy_hall.sh" "$HALL_BUILD" "$t" 2>&1)"
      echo "$out" | grep -q -E "NOT DEPLOYED|refusing|not deployed" && { echo "$out" | tail -3; echo "DEPLOY STOPPED: the hall's deploy to $t"; exit 1; }
      cmp -s "$HALL_BUILD/$ESP" "$d/$ESP" || { echo "DEPLOY STOPPED: $t's hall plugin differs from the build after its deploy"; exit 1; }
      # (2026-11-18) the ID ledger is the hall a save can hold: the plugin just deployed (unmerged). The next build keeps every ID it
      # gives a piece, and its renumbering gate (RefDiff) stops on any that would name another piece (the ledger had stood at
      # 2026-11-04's plugin, so each build numbered every piece added since by list order, and the lived-in pass shifted dozens)
      cp "$HALL_BUILD/$ESP.unmerged" "$HALL_WORK/ledger/$ESP" || { echo "DEPLOY STOPPED: refreshing the ID ledger"; exit 1; }
      # the 4K folder beside the install's mod folder: the pack mirrored in (--hall-4k), then, flag or not, checked against the hall's
      # textures, so a pack left from an older build is named rather than quietly showing older textures over newer ones
      d4="$d - Hall 4K"
      if [ $h4k -eq 1 ]; then
        mkdir -p "$d4"
        MSYS2_ARG_CONV_EXCL='*' robocopy "$(w "$K4")" "$(w "$d4")" /MIR /XF meta.ini /NFL /NDL /NJH /NJS /NP /R:1 /W:1 > /dev/null; [ $? -lt 8 ] || { echo "DEPLOY STOPPED: the 4K pack to $t"; exit 1; }
        cmp -s "$K4/$K4REC" "$d4/$K4REC" && [ "$(cd "$K4" && find . -type f | sort | xargs -d '\n' md5sum)" = "$(cd "$d4" && find . -type f ! -name meta.ini | sort | xargs -d '\n' md5sum)" ] \
          || { echo "DEPLOY STOPPED: $t's 4K folder differs from the pack after its copy"; exit 1; }
      fi
      if [ -d "$d4" ]; then
        python "$S/tools/HallGen/textures/make_4k_pack.py" --stale "$d4" "$HALL_BUILD/textures/AdventurersGuild" > "$L/hall4k_$t.log" 2>&1
        case $? in 0) ;; 2) echo "$t: its Hall 4K folder has no record (made before --hall-4k): bash build.sh --hall-4k replaces it" ;;
          *) echo "$t: WARNING its Hall 4K folder no longer matches the hall's textures ($(head -1 "$L/hall4k_$t.log" | cut -c1-90)): bash build.sh --hall-4k" ;; esac
      fi
    fi
    ST deployed "$t" "$commit" "$parts"; echo "$t: $parts in ($short)"
  done
  pending=("${left[@]+"${left[@]}"}"); [ ${#pending[@]} -eq 0 ] && break
  sleep 30
done
[ ${#pending[@]} -eq 0 ] || { echo "NOT DEPLOYED to ${pending[*]}: its game stayed open"; exit 1; }
echo "DEPLOYED $short to ${targets[*]}"
[ "$pass" -lt 5 ] && moved && { echo "== $(tip --short) came in while deploying: building and deploying it too"; continue; }
break
done
# (the lock is let go on exit; a commit made in the moment between the check above and then would have found the lock held and left
# its build to this one: one more look after letting go, and a new build if so)
if [ $deploy -eq 1 ] && [ "${AG_PACKAGE_BUILD:-}" != 1 ] && [ ${#args[@]} -eq 0 ]; then
  build_unlock; trap 'status_end' EXIT
  [ "$(tip)" = "$commit" ] || { echo "== $(tip --short) came in as this build ended: building it"; exec bash "$R/build.sh"; }
fi
