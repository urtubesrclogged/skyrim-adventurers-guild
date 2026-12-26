// facebake: what the Creation Kit bakes the Guild Hall's faces from (bake_faces.sh runs it, then the Creation Kit).
//   facebake <merged hall plugin> <High Poly Head.esm> <out dir>
// The hall's people ship baked faces (FaceGeom .nif + FaceTint .dds), as every NPC mod's people do: a face the game builds at
// run time is the dark-face case. Two sets: one on vanilla head parts, for the people's own records, and one on High Poly
// Head's, for their High Poly Head face records (npcgen: "<editor ID>HphFace", never placed), which AG's DLL makes their faces
// where High Poly Head is loaded (Faces.cpp). Both sets ship side by side: each face's files are named by its own record.
// Writes into <out dir>:
//   faces.json                       each NPC with a face of its own: its file ID, its High Poly Head face record's (hphFile),
//                                    editor ID, the face part each set must hold,
//                                    and the record data its face is made from (bake_faces.sh hashes it to know when to bake again)
//   vanilla/AdventurersGuild - Guild Hall.esp   the plugin the vanilla set is baked from: these NPCs alone, their face fields only
//   hph/AdventurersGuild - Guild Hall.esp   the same for the High Poly Head set, of the face records: each one's face, brows and
//                                    beard swapped for High Poly Head's twin ("00KLH_" + the vanilla part's editor ID), the face
//                                    and brows taken from the race's defaults when the NPC names none: what AG's DLL does in memory
//                                    when High Poly Head is loaded (Faces.cpp OnDataLoaded), so each record matches its face file.
//                                    Never shipped. Both unlocalized, so the Creation Kit needs no strings files.
using System.Text.Json;
using Mutagen.Bethesda;
using Mutagen.Bethesda.Plugins;
using Mutagen.Bethesda.Plugins.Binary.Parameters;
using Mutagen.Bethesda.Plugins.Cache;
using Mutagen.Bethesda.Plugins.Records;
using Mutagen.Bethesda.Skyrim;
using Noggog;

if (args.Length != 3) { Console.Error.WriteLine("usage: facebake <merged hall plugin> <High Poly Head.esm> <out dir>"); return 2; }
var hallPath = Path.GetFullPath(args[0]);
var hphPath = Path.GetFullPath(args[1]);
var outDir = Path.GetFullPath(args[2]);
var data = @"C:\Games\steamapps\common\Skyrim Special Edition\Data";
const string Prefix = "00KLH_";

var vanilla = new[] { "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm" }
    .Select(f => (ISkyrimModGetter)SkyrimMod.CreateFromBinaryOverlay(Path.Combine(data, f), SkyrimRelease.SkyrimSE)).ToList();
var hall = SkyrimMod.CreateFromBinary(hallPath, SkyrimRelease.SkyrimSE);         // changed: the High Poly Head heads
var ro = SkyrimMod.CreateFromBinaryOverlay(hallPath, SkyrimRelease.SkyrimSE);      // read: the plugin as built
var hph = SkyrimMod.CreateFromBinaryOverlay(hphPath, SkyrimRelease.SkyrimSE);
var cache = new List<ISkyrimModGetter>(vanilla) { hph, ro }.ToImmutableLinkCache();

// the twins by the original part's editor ID: High Poly Head's own parts (it edits no vanilla record), and ours named the same
// way (the Guild Master's beard, npcgen), as the DLL collects them
var twins = hph.HeadParts.Where(p => p.FormKey.ModKey == hph.ModKey).Concat(ro.HeadParts.Where(p => p.FormKey.ModKey == ro.ModKey))
    .Where(p => (p.EditorID ?? "").StartsWith(Prefix)).ToDictionary(p => p.EditorID![Prefix.Length..], p => p.FormKey);

bool Traits(INpcGetter n) => !n.Template.IsNull && n.Configuration.TemplateFlags.HasFlag(NpcConfiguration.TemplateFlag.Traits);
const string FaceSuffix = "HphFace";
bool FaceRecord(INpcGetter n) => (n.EditorID ?? "").EndsWith(FaceSuffix);
var ours = ro.Npcs.Where(n => n.FormKey.ModKey == ro.ModKey && !Traits(n) && !FaceRecord(n) && (n.HeadParts.Count > 0 || n.TintLayers.Count > 0)).ToList();
if (ours.Count == 0) { Console.Error.WriteLine("facebake: no NPC with a face of its own in " + hallPath); return 1; }
// each one's High Poly Head face record, which must carry the same face
var faceOf = new Dictionary<FormKey, INpcGetter>();
foreach (var n in ours)
{
    var f = ro.Npcs.FirstOrDefault(x => x.FormKey.ModKey == ro.ModKey && x.EditorID == n.EditorID + FaceSuffix);
    if (f == null) { Console.Error.WriteLine($"facebake: {n.EditorID} has no High Poly Head face record ({n.EditorID}{FaceSuffix}: npcgen)"); return 1; }
    if (!f.HeadParts.Select(h => h.FormKey).SequenceEqual(n.HeadParts.Select(h => h.FormKey)) || f.Race.FormKey != n.Race.FormKey
        || !Equals(f.FaceMorph, n.FaceMorph) || !Equals(f.FaceParts, n.FaceParts) || f.TintLayers.Count != n.TintLayers.Count)
    { Console.Error.WriteLine($"facebake: {f.EditorID}'s face is not {n.EditorID}'s"); return 1; }
    faceOf[n.FormKey] = f;
}

