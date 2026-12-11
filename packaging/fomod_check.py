"""Reads a packaged archive's installer the way a mod manager does and checks what each choice installs.
usage: python fomod_check.py <archive.zip> <staging folder>      (package.sh runs it after packaging)

For every choice the installer's pages allow, in order (a page shows only when its <visible> holds for the flags the pages before
it set; each group by its type, SelectExactlyOne: one option; SelectAny: any set; ...; here the Guild Hall page: the hall near
Riverwood, the hall near Solitude, or none; then, with a hall, the Hall Textures page: the hall's own or the player's texture
mods), it works out the installed files (destination path -> archive entry) from fomod/ModuleConfig.xml: the required files, the
chosen options' files, and each conditional install whose flags the choice sets. It checks:
  - info.xml and ModuleConfig.xml parse, with nothing left unfilled (@...@), and the elements in the order schema 5.0 requires;
  - every source folder or file the installer names is in the archive, and every archive entry outside fomod/ is installed by
    some choice (nothing packed for nobody);
  - no two entries install to the same path (paths compared without case, as Windows does);
  - the default choice is everything the installer marks Recommended or Required, and it equals the staging folder: core + the
    whole Riverwood hall (full/Riverwood) + docs (to docs/Adventurers Guild/), byte for byte. Each hall with each texture choice
    equals core + that whole hall (full/<site>, or yours/<site> for the player's texture mods: package.py's) + docs. (The archive
    holds the halls in layers of a shared folder and each hall's own: this is what proves a choice installs exactly that hall.)
  - no choice installs both halls' own folders;
  - every texture of ours (textures/AdventurersGuild/) a mesh a choice installs names is installed with it, and with the player's
    texture mods no installed mesh names one that has a vanilla original (packaging/vanilla_textures.json);
  - each plugin a choice installs comes with its Strings files in every language (both plugins are localized);
  - without the hall, both plugins' rule holds: the core plugin and DLL go in, nothing of the hall does (its plugin, its
    SKSE/Plugins/AdventurersGuild/Hall/ data, its scripts, meshes, textures and voices).
"""
import hashlib, itertools, json, os, re, sys, zipfile
import xml.etree.ElementTree as ET

# (2026-11-25) both plugins are localized (tools/Localize): each needs its Strings files in every language the game ships in, or
# its names show blank
LANGS = ["English", "French", "German", "Italian", "Spanish", "Polish", "Russian", "Japanese", "Chinese"]
def strings_of(plugin):
    return [f"Strings/{plugin}_{l}.{e}" for l in LANGS for e in ("STRINGS", "DLSTRINGS", "ILSTRINGS")]
CORE_MUST = ["AdventurersGuild.esp", "SKSE/Plugins/AdventurersGuild.dll"] + strings_of("AdventurersGuild")
HALL_ESP = "AdventurersGuild - Guild Hall.esp"
HALL_MUST = [HALL_ESP] + strings_of("AdventurersGuild - Guild Hall")
ORDER = {  # schema 5.0 (ModConfig5.0.xsd): each element's children, in the order allowed
    "config": ["moduleName", "moduleImage", "moduleDependencies", "requiredInstallFiles", "installSteps", "conditionalFileInstalls"],
    "installStep": ["visible", "optionalFileGroups"],
    "plugin": ["description", "image", "files", "conditionFlags", "typeDescriptor"],
    "pattern": ["dependencies", "files"],
}
# the hall's folders (package.py's): each site's own in every layer, and the shared ones
HALL_OWN = {"Riverwood": ("02 Guild Hall Riverwood/", "05 Guild Hall Textures Riverwood/", "08 Your Textures Riverwood/"),
            "Solitude": ("03 Guild Hall Solitude/", "06 Guild Hall Textures Solitude/", "09 Your Textures Solitude/")}
HALL_TOPS = ("01 Guild Hall Shared/", "04 Guild Hall Textures Shared/", "07 Your Textures Shared/") + HALL_OWN["Riverwood"] + HALL_OWN["Solitude"]
# each hall and texture choice (its flags) -> the staged whole hall it must install
WHOLE = {("Riverwood", "Guild"): "full/Riverwood", ("Solitude", "Guild"): "full/Solitude",
         ("Riverwood", "Yours"): "yours/Riverwood", ("Solitude", "Yours"): "yours/Solitude"}