IHeadPartGetter Part(IFormLinkGetter<IHeadPartGetter> l) => cache.Resolve<IHeadPartGetter>(l.FormKey);
IHeadPartGetter? RaceDefault(INpcGetter n, HeadPart.TypeEnum type)
{
    var race = cache.Resolve<IRaceGetter>(n.Race.FormKey);
    var female = n.Configuration.Flags.HasFlag(NpcConfiguration.Flag.Female);
    var parts = (female ? race.HeadData?.Female : race.HeadData?.Male)?.HeadParts;
    return parts?.Select(p => p.Head.TryResolve(cache)).FirstOrDefault(p => p?.Type == type);
}
// a head part as the face is made from it: its file and morphs, and its extra parts, recursively
object Describe(IHeadPartGetter p) => new
{
    id = p.FormKey.ToString(), ed = p.EditorID, type = p.Type?.ToString(), model = p.Model?.File.ToString(),
    parts = p.Parts.Select(x => $"{x.PartType}:{x.FileName}").ToList(), tex = p.TextureSet.FormKeyNullable?.ToString(),
    extra = p.ExtraParts.Select(x => Describe(Part(x))).ToList(),
};

var faces = new List<object>();
int swaps = 0, noTwin = 0;
foreach (var n in ours)
{
    var npc = hall.Npcs.RecordCache[faceOf[n.FormKey].FormKey];   // (its face record: the High Poly Head set's)
    var face = n.HeadParts.Select(Part).FirstOrDefault(p => p.Type == HeadPart.TypeEnum.Face) ?? RaceDefault(n, HeadPart.TypeEnum.Face);
    // the swap, as the DLL makes it: face, brows, beard, in place, or added when the race's default stands in
    var parts = npc.HeadParts.Select(l => l.FormKey).ToList();
    var log = new List<string>();
    foreach (var type in new[] { HeadPart.TypeEnum.Face, HeadPart.TypeEnum.Eyebrows, HeadPart.TypeEnum.FacialHair })
    {
        var at = parts.FindIndex(k => cache.Resolve<IHeadPartGetter>(k).Type == type);
        var cur = at >= 0 ? cache.Resolve<IHeadPartGetter>(parts[at]) : type == HeadPart.TypeEnum.FacialHair ? null : RaceDefault(n, type);
        if (cur == null) continue;
        if (!twins.TryGetValue(cur.EditorID ?? "", out var twin)) { noTwin++; log.Add($"{type} {cur.EditorID} (no twin)"); continue; }
        if (at >= 0) parts[at] = twin; else parts.Add(twin);
        swaps++; log.Add($"{type} {cur.EditorID} -> {Prefix}{cur.EditorID}");
    }
    npc.HeadParts.Clear();
    npc.HeadParts.AddRange(parts.Select(k => new FormLink<IHeadPartGetter>(k)));
    var hphFace = face != null && twins.ContainsKey(face.EditorID ?? "") ? Prefix + face.EditorID : face?.EditorID;
    var c = n.TextureLighting;
    faces.Add(new
    {
        file = $"{n.FormKey.ID:X8}", hphFile = $"{faceOf[n.FormKey].FormKey.ID:X8}", ed = n.EditorID, vanillaFace = face?.EditorID, hphFace,
        explicitParts = n.HeadParts.Select(l => Part(l).EditorID).ToList(), hphSwaps = log,
        record = new
        {
            race = n.Race.FormKey.ToString(), flags = n.Configuration.Flags.ToString(), weight = n.Weight, height = n.Height,
            headTex = n.HeadTexture.FormKeyNullable?.ToString(), hairColor = n.HairColor.FormKeyNullable?.ToString(),
            skin = c == null ? null : $"{c.Value.R},{c.Value.G},{c.Value.B}",
            morph = n.FaceMorph == null ? null : JsonSerializer.Serialize(n.FaceMorph.ToString()),
            faceParts = n.FaceParts == null ? null : $"{n.FaceParts.Nose},{n.FaceParts.Unknown},{n.FaceParts.Eyes},{n.FaceParts.Mouth}",
            tints = n.TintLayers.Select(t => $"{t.Index}:{t.Color?.ToArgb():X8}:{t.InterpolationValue}:{t.Preset}").ToList(),
            parts = n.HeadParts.Select(l => Describe(Part(l))).ToList(),
            raceFace = RaceDefault(n, HeadPart.TypeEnum.Face) is { } rf ? Describe(rf) : null,
        },
    });
}