TEXREF = re.compile(rb"(?i)(?:textures[\\/])?adventurersguild[\\/][\w\\/ .-]*?\.dds")
vt = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "vanilla_textures.json"), encoding="utf-8"))
ORIGINALS = {k.lower() for k in vt["originals"]}

zpath, stage = sys.argv[1], sys.argv[2]
z = zipfile.ZipFile(zpath)
names = [n for n in z.namelist() if not n.endswith("/")]
bad = []


def order_ok(el):
    want = ORDER.get(el.tag)
    if want:
        seen = [want.index(c.tag) if c.tag in want else -1 for c in el]
        if -1 in seen or seen != sorted(seen):
            bad.append(f"ModuleConfig.xml: <{el.tag}> children out of the schema's order or unknown: {[c.tag for c in el]}")
    for c in el:
        order_ok(c)


for f in ("fomod/info.xml", "fomod/ModuleConfig.xml"):
    if f not in names:
        sys.exit(f"FAILED - {f} is not in the archive")
    t = z.read(f).decode("utf-8")
    if re.search(r"@[A-Z_]+@", t):
        bad.append(f"{f}: a placeholder was not filled in")
info = ET.fromstring(z.read("fomod/info.xml"))
cfg = ET.fromstring(z.read("fomod/ModuleConfig.xml"))
order_ok(cfg)
version = info.findtext("Version")


def expand(files_el):
    """<files>/<requiredInstallFiles>: [(destination, entry)]"""
    out = []
    for el in files_el:
        src = el.get("source").replace("\\", "/").strip("/")
        dst = (el.get("destination") or "").replace("\\", "/").strip("/")
        if el.tag == "folder":
            hit = [n for n in names if n.startswith(src + "/")]
            if not hit:
                bad.append(f"the installer names folder '{src}', which is not in the archive (or is empty)")
            out += [((dst + "/" if dst else "") + n[len(src) + 1:], n) for n in hit]
        elif el.tag == "file":
            if src not in names:
                bad.append(f"the installer names file '{src}', which is not in the archive")
            out.append((dst or os.path.basename(src), src))
    return out


def holds(dep, flags):
    """a <visible>/<dependencies> (compositeDependency): its flagDependency children and nested <dependencies>, by its operator"""
    if dep is None:
        return True
    got = []
    for c in dep:
        if c.tag == "flagDependency":
            got.append(flags.get(c.get("flag"), "") == (c.get("value") or ""))
        elif c.tag == "dependencies":
            got.append(holds(c, flags))
        else:
            bad.append(f"ModuleConfig.xml: a <{c.tag}> condition, which this check does not model")
            got.append(False)
    return any(got) if dep.get("operator", "And") == "Or" else all(got)


rif = cfg.find("requiredInstallFiles")
required = expand(rif if rif is not None else [])
options = {}  # name -> (type, [(dst, entry)], {flag: value})
steps = []  # (step name, its <visible> or None, [(group name, type, [option names])])
for st in cfg.iter("installStep"):
    vis = st.find("visible")
    groups = []
    for g in st.iter("group"):
        names_in = []
        for p in g.iter("plugin"):
            t = p.find("typeDescriptor/type")
            fl = p.find("files")
            if fl is None and p.find("conditionFlags") is None:
                bad.append(f"option '{p.get('name')}' has neither files nor conditionFlags (schema 5.0 needs one)")
            if p.get("name") in options:
                bad.append(f"two options are named '{p.get('name')}'")
            options[p.get("name")] = (t.get("name") if t is not None else "?", expand(fl if fl is not None else []),
                                      {f.get("name"): (f.text or "") for f in p.iter("flag")})
            names_in.append(p.get("name"))
        groups.append((g.get("name"), g.get("type"), names_in))
    steps.append((st.get("name"), vis, groups))
patterns = []  # (<dependencies>, [(dst, entry)])
for pt in cfg.iter("pattern"):
    fl = pt.find("files")
    patterns.append((pt.find("dependencies"), expand(fl if fl is not None else [])))