Directory.CreateDirectory(outDir);
File.WriteAllText(Path.Combine(outDir, "faces.json"), JsonSerializer.Serialize(faces, new JsonSerializerOptions { WriteIndented = true }));
// The plugins the Creation Kit bakes from: the hall's name and these NPCs' IDs (a face's files are named by both), and nothing
// but what a face is made from. Given the whole hall plugin (its cells, navmeshes, quests, scripts...) the Creation Kit loaded it
// and exported no face, exit 127 (2026-12-18); a plugin of NPCs alone exports every one. Each NPC with its face fields only, and
// every record of the hall's they name (head parts, their texture sets and form lists, the hair colour), copied unchanged.
var hallIds = new HashSet<FormKey>(ro.EnumerateMajorRecords().Select(r => r.FormKey).Where(k => k.ModKey == ro.ModKey));
var order = new[] { "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm", "High Poly Head.esm" }.Select(f => ModKey.FromFileName(f))
    .Concat(ro.ModHeader.MasterReferences.Select(x => x.Master)).Distinct().ToList();
foreach (var (set, src) in new[] { ("vanilla", (ISkyrimModGetter)ro), ("hph", hall) })
{
    var m = new SkyrimMod(ro.ModKey, SkyrimRelease.SkyrimSE);
    var todo = new Queue<FormKey>();
    foreach (var o in ours)
    {
        var id = set == "vanilla" ? o.FormKey : faceOf[o.FormKey].FormKey;   // the people themselves, or their face records
        var n = src.Npcs.First(x => x.FormKey == id);
        var f = new Npc(n.FormKey, SkyrimRelease.SkyrimSE)
        {
            EditorID = n.EditorID, Configuration = n.Configuration.DeepCopy(), Race = n.Race.AsNullable().FormKey.AsLink<IRaceGetter>(),
            Height = n.Height, Weight = n.Weight, TextureLighting = n.TextureLighting,
            FaceMorph = n.FaceMorph?.DeepCopy(), FaceParts = n.FaceParts?.DeepCopy(),
        };
        f.Name = n.Name?.String;
        f.Configuration.TemplateFlags = 0;
        f.Class.SetTo(n.Class.FormKey);
        f.Voice.SetTo(n.Voice.FormKeyNullable);
        f.HairColor.SetTo(n.HairColor.FormKeyNullable);
        f.HeadTexture.SetTo(n.HeadTexture.FormKeyNullable);
        f.HeadParts.AddRange(n.HeadParts.Select(h => h.FormKey.AsLink<IHeadPartGetter>()));
        f.TintLayers.AddRange(n.TintLayers.Select(t => t.DeepCopy()));
        m.Npcs.Add(f);
        foreach (var l in f.EnumerateFormLinks()) todo.Enqueue(l.FormKey);
    }
    var copied = new HashSet<FormKey>();
    while (todo.Count > 0)
    {
        var k = todo.Dequeue();
        if (!hallIds.Contains(k) || m.Npcs.ContainsKey(k) || !copied.Add(k)) continue;
        var r = src.EnumerateMajorRecords().First(x => x.FormKey == k);
        var c = (MajorRecord)r.DeepCopy();
        m.GetTopLevelGroup(c.GetType()).AddUntyped(c);
        foreach (var l in c.EnumerateFormLinks()) todo.Enqueue(l.FormKey);
    }
    var kinds = string.Join(", ", copied.Select(k => src.EnumerateMajorRecords().First(x => x.FormKey == k).GetType().Name).GroupBy(t => t).Select(g => $"{g.Count()} {g.Key}"));
    Directory.CreateDirectory(Path.Combine(outDir, set));
    // the masters in load order (Mutagen's own order put Dawnguard before Skyrim.esm)
    m.WriteToBinary(Path.Combine(outDir, set, Path.GetFileName(hallPath)), new BinaryWriteParameters { MastersListOrdering = new MastersListOrderingByLoadOrder(order) });
    Console.WriteLine($"facebake: {set}: {m.Npcs.Count} NPC(s) and their {kinds}; masters {string.Join(", ", m.ModHeader.MasterReferences.Select(x => x.Master.FileName))}");
}
Console.WriteLine($"facebake: {ours.Count} NPC(s) with a face of their own; High Poly Head set: {swaps} part(s) swapped, {noTwin} with no twin kept");
return 0;