def picks(gtype, opts):
    """the selections a group of this type allows"""
    subsets = [set(c) for r in range(len(opts) + 1) for c in itertools.combinations(opts, r)]
    rule = {"SelectExactlyOne": lambda s: len(s) == 1, "SelectAtMostOne": lambda s: len(s) <= 1,
            "SelectAtLeastOne": lambda s: len(s) >= 1, "SelectAll": lambda s: len(s) == len(opts), "SelectAny": lambda s: True}
    if gtype not in rule:
        bad.append(f"group type {gtype} is not one schema 5.0 knows")
        return [set()]
    return [s for s in subsets if rule[gtype](s)]


def flags_of(chosen):
    fl = {}
    for _, _, groups in steps:
        for _, _, opts in groups:
            for o in opts:
                if o in chosen:
                    fl.update(options[o][2])
    return fl


def walk(i=0, chosen=frozenset(), only=None):
    """every choice the pages allow, a page at a time (only: each group's preselected options, for the default)"""
    if i == len(steps):
        yield set(chosen)
        return
    _, vis, groups = steps[i]
    if not holds(vis, flags_of(chosen)):
        yield from walk(i + 1, chosen, only)
        return
    per = [[only(opts)] if only else picks(t, opts) for _, t, opts in groups]
    for c in itertools.product(*per):
        yield from walk(i + 1, chosen | set().union(*c), only)


def install(chosen):
    fl = flags_of(chosen)
    m, lower = {}, {}
    extra = [x for o in options if o in chosen for x in options[o][1]] + [x for dep, fs in patterns if holds(dep, fl) for x in fs]
    for dst, entry in required + extra:
        k = dst.lower()
        if k in lower and lower[k] != entry:
            bad.append(f"two archive entries install to {dst}: {lower[k]} and {entry} (choice: {sorted(chosen) or 'none'})")
        lower[k] = entry
        m[dst] = entry
    return m


# (every entry some choice installs: read from the options and patterns, not installed all at once, which a choice-of-one group
# never does and whose two halls share every destination)
everything = {e for _, e in required} | {e for o in options.values() for _, e in o[1]} | {e for _, fs in patterns for _, e in fs}
orphans = sorted(set(n for n in names if not n.startswith("fomod/")) - everything)
bad += [f"packed but never installed: {n}" for n in orphans[:20]]
# every image the installer names is in the archive (a missing one leaves the installer's picture pane empty)
for im_ in cfg.iter():
    if im_.tag.split("}")[-1] in ("image", "moduleImage") and im_.get("path"):
        if im_.get("path").replace("\\", "/").lower() not in {n.lower() for n in names}:
            bad.append(f"the installer names an image the archive does not hold: {im_.get('path')}")
for _, _, groups in steps:
    for gname, gtype, opts in groups:
        pre = {o for o in opts if options[o][0] in ("Recommended", "Required")}
        if pre not in picks(gtype, opts):
            bad.append(f"group '{gname}' ({gtype}): its preselected options {sorted(pre)} are not a choice the group allows")
default = next(walk(only=lambda opts: {o for o in opts if options[o][0] in ("Recommended", "Required")}))
combos = list(walk())
nif_refs = {}


def textures_ok(combo, got):
    """every texture of ours an installed mesh names is installed; with the player's texture mods, none with a vanilla original"""
    keys = {k.lower() for k in got}
    yours = flags_of(combo).get("HallTextures") == "Yours"
    for dst, e in got.items():
        if not dst.lower().endswith(".nif"):
            continue
        if e not in nif_refs:
            nif_refs[e] = {("textures/" + t if not t.startswith("textures/") else t) for t in
                           (m.group().decode("latin1").lower().replace("\\", "/") for m in TEXREF.finditer(z.read(e)))}
        for t in nif_refs[e]:
            if t not in keys:
                bad.append(f"choice {sorted(combo)}: {dst} wears {t}, which the choice does not install")
            if yours and re.sub(r"_n$", "", os.path.basename(t)[:-4]) in ORIGINALS:
                bad.append(f"choice {sorted(combo)}: {dst} still wears {t}, though the player's texture mods were chosen")


hall_combos = {}
without = 0
for combo in combos:
    got = install(combo)
    textures_ok(combo, got)
    keys = {k.lower() for k in got}
    entries = set(got.values())
    in_hall = any(e.startswith(HALL_TOPS) for e in entries)
    for f in CORE_MUST:
        if f.lower() not in keys:
            bad.append(f"choice {sorted(combo) or 'none'}: the core's {f} is not installed")
    sites = [s for s, tops in HALL_OWN.items() if any(e.startswith(tops) for e in entries)]
    if len(sites) > 1:
        bad.append(f"choice {sorted(combo)}: installs both halls")
    if in_hall:
        for f in HALL_MUST:
            if f.lower() not in keys:
                bad.append(f"choice {sorted(combo)}: the hall's {f} is not installed")
        fl = flags_of(combo)
        k = (fl.get("GuildHall"), fl.get("HallTextures"))
        if k not in WHOLE:
            bad.append(f"choice {sorted(combo)}: installs the hall with flags {k}, which no staged hall stands for")
        elif k in hall_combos:
            bad.append(f"choices {sorted(hall_combos[k])} and {sorted(combo)} both stand for {k}")
        else:
            hall_combos[k] = combo
    else:
        without += 1
        hall_entries = [k for k, e in got.items() if e.startswith(HALL_TOPS)]
        if HALL_ESP.lower() in keys or hall_entries or any(k.startswith(("skse/plugins/adventurersguild/hall/", "strings/adventurersguild - guild hall_")) for k in keys):
            bad.append(f"choice {sorted(combo) or 'none'}: no hall chosen, but hall files are still installed ({len(hall_entries)})")
if not without:
    bad.append("no choice installs the core without the hall")
if not any(e.startswith(HALL_TOPS) for e in install(default).values()):
    bad.append("the default choice does not install the hall")


# each hall and texture choice against the staging folder, byte for byte
def against_stage(chosen, hall_top, what):
    d_ = install(chosen)
    want = {}
    for top, dst in (("00 Core", ""), (hall_top, ""), ("docs", "docs/Adventurers Guild")):
        root = os.path.join(stage, top)
        for dp, _, fs in os.walk(root):
            for f in fs:
                rel = os.path.relpath(os.path.join(dp, f), root).replace("\\", "/")
                want[(dst + "/" if dst else "") + rel] = os.path.join(dp, f)
    if not os.path.isdir(os.path.join(stage, hall_top)):
        bad.append(f"the {what} install: no staged {hall_top} to compare with")
    elif set(d_) != set(want):
        bad.append(f"the {what} install differs from the staging folder: {len(set(d_) - set(want))} extra, {len(set(want) - set(d_))} missing")
    else:
        for k, p in want.items():
            if hashlib.blake2b(z.read(d_[k]), digest_size=16).digest() != hashlib.blake2b(open(p, "rb").read(), digest_size=16).digest():
                bad.append(f"the archive's {d_[k]} differs from the staged file")
    return d_


counts = {}
for k, top in WHOLE.items():
    if k not in hall_combos:
        bad.append(f"no choice installs the {k[0]} hall with HallTextures={k[1]}")
        continue
    counts[k] = len(against_stage(hall_combos[k], top, f"{k[0]} hall with HallTextures={k[1]}"))
d = install(default)
if hall_combos.get(("Riverwood", "Guild")) != default:
    bad.append(f"the default choice ({sorted(default)}) is not the Riverwood hall with its own textures")

if bad:
    print("INSTALLER CHECK FAILED:", *bad[:40], sep="\n  ")
    sys.exit(1)
none_ = next(c for c in combos if not any(e.startswith(HALL_TOPS) for e in install(c).values()))
off = install(none_)
print(f"installer check: version {version}; {len(combos)} possible choice(s); the default ({', '.join(sorted(default))}) installs {len(d)} files; "
      + "; ".join(f"{s} hall, HallTextures={t}: {n} files" for (s, t), n in counts.items())
      + f", each same as staged, every texture its meshes name installed; without the hall ({', '.join(sorted(none_)) or 'nothing'}) {len(off)} files, "
      f"none of the hall's; no conflicts, nothing orphaned")
