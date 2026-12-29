// npcgen: writes AGNpcSpike.esp, the Guild Hall NPC spike's plugin (tools/HallSpike/npcs, private, not part of the mod).
//   dotnet run -- <AGHallSpike.esp> <out dir> [seed]
// Faces are recipes, not FaceGen files: each candidate takes its face sliders from one vanilla NPC of its race and sex
// (with a small jitter), its nose/eyes/mouth shapes and brows from a second, its skin (tint layers, complexion, face
// detail texture) from a third, its hair and hair colour from a fourth and its eyes from a fifth. The game builds the face
// at run time (AGFaceSpike.dll keeps the tint and swaps in High Poly Head's heads when it is loaded).
// Writes recipes.json beside the plugin: what each candidate was made from, so a face can be rebuilt or varied.
using System.Text.Json;
using Mutagen.Bethesda;
using Mutagen.Bethesda.Plugins;
using Mutagen.Bethesda.Plugins.Binary.Parameters;
using Mutagen.Bethesda.Plugins.Cache;
using Mutagen.Bethesda.Plugins.Records;
using Mutagen.Bethesda.Skyrim;
using Noggog;

// Two ways to run (the hall folk ship WITH THE HALL, in its own plugin):
//   npcgen <hall.esp> <out dir> [seed]          the spike: AGNpcSpike.esp, a light plugin of its own mastering the hall's
//   npcgen merge <hall.esp> <out.esp> [seed]    the release: the same records added INTO the hall's freshly built plugin
//                                               (its ModKey, its cell; no copy of the cell header), written to out.esp
// Merged, every record of ours takes the spike's ID + 0x7800: the block 0x8000-0x8FFF, which the hall's build never uses,
// and the second block 0x9000-0x97FF (spike 0x1800-0x1FFF), granted by the hall session 2026-11-05.
var merge = args[0] == "merge";
if (merge) args = args[1..];
var hallPath = args[0];
var outDir = merge ? Path.GetDirectoryName(Path.GetFullPath(args[1]))! : args[1];
var mergeOut = merge ? Path.GetFullPath(args[1]) : null;
var seed = args.Length > 2 ? int.Parse(args[2]) : 1;
uint idBase = merge ? 0x7800u : 0u;
var data = @"C:\Games\steamapps\common\Skyrim Special Edition\Data";
var vanilla = new[] { "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm" }
    .Select(f => SkyrimMod.CreateFromBinaryOverlay(Path.Combine(data, f), SkyrimRelease.SkyrimSE)).ToList();
var hall = SkyrimMod.CreateFromBinaryOverlay(hallPath, SkyrimRelease.SkyrimSE);
var all = new List<ISkyrimModGetter>(vanilla) { hall };
var cache = all.ToImmutableLinkCache();
var winners = ((IEnumerable<ISkyrimModGetter>)all).Reverse().ToList();

var mod = merge ? SkyrimMod.CreateFromBinary(hallPath, SkyrimRelease.SkyrimSE) : new SkyrimMod(ModKey.FromFileName("AGNpcSpike.esp"), SkyrimRelease.SkyrimSE);
if (!merge) mod.ModHeader.Flags |= SkyrimModHeader.HeaderFlag.Small;
// the NPC block lies beyond a light plugin's 0x800-0xFFF: the hall's plugin is full from hall2at.
// MERGE_TEST_FULL=1 clears the flag on the output, to try the merge on an older (light) build; never for a deploy.
if (merge && mod.ModHeader.Flags.HasFlag(SkyrimModHeader.HeaderFlag.Small))
{
    if (Environment.GetEnvironmentVariable("MERGE_TEST_FULL") != "1") throw new Exception($"merge: {hall.ModKey.FileName} is a light plugin; the NPC block 0x8000-0x8FFF needs the full plugin (hall2at on)");
    mod.ModHeader.Flags &= ~SkyrimModHeader.HeaderFlag.Small;
    Console.WriteLine("WARNING merge test: the light flag cleared on the output (MERGE_TEST_FULL)");
}
var hallIds = merge ? hall.EnumerateMajorRecords().Where(r => r.FormKey.ModKey == hall.ModKey).Select(r => r.FormKey.ID).ToHashSet() : new HashSet<uint>();
uint next = 0x800;
FormKey Key(uint id)
{
    var at = idBase + id;
    // the NPC blocks: 0x8000-0x8FFF, and 0x9000-0x97FF (spike 0x1800-0x1FFF; the hall session's grant, 2026-11-05)
    // ... and the promotion trials' block, 0x9800-0x99FF (spike 0x2000-0x21FF; the hall session's grant, 2026-11-05)
    // ... and the trunks' block, 0x9A00-0x9A3F (spike 0x2200-0x223F; the hall session's grant, 2026-11-17)
    // ... and Marius's practice idles, 0x9A40-0x9A7F (spike 0x2240-0x227F; the hall session's grant, 2026-11-17)
    // ... and Nessa's, 0x9A80-0x9BFF (spike 0x2280-0x23FF, 2026-11-18): her talk's own trunk, her quest and her lines after it
    // ... and Guild Secrets, 0x9C00-0x9DFF (spike 0x2400-0x25FF, 2026-11-20): the Hero quest, its global and Willem's lines
    // ... and the visiting adventurers, 0x9E00-0x9E7F (spike 0x2600-0x267F, 2026-11-20): their factions, steps and base
    // ... and the adventurers expansion, 0xA000-0xAFFF (spike 0x2800-0x37FF, the hall session's grant, 2026-11-30)
    // ... and Brynja's customers, 0x9E80-0x9EBF (spike 0x2680-0x26BF): her lines to seated visitors, and Cassius's bar,
    // 0x9EC0-0x9EFF (spike 0x26C0-0x26FF): his to visitors on its stools (the hall's own build keeps out of 0x8000-0xAFFF:
    // Hall2.cs Npc(), RefDiff.cs Npc())
    // ... and the clerks' counter greetings, 0x9F00-0x9F3F (spike 0x2700-0x273F): their lines to visitors at the counter
    // ... and the tavern chatter, 0x9F40-0x9F4F (spike 0x2740-0x274F, 2026-12-06): its sound records and the staff's working packages
    // ... and the adventurers' interactions' switches, 0x9F50-0x9F5F (spike 0x2750-0x275F, 2026-12-10): the MCM's globals
    // ... and the hall's stamps, 0x9F60-0x9F7F (spike 0x2760-0x277F, 2026-12-10): the clerks' stamp for a hold with no one left
    // ... and the Guild Master's High Poly Head beard, 0x9F80-0x9F8F (spike 0x2780-0x278F, 2026-12-18)
    // ... and the High Poly Head face records, 0x9F90-0x9F9F (spike 0x2790-0x279F, 2026-12-21)
    // ... and the hall folk's own outfits, 0x9FA0-0x9FAF (spike 0x27A0-0x27AF, 2026-12-23)
    if (merge && (at < 0x8000 || (at > 0x9FAF && at < 0xA000) || at > 0xAFFF)) throw new Exception($"ID 0x{at:X} is outside the NPC blocks 0x8000-0x9FAF and 0xA000-0xAFFF of the hall's plugin");
    if (merge && hallIds.Contains(at)) throw new Exception($"ID 0x{at:X} is already used by the hall's plugin");
    return new(mod.ModKey, at);
}
FormKey NewKey() => Key(next++);
// fixed ID blocks of their own, with a running cursor (KeyIn): a talk node with "ids": its topic and replies in that block of their own (64 IDs, a running cursor per block), so a node
// added to a voiced group moves no recorded line's ID (Cassius's regulars, 0x1E80). "backIds": the
// back choice to that node in the block (a back choice the new nodes brought in: here to CA3 and CA1).
var idCursor = new Dictionary<uint, uint>();
FormKey KeyIn(uint from)
{
    var at = idCursor.TryGetValue(from, out var c) ? c : from;
    if (at >= from + 0x40) throw new Exception($"the talk block 0x{from:X} is full");
    idCursor[from] = at + 1;
    return Key(at);
}
// a longer run of fixed IDs with a running cursor of its own (a_size IDs from a_from), for a set of records larger than a
// talk block: each new record is appended after the last, so no earlier one moves
FormKey KeyRun(uint from, uint size)
{
    var at = idCursor.TryGetValue(from, out var c) ? c : from;
    if (at >= from + size) throw new Exception($"the run 0x{from:X} is full ({size} IDs)");
    idCursor[from] = at + 1;
    return Key(at);
}
uint? BlockOf(JsonElement n) => n.TryGetProperty("ids", out var b) ? Convert.ToUInt32(b.GetString(), 16) : null;
// Records in a fixed stretch of IDs of their own (the second block), so whether they are built never moves another's ID
T InIds<T>(uint from, uint to, string what, Func<T> make)
{
    var keep = next;
    next = from;
    var made = make();
    if (next > to) throw new Exception($"{what} ran to 0x{next:X}, past their IDs' end at 0x{to:X}");
    next = keep;
    return made;
}

// the factions the adventurers (AGHallVisitorFaction) attack on sight, by group: people who attack anyone, the undead and
// wild vampires, dangerous beasts, dragons (decided 2026-12-20)
var adventurerFoes = new[] {
    "BanditFaction", "ForswornFaction", "NecromancerFaction", "WarlockFaction", "HagravenFaction",
    "DraugrFaction", "SkeletonFaction", "DragonPriestFaction", "FalmerFaction", "VampireFaction",
    "WolfFaction", "BearFaction", "SabreCatFaction", "TrollFaction", "SpiderFaction", "SkeeverFaction", "ChaurusFaction",
    "IceWraithFaction", "SprigganFaction", "DwarvenAutomatonFaction", "DLC2RieklingFaction", "DLC2AshSpawnFaction",
    "DragonFaction",
};

var edCache = new Dictionary<(Type, string), object>();
T Ed<T>(string editorId) where T : class, IMajorRecordGetter
{
    if (!edCache.TryGetValue((typeof(T), editorId), out var r))
        edCache[(typeof(T), editorId)] = r = winners.SelectMany(m => m.EnumerateMajorRecords<T>()).First(x => x.EditorID == editorId);
    return (T)r;
}
// NPCGEN_PROBE_PACKAGES=EdA,EdB prints those vanilla packages' inputs by index (a sandbox's 1 eating, 4 conversation,
// 5 idle markers, 6 sitting, 7 wandering, 31 special furniture) and stops: how a copied package was measured, 2026-11-07
if (Environment.GetEnvironmentVariable("NPCGEN_PROBE_PACKAGES") is { Length: > 0 } probe)
{
    foreach (var ed in probe.Split(','))
    {
        var pk = Ed<IPackageGetter>(ed);
        Console.WriteLine($"{ed}: template {pk.PackageTemplate.FormKey}, speed {pk.PreferredSpeed}, flags {pk.Flags}");
        // the template's own names for its inputs, by the same index
        if (pk.PackageTemplate.TryResolve(cache) is { } tmpl)
            Console.WriteLine($"  ({tmpl.EditorID}: {string.Join(", ", tmpl.Data.OrderBy(x => x.Key).Select(x => $"{x.Key} {x.Value.Name}"))})");
        foreach (var (k, v) in pk.Data.OrderBy(x => x.Key))
            Console.WriteLine($"  {k,3}: {v switch { IPackageDataBoolGetter b => b.Data.ToString(), IPackageDataTargetGetter t => $"target {t.Target?.GetType().Name} {(t.Target as IPackageTargetSpecificReferenceGetter)?.Reference.FormKey}", IPackageDataFloatGetter f => f.Data.ToString(), IPackageDataLocationGetter l => $"location r{(l.Location as ILocationTargetRadiusGetter)?.Radius} {((l.Location as ILocationTargetRadiusGetter)?.Target)?.GetType().Name} {(((l.Location as ILocationTargetRadiusGetter)?.Target) as ILocationTargetGetter)?.Link.FormKey}{(((l.Location as ILocationTargetRadiusGetter)?.Target) as ILocationFallbackGetter)?.Type}", _ => v.GetType().Name }}");
    }
    return;
}
var npcsByKey = winners.SelectMany(m => m.Npcs).GroupBy(n => n.FormKey).Select(g => g.First()).ToList();

var rng = new Random(seed);
var recipes = new List<object>();

// vanilla NPCs whose face can be borrowed: unique, of this race and sex, with face sliders, tint layers and hair of
// their own (not templated)
// young (the clerks are young and lively; round 1 looked old): donors only from the
// race's character-creation presets and from women with young voices
var youngVoices = new HashSet<string> { "FemaleYoungEager", "FemaleSultry", "FemaleEvenToned" };
List<INpcGetter> Pool(string race, bool female, bool needBeard = false, bool young = false)
{
    var raceKey = Ed<IRaceGetter>(race).FormKey;
    return npcsByKey
        .Where(n => n.Race.FormKey == raceKey)
        .Where(n => n.Configuration.Flags.HasFlag(NpcConfiguration.Flag.Female) == female)
        .Where(n => n.Configuration.Flags.HasFlag(NpcConfiguration.Flag.Unique) && n.Template.IsNull)
        .Where(n => n.FaceMorph != null && n.FaceParts != null && n.TintLayers.Count > 0 && n.HeadParts.Count > 0)
        .Where(n => Has(n, HeadPart.TypeEnum.Hair) && (!needBeard || Has(n, HeadPart.TypeEnum.FacialHair)))
        .Where(n => !young || (n.EditorID ?? "").Contains("Preset") || (n.Voice.TryResolve(cache)?.EditorID is { } vt && youngVoices.Contains(vt)))
        .OrderBy(n => n.FormKey.ToString()).ToList();
}

bool Has(INpcGetter n, HeadPart.TypeEnum t) => Part(n, t) != null;
IHeadPartGetter? Part(INpcGetter n, HeadPart.TypeEnum t) =>
    n.HeadParts.Select(h => cache.TryResolve<IHeadPartGetter>(h.FormKey, out var p) ? p : null).FirstOrDefault(p => p?.Type == t);

// eyes and parts made for vampires, the Dremora, the blind or the undead: never on a guild clerk
var Odd = new System.Text.RegularExpressions.Regex("Demon|Vampire|Blind|Dremora|Draugr|Snow|Glow|Undead", System.Text.RegularExpressions.RegexOptions.IgnoreCase);
var pools = new Dictionary<(string, bool, bool, bool), List<INpcGetter>>();
float J(float v) => Math.Clamp(v + (float)(rng.NextDouble() * 0.16 - 0.08), -1f, 1f);

// Hair from Vanilla hair remake by jg1 (Nexus SE 63979; shipped with credit, its permissions checked),
// copied under meshes\AdventurersGuild\Hair so only our NPCs use it: the mod itself replaces vanilla's
// files in place, which would change every NPC in the game. Our head parts copy vanilla's records (race list, hairline
// extra part) with our model paths, and are NOT playable, so they never show in the player's RaceMenu list.
uint hairNext = 0x810;
// the talks' back choice from their top answer (so "Tell me about yourself" has a way back up): its own
// block after the board lines, 0x17C0-0x17FF, so no record made earlier moves
uint topNext = 0x17C0;
var ourHair = new Dictionary<string, HeadPart>();
HeadPart ShipHair(string vanillaEd, string newEd, string nif, string? tri, HeadPart? extra)
{
    var h = Ed<IHeadPartGetter>(vanillaEd).Duplicate(Key(hairNext++));
    h.EditorID = newEd;
    h.Model = new Model { File = $@"AdventurersGuild\Hair\{nif}" };
    h.Parts.Clear();
    if (tri != null) h.Parts.Add(new Mutagen.Bethesda.Skyrim.Part { PartType = Mutagen.Bethesda.Skyrim.Part.PartTypeEnum.Tri, FileName = $@"AdventurersGuild\Hair\{tri}" });
    h.ExtraParts.Clear();
    if (extra != null) h.ExtraParts.Add(extra.ToLink());
    h.Flags &= ~HeadPart.Flag.Playable;
    mod.HeadParts.Add(h);
    return ourHair[newEd] = h;
}
// the day clerk's: vanilla Nord 17 remade (side-swept, a braid coiled at the nape); the evening clerk's: Dark Elf 04
// remade (two buns, loose strands at the sides), with the hairline vanilla gives it (Dark Elf 03's)
ShipHair("HairFemaleNord17", "AGHairClerkBraidBun", "hair17.nif", "hair17.tri",
    ShipHair("HairLineFemaleNord17", "AGHairLineClerkBraidBun", "hairline17.nif", "hairline17.tri", null));
var twinBuns = ShipHair("HairFemaleDarkElf04", "AGHairClerkTwinBuns", "femaledarkelfhair04.nif", "femaledarkelfhair04.tri",
    ShipHair("HairLineFemaleDarkElf03", "AGHairLineClerkTwinBuns", "femaledarkelfhair03_hairline.nif", "femaledarkelfhair03_hairline.tri", null));
// an elf hair on a human head: rendered on the Imperial and Dunmer heads (FemaleHeadRaces.tri), it sits the same on both;
// the race list only filters RaceMenu's menus, and this record is ours, so it takes every race but the beast races
twinBuns.ValidRaces.SetTo(Ed<IFormListGetter>("HeadPartsAllRacesMinusBeast"));
foreach (var x in twinBuns.ExtraParts) ourHair.Values.First(h => h.FormKey == x.FormKey).ValidRaces.SetTo(Ed<IFormListGetter>("HeadPartsAllRacesMinusBeast"));

Npc Make(string editorId, string name, string race, bool female, string voice, string outfit, string package, bool beard, string? hairStyle = null, bool clean = false, bool young = false)
{
    var pool = pools.TryGetValue((race, female, beard, young), out var pl) ? pl : pools[(race, female, beard, young)] = Pool(race, female, beard, young);
    INpcGetter Pick() => pool[rng.Next(pool.Count)];
    var (shape, parts, skin, hair, eyes) = (Pick(), Pick(), Pick(), Pick(), Pick());
    var whiskers = beard ? Pick() : null;

    var npc = new Npc(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = editorId,
        Name = name,
        Race = Ed<IRaceGetter>(race).ToLink(),
        Voice = Ed<IVoiceTypeGetter>(voice).ToNullableLink(),
        Class = Ed<IClassGetter>("Citizen").ToLink(),
        DefaultOutfit = Ed<IOutfitGetter>(outfit).ToNullableLink(),
        Height = 1.0f,
        Weight = Math.Clamp(shape.Weight + rng.Next(-15, 16), 0, 100),
        HairColor = hair.HairColor.FormKeyNullable is { } hc ? new FormLinkNullable<IColorRecordGetter>(hc) : new FormLinkNullable<IColorRecordGetter>(),
        HeadTexture = skin.HeadTexture.FormKeyNullable is { } ht ? new FormLinkNullable<ITextureSetGetter>(ht) : new FormLinkNullable<ITextureSetGetter>(),
        TextureLighting = skin.TextureLighting,
        FaceParts = parts.FaceParts!.DeepCopy(),
        FaceMorph = shape.FaceMorph!.DeepCopy(),
    };
    var m = npc.FaceMorph;
    foreach (var p in typeof(NpcFaceMorph).GetProperties().Where(p => p.PropertyType == typeof(float) && p.Name != "Unknown"))
        p.SetValue(m, J((float)p.GetValue(m)!));
    npc.Configuration.Flags = NpcConfiguration.Flag.Unique | NpcConfiguration.Flag.Protected | NpcConfiguration.Flag.AutoCalcStats
        | (female ? NpcConfiguration.Flag.Female : 0);
    npc.Configuration.Level = new NpcLevel { Level = 10 };
    // a new NPC's speed multiplier is 0 unless set (vanilla's are 100): at 0 they could not walk (Marius stuck on a table,
    // Ghrulek standing still) and a +20 from elsewhere made Zhasim walk in slow motion (2026-11-06)
    npc.Configuration.SpeedMultiplier = 100;
    // clean (the hall's staff): no dirt and no war paint from the skin donor, and no rough complexion
    var raceRec = Ed<IRaceGetter>(race);
    var maskTypes = ((female ? raceRec.HeadData?.Female : raceRec.HeadData?.Male)?.TintMasks ?? new List<ITintAssetsGetter>())
        .Where(t => t.Index != null).GroupBy(t => (int)t.Index!).ToDictionary(g => g.Key, g => g.First().MaskType?.ToString() ?? "");
    // young: no wrinkle layers (laugh lines, forehead) and a lighter eyeliner
    string MaskType(ITintLayerGetter t) => t.Index is { } ti && maskTypes.TryGetValue(ti, out var mt) ? mt : "";
    var drop = new HashSet<string>(clean ? new[] { "Dirt", "Paint" } : Array.Empty<string>());
    if (young) { drop.Add("LaughLines"); drop.Add("Forehead"); }
    foreach (var t in skin.TintLayers.Where(t => !drop.Contains(MaskType(t))))
    {
        var c = t.DeepCopy();
        if (young && MaskType(t) == "Eyeliner" && c.InterpolationValue is { } iv) c.InterpolationValue = iv * 0.4f;
        npc.TintLayers.Add(c);
    }
    if ((clean || young) && skin.HeadTexture.TryResolve(cache) is { } hts && ((hts.EditorID ?? "").Contains("Rough") || (young && (hts.EditorID ?? "").Contains("Age"))))
        npc.HeadTexture.Clear();
    // head parts: the hair donor's hair, the eye donor's eyes, the shape-parts donor's brows, the beard donor's beard;
    // the face itself stays the race's default (which High Poly Head can swap)
    foreach (var (donor, type) in new[] { (hair, HeadPart.TypeEnum.Hair), (eyes, HeadPart.TypeEnum.Eyes), (parts, HeadPart.TypeEnum.Eyebrows), (whiskers, HeadPart.TypeEnum.FacialHair) })
        if (type == HeadPart.TypeEnum.Hair && hairStyle != null) npc.HeadParts.Add(ourHair.TryGetValue(hairStyle, out var oh) ? oh.ToLink() : Ed<IHeadPartGetter>(hairStyle).ToLink());
        else if (donor != null && Part(donor, type) is { } hp && !Odd.IsMatch(hp.EditorID ?? "")) npc.HeadParts.Add(hp.ToLink());
    npc.Packages.Add(Ed<IPackageGetter>(package).ToLink());
    npc.AIData.Confidence = Confidence.Average;
    npc.AIData.Responsibility = Responsibility.NoCrime;
    mod.Npcs.Add(npc);
    recipes.Add(new
    {
        editorId, formId = $"{npc.FormKey.ID:X6}", name, race, female, voice,
        shape = shape.EditorID, parts = parts.EditorID, skin = skin.EditorID, hair = hair.EditorID, eyes = eyes.EditorID, beard = whiskers?.EditorID,
        headParts = npc.HeadParts.Select(h => ourHair.Values.FirstOrDefault(x => x.FormKey == h.FormKey)?.EditorID ?? cache.Resolve<IHeadPartGetter>(h.FormKey).EditorID).ToList(),
    });
    return npc;
}

// The clerks: both women, one FemaleCommoner, one FemaleYoungEager, their hair two styles chosen from Vanilla hair
// remake (only that mod's hair), matched to its files by rendering them.
// the day clerk, standing behind the guild services counter, facing the public side (hall -x = cell -y). hall2t: the
// counter at hall x 832..882 from the front wall to the pen's wall at y 570; she stands in the pen at hall (945, 250), the evening clerk at (945, 460).
// Hall (x, y) is cell (-y, x). (hall2s had the counter at 764..814; placed for that, she stood inside hall2t's counter.)
// Audition (env AUDITION="<prefix>:<race>:<voice>:<hair head part>:<count>;..."): only clean candidates, none placed,
// written to <out dir>/audition/AGNpcSpike.esp + recipes.json for facedata and render_face.py; the spike plugin is untouched.
if (Environment.GetEnvironmentVariable("AUDITION") is { Length: > 0 } aud)
{
    next = 0x900;   // clear of the hair records at 0x810..
    foreach (var spec in aud.Split(';'))
    {
        var f = spec.Split(':');
        for (int i = 1; i <= int.Parse(f[4]); i++)
            Make($"AGAud{f[0]}{i:00}", $"{f[0]} {i}", f[1], true, f[2], "FineClothesOutfit01", "DefaultStayAtCurrentLocationSkipFallout", false, f[3], clean: true, young: f.Length > 5 && f[5] == "young");
    }
    var audDir = Path.Combine(outDir, "audition"); Directory.CreateDirectory(audDir);
    mod.ModHeader.Stats.NextFormID = Math.Max(next, hairNext);
    mod.WriteToBinary(Path.Combine(audDir, "AGNpcSpike.esp"), new BinaryWriteParameters { ModKey = ModKeyOption.CorrectToPath, MastersListContent = MastersListContentOption.Iterate, MastersListOrdering = new MastersListOrderingByLoadOrder(all.Select(x => x.ModKey).ToList()) });
    File.WriteAllText(Path.Combine(audDir, "recipes.json"), JsonSerializer.Serialize(new { seed, recipes }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"wrote {audDir}: {mod.Npcs.Count} candidates; young pools: " + string.Join(", ", pools.Where(kv => kv.Key.Item4).Select(kv => $"{kv.Key.Item1} {kv.Value.Count}")));
    return;
}

// A face cloned from a vanilla NPC (three rounds of generated faces fell short; vanilla records are free to reuse and
// rebuild exactly at run time): the donor's race, sliders, feature
// types, complexion, weight, eyes and brows; our remake hair in its own colour; the donor's tint without dirt or paint.
ColorRecord HairColour(string ed, int r, int g, int b)
{
    var c = new ColorRecord(Key(hairNext++), SkyrimRelease.SkyrimSE) { EditorID = ed, Color = System.Drawing.Color.FromArgb(r, g, b) };
    mod.Colors.Add(c); return c;
}
// hairEd/hairColour null: the donor's own hair and colour (vanilla's records, so a player's hair replacer applies to them).
// The donor's beard and scars come along (the clerks' donors have neither).
void Clone(Npc npc, string donorEd, string? hairEd, ColorRecord? hairColour)
{
    var d = npcsByKey.First(n => n.EditorID == donorEd);
    var race = cache.Resolve<IRaceGetter>(d.Race.FormKey);
    var female = d.Configuration.Flags.HasFlag(NpcConfiguration.Flag.Female);
    var types = ((female ? race.HeadData?.Female : race.HeadData?.Male)?.TintMasks ?? new List<ITintAssetsGetter>()).Where(t => t.Index != null)
        .GroupBy(t => (int)t.Index!).ToDictionary(g => g.Key, g => g.First().MaskType?.ToString() ?? "");
    npc.Race.SetTo(d.Race.FormKey);
    npc.FaceMorph = d.FaceMorph?.DeepCopy();
    npc.FaceParts = d.FaceParts?.DeepCopy();
    npc.TextureLighting = d.TextureLighting;
    npc.HeadTexture.SetTo(d.HeadTexture.FormKeyNullable);
    npc.Weight = d.Weight;
    npc.TintLayers.Clear();
    // no war paint (Muiri's teal eye sockets and blue eyeliner count as war paint too)
    var paint = new HashSet<string> { "Dirt", "Paint", "EyeSocketUpper", "EyeSocketLower", "Eyeliner" };
    // except on beast races: a Khajiit's or Argonian's "Paint" layers are its fur stripes and scale patterns
    // (KhajiitStripes*.dds) and its eye markings are part of the face; stripping them turned Ma'jhad's black fur grey
    if (race.EditorID is { } re && (re.Contains("Khajiit") || re.Contains("Argonian"))) paint.Clear();
    npc.TintLayers.AddRange(d.TintLayers.Where(t => !(t.Index is { } i && types.TryGetValue(i, out var mt) && paint.Contains(mt))).Select(t => t.DeepCopy()));
    // some vanilla NPCs (Mena) carry their skin colour only in QNAM, with no SkinTone layer: the CK's bake falls back to
    // it, a face built at run time might not. Give the clone the layer explicitly.
    if (!npc.TintLayers.Any(t => t.Index is { } i && types.TryGetValue(i, out var mt) && mt == "SkinTone") && d.TextureLighting is { } q
        && types.FirstOrDefault(kv => kv.Value == "SkinTone") is { Value: "SkinTone" } st)
        npc.TintLayers.Insert(0, new TintLayer { Index = (ushort)st.Key, Color = q, InterpolationValue = 1.0f, Preset = -1 });
    npc.HeadParts.Clear();
    // our own hair (ourHair), or a vanilla one by its editor ID (Jod's HairMaleRedguard2 showed patches on MGO, where High
    // Poly Head replaces that mesh)
    if (hairEd != null) npc.HeadParts.Add(ourHair.TryGetValue(hairEd, out var ownHair) ? ownHair.ToLink()
        : Ed<IHeadPartGetter>(hairEd).ToLink());
    foreach (var hp in d.HeadParts.Select(h => cache.Resolve<IHeadPartGetter>(h.FormKey)).Where(h => h.Type is HeadPart.TypeEnum.Eyes
        or HeadPart.TypeEnum.Eyebrows or HeadPart.TypeEnum.FacialHair or HeadPart.TypeEnum.Scars
        // with the donor's own hair, its Misc parts too: some list the hairline separately (the Altmer preset's
        // HairLineMaleDarkElf01; without it the noble's slicked hair rendered as a flat cap)
        || (hairEd == null && h.Type is HeadPart.TypeEnum.Hair or HeadPart.TypeEnum.Misc)))
        npc.HeadParts.Add(hp.ToLink());
    // The race's default mouth is a Misc part too. Only vanilla's chargen presets name a Misc part of their own (no NPC
    // does), so whether the engine still adds the default mouth then is unproven: name it explicitly.
    if (npc.HeadParts.Any(h => (mod.HeadParts.TryGetValue(h.FormKey, out var own) ? own.Type : cache.Resolve<IHeadPartGetter>(h.FormKey).Type) == HeadPart.TypeEnum.Misc))
        foreach (var dp in ((female ? race.HeadData?.Female : race.HeadData?.Male)?.HeadParts ?? new List<IHeadPartReferenceGetter>())
            .Select(r => cache.Resolve<IHeadPartGetter>(r.Head.FormKey)).Where(h => h.Type == HeadPart.TypeEnum.Misc))
            if (!npc.HeadParts.Any(h => h.FormKey == dp.FormKey)) npc.HeadParts.Add(dp.ToLink());
    if (hairColour != null) npc.HairColor.SetTo(hairColour); else npc.HairColor.SetTo(d.HairColor.FormKeyNullable);
    recipes.Add(new { editorId = npc.EditorID, clonedFrom = donorEd, race = race.EditorID, hair = hairEd ?? "donor's", hairColour = hairColour?.EditorID ?? "donor's" });
}
// one tint layer on a face, by its mask texture's name in the NPC's race (MaleHeadDirt_03): the race numbers its masks, and two
// races number the same mask apart. Replaces any layer already on that mask.
void TintByMask(Npc npc, bool female, string mask, int r, int g, int b, float strength)
{
    var race = cache.Resolve<IRaceGetter>(npc.Race.FormKey);
    var t = ((female ? race.HeadData?.Female : race.HeadData?.Male)?.TintMasks ?? new List<ITintAssetsGetter>())
        .FirstOrDefault(m => m.Index != null && string.Equals(Path.GetFileNameWithoutExtension(m.FileName ?? ""), mask, StringComparison.OrdinalIgnoreCase))
        ?? throw new Exception($"{npc.EditorID}: {race.EditorID} has no tint mask {mask}");
    npc.TintLayers.RemoveAll(x => x.Index == t.Index);
    npc.TintLayers.Add(new TintLayer { Index = t.Index, Color = System.Drawing.Color.FromArgb(0, r, g, b), InterpolationValue = strength, Preset = -1 });
}
// hair colours from two reference pictures: copper-blonde (braided bun), auburn (twin buns)
var copper = HairColour("AGHairColourCopper", 158, 94, 51);
var auburn = HairColour("AGHairColourAuburn", 115, 43, 20);

// The clerks' hair from KS Hairdos SSE by Kalilies and Stealthic (Nexus SE 6817: free for NPC mods with credit and a link),
// chosen after the remake's styles: Sky275 (two loose braids) for the day clerk, Aftershock (low
// twin buns) for the evening clerk. Under meshes\ and textures\AdventurersGuild\Hair\KS, the meshes' texture paths
// rewritten by retexture_nif.py. Records built the way KS builds them (hair plus its hairline and its "HL" second pass as
// extra parts), from vanilla's records for everything KS leaves at the defaults. The remake's records above stay, unused.
HeadPart KsPart(string templateEd, string newEd, string nif, string tri, string races, params HeadPart[] extras)
{
    var h = ShipHair(templateEd, newEd, $@"KS\{nif}", $@"KS\{tri}", null);
    foreach (var x in extras) h.ExtraParts.Add(x.ToLink());
    h.ValidRaces.SetTo(Ed<IFormListGetter>(races));
    return h;
}
var ksHairline = KsPart("HairLineFemaleNord17", "AGHairLineKSStraightHuman", @"hairline\straightscalpHUMAN.nif", @"hairline\straightscalpHUMAN.tri", "HeadPartsHumansandVampires");
KsPart("HairFemaleNord17", "AGHairClerkTwinBraids", "Sky275.nif", "Sky275.tri", "HeadPartsAllRacesMinusBeast", ksHairline,
    KsPart("HairLineFemaleNord17", "AGHairClerkTwinBraidsHL", "Sky275Hl.nif", "Sky275.tri", "HeadPartsAllRacesMinusBeast"));
KsPart("HairFemaleNord17", "AGHairClerkLowBuns", "Aftershock.nif", "Aftershock.tri", "HeadPartsHumansOrcsandVampires",
    KsPart("HairLineFemaleNord17", "AGHairClerkLowBunsHL", "AftershockHl.nif", "Aftershock.tri", "HeadPartsHumansOrcsandVampires"));

// (dressed as the inns' counter keepers, and not alike: Margot as most of them, Nessa as Hulda)
var clerk = Make("AGHallClerkDay", "Margot Belleau", "ImperialRace", true, "FemaleCommoner", "BarkeepClothes01", "DefaultStayAtEditorLocation", false, "AGHairClerkBraidBun", clean: true);
// colours swapped: the day clerk takes the auburn (it rendered red, the look wanted for her), the
// evening clerk a browner auburn (option C of six rendered); copper is no longer worn
var auburnBrown = HairColour("AGHairColourAuburnBrown", 80, 48, 34);
Clone(clerk, "Muiri", "AGHairClerkTwinBraids", auburn);
// ... but on the KS braids' light texture the auburn came out bright orange in game, not vanilla's red: the closest
// vanilla colour for a red head instead, vanilla's own HairColor06Auburn, the one Aela, Ysolda and Hulda wear. The auburn record stays (its ID reserved), unworn.
clerk.HairColor.SetTo(Ed<IColorRecordGetter>("HairColor06Auburn").FormKey);
// the hall's interior cell (0x908, whatever the hall's plugin is called): merged, the hall's own record; the spike, a copy
var cellCtx = cache.ResolveContext<ICell, ICellGetter>(new FormKey(hall.ModKey, 0x908));
var cell = merge ? mod.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).First(c => c.FormKey == cellCtx.Record.FormKey)
    : cellCtx.GetOrAddAsOverride(mod);
// the hall is all of its interior cells (the basement and the strongroom are cells of their own but still part of the
// guild hall): a check that someone is "in the hall" is one GetInCell per cell,
// ORed (2026-11-03: Nessa's archery in the basement left her with no line at all, so a click did nothing)
var hallCells = hall.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells)
    .Where(c => c.FormKey.ModKey == hall.ModKey && c.Flags.HasFlag(Cell.Flag.IsInteriorCell)).Select(c => c.FormKey).ToList();
if (!hallCells.Contains(cellCtx.Record.FormKey)) throw new Exception("the hall's main cell is not among its interior cells");
Console.WriteLine($"hall cells: {string.Join(", ", hall.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).Where(c => hallCells.Contains(c.FormKey)).Select(c => c.EditorID))}");
// in any of the hall's cells: the subject (no reference) or a named reference; the OR group ends at the last cell, so it
// must be the last of an OR group, never followed by more ORed conditions
Condition[] InHallCells(FormKey? reference = null) => hallCells.Select((k, i) =>
{
    var d = new GetInCellConditionData();
    if (reference is { } r) { d.RunOnType = Condition.RunOnType.Reference; d.Reference.SetTo(r); }
    d.Cell.Link.SetTo(k);
    return (Condition)new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d,
        Flags = i < hallCells.Count - 1 ? Condition.Flag.OR : 0 };
}).ToArray();
// in none of them: one GetInCell == 0 per cell, ANDed
Condition[] OutOfHall(FormKey reference) => hallCells.Select(k =>
{
    var d = new GetInCellConditionData { RunOnType = Condition.RunOnType.Reference };
    d.Reference.SetTo(reference); d.Cell.Link.SetTo(k);
    return (Condition)new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d };
}).ToArray();
ConditionFloat Teammate(FormKey reference, float v, bool or = false)
{
    var d = new GetPlayerTeammateConditionData { RunOnType = Condition.RunOnType.Reference };
    d.Reference.SetTo(reference);
    return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = v, Data = d, Flags = or ? Condition.Flag.OR : 0 };
}
// away from the counter: following the player (the player's teammate, in the hall or out of it), or in none of the hall's
// cells; one group per cell, (teammate OR not in that cell), the groups ANDed
Condition[] Away(FormKey reference) => OutOfHall(reference).SelectMany(o => new Condition[] { Teammate(reference, 1, or: true), o }).ToArray();
// Staff spots come from markers the hall session places and moves with its counters (tools/HallSpike/COORDINATION.md:
// the hall plugin owns where staff stand, this plugin owns who stands there). Until a marker exists, the last spot
// agreed by hand is used, and the build says so.
// the hall's named references, by editor ID; two with one name is the hall build's mistake, and the merge says which
// (2026-10-27: a retired board ref kept the live activator's name, and ToDictionary only said "same key")
Dictionary<string, IPlacedObjectGetter> ByName(ICellGetter c)
{
    var named = c.Persistent.Concat(c.Temporary).OfType<IPlacedObjectGetter>().Where(r => r.EditorID != null).ToList();
    var dup = named.GroupBy(r => r.EditorID!).Where(g => g.Count() > 1)
        .Select(g => $"{g.Key} ({string.Join(", ", g.Select(r => $"0x{r.FormKey.ID:X}"))})").ToList();
    if (dup.Count > 0) throw new Exception($"the hall's cell has references sharing an editor ID: {string.Join("; ", dup)}");
    return named.ToDictionary(r => r.EditorID!, r => r);
}
var hallMarkers = ByName(cellCtx.Record);
Placement Spot(string marker, P3Float fallback)
{
    if (hallMarkers.TryGetValue(marker, out var m) && m.Placement is { } at)
    {
        Console.WriteLine($"spot {marker}: from the hall plugin, {at.Position}");
        return new Placement { Position = at.Position, Rotation = at.Rotation };
    }
    Console.WriteLine($"WARNING spot {marker}: not in the hall plugin yet; using the hand-placed {fallback}");
    return new Placement { Position = fallback, Rotation = new(0, 0, MathF.PI) };
}
cell.Persistent.Add(new PlacedNpc(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallClerkDayRef",
    Base = clerk.ToNullableLink(),
    Placement = Spot("AGHallClerkDayMarker", new(-250, 945, 0)),
});

// the audition: ten more Imperial women for the clerk, and two bearded middle-aged Nord men (the Guild Master's kind, and
// a test of High Poly Head's beard twins). Spawned by hand: player.placeatme <id>.
for (int i = 1; i <= 10; i++)
    Make($"AGHallFaceCandidate{i:00}", $"Candidate {i}", "ImperialRace", true, "FemaleCommoner", "FineClothesOutfit01", "DefaultStayAtCurrentLocationSkipFallout", false);
for (int i = 11; i <= 12; i++)
    Make($"AGHallFaceCandidate{i:00}", $"Candidate {i}", "NordRace", false, "MaleNord", "FineClothesOutfit02", "DefaultStayAtCurrentLocationSkipFallout", true);

// the evening clerk (after the audition so every earlier ID stays put): a young Breton, in the elf twin buns, at the pen's other end
var evening = Make("AGHallClerkEvening", "Nessa", "BretonRace", true, "FemaleYoungEager", "FarmClothesOutfit02", "DefaultStayAtEditorLocation", false, "AGHairClerkTwinBuns", clean: true);
Clone(evening, "Mena", "AGHairClerkLowBuns", auburnBrown);
// (2026-12-20, hands under the guild counter on MGO) both clerks are Breton women from their donors, whose race stands
// them at 0.95: the counter idles are made for 1.0 (vanilla's hands 79..81 over the floor, on the bar kit's 78), so at
// 0.95 the hands sank 1..3 under the counter's 78.1, and MGO's female counter set 2..8. They stand at 1.0, as an
// Imperial or Redguard woman does
foreach (var clerkNpc in new[] { clerk, evening }) clerkNpc.Height = 1f / 0.95f;
cell.Persistent.Add(new PlacedNpc(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallClerkEveningRef",
    Base = evening.ToNullableLink(),
    Placement = Spot("AGHallClerkEveMarker", new(-460, 945, 0)),
});

// The rest of the staff (chosen from the vanilla face galleries): each a clone of a vanilla face with
// that NPC's race, placed where the hall session puts its marker; with no marker yet the NPC exists but is not placed
// (COORDINATION.md: the hall plugin owns where staff stand). Names are the roles until named. IDs from 0x830,
// clear of the hair records from 0x810.
// The waitress's hair, from the tied-back KS styles: Chignon (bun at the crown, short fringe).
// After every other hair record, so their IDs stay put.
KsPart("HairFemaleNord17", "AGHairServerChignon", "Chignon.nif", "Chignon.tri", "HeadPartsAllRacesMinusBeast",
    KsPart("HairLineFemaleNord17", "AGHairServerChignonHL", "ChignonHl.nif", "Chignon.tri", "HeadPartsAllRacesMinusBeast"));
// The Guild Master's hair, moustache and clothes, after the hair records above and clear of the NPCs at 0x830 (0x81E-0x824),
// so no earlier record moves. Haunting 2 from KS Hairdos, built as KS builds it: the hair, its HL second pass, and KS's
// curly male hairline.
var ksMaleHairline = KsPart("HairLineMaleNord01", "AGHairLineKSCurlyHumanMale", @"hairline\scalpHUMAN_MALE.nif", @"hairline\scalpHUMAN_MALE.tri", "HeadPartsHumansandVampires");
KsPart("HairMaleNord01", "AGHairGuildMaster", "Haunting2.nif", "Haunting2.tri", "HeadPartsHumansandVampires",
    KsPart("HairLineMaleNord01", "AGHairGuildMasterHL", "Haunting2Hl.nif", "Haunting2.tri", "HeadPartsHumansandVampires"), ksMaleHairline);
// The moustache: Beards of Power's moustache 13 by Mharlek1 (Nexus SE 42635; asset use with credit, kept out of the public
// source, CREDITS.md) over vanilla's short stubble (HumanBeardShort17), built as Beards of Power builds it: a facial hair
// part with no mesh of its own, the two meshes as extra parts, each with its race, expression and chargen morphs so it
// follows the face's shape. Under meshes\AdventurersGuild\Hair\BoP; the moustache keeps the game's own beard textures.
HeadPart BeardPart(string newEd, string nif, string races, string tri, string chargen, HeadPart.TypeEnum type)
{
    var h = Ed<IHeadPartGetter>("HumanBeard16").Duplicate(Key(hairNext++));
    h.EditorID = newEd;
    h.Type = type;
    h.Model = nif.Length == 0 ? null : new Model { File = nif };
    h.Parts.Clear();
    if (nif.Length > 0)
        foreach (var (t, f) in new[] { (Mutagen.Bethesda.Skyrim.Part.PartTypeEnum.RaceMorph, races), (Mutagen.Bethesda.Skyrim.Part.PartTypeEnum.Tri, tri), (Mutagen.Bethesda.Skyrim.Part.PartTypeEnum.ChargenMorph, chargen) })
            h.Parts.Add(new Mutagen.Bethesda.Skyrim.Part { PartType = t, FileName = f });
    h.ExtraParts.Clear();
    h.Flags &= ~HeadPart.Flag.Playable;
    if (type == HeadPart.TypeEnum.Misc) h.Flags |= HeadPart.Flag.IsExtraPart;
    mod.HeadParts.Add(h);
    return ourHair[newEd] = h;
}
const string vb = @"Actors\Character\Character Assets\Beards\HumanBeardShort17";
const string bop = @"AdventurersGuild\Hair\BoP\new_mustache_13";
var willemMoustache = BeardPart("AGBeardGuildMaster", "", "", "", "", HeadPart.TypeEnum.FacialHair);
willemMoustache.ExtraParts.Add(BeardPart("AGBeardGuildMasterStubble", vb + ".nif", vb + "Races.tri", vb + ".tri", vb + "Chargen.tri", HeadPart.TypeEnum.Misc).ToLink());
willemMoustache.ExtraParts.Add(BeardPart("AGBeardGuildMasterMoustache", bop + ".nif", bop + "_races.tri", bop + ".tri", bop + "_chargen.tri", HeadPart.TypeEnum.Misc).ToLink());
// ... and its twin for High Poly Head's head, named as High Poly Head names its own ("00KLH_" + the editor ID): AG's DLL swaps it
// in when High Poly Head is loaded (Faces.cpp), and the High Poly Head face set is baked on it (facebake). High Poly Head's own
// short stubble (its twin of HumanBeard16, the same mesh's High Poly version, read from its plugin) and Beards of Power's High
// Poly Head version of moustache 13 (the same author's, Nexus SE 42635; under ...\BoP\HPH). Its own IDs, 0x2780 on, so nothing
// moves; the stubble's mesh is High Poly Head's, there only when High Poly Head is, which is the only time the twin is worn.
{
    const string kb = @"KL\High Poly Head\Beards\HumanBeardShort17";
    const string bopH = @"AdventurersGuild\Hair\BoP\HPH\new_mustache_13";
    var keep = hairNext; hairNext = 0x2780;
    var twin = BeardPart("00KLH_AGBeardGuildMaster", "", "", "", "", HeadPart.TypeEnum.FacialHair);
    twin.ExtraParts.Add(BeardPart("00KLH_AGBeardGuildMasterStubble", kb + ".nif", kb + "Races.tri", kb + ".tri", kb + "Chargen.tri", HeadPart.TypeEnum.Misc).ToLink());
    twin.ExtraParts.Add(BeardPart("00KLH_AGBeardGuildMasterMoustache", bopH + ".nif", bopH + "_races.tri", bopH + ".tri", bopH + "_chargen.tri", HeadPart.TypeEnum.Misc).ToLink());
    hairNext = keep;
}
// vanilla's Jarl tunic (ClothesJarl03_var1, the High King's in Sovngarde) and its shoes, without his circlet
var willemOutfit = new Outfit(Key(hairNext++), SkyrimRelease.SkyrimSE) { EditorID = "AGHallGuildMasterOutfit" };
willemOutfit.Items = new() { Ed<IArmorGetter>("ClothesJarl03_var1").ToLink<IOutfitTargetGetter>(), Ed<IArmorGetter>("ClothesJarlShoes03").ToLink<IOutfitTargetGetter>() };
mod.Outfits.Add(willemOutfit);
if (hairNext != 0x825u) throw new Exception($"the Guild Master's look ran to 0x{hairNext:X}: its records belong in 0x81E-0x824, before the NPCs at 0x830");
next = 0x830;
var placed = 2;
Npc Staff(string ed, string name, string donor, bool female, string voice, string outfit, string marker, string? hair = null, ColorRecord? colour = null, (short Preset, System.Drawing.Color Rgb, float Value)? lips = null)
{
    var d = npcsByKey.First(n => n.EditorID == donor);
    var npc = Make(ed, name, cache.Resolve<IRaceGetter>(d.Race.FormKey).EditorID!, female, voice, outfit, "DefaultStayAtEditorLocation", false, clean: true);
    Clone(npc, donor, hair, colour);
    if (lips is var (preset, rgb, value))
    {
        var masks = (female ? cache.Resolve<IRaceGetter>(d.Race.FormKey).HeadData?.Female : cache.Resolve<IRaceGetter>(d.Race.FormKey).HeadData?.Male)?.TintMasks;
        var lip = masks?.FirstOrDefault(t => t.MaskType == TintAssets.TintMaskType.LipColor)?.Index;
        npc.TintLayers.RemoveAll(t => t.Index == lip);
        npc.TintLayers.Add(new TintLayer { Index = lip, Color = rgb, InterpolationValue = value, Preset = preset });
    }
    // the reference's ID is reserved whether or not the marker exists yet, so no NPC's ID depends on which markers the hall
    // has placed (2026-10-27: the residents' markers arriving shifted every later resident's ID by one)
    var refKey = NewKey();
    if (hallMarkers.TryGetValue(marker, out var m) && m.Placement is { } at)
    {
        Console.WriteLine($"spot {marker}: from the hall plugin, {at.Position}");
        cell.Persistent.Add(new PlacedNpc(refKey, SkyrimRelease.SkyrimSE) { EditorID = ed + "Ref", Base = npc.ToNullableLink(), Placement = new Placement { Position = at.Position, Rotation = at.Rotation } });
        placed++;
    }
    else Console.WriteLine($"NOT PLACED {ed}: no {marker} in the hall plugin yet");
    return npc;
}
// voices: the Guild Master's is a placeholder until a voice type of his own exists
{
    var gm = Staff("AGHallGuildMaster", "Willem", "Jod", false, "MaleCommander", "FineClothesOutfit02", "AGHallGuildMasterMarker", "AGHairGuildMaster");
    // his own look on Jod's face: grey, the moustache in place of Jod's beard, the left-cheek gash in place of Jod's scar,
    // the Nord man's Age40 complexion (lined; vanilla's male Age50 detail map is darker than neutral and darkens a face built
    // at run time on vanilla textures), the Jarl's clothes
    var jodsBeard = gm.HeadParts.Where(h => !mod.HeadParts.ContainsKey(h.FormKey) && cache.Resolve<IHeadPartGetter>(h.FormKey).Type is HeadPart.TypeEnum.FacialHair or HeadPart.TypeEnum.Scars).ToList();
    foreach (var h in jodsBeard) gm.HeadParts.Remove(h);
    gm.HeadParts.Add(willemMoustache.ToLink());
    gm.HeadParts.Add(Ed<IHeadPartGetter>("MarksMaleHumanoid03LeftGash").ToLink());
    gm.HairColor.SetTo(Ed<IColorRecordGetter>("HairColor14Grey").FormKey);
    gm.HeadTexture.SetTo(Ed<ITextureSetGetter>("SkinHeadMaleNordComplexion_Age40").FormKey);
    gm.DefaultOutfit.SetTo(willemOutfit.FormKey);
}
Staff("AGHallAssistant", "Merila Andalen", "DLC2RRDreylaAlor", true, "FemaleDarkElf", "FineClothesOutfit01Variant", "AGHallAssistantMarker");
// the barkeeper is Imperial (his donor's race): MaleEvenToned, as vanilla's Imperial innkeeper Corpulus Vinius and the donor
Staff("AGHallBarkeeper", "Cassius Varro", "TG04EECDockmaster", false, "MaleEvenToned", "BarkeepClothes02", "AGHallBarLeanMarker");
// "Old Henriette" to everyone, as vanilla's Nana Ildene; her own name is Henriette (the short name dialogue uses)
// Henriette: Hafjorg's face (ElderRace, vanilla's way for an old woman; Ildene's Breton Age50 face, the oldest a Breton
// gets, looked far too young for her old voice)
Staff("AGHallCook", "Old Henriette", "Hafjorg", true, "FemaleOldKindly", "ChefOutfit", "AGHallCookMarker").ShortName = "Henriette";
Staff("AGHallServer", "Brynja", "IdgrodTheYounger", true, "FemaleSultry", "ClothesTavernWenchOutfit", "AGHallServerMarker", "AGHairServerChignon",
    // Idgrod's dark bluish lips warmed, the rest of her face kept: the Nord women's RedTintLight preset
    lips: (656, System.Drawing.Color.FromArgb(169, 84, 82), 0.38f));

// The resident adventurers (chosen from the face galleries), with the design page's voices. Names are
// their roles until named; placed once the hall session gives each a marker where they live.
Staff("AGHallResidentOrc", "Ghrulek", "Ghorbash", false, "MaleOrc", "ArmorOrcStrongholdNoHelmetOutfit", "AGHallResidentOrcMarker");
{
    var ylva = Staff("AGHallResidentRanger", "Ylva", "Threki", true, "FemaleCommander", "DA05HunterOutfit2", "AGHallResidentRangerMarker");
    // Threki's eye shape (5) set the eyeballs further out past the lids than any other woman in the hall's (bug-eyed on the
    // High Poly Head bake); shape 18 sits them as the others' do, the rest of her face kept (chosen 2026-12-20)
    ylva.FaceParts!.Eyes = 18;
    // a hunter's look (chosen 2026-12-23): teal cheek stripes (vanilla's war paint 03, in the teal of Aela's and Mjoll's paint),
    // trail dirt, and a gash on her left cheek
    TintByMask(ylva, true, "FemaleHeadWarPaint_03", 26, 73, 87, 1.0f);
    TintByMask(ylva, true, "FemaleHeadDirt_01", 86, 49, 18, 0.6f);
    // (in place of Threki's "no gash" part, which has no mesh)
    foreach (var h in ylva.HeadParts.Where(h => !mod.HeadParts.ContainsKey(h.FormKey) && cache.Resolve<IHeadPartGetter>(h.FormKey).Type == HeadPart.TypeEnum.Scars).ToList()) ylva.HeadParts.Remove(h);
    ylva.HeadParts.Add(Ed<IHeadPartGetter>("MarksFemaleHumanoid01LeftGash").ToLink());
}
Staff("AGHallResidentScout", "Zhasim", "Majhad", false, "MaleKhajiit", "ArmorLeatherNoHelmetOutfit", "AGHallResidentScoutMarker");   // (with gauntlets)
{
    // a gruff old veteran of the Legion's wars (chosen 2026-12-23): General Falx Carius's face made old the way vanilla ages its
    // Imperials past sixty (the Elder race: its head, its lined skin), Eorlund Gray-Mane's weathering, grey hair and a full
    // beard, a cheek gash, a heavy build, and a farmer's clothes in retirement
    var marius = Staff("AGHallResidentVeteran", "Marius Crassus", "DLC2GeneralCarius", false, "MaleOldGrumpy", "FarmClothesOutfit03", "AGHallResidentVeteranMarker", "HairMaleElder1");
    // Carius's blind eyes, goatee and scar out; brown eyes, beard 42 and gash 10 in
    foreach (var h in marius.HeadParts.Where(h => !mod.HeadParts.ContainsKey(h.FormKey) && cache.Resolve<IHeadPartGetter>(h.FormKey).Type is HeadPart.TypeEnum.Eyes
        or HeadPart.TypeEnum.FacialHair or HeadPart.TypeEnum.Scars).ToList()) marius.HeadParts.Remove(h);
    foreach (var ed in new[] { "MaleEyesHumanBrown", "HumanBeard42", "MarksMaleHumanoid10RightGashR" }) marius.HeadParts.Add(Ed<IHeadPartGetter>(ed).ToLink());
    // the Elder race: its own tint masks are numbered apart from the Imperial's, so each of Carius's layers moves to the Elder
    // mask of the same texture (the face's default head, MaleHeadElder, comes with the race)
    var impMasks = cache.Resolve<IRaceGetter>(marius.Race.FormKey).HeadData?.Male?.TintMasks ?? throw new Exception("Marius: no Imperial tint masks");
    marius.Race.SetTo(Ed<IRaceGetter>("ElderRace").FormKey);
    var elderMasks = cache.Resolve<IRaceGetter>(marius.Race.FormKey).HeadData?.Male?.TintMasks ?? throw new Exception("Marius: no Elder tint masks");
    string MaskFile(ITintAssetsGetter t) => Path.GetFileNameWithoutExtension(t.FileName ?? "").ToLowerInvariant();
    var elderByFile = elderMasks.Where(t => t.Index != null).ToDictionary(MaskFile, t => t.Index);
    foreach (var layer in marius.TintLayers.ToList())
    {
        var from = impMasks.FirstOrDefault(t => t.Index == layer.Index);
        if (from != null && elderByFile.TryGetValue(MaskFile(from), out var to)) layer.Index = to;
        else marius.TintLayers.Remove(layer);
    }
    marius.HeadTexture.SetTo(Ed<ITextureSetGetter>("SkinHeadMaleOld").FormKey);
    marius.HairColor.SetTo(Ed<IColorRecordGetter>("HairColor14Grey").FormKey);
    marius.Weight = 100;
    // Eorlund's own weathering layers and colours
    TintByMask(marius, false, "MaleHeadDirt_03", 47, 32, 19, 1.0f);
    TintByMask(marius, false, "MaleHead_Cheeks2", 47, 32, 19, 1.0f);
    foreach (var m in new[] { "MaleHeadHuman_Chin", "MaleHeadHuman_Neck", "MaleHead_FrownLines" }) TintByMask(marius, false, m, 80, 9, 1, 0.5f);
}
// (after the veteran, so the earlier IDs stay put) the fifth resident, the arrogant rival: the noble's son with a bought rank who sneers at
// commoners. An Altmer character-creation preset (no one's face in the game), gilded Elven armour, the haughty elf voice.
Staff("AGHallResidentNoble", "Caralion of Cloudrest", "HighElfMalePreset03", false, "MaleElfHaughty", "ArmorElvenGildedNoHelmetOutfit", "AGHallResidentNobleMarker");

// Factions and ownership (the Guild, like Jorrvaskr). Vanilla's Jorrvaskr, measured: CompanionsFaction
// owns the cells and is its people's crime faction (TrackCrime, DoNotReportCrimesAgainstMembers); the Harbinger's rooms
// belong to CompanionsHarbingerFaction; senior members' beds and chests are owned by name, the members' bunks by the faction.
// The hall's factions are the hall plugin's records; their flags and the cells' owners are set there.
Npc Hall(string ed) => mod.Npcs.First(n => n.EditorID == ed);
var hallFolk = new[] { "AGHallClerkDay", "AGHallClerkEvening", "AGHallGuildMaster", "AGHallAssistant", "AGHallBarkeeper", "AGHallCook", "AGHallServer",
    "AGHallResidentOrc", "AGHallResidentRanger", "AGHallResidentScout", "AGHallResidentVeteran", "AGHallResidentNoble" }.Select(Hall).ToList();
IFactionGetter? HallFaction(string ed) => hall.Factions.FirstOrDefault(f => f.EditorID == ed);
var guildFaction = HallFaction("AGHall2GuildFaction") ?? throw new Exception("the hall plugin has no AGHall2GuildFaction");
var gmFaction = HallFaction("AGHall2GuildMasterFaction");
if (gmFaction is null) Console.WriteLine("WARNING AGHall2GuildMasterFaction: not in the hall plugin yet; Willem is not given his quarters' faction");
void Join(Npc n, FormKey f, int rank = 0) => n.Factions.Add(new RankPlacement { Faction = f.ToLink<IFactionGetter>(), Rank = (sbyte)rank });
// A creature copied from vanilla keeps creature factions only. Dawnguard's armored trolls also carry DLC1HunterFaction,
// which is allied to itself and which the player joins with the Dawnguard: such a player was the troll's friend, and it
// never fought. Any other faction on a copy stops the build, so a new base is looked at before it ships.
void CreatureFactionsOnly(Npc n)
{
    var hunter = Ed<IFactionGetter>("DLC1HunterFaction").FormKey;
    n.Factions.RemoveAll(f => f.Faction.FormKey == hunter);
    var allowed = new[] { "CreatureFaction", "TrollFaction", "HagravenFaction", "MammothFaction", "DwarvenAutomatonFaction", "DragonFaction" }
        .Select(e => Ed<IFactionGetter>(e).FormKey).ToHashSet();
    var other = n.Factions.Where(f => !allowed.Contains(f.Faction.FormKey)).Select(f => f.Faction.FormKey.ToString()).ToList();
    if (other.Count > 0) throw new Exception($"{n.EditorID}: a creature copy keeps a faction outside the creature list: {string.Join(", ", other)}");
}
foreach (var n in hallFolk)
{
    Join(n, guildFaction.FormKey);
    n.CrimeFaction.SetTo(guildFaction.FormKey);
    // the staff are civilians who flee; the fighters (below) stand
    n.AIData.Aggression = Aggression.Unaggressive; n.AIData.Confidence = Confidence.Cowardly;
    n.AIData.Responsibility = Responsibility.NoCrime; n.AIData.Assistance = Assistance.HelpsAllies;
}
if (gmFaction is not null) Join(Hall("AGHallGuildMaster"), gmFaction.FormKey);
// Willem and his assistant Merila each carry the Guild Hall Key (the hall's KEYM: the upstairs display case, locked at
// Expert, and the strongroom, at Adept). An inventory item, as vanilla's keyholders carry theirs,
// so it can be pickpocketed or looted.
var hallKey = hall.Keys.FirstOrDefault(k => k.EditorID == "AGHall2DisplayCaseKey");
if (hallKey is null) Console.WriteLine("WARNING AGHall2DisplayCaseKey: not in the hall plugin yet; Willem and Merila carry no Guild Hall Key");
else
    foreach (var ed in new[] { "AGHallGuildMaster", "AGHallAssistant" })
    {
        var n = Hall(ed);
        n.Items ??= new();
        n.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = hallKey.ToLink<IItemGetter>(), Count = 1 } });
    }
// (the Back Office Key is gone: the counter's back office door is unlocked, after Uthgerd walked
// through it locked; the hall's commit 94f1d4a removed the record)
// the weapon Willem's practice uses (schedules.json's train): vanilla's practice package draws the trainee's
// own weapon, so he carries a steel sword. An archer is handed her bow by the practice itself (Make1's archery: the
// bow is for practice only, so Nessa's never shows at the counter).
var willem = Hall("AGHallGuildMaster");
willem.Items ??= new();
willem.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = Ed<IWeaponGetter>("SteelSword").ToLink<IItemGetter>(), Count = 1 } });
// Willem and both clerks essential (the counter must keep working), everyone else protected (Make's default)
foreach (var ed in new[] { "AGHallGuildMaster", "AGHallClerkDay", "AGHallClerkEvening" })
{
    var n = Hall(ed);
    n.Configuration.Flags = (n.Configuration.Flags & ~NpcConfiguration.Flag.Protected) | NpcConfiguration.Flag.Essential;
}
// fighters: the residents, the Guild Master and the old sergeant; Caralion has the training and not the nerve
foreach (var (ed, cls, brave) in new[] { ("AGHallGuildMaster", "CombatWarrior1H", true), ("AGHallResidentOrc", "CombatWarrior2H", true),
    ("AGHallResidentRanger", "CombatRanger", true), ("AGHallResidentScout", "CombatScout", true), ("AGHallResidentVeteran", "CombatWarrior1H", true),
    ("AGHallResidentNoble", "CombatSpellsword", false) })
{
    var n = Hall(ed);
    n.Class.SetTo(Ed<IClassGetter>(cls).FormKey);
    if (brave) { n.AIData.Confidence = Confidence.Brave; n.AIData.Assistance = Assistance.HelpsFriendsAndAllies; }
}
// The followers' weapons (added after Zhasim was recruited bare-handed: their outfits are armour
// only). Ghrulek an Orcish Battleaxe (his stronghold's make, his bio's axe); Ylva an Elven bow, arrows and a steel dagger
// (a B-rank's bow), and a hunter's supplies (potions, food and the like); Zhasim two steel
// daggers, with vanilla's Thieves Guild combat style (csTGStandard), one that allows dual wielding, or he would fight
// with one. Caralion an Elven sword and, below, two spells, as vanilla's spellswords fight. Their helmets are not here:
// AGHallFollowerTIF puts one on when they are recruited and takes it off when dismissed (bareheaded in the hall, as the
// outfits and Ghrulek's bio have it). Items on their records only: no record of their own, so no ID moves.
foreach (var (ed, gear) in new[] {
    ("AGHallResidentOrc", new[] { ("OrcishBattleaxe", 1) }),
    ("AGHallResidentRanger", new[] { ("ElvenBow", 1), ("ElvenArrow", 30), ("SteelDagger", 1),
        ("RestoreHealth02", 3), ("RestoreStamina02", 2), ("CureDisease", 1), ("FoodVenisonCooked", 2), ("FoodRabbitCooked", 2), ("FoodApple", 2) }),
    ("AGHallResidentScout", new[] { ("SteelDagger", 2) }),
    ("AGHallResidentNoble", new[] { ("ElvenSword", 1) }) })
{
    var n = Hall(ed);
    n.Items ??= new();
    foreach (var (item, count) in gear)
        n.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = Ed<IItemGetter>(item).ToLink<IItemGetter>(), Count = count } });
}
Hall("AGHallResidentScout").CombatStyle.SetTo(Ed<ICombatStyleGetter>("csTGStandard").FormKey);
{   // Caralion's spells: an apprentice's destruction and healing, the NPC (left-hand) versions vanilla's spellswords carry
    var caralion = Hall("AGHallResidentNoble");
    caralion.ActorEffect ??= new();
    foreach (var sp in new[] { "FireboltLeftHand", "FastHealingLeftHand" })
        caralion.ActorEffect.Add(Ed<ISpellGetter>(sp).ToLink<ISpellRecordGetter>());
}
// The tavern: Cassius and Brynja sell food and drink as servers, as Saadia does at the Bannered Mare (JobMerchantFaction -1,
// JobInnServer 0 and the inn's services faction, a vendor faction with a merchant chest and the innkeeper's list). Cassius
// is also an innkeeper (JobInnkeeperFaction, below with his bar).
var merchantChest = (Container)Ed<IContainerGetter>("MerchantWhiterunBannerdMareChest").Duplicate(NewKey());
merchantChest.EditorID = "AGHallMerchantChest";
mod.Containers.Add(merchantChest);
var merchantChestRef = new PlacedObject(NewKey(), SkyrimRelease.SkyrimSE)
{
    // out of sight under the hall's floor, as merchant chests are kept out of reach
    EditorID = "AGHallMerchantChestRef", Base = merchantChest.ToNullableLink(),
    Placement = new Placement { Position = new P3Float(0, 0, -2000), Rotation = new P3Float(0, 0, 0) },
};
cell.Persistent.Add(merchantChestRef);
var services = new Faction(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallServicesFaction", Name = "Guild Hall Services",
    Flags = Faction.FactionFlag.Vendor | Faction.FactionFlag.CanBeOwner | Faction.FactionFlag.HiddenFromPC,
    MerchantContainer = merchantChestRef.ToNullableLink(),
    VendorBuySellList = Ed<IFormListGetter>("VendorItemsInnkeeper").ToNullableLink(),
    // open through her shift on the tavern floor, 10 to midnight (schedules.json); her meals and free time are off the floor,
    // in the common room. Cassius has his own, below
    VendorValues = new VendorValues { StartHour = 10, EndHour = 24 },
    // the shop is the whole hall, as the Bannered Mare's services are: every vanilla vendor faction names a location, and
    // without one the engine never counts its vendor as offering services (no "What have you got for sale?")
    VendorLocation = new LocationTargetRadius { Target = new LocationCell { Link = new FormLink<ICellGetter>(cellCtx.Record.FormKey) } },
};
mod.Factions.Add(services);
foreach (var ed in new[] { "AGHallBarkeeper", "AGHallServer" })
{
    var n = Hall(ed);
    Join(n, Ed<IFactionGetter>("JobMerchantFaction").FormKey, -1);
    Join(n, Ed<IFactionGetter>("JobInnServer").FormKey);
    Join(n, services.FormKey);
}
// Followers: the three good-natured residents who still take contracts. Vanilla's "Follow me. I need your help." asks for
// PotentialFollowerFaction, a relationship rank of 1 or more with the player and a follower voice (MaleOrc, FemaleCommander
// and MaleKhajiit all are); the relationship is a record, as custom followers do it. Marius is retired; Caralion is not nice.
var player = new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x7);
foreach (var ed in new[] { "AGHallResidentOrc", "AGHallResidentRanger", "AGHallResidentScout" })
{
    var n = Hall(ed);
    Join(n, Ed<IFactionGetter>("PotentialFollowerFaction").FormKey);
    Join(n, Ed<IFactionGetter>("CurrentFollowerFaction").FormKey, -1);
    mod.Relationships.Add(new Relationship(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = ed + "PlayerRel", Parent = n.FormKey.ToLink<INpcGetter>(), Child = player.ToLink<INpcGetter>(), Rank = Relationship.RankType.Friend,
    });
}
// Marriageable (Margot, Nessa, Brynja and Ylva; plans/vanilla-follower-marriage-lines.md):
// vanilla's marriage lines ask for PotentialMarriageFaction, the NPC's marriage voice list (the DLL joins theirs) and, to
// propose, a relationship rank of 1 or more. Ylva has hers as a follower; Margot, Nessa and Brynja reach it later, each by
// a quest or favor of her own. No record of its own, so no ID moves.
foreach (var ed in new[] { "AGHallClerkDay", "AGHallClerkEvening", "AGHallServer", "AGHallResidentRanger" })
    Join(Hall(ed), Ed<IFactionGetter>("PotentialMarriageFaction").FormKey);
// Room 5, the hall's best room: its own faction rather than Caralion by name (so the player can
// take it over from him), as the Guild Master's quarters are the Guild Master faction's. Caralion is its one member;
// handing the room over later (a quest, or a high enough rank and something "unfortunate" happening to him: undecided)
// is adding the player to it. After every other record, so no earlier ID moves.
var room5 = new Faction(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallRoom5Faction", Name = "Guild Hall's Best Room", Flags = Faction.FactionFlag.CanBeOwner | Faction.FactionFlag.HiddenFromPC,
};
mod.Factions.Add(room5);
Join(Hall("AGHallResidentNoble"), room5.FormKey);
// Beds and their chests, owned by name; the hall session names them (AGHallBed*, AGHallBunk*, AGHallChest*) and owns the
// rest. An override of a hall reference, refreshed from the deployed hall on every build, as the cell header is.
// the named beds and chests of every hall cell (2026-11-06: Henriette's AGHallBedRoom6 and chest stand in the basement, and a
// main-cell-only lookup left them unowned); a name in two cells stops the build, as a name twice in one cell does
var hallRefs = ByName(cellCtx.Record);
foreach (var c in hall.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells)
             .Where(c => hallCells.Contains(c.FormKey) && c.FormKey != cellCtx.Record.FormKey))
    foreach (var (name, r) in ByName(c))
        if (!hallRefs.TryAdd(name, r))
            throw new Exception($"the hall's cells share an editor ID: {name} (0x{hallRefs[name].FormKey.ID:X}, 0x{r.FormKey.ID:X})");
// (Willem's bed and furniture are the Guild Master faction's, set by the hall, so that a player who
// one day becomes Guild Master inherits them, as a new Harbinger inherits Kodlak's)
var beds = new List<(string Bed, string Owner)> {
    ("Bunk1", "AGHallResidentOrc"), ("Bunk2", "AGHallResidentRanger"), ("Bunk3", "AGHallResidentScout"), ("Bunk4", "AGHallResidentVeteran"),
    ("Bunk5", "AGHallBarkeeper") };
// the staff rooms: the clerks share the room the hall session gives two beds (its second bed named ...b); the others one
// each, in room order: Merila, Henriette, Brynja
var clerksRoom = new[] { "3", "4", "6", "7" }.FirstOrDefault(r => hallRefs.ContainsKey($"AGHallBedRoom{r}b"));
if (clerksRoom is not null)
{
    beds.Add(($"BedRoom{clerksRoom}", "AGHallClerkDay"));
    beds.Add(($"BedRoom{clerksRoom}b", "AGHallClerkEvening"));
    foreach (var (room, ed) in new[] { "3", "4", "6", "7" }.Where(r => r != clerksRoom).Zip(new[] { "AGHallAssistant", "AGHallCook", "AGHallServer" }))
        beds.Add(($"BedRoom{room}", ed));
}
else Console.WriteLine("WARNING staff beds: no staff room has a second bed (AGHallBedRoom<n>b) yet; staff rooms not assigned");
void Own(FormKey at, FormKey owner)
{
    // (2026-11-06) any of the hall's cells: Henriette's room, its bed and chest are in the basement
    var o = merge ? mod.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).Where(c => hallCells.Contains(c.FormKey))
            .SelectMany(c => c.Persistent.Concat(c.Temporary)).OfType<PlacedObject>().First(x => x.FormKey == at)
        : (PlacedObject)cache.ResolveContext<IPlacedObject, IPlacedObjectGetter>(at).GetOrAddAsOverride(mod);
    o.Owner.SetTo(owner);
}
var owned = 0;
foreach (var (bed, owner) in beds)
    foreach (var name in new[] { "AGHall" + bed, "AGHallChest" + bed.Replace("Bed", "") })
    {
        if (!hallRefs.TryGetValue(name, out var r)) { Console.WriteLine($"WARNING {name}: not in the hall plugin yet; not owned"); continue; }
        Own(r.FormKey, Hall(owner).FormKey);
        owned++;
    }
foreach (var name in new[] { "AGHallBedRoom5", "AGHallChestRoom5" })
{
    if (!hallRefs.TryGetValue(name, out var r)) { Console.WriteLine($"WARNING {name}: not in the hall plugin yet; not owned"); continue; }
    Own(r.FormKey, room5.FormKey);
    owned++;
}
// the player's own bunk (only the first bed, by the windows as you walk in, with a safe storage chest): bunk 6, inside the attic door by the dormer, and its chest (AGHall2Chest, which
// never respawns), owned by vanilla's PlayerFaction as a bought home is; bunks 7 and 8 stay the guild's, for members
foreach (var name in new[] { "AGHallBunk6", "AGHallChestBunk6" })
{
    if (!hallRefs.TryGetValue(name, out var r)) { Console.WriteLine($"WARNING {name}: not in the hall plugin yet; not owned"); continue; }
    Own(r.FormKey, Ed<IFactionGetter>("PlayerFaction").FormKey);
    owned++;
}
// the bedroom doors close only when their sleeper goes to bed (the back office door still closes behind everyone, the guild master's suite door
// and the attic's are left as they are left). AGHallBedroomDoor on each, its Sleeper the one bed behind it: the rooms as
// groupOwner names them below (plan D), Caralion's room 5, Willem's bedroom. A door the hall no longer has stops the build.
foreach (var (door, sleeper) in new[] { ("AGHall2Room3Door", "AGHallClerkEvening"), ("AGHall2Room4Door", "AGHallClerkDay"), ("AGHall2Room5Door", "AGHallResidentNoble"),
                                        ("AGHall2Room6Door", "AGHallAssistant"), ("AGHall2Room7Door", "AGHallServer"), ("AGHall2GMBedroomDoor", "AGHallGuildMaster") })
{
    if (!hallRefs.TryGetValue(door, out var dr)) throw new Exception($"bedroom doors: no door named {door} in the hall");
    var o = merge ? mod.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).Where(c => hallCells.Contains(c.FormKey))
            .SelectMany(c => c.Persistent.Concat(c.Temporary)).OfType<PlacedObject>().First(x => x.FormKey == dr.FormKey)
        : (PlacedObject)cache.ResolveContext<IPlacedObject, IPlacedObjectGetter>(dr.FormKey).GetOrAddAsOverride(mod);
    var who = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == sleeper + "Ref").FormKey;
    o.VirtualMachineAdapter = new VirtualMachineAdapter { Scripts = { new ScriptEntry { Name = "AGHallBedroomDoor", Properties = {
        new ScriptObjectProperty { Name = "Sleeper", Object = new FormLink<ISkyrimMajorRecordGetter>(who), Flags = ScriptProperty.Flag.Edited } } } } };
}
// Caralion's armor: his family's ebony plate, "Cuirass of Cloudrest" and the rest, each with one
// of vanilla's Eminent (04) enchantments, a mixed set. It waits in his chest in room 5 (Expert, his key
// on him) and he wears it only in his quest's ambush (AGHallCaralionQuestScript.Ambush moves whatever is still in the
// chest onto him); spared, he leaves with it; killed, it is on his body; dead before his quest, it is still in the chest
// when the player buys the room (AG_TIF_HallRoom5Buy unlocks it; the room's faction owns it, so nothing is stolen).
// Own IDs (0x1E00 here, 0x9600 merged), so no other record's ID moves. The chest gets a container of its own holding the
// set, and turns persistent: the quest reaches it from Riverwood, with the hall's cells unloaded.
var cloudrest = new List<Armor>();
Key? cloudrestKey = null;
InIds(0x1E00u, 0x1E10u, "Caralion's armor", () =>
{
    var noDisenchant = Ed<IKeywordGetter>("MagicDisallowEnchanting").FormKey;
    foreach (var (piece, baseEd, ench) in new[] {
        ("Cuirass", "ArmorEbonyCuirass", "EnchArmorFortifyHealth04"), ("Gauntlets", "ArmorEbonyGauntlets", "EnchArmorFortifyOneHanded04"),
        ("Boots", "ArmorEbonyBoots", "EnchArmorResistMagic04"), ("Helmet", "ArmorEbonyHelmet", "EnchArmorFortifyDestruction04") })
    {
        var src = Ed<IArmorGetter>(baseEd);
        var a = (Armor)src.Duplicate(NewKey());
        a.EditorID = $"AGHallCloudrest{piece}"; a.Name = $"{piece} of Cloudrest";
        a.ObjectEffect.SetTo(Ed<IEffectRecordGetter>(ench).FormKey);
        a.TemplateArmor.SetTo(src.FormKey);   // as vanilla's enchanted variants: tempered and crafted as their base
        a.Keywords ??= new();
        if (!a.Keywords.Any(k => k.FormKey == noDisenchant)) a.Keywords.Add(noDisenchant);   // a unique: not to be learned, as vanilla's artifacts
        mod.Armors.Add(a);
        cloudrest.Add(a);
    }
    var key = (Key)Ed<IKeyGetter>("RiftenSnowShodHouseKey").Duplicate(NewKey());
    key.EditorID = "AGHallCaralionChestKey"; key.Name = "Caralion's Chest Key"; key.VirtualMachineAdapter = null;
    mod.Keys.Add(key);
    cloudrestKey = key;
    if (!hallRefs.TryGetValue("AGHallChestRoom5", out var chestRef)) { Console.WriteLine("WARNING AGHallChestRoom5: not in the hall plugin yet; Caralion's armor has no chest"); return 0; }
    var box = (Container)cache.Resolve<IContainerGetter>(chestRef.Base.FormKey).Duplicate(NewKey());
    box.EditorID = "AGHallCaralionChest";
    box.Items = new(cloudrest.Select(a => new ContainerEntry { Item = new ContainerItem { Item = a.ToLink<IItemGetter>(), Count = 1 } }));
    mod.Containers.Add(box);
    if (!merge) { Console.WriteLine("WARNING Caralion's chest: only the merged build makes it persistent; the spike plugin leaves room 5's chest as it is"); return 0; }
    var hallCellsOf = mod.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).Where(c => hallCells.Contains(c.FormKey));
    var (home, o) = hallCellsOf.SelectMany(c => c.Persistent.Concat(c.Temporary).OfType<PlacedObject>().Select(x => (c, x))).First(t => t.x.FormKey == chestRef.FormKey);
    o.Base.SetTo(box.FormKey);
    o.Lock = new LockData { Level = LockLevel.Expert };
    o.Lock.Key.SetTo(key.FormKey);
    if (home.Temporary.Remove(o)) { o.MajorRecordFlagsRaw |= 0x400; home.Persistent.Add(o); }
    return 0;
});
if (cloudrestKey is not null)
{
    var c_ = Hall("AGHallResidentNoble");
    c_.Items ??= new();
    c_.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = cloudrestKey.ToLink<IItemGetter>(), Count = 1 } });
}
// Everything else that is someone's (a member takes the guild's clutter freely, but not from the
// staff's and residents' rooms, the tavern's stock or the kitchen). The hall's build lists which of its pieces stand
// where, in hall-owners.json beside its plugin ({"groups": {"room3": ["0x0009A1", ...], "bunk1": [...], "tavern": [...],
// "kitchen": [...]}}, local IDs in the hall's plugin); who owns each group is ours to say. The wall weapons, display
// cases, counter coin and Willem's quarters are the Guild Master faction's, set by the hall itself.
var groupOwner = new Dictionary<string, FormKey> { ["room5"] = room5.FormKey,   // (no "kitchen": kitchen clutter is free to take)
    ["tavern"] = services.FormKey, ["bunk1"] = Hall("AGHallResidentOrc").FormKey, ["bunk2"] = Hall("AGHallResidentRanger").FormKey,
    ["bunk3"] = Hall("AGHallResidentScout").FormKey, ["bunk4"] = Hall("AGHallResidentVeteran").FormKey, ["bunk5"] = Hall("AGHallBarkeeper").FormKey,
    ["henriette"] = Hall("AGHallCook").FormKey };   // her basement room, the hall's "henriette" group
// a staff room's clutter: whoever sleeps in that room. hall-owners.json groups pieces by the room they stand in, and since
// plan D (2026-11-06) the bed names no longer match the rooms: the clerks next door to each other
// (Nessa room 3 with Room3b, Margot room 4 with AGHallBedRoom3), Merila room 6 (AGHallBedRoom4), Henriette's AGHallBedRoom6
// in the basement. So the rooms are named here, not read off the beds.
foreach (var (room, ed) in new[] { ("room3", "AGHallClerkEvening"), ("room4", "AGHallClerkDay"), ("room6", "AGHallAssistant"), ("room7", "AGHallServer") })
    groupOwner[room] = Hall(ed).FormKey;
var ownersPath = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(hallPath))!, "hall-owners.json");
var grouped = 0;
if (File.Exists(ownersPath))
{
    var groups = JsonDocument.Parse(File.ReadAllText(ownersPath)).RootElement.GetProperty("groups");
    // every cell of the hall (main, basement, strongroom): a group may stand in any of them (Henriette's, the basement)
    var inCell = hall.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).Where(c => hallCells.Contains(c.FormKey))
        .SelectMany(c => c.Persistent.Concat(c.Temporary)).Select(r => r.FormKey.ID).ToHashSet();
    foreach (var g in groups.EnumerateObject())
    {
        if (!groupOwner.TryGetValue(g.Name, out var owner)) { Console.WriteLine($"WARNING hall-owners.json: no owner for group {g.Name} (left the guild's)"); continue; }
        foreach (var id in g.Value.EnumerateArray().Select(v => Convert.ToUInt32(v.GetString()!, 16)))
        {
            if (!inCell.Contains(id)) throw new Exception($"hall-owners.json: {g.Name} lists 0x{id:X}, not a reference in any of the hall's cells");
            Own(new FormKey(hall.ModKey, id), owner);
            grouped++;
        }
    }
}
else Console.WriteLine("WARNING hall-owners.json: not beside the hall's plugin yet; the rooms' clutter stays the guild's");
Console.WriteLine($"ownership: {hallFolk.Count} in the guild, {owned} beds and chests owned by name, {grouped} pieces by room, clerks' room {clerksRoom ?? "(none yet)"}");

Directory.CreateDirectory(outDir);
var outPath = mergeOut ?? Path.Combine(outDir, "AGNpcSpike.esp");
// merged, the file keeps the hall's name: it is the hall's plugin, its ModKey and every master reference unchanged
if (merge && !string.Equals(Path.GetFileName(outPath), hall.ModKey.FileName, StringComparison.OrdinalIgnoreCase))
    throw new Exception($"merge: write to a file named {hall.ModKey.FileName}, not {Path.GetFileName(outPath)}");
// The clerks keep the hall's Guild counter (their lines: clerk_dialogue.json).
// AG's own "I have guild business." as a topic of our own, in our own start-game quest: each clerk's reply opens the
// counter through AG's fragment (AG_TIF_GuildBusiness: AG_Native.ActionOpenCounter, which gives a hall clerk the hall's
// view; its ShowBarterMenu name is what lets SkyrimNet offer the line as an action). As AG's business topic does: one
// RANDOM group of lines per clerk, each line with its full conditions (registered, the player's rank); while AG's
// representative lines are switched off (MCM > Audio, AG_RepLinesGlobal 0) a twin borrows the game's "Of course."
// (Skyrim.esm 0x0DBA22). Our clerks, our cell: GetIsID and GetInCell on our own records.
var agEsp = ModKey.FromFileName("AdventurersGuild.esp");
var gRank = new FormKey(agEsp, 0x800);       // AG_PlayerRankGlobal: 0..5 = E..S, -1 not registered
var gRegistered = new FormKey(agEsp, 0x801); // AG_RegisteredGlobal
var gRepLines = new FormKey(agEsp, 0xC8A);   // AG_RepLinesGlobal
var gSite = new FormKey(agEsp, 0x80E);       // AG_GuildHallSiteGlobal: the installed hall's site, 1 Riverwood, 2 Solitude (the DLL sets it each load)
ConditionFloat AtSite(int site, bool at = true) => GlobalIs(gSite, at ? CompareOperator.EqualTo : CompareOperator.NotEqualTo, site);
ConditionFloat GlobalIs(FormKey g, CompareOperator op, float v)
{
    var d = new GetGlobalValueConditionData();
    d.Global.Link.SetTo(g);
    return new ConditionFloat { CompareOperator = op, ComparisonValue = v, Data = d };
}
var clerkDlg = JsonDocument.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "..", "..", "..", "..", "clerk_dialogue.json"))).RootElement;
var clerkQuest = new Quest(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallClerkDialogue", Name = "Guild Hall", Flags = Quest.Flag.StartGameEnabled, Priority = 50,
};
mod.Quests.Add(clerkQuest);
var clerkBranch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallClerkBranchBusiness", Quest = clerkQuest.ToLink<IQuestGetter>(),
    Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel,
};
mod.DialogBranches.Add(clerkBranch);
var clerkTopic = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallClerkTopicBusiness", Name = clerkDlg.GetProperty("prompt").GetString(), Priority = 50,
    Branch = clerkBranch.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
    Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom,
    SubtypeName = new RecordType("CUST"),   // as AG's EspGen: Mutagen writes 0 unless set, and every working topic has CUST
};
clerkBranch.StartingTopic.SetTo(clerkTopic.FormKey);
DialogResponsesAdapter OpensCounter() => new()
{
    ScriptFragments = new ScriptFragments
    {
        FileName = "AG_TIF_GuildBusiness",
        OnEnd = new ScriptFragment { ScriptName = "AG_TIF_GuildBusiness", FragmentName = "Fragment_0" },
    },
};
var twins = new List<DialogResponses>();
var lines = new List<DialogResponses>();
var clerkLines = new List<(string Key, string Clerk, uint Id, string Text)>();   // for the voice files and translations
foreach (var c in clerkDlg.GetProperty("clerks").EnumerateObject())
{
    var clerkNpc = Hall(c.Name);
    Condition[] Who()
    {
        var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(clerkNpc.FormKey);
        return new Condition[] { new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId },
            GlobalIs(gRegistered, CompareOperator.EqualTo, 1) }.Concat(InHallCells()).ToArray();
    }
    var twin = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = $"AGHallInfo_{c.Name}_business_short", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye },
        ResponseData = new FormLinkNullable<IDialogResponsesGetter>(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x0DBA22)),
        VirtualMachineAdapter = OpensCounter(),
    };
    twin.Conditions.Add(GlobalIs(gRepLines, CompareOperator.EqualTo, 0));
    twin.Conditions.AddRange(Who());
    twins.Add(twin);
    // These are also the clerk's greeting when the player clicks on her (her Hello, built in its
    // own topic further down, AGHallClerkTopicHello); "I have guild business." has short replies of its own, which open
    // the counter. Created here, in the same order as before, so each keeps its ID and its voice file.
    DialogResponses Line(string key, string text, IEnumerable<Condition> extra)
    {
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallInfo_{c.Name}_{key}",
            Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Random },
        };
        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        info.Conditions.Add(GlobalIs(gRepLines, CompareOperator.EqualTo, 1));   // first, ANDed with all after it
        info.Conditions.AddRange(Who());
        info.Conditions.AddRange(extra);
        lines.Add(info);
        clerkLines.Add(($"{c.Name}:{key}", c.Name, info.FormKey.ID, text));
        return info;
    }
    var byRank = c.Value.GetProperty("byRank");
    const string ranks = "EDCBAS";
    var plain = byRank.EnumerateObject().Select(r => (Condition)GlobalIs(gRank, CompareOperator.NotEqualTo, ranks.IndexOf(r.Name))).ToList();
    foreach (var r in byRank.EnumerateObject())
        Line($"business_{r.Name}", r.Value.GetString()!, new Condition[] { GlobalIs(gRank, CompareOperator.EqualTo, ranks.IndexOf(r.Name)) });
    var n = 0;
    foreach (var x in c.Value.GetProperty("extra").EnumerateArray()) Line($"business_x{++n}", x.GetString()!, Array.Empty<Condition>());
    Line("business", c.Value.GetProperty("business").GetString()!, plain).Flags!.Flags |= DialogResponses.Flag.RandomEnd;   // the next clerk's lines are their own group
}
// the business topic: the twins first (the first reply whose conditions pass is said); the clerks' short replies follow
// them, built in the clerks' own ID block below
for (var i = 0; i < twins.Count; i++)
{
    if (i > 0) twins[i].PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(twins[i - 1].FormKey);
    clerkTopic.Responses.Add(twins[i]);
}
mod.DialogTopics.Add(clerkTopic);
const string clerkHelloEd = "AGHallClerkTopicHello";   // its first 15 letters are the business topic's: the voice files keep their names
var npcsDir = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "..", "..", "..", ".."));
Directory.CreateDirectory(Path.Combine(npcsDir, "build"));
File.WriteAllText(Path.Combine(npcsDir, "build", "clerk_lines.json"), JsonSerializer.Serialize(clerkLines.Select(l => new { key = l.Key, npc = l.Clerk,
    voice = cache.Resolve<IVoiceTypeGetter>(Hall(l.Clerk).Voice.FormKey).EditorID, info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = clerkHelloEd, text = l.Text }),
    new JsonSerializerOptions { WriteIndented = true }));
Console.WriteLine($"clerks: {lines.Count} greetings and {twins.Count} twins");
// A recorded line's voice file is named after its INFO ID. If a record added mid-build moved the IDs (2026-10-28: a
// faction did, by one), every take would play under the wrong line: stop the build rather than ship that.
CheckTakes(clerkLines.Select(l => (l.Key, l.Id)));
void CheckTakes(IEnumerable<(string Key, uint Id)> built)
{
    var takesPath = Path.Combine(AppContext.BaseDirectory, "..", "..", "..", "..", "..", "..", "hall-private", "npcs", "elevenlabs", "takes.json");
    if (!File.Exists(takesPath)) return;
    var ids = built.ToDictionary(l => l.Key, l => l.Id);
    foreach (var t in JsonDocument.Parse(File.ReadAllText(takesPath)).RootElement.EnumerateObject())
    {
        var key = t.Value.GetProperty("key").GetString()!;
        var m = System.Text.RegularExpressions.Regex.Match(t.Name, "_([0-9a-fA-F]{8})_\\d+$");
        if (!m.Success || !ids.TryGetValue(key, out var id)) continue;
        var was = Convert.ToUInt32(m.Groups[1].Value, 16);
        var now = id >= 0x8000 ? id : idBase + id;   // the merged plugin's ID, which the voice files are named after
        if (was != now)
            throw new Exception($"{key}: its recorded voice file is for line 0x{was:X8} but the line is now 0x{now:X8}: a record added before it moved the IDs. Add new records after the routines, in their own ID block.");
    }
}

// The bar's own shop (Cassius sells drinks, food and some limited supplies; Brynja food and drink): Cassius leaves the shared services faction (Brynja's alone now: the innkeeper's food and
// drink, 10-24) for a vendor faction of his own, as vanilla gives each inn its services faction: the innkeeper's food and
// drink plus a few adventurer's supplies (torches, lockpicks, minor healing potions), 12-24, his shift. After every other
// record, so no earlier ID moves.
var barChest = (Container)Ed<IContainerGetter>("MerchantWhiterunBannerdMareChest").Duplicate(NewKey());
barChest.EditorID = "AGHallBarChest";
barChest.Items ??= new();
foreach (var (item, count) in new[] { (new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x01D4EC), 10),   // Torch01
                                      (new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x00000A), 10),   // Lockpick
                                      (new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x03EADD), 5) })  // RestoreHealth01
    barChest.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = new FormLink<IItemGetter>(item), Count = count } });
mod.Containers.Add(barChest);
var barChestRef = new PlacedObject(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallBarChestRef", Base = barChest.ToNullableLink(),
    Placement = new Placement { Position = new P3Float(0, 0, -2050), Rotation = new P3Float(0, 0, 0) },
};
cell.Persistent.Add(barChestRef);
var barShop = new Faction(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallBarFaction", Name = "Guild Hall Bar",
    Flags = Faction.FactionFlag.Vendor | Faction.FactionFlag.CanBeOwner | Faction.FactionFlag.HiddenFromPC,
    MerchantContainer = barChestRef.ToNullableLink(),
    VendorBuySellList = Ed<IFormListGetter>("VendorItemsInnkeeper").ToNullableLink(),
    // the bar runs to 2 AM, and vendor hours cannot cross midnight (no vanilla vendor's do): open at all hours, selling
    // only within 350 of the bar, as Eorlund's and Fralia's services sell only near their stalls (a reference and a
    // radius); his schedule keeps him there 12-2
    VendorValues = new VendorValues { StartHour = 0, EndHour = 24, Radius = 350 },
    VendorLocation = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(
        (hallRefs.TryGetValue("AGHallBarLeanMarker", out var barLean) ? barLean : throw new Exception("the hall has no AGHallBarLeanMarker")).FormKey) } },
};
mod.Factions.Add(barShop);
var cassius = Hall("AGHallBarkeeper");
cassius.Factions.RemoveAll(f => f.Faction.FormKey == services.FormKey);
Join(cassius, barShop.FormKey);
// Cassius is the tavern's innkeeper (JobInnkeeperFaction), so mods that find innkeepers by it find him. Vanilla gives an
// innkeeper's food and room through JobMerchantFaction (-1 here) and JobRentRoomFaction (not given), so he keeps his own
// shop and rents nothing. AG_NoGenericInnkeeperFaction (core 0xCDE) keeps AG's "no Guild counter here" line off him.
Join(cassius, Ed<IFactionGetter>("JobInnkeeperFaction").FormKey);
Join(cassius, new FormKey(agEsp, 0xCDE));
Console.WriteLine("shops: Brynja (AGHallServicesFaction, 10-24), Cassius (AGHallBarFaction, at the bar, with supplies)");

// The routines' packages come and go as the schedule changes, so they have a block of their own (from 0x900 in the spike,
// 0x8100 merged): a schedule edit never moves another record's ID.
next = Math.Max(next, 0x900u);
// The daily routines (schedules.json, from SCHEDULES.md). Each block is a copy of the vanilla
// package that does the same thing, with our spot, radius and hours: work = Saadia's Sandbox at her work area (close,
// busy), leisure = the Companions' training Sandbox (sit, eat, wander), eat = the Companions' Eat, sleep = the
// Companions' Sleep, sent to the NPC's own bed. The engine takes the first package whose schedule applies, so the timed
// blocks come first and an all-day leisure Sandbox at the NPC's default spot closes the list (the Companions'
// HangOutInJorrvaskr). After every other record, so no earlier ID moves.
var sched = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "schedules.json"))).RootElement;
var spotRadius = sched.GetProperty("spots").EnumerateObject().ToDictionary(p => p.Name, p => p.Value.GetSingle());
var ownRadius = sched.GetProperty("own").GetSingle();
// every named ref in the hall's cells (the Strongroom is a cell of its own)
var hallNamed = hall.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells)
    .SelectMany(c => c.Persistent.Concat(c.Temporary)).OfType<IPlacedObjectGetter>().Where(r => r.EditorID != null)
    .GroupBy(r => r.EditorID!).ToDictionary(g => g.Key, g => g.First().FormKey);
// ... and the cell each one stands in
var hallNamedCell = hall.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells)
    .SelectMany(c => c.Persistent.Concat(c.Temporary).OfType<IPlacedObjectGetter>().Where(r => r.EditorID != null).Select(r => (r.EditorID!, c.FormKey)))
    .GroupBy(p => p.Item1).ToDictionary(g => g.Key, g => g.First().Item2);
// lean =Wilhelm's SitTarget on his bar's lean marker (Vilemyr Inn; Ungrien, Mallus and Haelga lean the same way): the
// NPC goes to the marker and leans there for the shift, as a sitter takes a chair, offering services as he does. Work's
// Sandbox let the clerks drift (2026-10-28, read in game: Nessa 177 units from her marker, turned away from the counter).
// train and archery (the basement: Willem's sword drill and Nessa's archery) are vanilla's
// practice packages, measured: a Riften guard's UseWeapon at a dummy (a heading marker 140-166 in front, the dummy's ref
// the target) and Sky Haven's archery (a heading marker 400-425 from an XMarker on the target, the bow already held). Each
// block names its stand ('where') and its target ('target'); until the hall places both, the block is leisure at its
// stand-in. noSpecial (any Sandbox block): the Sandbox's "Allow Special Furniture" off, so a wander through the great hall
// does not end at the hearth's cooking spit.
var pkgSrc = new Dictionary<string, IPackageGetter> { ["work"] = Ed<IPackageGetter>("WhiterunSaadiaBanneredMarePackage9x12"),
    ["lean"] = Ed<IPackageGetter>("IvarsteadWilhelmBarkeeperPackage0x0"),
    // sit = a jarl's throne package, a sit on one named piece of furniture for the whole block (so
    // Willem does not stand by his desk all day: his desk hours seated, all of them)
    ["sit"] = Ed<IPackageGetter>("WindhelmJarlSitInThrone"),
    ["use"] = Ed<IPackageGetter>("MGRAppBrelynaStage20Read"),   // UseIdleMarker on one idle marker (60 such in Skyrim.esm, measured 2026-11-04)
    ["leisure"] = Ed<IPackageGetter>("CompanionsShift2Train7x5"), ["eat"] = Ed<IPackageGetter>("CompanionsShift2Eat13x3"),
    ["sleep"] = Ed<IPackageGetter>("CompanionsShift2Sleep22x8"),
    ["train"] = Ed<IPackageGetter>("GuardRiftenPracticeDayDummy01_20x2"), ["archery"] = Ed<IPackageGetter>("MQSkyHavenTempleArcheryPracticeA8x2"),
    // walkto = a Bards College student's walk to class (Travel, no flags): ahead of each practice block, so the walk down to
    // the training room is made with the weapon put away. The practice packages are the Riften guard's, whose Weapon Drawn
    // flag holds for the whole package, its travel included: the guard stands at his dummy already, ours start upstairs
    ["walkto"] = Ed<IPackageGetter>("SolitudeBardsCollegeClassPanteaIngeAttend8x4") };
var missingSpots = new SortedSet<string>();
var packages = 0;
string[] clerkIds = { "AGHallClerkDay", "AGHallClerkEvening" };
var coverLater = new List<Action>();   // the clerks' cover packages, made after every routine so no routine's ID moves
foreach (var n in sched.GetProperty("npcs").EnumerateObject())
{
    var npc = Hall(n.Name);
    var ownMarker = n.Value.GetProperty("default").GetString()!;
    (FormKey At, float Radius) Where(string where, string kind, float? radius, string? orElse = null, float? orElseRadius = null)
    {
        if (where == "bed") where = n.Value.GetProperty("bed").GetString()!;
        var r = radius ?? (spotRadius.TryGetValue(where, out var sr) ? sr : kind == "sleep" ? 150 : ownRadius);
        if (hallNamed.TryGetValue(where, out var fk)) return (fk, r);
        missingSpots.Add(where);
        // the block's own stand-in ("else"), when the hall has it, before the NPC's default spot
        if (orElse != null && hallNamed.TryGetValue(orElse, out var f1)) return (f1, orElseRadius ?? ownRadius);
        // a spot the hall has not placed yet: the NPC's own default spot
        if (hallNamed.TryGetValue(ownMarker, out var f2)) return (f2, ownRadius);
        throw new Exception($"schedules.json: {n.Name}: neither {where} nor {ownMarker} is in the hall's plugin");
    }
    Package Make1(string kind, string ed, string where, float? radius, int hour, int hours, string? days, string? orElse = null, float? orElseRadius = null,
        string? target = null, bool noSpecial = false)
    {
        // a lean marker the hall has not placed yet: the shift works from the stand-in instead
        if (kind is "lean" or "sit" && !hallNamed.ContainsKey(where)) { missingSpots.Add(where); kind = "work"; where = orElse ?? ownMarker; radius = orElseRadius; }
        // an idle marker the hall has not placed yet: leisure at the stand-in instead
        if (kind == "use" && !hallNamed.ContainsKey(where)) { missingSpots.Add(where); kind = "leisure"; where = orElse ?? ownMarker; radius = orElseRadius; }
        // practice whose stand or target the hall has not placed yet: leisure at the stand-in instead
        if (kind is "train" or "archery" && !(hallNamed.ContainsKey(where) && target != null && hallNamed.ContainsKey(target)))
        {
            missingSpots.Add(hallNamed.ContainsKey(where) ? target ?? "(no target)" : where); kind = "leisure"; where = orElse ?? ownMarker; radius = orElseRadius;
        }
        var pk = (Package)pkgSrc[kind].Duplicate(NewKey());
        pk.EditorID = ed;
        // a routine runs by its schedule alone: drop whatever conditions the vanilla source carried (2026-11-03: the Sky Haven
        // Temple archery's "Blades moved in" marker and its rain and snow checks kept Nessa from ever practising)
        pk.Conditions.Clear();
        // ... and its owner quest: a package in an NPC's own list must have none (2026-11-04: the "use" kind, copied from
        // Brelyna's MGRAppBrelynaStage20Read, kept MGRApp's; the engine rejects such a package at data load and its removal
        // from the list never ends: every install hung on the first loading screen)
        pk.OwnerQuest.Clear();
        pk.ScheduleHour = (sbyte)hour; pk.ScheduleMinute = 0; pk.ScheduleDurationInMinutes = hours * 60;
        pk.ScheduleDayOfWeek = days is null ? Package.DayOfWeek.Any : Enum.Parse<Package.DayOfWeek>(days);
        var (at, r) = Where(where, kind, radius, orElse, orElseRadius);
        if (kind is "lean" or "use" or "sit")
        {
            pk.Data.Values.OfType<PackageDataTarget>().First().Target = new PackageTargetSpecificReference { Reference = new FormLink<IPlacedGetter>(at) };
            // sit: where its Sit template looks for the seat and travels meanwhile. As the jarls' own, the seat itself
            // (the source's is Windhelm's throne); the source's radius
            foreach (var pl in pk.Data.Values.OfType<PackageDataLocation>())
                pl.Location = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(at) }, Radius = pl.Location.Radius };
        }
        else if (kind is "train" or "archery")
        {
            // vanilla's inputs: 3 Use Weapon Location (the stand, radius 32 as vanilla's), 4 Target to Attack and 28 Trigger Ref
            ((PackageDataLocation)pk.Data[3]).Location = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(at) }, Radius = 32 };
            foreach (var k in new sbyte[] { 4, 28 })
                ((PackageDataTarget)pk.Data[k]).Target = new PackageTargetSpecificReference { Reference = new FormLink<IPlacedGetter>(hallNamed[target!]) };
            // archery: the bow and arrows only for the practice (npcs/papyrus/PF_AGHallPracticeBow.psc, built by
            // build_scripts.sh): handed over and equipped as it begins, taken back when it ends or the schedule moves on
            if (kind == "archery")
            {
                const string pf = "PF_AGHallPracticeBow";
                pk.VirtualMachineAdapter = new PackageAdapter
                {
                    Scripts = { new ScriptEntry { Name = pf, Properties = {
                        new ScriptObjectProperty { Name = "Bow", Object = Ed<IWeaponGetter>("HuntingBow").ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited },
                        new ScriptObjectProperty { Name = "Arrows", Object = Ed<IAmmunitionGetter>("IronArrow").ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited } } } },
                    ScriptFragments = new PackageScriptFragments
                    {
                        FileName = pf,
                        OnBegin = new ScriptFragment { ScriptName = pf, FragmentName = "Fragment_0" },
                        OnEnd = new ScriptFragment { ScriptName = pf, FragmentName = "Fragment_1" },
                        OnChange = new ScriptFragment { ScriptName = pf, FragmentName = "Fragment_1" },
                    },
                };
            }
        }
        else if (kind == "walkto")
            pk.Data.Values.OfType<PackageDataLocation>().First().Location = new LocationTargetRadius
            {
                Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(at) }, Radius = (uint)r,
            };
        else
            ((PackageDataLocation)pk.Data[0]).Location = new LocationTargetRadius
            {
                Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(at) }, Radius = (uint)r,
            };
        if (noSpecial && pk.Data.TryGetValue(31, out var sp) && sp is PackageDataBool spb) spb.Data = false;   // Sandbox: Allow Special Furniture
        mod.Packages.Add(pk);
        packages++;
        return pk;
    }
    npc.Packages.Clear();
    var i = 0;
    foreach (var b in n.Value.GetProperty("blocks").EnumerateArray())
    {
        var kind = b.GetProperty("do").GetString()!;
        var hour = b.GetProperty("at").GetInt32();
        var pk = Make1(kind, $"{n.Name}Pkg{++i:00}{char.ToUpper(kind[0])}{kind[1..]}{hour:00}", b.GetProperty("where").GetString()!,
            b.TryGetProperty("radius", out var rr) ? rr.GetSingle() : null, hour, b.GetProperty("hours").GetInt32(),
            b.TryGetProperty("days", out var dd) ? dd.GetString() : null,
            b.TryGetProperty("else", out var ee) ? ee.GetString() : null, b.TryGetProperty("elseRadius", out var er) ? er.GetSingle() : null,
            b.TryGetProperty("target", out var tg) ? tg.GetString() : null, b.TryGetProperty("noSpecial", out var ns) && ns.GetBoolean());
        // a practice block (stand and target both placed) gets the walk down first, in the same hours and ahead of it in the
        // list: it applies while the NPC is out of the stand's cell or more than 256 from the stand, so the practice package
        // (and its drawn weapon, or the archers' bow) only begins at the stand
        var standAt = b.GetProperty("where").GetString()!;
        if (kind is "train" or "archery" && hallNamed.ContainsKey(standAt) && tg.ValueKind == JsonValueKind.String && hallNamed.ContainsKey(tg.GetString()!))
        {
            var go = Make1("walkto", $"{n.Name}Pkg{i:00}WalkTo{hour:00}", standAt, 64, hour, b.GetProperty("hours").GetInt32(),
                b.TryGetProperty("days", out var gd) ? gd.GetString() : null);
            var inCell = new GetInCellConditionData(); inCell.Cell.Link.SetTo(hallNamedCell[standAt]);
            var far = new GetDistanceConditionData(); far.Target.Link.SetTo(hallNamed[standAt]);
            go.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = inCell, Flags = Condition.Flag.OR });
            go.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.GreaterThan, ComparisonValue = 256, Data = far });
            npc.Packages.Add(go.ToLink<IPackageGetter>());
        }
        // allow (any Sandbox block): switch on what Saadia's Sandbox, the work blocks' source, has off (measured 2026-11-07:
        // no wandering, no sitting, no special furniture, so a worker stood frozen). "wander" (7) walks the area, "sit" (6)
        // takes a chair, "special" (31) uses special furniture such as a cooking pot, as vanilla's forge workers do
        if (b.TryGetProperty("allow", out var al))
            foreach (var a in al.EnumerateArray().Select(x => x.GetString()))
            {
                sbyte k = a switch { "wander" => 7, "sit" => 6, "special" => 31, _ => throw new Exception($"{n.Name}: allow '{a}' is not wander, sit or special") };
                if (pk.Data.TryGetValue(k, out var dv) && dv is PackageDataBool db) db.Data = true;
                else throw new Exception($"{n.Name}: a '{kind}' block has no Sandbox input {k} to allow '{a}'");
            }
        // deny: the reverse, off what the source has on (the residents' wandering blocks neither cook
        // at the hearth's spit or Henriette's pot nor nap in a bed by day): "special" (31), "sleep" (3), "sit" (6), "wander" (7)
        if (b.TryGetProperty("deny", out var dn))
            foreach (var a in dn.EnumerateArray().Select(x => x.GetString()))
            {
                sbyte k = a switch { "wander" => 7, "sit" => 6, "special" => 31, "sleep" => 3, _ => throw new Exception($"{n.Name}: deny '{a}' is not wander, sit, special or sleep") };
                if (pk.Data.TryGetValue(k, out var dv) && dv is PackageDataBool db) db.Data = false;
                else throw new Exception($"{n.Name}: a '{kind}' block has no Sandbox input {k} to deny '{a}'");
            }
        // energy (any Sandbox block): how often the NPC moves on to another spot or activity (vanilla 0-100; Saadia's work
        // Sandbox, the work blocks' source, has 50, WITavern's server Sandbox 100)
        if (b.TryGetProperty("energy", out var en))
        {
            if (pk.Data.TryGetValue(29, out var ev) && ev is PackageDataFloat ef) ef.Data = en.GetSingle();
            else throw new Exception($"{n.Name}: a '{kind}' block has no Sandbox input 29 to set its energy");
        }
        npc.Packages.Add(pk.ToLink<IPackageGetter>());
    }
    // all day, when no block applies: leisure at their default spot (schedule "any time": hour -1, no duration)
    var idle = Make1("leisure", $"{n.Name}PkgIdle", ownMarker, null, 0, 0, null);
    idle.ScheduleHour = -1; idle.ScheduleMinute = -1; idle.ScheduleDurationInMinutes = 0;
    npc.Packages.Add(idle.ToLink<IPackageGetter>());
    // the counter's cover (see OnShift): through the other clerk's hours outside her own, while that clerk is out of the
    // hall, she leans at her own place at the counter, ahead of every other block
    if (clerkIds.Contains(n.Name))
    {
        var me = n.Name;
        coverLater.Add(() =>
        {
            var lean = n.Value.GetProperty("blocks").EnumerateArray().First(b => b.GetProperty("do").GetString() == "lean");
            var (at, end) = ShiftOf(me);
            var other = clerkIds.First(c => c != me);
            var (oAt, oEnd) = ShiftOf(other);
            var (from, to) = oEnd > end ? (end, oEnd) : (oAt, at);
            var pk = Make1("lean", $"{me}PkgCover{from:00}", lean.GetProperty("where").GetString()!, null, from, to - from, null,
                lean.TryGetProperty("else", out var ee) ? ee.GetString() : null, lean.TryGetProperty("elseRadius", out var er) ? er.GetSingle() : null);
            pk.Conditions.AddRange(Away(ClerkRef(other)));
            npc.Packages.Insert(0, pk.ToLink<IPackageGetter>());
        });
    }
}
foreach (var cover in coverLater) cover();
if (next > 0xA00) throw new Exception($"the routines and the clerks' cover ran to 0x{next:X}, into the clerk business's block at 0xA00");
foreach (var s in missingSpots) Console.WriteLine($"WARNING routine spot {s}: not in the hall plugin yet; its blocks use their stand-in ('else') or the NPC's own marker");
Console.WriteLine($"routines: {packages} packages for {sched.GetProperty("npcs").EnumerateObject().Count()} NPCs");

// The clerks' guild business (2.0: registration and promotion at the hall, in the clerks' own
// voices). Its own ID block (0xA00 here, 0x8200 merged), after the routines' (0x900-0x9FF): nothing added before it
// moves its IDs, and its voiced lines keep their files. As AG's innkeeper topics (tools/EspGen MakeTopic) and the DLL's
// rules for them (Guild.cpp RoleOfLine, by these topics' editor IDs): in RegisterPay and PromotePay the lines that act
// are the Goodbyes, so only "register"/"promote" are, and only with the fee in hand; in Replace the acting line ends
// nothing and needs the fee; every CardHandIn line acts. The clerks speak these whatever AG_RepLinesGlobal says (that
// switch is for the innkeepers' lines). Not tied to the hall-only toggles: at the hall these are always offered.
next = Math.Max(next, 0xA00u);
// AG's DLL offers the Guild's SkyrimNet actions at the hall (register, promotion, card, reports, the counter) to this
// faction's members, found by its editor ID at run time (the board session's request, 2026-10-28)
var clerkFaction = new Faction(NewKey(), SkyrimRelease.SkyrimSE)
{
    EditorID = "AGHallClerkFaction", Name = "Guild Hall Clerks", Flags = Faction.FactionFlag.HiddenFromPC,
};
mod.Factions.Add(clerkFaction);
var agDlg = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "..", "..", "..", "config", "dialogue.json"))).RootElement;
string Prompt(string k) => agDlg.GetProperty("prompts").GetProperty(k).GetString()!;
var gPromoReady = new FormKey(agEsp, 0x802);   // AG_PromotionReadyGlobal
var gRegFee = new FormKey(agEsp, 0x814);       // AG_RegisterFee
var gPromoFee = new FormKey(agEsp, 0x815);     // AG_PromotionFee
// the pay lines show "(<Global=AG_RegisterFee> gold)": the game fills a <Global=> only from the owning quest's
// Text Display Globals, as AG's own dialogue quest does; without them the clerks' line reads "((...) gold)"
clerkQuest.TextDisplayGlobals.Add(new FormLink<IGlobalGetter>(gRegFee));
clerkQuest.TextDisplayGlobals.Add(new FormLink<IGlobalGetter>(gPromoFee));
var gCardFee = new FormKey(agEsp, 0x81D);      // AG_CardFee
var gCardsCarried = new FormKey(agEsp, 0xCF9); // AG_CardsCarriedGlobal
var gCardCase = new FormKey(agEsp, 0xCFA);     // AG_CardCaseGlobal: 1 alive, 2 dead, 3 fell in the player's party, 4 worn
var guildCard = new FormKey(agEsp, 0x81A);
Condition Gold(FormKey fee, bool enough)   // the player (the dialogue target) carries at least / less than the fee
{
    var d = new GetItemCountConditionData { RunOnType = Condition.RunOnType.Target };
    d.ItemOrList.Link.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x00000F));   // Gold001
    return new ConditionGlobal { CompareOperator = enough ? CompareOperator.GreaterThanOrEqualTo : CompareOperator.LessThan,
        ComparisonValue = new FormLink<IGlobalGetter>(fee), Data = d };
}
Condition NoCard()
{
    var d = new GetItemCountConditionData { RunOnType = Condition.RunOnType.Target };
    d.ItemOrList.Link.SetTo(guildCard);
    return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d };
}
var topicLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic)>();
var boxLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic, int Response, string? CopyOf)>();   // the free Guild Box promotion line's two parts
var clerkTopics = clerkDlg.GetProperty("topics");
Condition[] At(Npc who)
{
    var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(who.FormKey);
    return new Condition[] { new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId } }
        .Concat(InHallCells()).ToArray();
}
// The counter is closed outside the clerks' shifts (schedules.json's lean blocks, Margot 6-16, Nessa
// 12-22): a clerk does the Guild's business only on shift; off it, "afterHours" below. The menu only: SkyrimNet's and CHIM's
// actions have no hours: a player who talks a clerk into opening the counter after hours is not blocked.
(int At, int End) ShiftOf(string clerk)
{
    var b = sched.GetProperty("npcs").GetProperty(clerk).GetProperty("blocks").EnumerateArray().First(x => x.GetProperty("do").GetString() == "lean");
    return (b.GetProperty("at").GetInt32(), b.GetProperty("at").GetInt32() + b.GetProperty("hours").GetInt32());
}
ConditionFloat Hour(CompareOperator op, float v, bool or = false) =>
    new() { CompareOperator = op, ComparisonValue = v, Data = new GetCurrentTimeConditionData(), Flags = or ? Condition.Flag.OR : 0 };
// The counter's cover: while one clerk is away from the counter (following the player, or out of the hall: Away),
// the other counts as on shift through both clerks' hours, so the counter never stands empty.
// Skyrim reads conditions with the ORs binding first and ANDs joining the groups: the hours both shifts span, AND
// (her own shift's edge OR the other clerk away). "Away" is one group per cell, so the edge joins each in turn:
// (edge OR teammate OR not in A) AND (edge OR teammate OR not in B) ...
FormKey ClerkRef(string clerk) => cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == clerk + "Ref").FormKey;
Condition[] InHall(string clerk) => InHallCells(ClerkRef(clerk));
Condition[] EdgeOrAway(Func<ConditionFloat> edge, string clerk) =>
    OutOfHall(ClerkRef(clerk)).SelectMany(o => new[] { (Condition)edge(), Teammate(ClerkRef(clerk), 1, or: true), o }).ToArray();
Condition[] OnShift(string clerk)
{
    var (at, end) = ShiftOf(clerk);
    var other = clerkIds.First(c => c != clerk);
    var (oAt, oEnd) = ShiftOf(other);
    if (oAt > end || at > oEnd) throw new Exception("schedules.json: the clerks' shifts must meet for the counter's cover");
    var c = new List<Condition> { Hour(CompareOperator.GreaterThanOrEqualTo, Math.Min(at, oAt)), Hour(CompareOperator.LessThan, Math.Max(end, oEnd)) };
    if (oEnd > end) c.AddRange(EdgeOrAway(() => Hour(CompareOperator.LessThan, end, or: true), other));
    if (oAt < at) c.AddRange(EdgeOrAway(() => Hour(CompareOperator.GreaterThanOrEqualTo, at, or: true), other));
    return c.ToArray();
}
DialogBranch NewBranch(string stem) { var b = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
    { EditorID = $"AGHallClerkBranch{stem}", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player,
      Flags = DialogBranch.Flag.TopLevel }; mod.DialogBranches.Add(b); return b; }
DialogTopic NewTopic(DialogBranch b, string stem, string text) { var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    { EditorID = $"AGHallClerkTopic{stem}", Name = text, Priority = 50, Branch = b.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
      Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST") };
    mod.DialogTopics.Add(t); return t; }
DialogResponses Say(DialogTopic t, string clerk, string slot, bool goodbye, IEnumerable<Condition> conds, FormKey? key = null)
{
    var text = clerkTopics.GetProperty(clerk).GetProperty(slot).GetString()!;
    var info = new DialogResponses(key ?? NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = $"AGHallInfo_{clerk}_{slot.Replace(':', '_')}",
        Flags = new DialogResponseFlags { Flags = goodbye ? DialogResponses.Flag.Goodbye : 0 },
    };
    info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
    info.Conditions.AddRange(At(Hall(clerk)));
    info.Conditions.AddRange(conds);
    if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
    t.Responses.Add(info);
    topicLines.Add(($"{clerk}:{slot}", clerk, info.FormKey.ID, text, t.EditorID!));
    return info;
}
var clerkNames = clerkTopics.EnumerateObject().Select(c => c.Name).ToList();
foreach (var ed in clerkNames) Join(Hall(ed), clerkFaction.FormKey);
// Register and Promote: the ask names the fee and offers "Here's the fee." / "Not now."; the pay line acts (a Goodbye)
void FeeTopics(string stem, string role, FormKey fee, Condition[] state)
{
    var b = NewBranch(stem);
    var ask = NewTopic(b, stem, Prompt(role));
    b.StartingTopic.SetTo(ask.FormKey);
    var pay = NewTopic(b, stem + "Pay", Prompt(role + "Pay"));
    var later = NewTopic(b, stem + "Later", Prompt("later"));
    foreach (var c in clerkNames)
    {
        var a = Say(ask, c, role + "Ask", false, state.Concat(OnShift(c)));
        a.LinkTo.Add(new FormLink<IDialogTopicGetter>(pay.FormKey));
        a.LinkTo.Add(new FormLink<IDialogTopicGetter>(later.FormKey));
        // A promotion to D, C or B (the player E, D or C before it) unlocks a Guild Box tier whose first box is free
        // (Guild.cpp g_freeBoxes): the pay line then says so after her usual words, as a second response of the same
        // goodbye INFO, so the DLL's promote role (any goodbye in PromotePay) acts on it as on the plain one. Ahead of
        // the plain line so it is picked first; its own IDs (0x1FE0 here, 0x97E0 merged), so no recorded line moves. The
        // first response reuses her recorded promote take (copyOf).
        if (role == "promote" && clerkTopics.GetProperty(c).TryGetProperty("promoteBox", out var boxText))
        {
            var i = (uint)clerkNames.IndexOf(c);
            InIds(0x1FE0u + i, 0x1FE1u + i, "the free Guild Box promotion line", () =>
            {
                var first = clerkTopics.GetProperty(c).GetProperty("promote").GetString()!;
                var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
                {
                    EditorID = $"AGHallInfo_{c}_promoteBox",
                    Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye },
                };
                info.Responses.Add(new DialogResponse { Text = first, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
                info.Responses.Add(new DialogResponse { Text = boxText.GetString()!, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 2 });
                info.Conditions.AddRange(At(Hall(c)));
                info.Conditions.AddRange(state.Append(Gold(fee, true)).Append(GlobalIs(gRank, CompareOperator.LessThanOrEqualTo, 2)));
                if (pay.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(pay.Responses[^1].FormKey);
                pay.Responses.Add(info);
                boxLines.Add(($"{c}:promoteBox#1", c, info.FormKey.ID, first, pay.EditorID!, 1, $"{c}:promote"));
                boxLines.Add(($"{c}:promoteBox#2", c, info.FormKey.ID, boxText.GetString()!, pay.EditorID!, 2, null));
                return info;
            });
        }
        Say(pay, c, role, true, state.Append(Gold(fee, true)));
        Say(pay, c, role + "Nofee", false, state.Append(Gold(fee, false)));
        Say(later, c, role + "Later", false, state);
    }
}
FeeTopics("Register", "register", gRegFee, new[] { (Condition)GlobalIs(gRegistered, CompareOperator.EqualTo, 0) });
FeeTopics("Promote", "promote", gPromoFee, new[] { (Condition)GlobalIs(gRegistered, CompareOperator.EqualTo, 1), GlobalIs(gPromoReady, CompareOperator.EqualTo, 1) });
{
    // a lost card: the fee is in the player's own line, so no ask; the new card does not end the conversation
    var b = NewBranch("Replace");
    var t = NewTopic(b, "Replace", Prompt("replace"));
    b.StartingTopic.SetTo(t.FormKey);
    var state = new[] { (Condition)GlobalIs(gRegistered, CompareOperator.EqualTo, 1), NoCard() };
    foreach (var c in clerkNames)
    {
        Say(t, c, "replace", false, state.Append(Gold(gCardFee, true)).Concat(OnShift(c)));
        Say(t, c, "replaceNofee", false, state.Append(Gold(gCardFee, false)).Concat(OnShift(c)));
    }
}
{
    // other adventurers' cards, by the weightiest of those carried (AG's MemberCards.cpp keeps the two globals)
    var b = NewBranch("CardHandIn");
    var t = NewTopic(b, "CardHandIn", Prompt("cardHandIn"));
    b.StartingTopic.SetTo(t.FormKey);
    // the hall folk they knew: a dead or fallen resident's card (Willem's too) gets each clerk's own line
    // for them, before the plain ones. AG's DLL sets AGHallCardOwnerGlobal (merged 0x96C0) to the owner's placed ref, as
    // the card's key names it. Its own IDs: the global at 0x1EC0, the lines from 0x1ED0, so no recorded line moves.
    var gOwner = InIds(0x1EC0u, 0x1EC1u, "the card owner global", () => { var g = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCardOwnerGlobal", Data = 0 }; mod.Globals.Add(g); return g; });
    if (merge && gOwner.FormKey.ID != 0x96C0) throw new Exception($"AGHallCardOwnerGlobal is 0x{gOwner.FormKey.ID:X}; AG's DLL reads 0x96C0");
    foreach (var c in clerkNames)
    {
        foreach (var ed in new[] { "AGHallGuildMaster", "AGHallResidentVeteran", "AGHallResidentRanger", "AGHallResidentOrc", "AGHallResidentScout", "AGHallResidentNoble" })
        {
            if (!clerkTopics.GetProperty(c).TryGetProperty($"cardHandIn:{ed}", out _)) continue;
            var refId = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == ed + "Ref").FormKey.ID;
            Say(t, c, $"cardHandIn:{ed}", false, new Condition[] { GlobalIs(gRegistered, CompareOperator.EqualTo, 1),
                GlobalIs(gCardsCarried, CompareOperator.GreaterThanOrEqualTo, 1), GlobalIs(gCardCase, CompareOperator.GreaterThanOrEqualTo, 2),
                GlobalIs(gCardCase, CompareOperator.LessThanOrEqualTo, 3), GlobalIs(gOwner.FormKey, CompareOperator.EqualTo, refId) }.Concat(OnShift(c)), KeyIn(0x1ED0u));
        }
        foreach (var (name, n) in new[] { ("fallen", 3), ("dead", 2), ("alive", 1), ("worn", 4) })
            Say(t, c, $"cardHandIn:{name}", false, new Condition[] { GlobalIs(gRegistered, CompareOperator.EqualTo, 1),
                GlobalIs(gCardsCarried, CompareOperator.GreaterThanOrEqualTo, 1), GlobalIs(gCardCase, CompareOperator.EqualTo, n) }.Concat(OnShift(c)));
    }
    // a dead adventurer who led a party (AG_CardCaseGlobal 5, MemberCards.cpp): each clerk's own line, after the hall folk's
    // in their block
    foreach (var c in clerkNames)
        if (clerkTopics.GetProperty(c).TryGetProperty("cardHandIn:leader", out _))
            Say(t, c, "cardHandIn:leader", false, new Condition[] { GlobalIs(gRegistered, CompareOperator.EqualTo, 1),
                GlobalIs(gCardsCarried, CompareOperator.GreaterThanOrEqualTo, 1), GlobalIs(gCardCase, CompareOperator.EqualTo, 5) }.Concat(OnShift(c)), KeyIn(0x1ED0u));
}
CheckTakes(topicLines.Select(l => (l.Key, l.Id)).Concat(boxLines.Select(l => (l.Key, l.Id))));
File.WriteAllText(Path.Combine(npcsDir, "build", "clerk_topic_lines.json"), JsonSerializer.Serialize(topicLines.Select(l => (object)new { key = l.Key, npc = l.Clerk,
    voice = cache.Resolve<IVoiceTypeGetter>(Hall(l.Clerk).Voice.FormKey).EditorID, info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text })
    .Concat(boxLines.Select(l => (object)new { key = l.Key, npc = l.Clerk, voice = cache.Resolve<IVoiceTypeGetter>(Hall(l.Clerk).Voice.FormKey).EditorID,
        info = $"{l.Id:X8}", response = l.Response, quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text, copyOf = l.CopyOf })),
    new JsonSerializerOptions { WriteIndented = true, DefaultIgnoreCondition = System.Text.Json.Serialization.JsonIgnoreCondition.WhenWritingNull }));
Console.WriteLine($"clerk topics: {topicLines.Count} lines in Register, Promote, Replace and CardHandIn; faction {clerkFaction.EditorID} on {clerkNames.Count} clerks");

// The clerks' greetings become their Hello: said when the player clicks on her
// (IsInDialogueWithPlayer, as vanilla's click-only openers use it: the Old Hroldan's keeper, Wulf Wild-Blood), to a
// member, during her counter shift; a walk-by or another hour gets vanilla's. "I have guild business." then gets short
// replies of their own (clerk_dialogue.json "replies"), which open the counter as the greetings used to. Until those
// replies are approved the greetings stay where they were, as the business topic's replies. After every record above.
var replies = clerkDlg.TryGetProperty("replies", out var rp) ? rp : default;
var helloLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic)>();
if (replies.ValueKind == JsonValueKind.Object)
{
    var hello = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = clerkHelloEd, Priority = 50, Quest = clerkQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Misc, Subtype = DialogTopic.SubtypeEnum.Hello, SubtypeName = new RecordType("HELO"),
    };
    var clerkOf = clerkLines.ToDictionary(l => l.Id, l => l.Clerk);
    var shift = sched.GetProperty("npcs").EnumerateObject().ToDictionary(x => x.Name,
        x => x.Value.GetProperty("blocks").EnumerateArray().Where(b => b.GetProperty("do").GetString() == "lean")
              .Select(b => (At: b.GetProperty("at").GetInt32(), Hours: b.GetProperty("hours").GetInt32())).FirstOrDefault());
    for (var i = 0; i < lines.Count; i++)
    {
        var info = lines[i];
        var (at, hours) = shift[clerkOf[info.FormKey.ID]];
        var talking = new IsInDialogueWithPlayerConditionData();
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = talking });
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.GreaterThanOrEqualTo, ComparisonValue = at, Data = new GetCurrentTimeConditionData() });
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = at + hours, Data = new GetCurrentTimeConditionData() });
        if (i > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(lines[i - 1].FormKey);
        hello.Responses.Add(info);
    }
    mod.DialogTopics.Add(hello);
    // (the twins open the counter too, so they keep the same hours)
    var twinClerks = clerkDlg.GetProperty("clerks").EnumerateObject().Select(c => c.Name).ToList();
    for (var i = 0; i < twins.Count; i++) twins[i].Conditions.AddRange(OnShift(twinClerks[i]));
    // the replies, after the twins in the business topic: one RANDOM group per clerk, each a Goodbye that opens the counter
    foreach (var c in replies.EnumerateObject())
    {
        var who = Hall(c.Name);
        var texts = c.Value.EnumerateArray().Select(x => x.GetString()!).ToList();
        for (var k = 0; k < texts.Count; k++)
        {
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallInfo_{c.Name}_reply{k + 1}",
                Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye | DialogResponses.Flag.Random | (k == texts.Count - 1 ? DialogResponses.Flag.RandomEnd : 0) },
                VirtualMachineAdapter = OpensCounter(),
            };
            info.Responses.Add(new DialogResponse { Text = texts[k], Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            info.Conditions.Add(GlobalIs(gRepLines, CompareOperator.EqualTo, 1));
            info.Conditions.AddRange(At(who));
            info.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
            info.Conditions.AddRange(OnShift(c.Name));
            info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(clerkTopic.Responses[^1].FormKey);
            clerkTopic.Responses.Add(info);
            helloLines.Add(($"{c.Name}:reply{k + 1}", c.Name, info.FormKey.ID, texts[k], clerkTopic.EditorID!));
        }
    }
    CheckTakes(helloLines.Select(l => (l.Key, l.Id)));
    Console.WriteLine($"clerk greetings: {lines.Count} in {clerkHelloEd} (on click, on shift); {helloLines.Count} replies in {clerkTopic.EditorID}");
}
else
{
    // not yet: the greetings answer "I have guild business." as before, Goodbyes that open the counter
    var prev = clerkTopic.Responses.Count > 0 ? clerkTopic.Responses[^1] : null;
    foreach (var info in lines)
    {
        info.Flags!.Flags |= DialogResponses.Flag.Goodbye;
        info.VirtualMachineAdapter = OpensCounter();
        if (prev != null) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(prev.FormKey);
        clerkTopic.Responses.Add(info);
        prev = info;
    }
    Console.WriteLine($"clerk greetings: no approved replies yet (clerk_dialogue.json \"replies\"): the {lines.Count} greetings stay the replies to \"I have guild business.\"");
}
File.WriteAllText(Path.Combine(npcsDir, "build", "clerk_reply_lines.json"), JsonSerializer.Serialize(helloLines.Select(l => new { key = l.Key, npc = l.Clerk,
    voice = cache.Resolve<IVoiceTypeGetter>(Hall(l.Clerk).Voice.FormKey).EditorID, info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }),
    new JsonSerializerOptions { WriteIndented = true }));

// A voice of her own (the vanilla lines too, in the clerk's own voice; Margot first, as a test):
// a voice type of our own ("voiceTypes"), allowed vanilla's default dialogue, so the game hands her vanilla's generic lines
// that test no voice type, played from the files recorded under it (vanilla_lines.json: Sound\Voice\Skyrim.esm\<it>\);
// her own lines' files move to its folder. Her own click greetings off shift and for a non-member, and her goodbyes
// ("greetings"), take the place of vanilla's. All after every record above, so nothing earlier moves.
// Only the first voice type is made here, where Margot's was when her voiced lines were built; every later one is made
// at the very end of the build (2026-10-29: Nessa's, made here, moved Margot's voiced greetings by one ID). Each NPC's
// voice is named now, so the line lists carry it.
var ownVoice = new Dictionary<string, string>();
var laterVoices = new List<(string Npc, string Ed)>();
void MakeVoice(string npc, string ed)
{
    var who = Hall(npc);
    var vt = new VoiceType(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = ed, Flags = VoiceType.Flag.AllowDefaultDialog };
    if (who.Configuration.Flags.HasFlag(NpcConfiguration.Flag.Female)) vt.Flags |= VoiceType.Flag.Female;
    mod.VoiceTypes.Add(vt);
    who.Voice.SetTo(vt);
}
if (clerkDlg.TryGetProperty("voiceTypes", out var vts))
    foreach (var v in vts.EnumerateObject())
    {
        ownVoice[v.Name] = v.Value.GetString()!;
        if (ownVoice.Count == 1) MakeVoice(v.Name, ownVoice[v.Name]);
        else laterVoices.Add((v.Name, ownVoice[v.Name]));
    }
var greetLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic)>();
if (clerkDlg.TryGetProperty("greetings", out var greet) && mod.DialogTopics.FirstOrDefault(t => t.EditorID == clerkHelloEd) is { } helloTopic)
{
    var byeTopic = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallClerkTopicGoodbye", Priority = 50, Quest = clerkQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Misc, Subtype = DialogTopic.SubtypeEnum.Goodbye, SubtypeName = new RecordType("GBYE"),
    };
    var shiftOf = sched.GetProperty("npcs").EnumerateObject().ToDictionary(x => x.Name,
        x => x.Value.GetProperty("blocks").EnumerateArray().Where(b => b.GetProperty("do").GetString() == "lean")
              .Select(b => (At: b.GetProperty("at").GetInt32(), Hours: b.GetProperty("hours").GetInt32())).FirstOrDefault());
    ConditionFloat Talking() => new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new IsInDialogueWithPlayerConditionData() };
    // one RANDOM group per clerk and slot, each line with its full conditions, after whatever the topic holds
    void Group(DialogTopic t, string clerk, string slot, IReadOnlyList<Condition> conds)
    {
        var texts = greet.GetProperty(clerk).GetProperty(slot).EnumerateArray().Select(x => x.GetString()!).ToList();
        for (var k = 0; k < texts.Count; k++)
        {
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallInfo_{clerk}_{slot}{k + 1}",
                Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Random | (k == texts.Count - 1 ? DialogResponses.Flag.RandomEnd : 0) },
            };
            info.Responses.Add(new DialogResponse { Text = texts[k], Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            foreach (var c in conds) info.Conditions.Add(c.DeepCopy());
            if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
            t.Responses.Add(info);
            greetLines.Add(($"{clerk}:{slot}{k + 1}", clerk, info.FormKey.ID, texts[k], t.EditorID!));
        }
    }
    foreach (var c in greet.EnumerateObject())
    {
        var at = At(Hall(c.Name));
        var (from, hours) = shiftOf[c.Name];
        if (c.Value.TryGetProperty("helloOff", out _))   // a member clicks on her outside her shift (before it OR from its end)
            Group(helloTopic, c.Name, "helloOff", at.Concat(new Condition[] { GlobalIs(gRegistered, CompareOperator.EqualTo, 1), Talking(),
                new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = from, Data = new GetCurrentTimeConditionData(), Flags = Condition.Flag.OR },
                new ConditionFloat { CompareOperator = CompareOperator.GreaterThanOrEqualTo, ComparisonValue = from + hours, Data = new GetCurrentTimeConditionData() } }).ToList());
        if (c.Value.TryGetProperty("helloNew", out _))   // someone not yet a member clicks on her, any time
            Group(helloTopic, c.Name, "helloNew", at.Concat(new Condition[] { GlobalIs(gRegistered, CompareOperator.EqualTo, 0), Talking() }).ToList());
        if (c.Value.TryGetProperty("goodbye", out _))
            Group(byeTopic, c.Name, "goodbye", at.ToList());
    }
    if (byeTopic.Responses.Count > 0) mod.DialogTopics.Add(byeTopic);
    CheckTakes(greetLines.Select(l => (l.Key, l.Id)));
    Console.WriteLine($"clerk own voice: {string.Join(", ", ownVoice.Select(kv => $"{kv.Key} {kv.Value}"))}; {greetLines.Count} own greetings and goodbyes");
}
string VoiceOf(string npc) => ownVoice.TryGetValue(npc, out var v) ? v : cache.Resolve<IVoiceTypeGetter>(Hall(npc).Voice.FormKey).EditorID!;
File.WriteAllText(Path.Combine(npcsDir, "build", "clerk_greeting_lines.json"), JsonSerializer.Serialize(greetLines.Select(l => new { key = l.Key, npc = l.Clerk,
    voice = VoiceOf(l.Clerk), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));

// The clerks' answers to AG's own "What's Guild work like around here?" ("about": the hall's area, Riverwood and Whiterun
// Hold), and their idles ("idles": what each says to herself when the player is near).
// One RANDOM group per clerk in each topic. After every record above.
var extraLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic)>();
// Idles only while she is up and the player can be seen (at 03:30 they talked constantly, heard a
// floor below; the SkyrimNet log had a clerk's idle every 16 seconds, from up to 780 away): between her waking and her bedtime
// by schedules.json, not asleep (she can lie awake), in line of sight of the player, and each line waits four game hours
// (vanilla's idles wait 0.2 to 2; these are personal lines, which wear out sooner).
// (they still ran through all six and stopped. A line's wait is its own, and the engine asks for an idle every
// 10-20 seconds, fIdleChatterCommentTimer, so a pool with no chance on it empties in a minute and a half. Vanilla's idles roll
// GetRandomPercent, 25% at most; here 1% a line, rolled per line, so six lines speak about every four minutes.)
Condition[] Idling(string clerk)
{
    var bed = sched.GetProperty("npcs").GetProperty(clerk).GetProperty("blocks").EnumerateArray().First(x => x.GetProperty("do").GetString() == "sleep");
    var (asleep, wake) = (bed.GetProperty("at").GetInt32(), (bed.GetProperty("at").GetInt32() + bed.GetProperty("hours").GetInt32()) % 24);
    if (asleep == 0) asleep = 24;   // (bed at midnight, as Caralion's: awake from waking until 24, not "before 0", which is never)
    var los = new GetLineOfSightConditionData();
    los.Target.Link.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14));
    // (a day that crosses midnight, as Cassius's does: awake from his waking OR before his bedtime)
    return new Condition[] { Hour(CompareOperator.GreaterThanOrEqualTo, wake, asleep < wake), Hour(CompareOperator.LessThan, asleep),
        new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = new GetSleepingConditionData() },
        new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = los },
        new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 1, Data = new GetRandomPercentConditionData() } };
}
// twins: a line's version for the Solitude site (site 2), which plays there in place of the line it twins (that one then
// plays only at site != 2), in the same RANDOM group. Twins take their IDs from a block of their own (twinBlock), so the
// recorded lines keep theirs. A twin's "unlessDone": a quest whose completion ends it (what it tells of is over).
void RandomGroup(DialogTopic t, string clerk, string slot, IEnumerable<string> texts, Condition[]? extra = null, float resetHours = 0,
    IReadOnlyList<SiteTwin>? twins = null, uint twinBlock = 0)
{
    var list = texts.ToList();
    twins ??= Array.Empty<SiteTwin>();
    foreach (var tw in twins) if (tw.Of < 1 || tw.Of > list.Count) throw new Exception($"{clerk} {slot}: a site twin of line {tw.Of}, which it does not have");
    var made = new List<DialogResponses>();
    DialogResponses Make(FormKey key, string ed, string text, string lineKey)
    {
        var info = new DialogResponses(key, SkyrimRelease.SkyrimSE)
        {
            EditorID = ed, Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Random, ResetHours = resetHours },
        };
        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        info.Conditions.AddRange(At(Hall(clerk)));
        if (extra != null) info.Conditions.AddRange(extra);
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info); made.Add(info);
        extraLines.Add((lineKey, clerk, info.FormKey.ID, text, t.EditorID!));
        return info;
    }
    for (var k = 0; k < list.Count; k++)
    {
        var info = Make(NewKey(), $"AGHallInfo_{clerk}_{slot}{k + 1}", list[k], $"{clerk}:{slot}{k + 1}");
        if (twins.Any(tw => tw.Of == k + 1)) info.Conditions.Add(AtSite(2, false));
    }
    foreach (var tw in twins)
    {
        var info = Make(KeyIn(twinBlock), $"AGHallInfo_{clerk}_{slot}{tw.Of}_solitude", tw.Text, $"{clerk}:{slot}{tw.Of}:solitude");
        info.Conditions.Add(AtSite(2));
        if (tw.UnlessDone is { } q)
        {
            var d = new GetQuestCompletedConditionData(); d.Quest.Link.SetTo(Ed<IQuestGetter>(q).FormKey);
            info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d });
        }
    }
    made[^1].Flags!.Flags |= DialogResponses.Flag.RandomEnd;
}
if (clerkDlg.TryGetProperty("about", out var aboutDlg))
{
    var b = NewBranch("About");
    var t = NewTopic(b, "About", Prompt("about"));
    b.StartingTopic.SetTo(t.FormKey);
    // members only (the hall's talk that assumes a new member is hidden until the player joins)
    // "aboutSolitude": the Solitude site's versions, by clerk and the line number they stand in for
    var aboutSol = clerkDlg.TryGetProperty("aboutSolitude", out var asol) ? asol : default;
    foreach (var c in aboutDlg.EnumerateObject())
    {
        var clerkTwins = aboutSol.ValueKind == JsonValueKind.Object && aboutSol.TryGetProperty(c.Name, out var tw)
            ? tw.EnumerateObject().Select(x => x.Value.ValueKind == JsonValueKind.String ? new SiteTwin(int.Parse(x.Name), x.Value.GetString()!, null)
                : new SiteTwin(int.Parse(x.Name), x.Value.GetProperty("text").GetString()!, x.Value.TryGetProperty("unlessDone", out var ud) ? ud.GetString() : null)).ToList()
            : new List<SiteTwin>();
        RandomGroup(t, c.Name, "about", c.Value.EnumerateArray().Select(x => x.GetString()!),
            new Condition[] { GlobalIs(gRegistered, CompareOperator.EqualTo, 1) }, twins: clerkTwins, twinBlock: 0x1F90);
    }
}
if (clerkDlg.TryGetProperty("idles", out var idleDlg))
{
    var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallClerkTopicIdle", Priority = 50, Quest = clerkQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Misc, Subtype = DialogTopic.SubtypeEnum.Idle, SubtypeName = new RecordType("IDLE"),
    };
    foreach (var c in idleDlg.EnumerateObject()) RandomGroup(t, c.Name, "idle", c.Value.EnumerateArray().Select(x => x.GetString()!), Idling(c.Name), 4);
    mod.DialogTopics.Add(t);
}
CheckTakes(extraLines.Select(l => (l.Key, l.Id)));
File.WriteAllText(Path.Combine(npcsDir, "build", "clerk_extra_lines.json"), JsonSerializer.Serialize(extraLines.Select(l => new { key = l.Key, npc = l.Clerk,
    voice = VoiceOf(l.Clerk), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
if (extraLines.Count > 0) Console.WriteLine($"clerk about and idles: {extraLines.Count} lines");
// the later voice types (see MakeVoice): after every other record. Anything new goes after these.
foreach (var (npc, ed) in laterVoices) MakeVoice(npc, ed);
// After hours: "I have guild business." stays, and off shift she sends the player to the other
// clerk if she is working, or says when the counter opens. One line each ("afterHours": no alternates). Neither is a Goodbye
// and neither has the counter's fragment: AG's line watcher opens the counter on a business line flagged Goodbye (End
// Scene). A non-member has no business topic, so their "join" gets the same line, shared (DNAM, vanilla's way, as the
// twins share "Of course."), so one voice file serves both. After every record above.
var hoursLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic)>();
if (clerkDlg.TryGetProperty("afterHours", out var hoursDlg))
{
    var regTopic = mod.DialogTopics.First(t => t.EditorID == "AGHallClerkTopicRegister");
    var names = hoursDlg.EnumerateObject().Select(c => c.Name).ToList();
    var (open, close) = (names.Min(n => ShiftOf(n).At), names.Max(n => ShiftOf(n).End));
    void AfterHours(string clerk, string slot, string text, Condition[] when)
    {
        var who = Hall(clerk);
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{clerk}_{slot}1", Flags = new DialogResponseFlags() };
        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        info.Conditions.AddRange(At(who));
        info.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
        info.Conditions.AddRange(when);
        info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(clerkTopic.Responses[^1].FormKey);
        clerkTopic.Responses.Add(info);
        hoursLines.Add(($"{clerk}:{slot}1", clerk, info.FormKey.ID, text, clerkTopic.EditorID!));
        var join = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallInfo_{clerk}_{slot}Join", Flags = new DialogResponseFlags(),
            ResponseData = new FormLinkNullable<IDialogResponsesGetter>(info.FormKey),
        };
        join.Conditions.AddRange(At(who));
        join.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 0));
        join.Conditions.AddRange(when);
        join.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(regTopic.Responses[^1].FormKey);
        regTopic.Responses.Add(join);
    }
    foreach (var c in hoursDlg.EnumerateObject())
    {
        var mine = ShiftOf(c.Name);
        var other = ShiftOf(names.First(n => n != c.Name));
        // the hours the other clerk works and she doesn't: after her shift or before it
        var (from, to) = other.End > mine.End ? (mine.End, other.End) : (other.At, mine.At);
        // ("she has the counter now" only while she is in the hall and not following the player: otherwise this clerk keeps
        // the counter, OnShift's cover)
        AfterHours(c.Name, "otherClerk", c.Value.GetProperty("otherClerk").GetString()!,
            new Condition[] { Hour(CompareOperator.GreaterThanOrEqualTo, from), Hour(CompareOperator.LessThan, to),
            }.Concat(InHall(names.First(n => n != c.Name))).Append(Teammate(ClerkRef(names.First(n => n != c.Name)), 0)).ToArray());
        AfterHours(c.Name, "closed", c.Value.GetProperty("closed").GetString()!,
            new Condition[] { Hour(CompareOperator.LessThan, open, or: true), Hour(CompareOperator.GreaterThanOrEqualTo, close) });
    }
    Console.WriteLine($"clerk after hours: {hoursLines.Count} lines; the counter's hours {open}-{close}");
}
CheckTakes(hoursLines.Select(l => (l.Key, l.Id)));
File.WriteAllText(Path.Combine(npcsDir, "build", "clerk_hours_lines.json"), JsonSerializer.Serialize(hoursLines.Select(l => new { key = l.Key, npc = l.Clerk,
    voice = VoiceOf(l.Clerk), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
// The counter exchanges: two clerks chatting while their shifts overlap. Vanilla's
// way, measured on the Sleeping Giant's (DialogueRiverwoodSleepingGiantScene8 and 784 like it): each is a quest of its own,
// started by the engine's Actor Dialogue event (ADIA) when two NPCs near each other are free to talk, its scene beginning
// with the quest and ending it; Actor1 and Actor2 are the event's two speakers, by ID; the scene runs on unique-actor aliases.
// The Story Manager picks one. Riverwood's nodes hang under the hold's, by location; the hall's are a branch of their own near
// the top of the event's children, so generic chatter does not take the event first, held to this cell and the overlap by
// the branch's conditions. An exchange that names someone needs them alive and in the hall: each such group is its own
// quest node, as a node's conditions are the ones the Story Manager reads. Each waits a game day before it can play again.
var chatLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic, string Quest)>();
if (clerkDlg.TryGetProperty("chats", out var chats))
{
    var (margot, nessa) = (Hall("AGHallClerkDay"), Hall("AGHallClerkEvening"));
    var overlap = (From: Math.Max(ShiftOf("AGHallClerkDay").At, ShiftOf("AGHallClerkEvening").At), To: Math.Min(ShiftOf("AGHallClerkDay").End, ShiftOf("AGHallClerkEvening").End));
    var sample = Ed<IStoryManagerQuestNodeGetter>("RiverwoodSleepingGiantScenes").Conditions[0].Data;   // how vanilla names the event's data
    T Event<T>(T d) where T : ConditionData { d.RunOnType = sample.RunOnType; d.RunOnTypeIndex = sample.RunOnTypeIndex; return d; }
    Condition Present(FormKey placed, ConditionData d, float want) { d.RunOnType = Condition.RunOnType.Reference; d.Reference.SetTo(placed); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = want, Data = d }; }
    var branch = new StoryManagerBranchNode(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallChatsBranch", MaxConcurrentQuests = 1 };
    branch.Parent.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x015FCE));   // the Actor Dialogue event's node
    branch.PreviousSibling.SetTo(Ed<IStoryManagerBranchNodeGetter>("MainQuestPartyScenes").FormKey);
    var inCell = Event(new GetInCellConditionData()); inCell.Cell.Link.SetTo(cell.FormKey);
    branch.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = inCell });
    branch.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.GreaterThanOrEqualTo, ComparisonValue = overlap.From, Data = Event(new GetCurrentTimeConditionData()) });
    branch.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = overlap.To, Data = Event(new GetCurrentTimeConditionData()) });
    mod.StoryManagerBranchNodes.Add(branch);
    Quest MakeChat(int n, JsonElement chat)
    {
        var q = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallChat{n}", Priority = 30, Event = new RecordType("ADIA"), NextAliasID = 4 };
        foreach (var (id, name, data) in new[] { (0u, "Actor1", 12626), (1u, "Actor2", 12882) })   // the event's R1 and R2
        {
            var a = new QuestAlias { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = 0, FindMatchingRefFromEvent = new FindMatchingRefFromEvent { FromEvent = new RecordType("ADIA"), EventData = (GetEventDataConditionData.EventMember)data } };
            foreach (var who in new[] { margot, nessa })
            {
                var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(who.FormKey);
                a.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId, Flags = Condition.Flag.OR });
            }
            q.Aliases.Add(a);
        }
        q.Aliases.Add(new QuestAlias { ID = 2, Name = "Margot", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReuseInQuest, UniqueActor = new FormLinkNullable<INpcGetter>(margot.FormKey) });
        q.Aliases.Add(new QuestAlias { ID = 3, Name = "Nessa", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReuseInQuest, UniqueActor = new FormLinkNullable<INpcGetter>(nessa.FormKey) });
        mod.Quests.Add(q);
        var scene = new Scene(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallChat{n}Scene", Flags = Scene.Flag.BeginOnQuestStart | Scene.Flag.StopQuestOnEnd | Scene.Flag.ShowAllText, Quest = q.ToNullableLink() };
        foreach (var id in new uint[] { 2, 3 })
            scene.Actors.Add(new SceneActor { ID = id, Flags = 0, BehaviorFlags = SceneActor.BehaviorFlag.DeathEnd | SceneActor.BehaviorFlag.CombatEnd | SceneActor.BehaviorFlag.DialoguePause });
        var spoken = chat.GetProperty("lines").EnumerateArray().ToList();
        for (var i = 0; i < spoken.Count; i++)
        {
            var (npc, text) = (spoken[i].GetProperty("npc").GetString()!, spoken[i].GetProperty("text").GetString()!);
            var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallChat{n}Line{i + 1}", Priority = 50, Quest = q.ToNullableLink(),
                Category = DialogTopic.CategoryEnum.Scene, Subtype = DialogTopic.SubtypeEnum.Scene, SubtypeName = new RecordType("SCEN"),
            };
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{npc}_chat{n}_{i + 1}", Flags = new DialogResponseFlags() };
            info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            t.Responses.Add(info);
            mod.DialogTopics.Add(t);
            scene.Phases.Add(new ScenePhase { Name = "", Unused = new ScenePhaseUnusedData(), Unused2 = new ScenePhaseUnusedData(), EditorWidth = 200 });
            scene.Actions.Add(new SceneAction { Type = SceneAction.TypeEnum.Dialog, Name = "", ActorID = npc == "AGHallClerkDay" ? 2 : 3, Index = (uint)(i + 1), StartPhase = (uint)i, EndPhase = (uint)i,
                Topic = new FormLinkNullable<IDialogTopicGetter>(t.FormKey), HeadtrackActorID = -1, LoopingMax = 10, LoopingMin = 1, Emotion = Emotion.Neutral, EmotionValue = 0 });
            chatLines.Add(($"{npc}:chat{n}_{i + 1}", npc, info.FormKey.ID, text, t.EditorID!, q.EditorID!));
        }
        scene.LastActionIndex = (uint)spoken.Count;
        mod.Scenes.Add(scene);
        return q;
    }
    // one quest node per "needs" (named people first: a node that cannot run leaves the event to the next)
    var groups = chats.EnumerateArray().Select((c, i) => (Chat: c, N: i + 1, Needs: string.Join(",", c.GetProperty("needs").EnumerateArray().Select(x => x.GetString()))))
        .GroupBy(x => x.Needs).OrderBy(g => g.Key == "" ? 1 : 0).ToList();
    FormKey? prev = null;
    foreach (var g in groups)
    {
        var node = new StoryManagerQuestNode(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallChats{(g.Key == "" ? "Clerks" : g.Key.Replace("AGHall", ""))}", Flags = StoryManagerQuestNode.Flag.Random };
        node.Parent.SetTo(branch.FormKey);
        if (prev is { } p) node.PreviousSibling.SetTo(p);
        foreach (var ed in g.Key.Split(',', StringSplitOptions.RemoveEmptyEntries))
        {
            var named = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == ed + "Ref").FormKey;
            node.Conditions.Add(Present(named, new GetDeadConditionData(), 0));
            var there = new GetInCellConditionData(); there.Cell.Link.SetTo(cell.FormKey);
            node.Conditions.Add(Present(named, there, 1));
        }
        foreach (var c in g) node.Quests.Add(new StoryManagerQuest { Quest = new FormLinkNullable<IQuestGetter>(MakeChat(c.N, c.Chat).FormKey), HoursUntilReset = 24 });
        mod.StoryManagerQuestNodes.Add(node);
        prev = node.FormKey;
    }
    Console.WriteLine($"clerk exchanges: {chatLines.Count} lines in {chats.GetArrayLength()} scenes, {overlap.From}-{overlap.To}, {groups.Count} nodes");
}
CheckTakes(chatLines.Select(l => (l.Key, l.Id)));
File.WriteAllText(Path.Combine(npcsDir, "build", "clerk_chat_lines.json"), JsonSerializer.Serialize(chatLines.Select(l => new { key = l.Key, npc = l.Clerk,
    voice = VoiceOf(l.Clerk), info = $"{l.Id:X8}", quest = l.Quest, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
// the line lists written above named each clerk's voice type before she got her own: name the one her files now live under
foreach (var f in new[] { "clerk_lines.json", "clerk_topic_lines.json", "clerk_reply_lines.json" })
{
    var p = Path.Combine(npcsDir, "build", f);
    var arr = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(p))!.AsArray();
    foreach (var n in arr) if (ownVoice.TryGetValue(n!["npc"]!.GetValue<string>(), out var v)) n["voice"] = v;
    File.WriteAllText(p, arr.ToJsonString(new JsonSerializerOptions { WriteIndented = true }));
}

// The other five staff's standard lines (staff_dialogue.json): greetings, goodbyes, idles
// and the Guild work answers, in the clerks' own topics, one RANDOM group per NPC and slot. Willem greets by the player's
// rank; Cassius and Brynja on and off shift; someone not yet a member gets helloNew at any hour. Willem's taunts test a
// vanilla voice type there, so his are in a topic of our own (vanilla's exact words).
// After every record above, and the voice types after those: anything new goes after these.
// Held out of the plugin until each of their voice files is in build/Sound (the hall session, 2026-11-01): a voice type with
// no files leaves the NPC silent, and the hall rebuilds all through a walk. Being the last records, they keep their IDs
// either way, and the first merge after the recording takes them in. AG_STAFF_BUILD=1 builds them regardless, which is how
// a new line gets the ID its voice file is named after; staff_lines.json is left alone by a build that holds them out.
var staffLines = new List<(string Key, string Clerk, uint Id, string Text, string Topic)>();
var staffPath = Path.Combine(npcsDir, "staff_dialogue.json");
bool StaffRecorded()
{
    if (Environment.GetEnvironmentVariable("AG_STAFF_BUILD") == "1") return true;
    var d = JsonDocument.Parse(File.ReadAllText(staffPath)).RootElement;
    var vanillaLines = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "..", "..", "hall-private", "npcs", "vanilla_lines.json"))).RootElement.GetProperty("lines").EnumerateArray().ToList();
    int Fuz(string plugin, string vt)
    {
        var dir = Path.Combine(npcsDir, "build", "Sound", "Voice", plugin, vt);
        return Directory.Exists(dir) ? Directory.GetFiles(dir, "*.fuz").Length : 0;
    }
    var missing = 0;
    foreach (var v in d.GetProperty("voiceTypes").EnumerateObject())
    {
        var vt = v.Value.GetString()!;
        missing += Math.Max(0, d.GetProperty("lines").GetProperty(v.Name).EnumerateObject().Count() - Fuz(hall.ModKey.FileName, vt));
        // each vanilla line's own file, under its own plugin and voice (vanilla_lines.json names both): counting Skyrim.esm's
        // folder alone took Brynja's HearthFires lines for missing files and held every staff voice out (2026-11-06)
        missing += vanillaLines.Count(l => l.GetProperty("npc").GetString() == v.Name && !File.Exists(Path.Combine(npcsDir, "build", "Sound",
            "Voice", l.GetProperty("plugin").GetString()!, l.GetProperty("voice").GetString()!, l.GetProperty("file").GetString()!)));
    }
    if (missing > 0) Console.WriteLine($"WARNING staff lines held out of this build: {missing} voice files not in build/Sound yet; the five keep their vanilla voices");
    return missing == 0;
}
if (File.Exists(staffPath) && StaffRecorded())
{
    var staffDlg = JsonDocument.Parse(File.ReadAllText(staffPath)).RootElement;
    foreach (var v in staffDlg.GetProperty("voiceTypes").EnumerateObject()) ownVoice[v.Name] = v.Value.GetString()!;
    DialogTopic Topic(string ed) => mod.DialogTopics.First(t => t.EditorID == ed);
    var (helloT, byeT, idleT) = (Topic(clerkHelloEd), Topic("AGHallClerkTopicGoodbye"), Topic("AGHallClerkTopicIdle"));
    // The staff's about lines answer a question of their own ("What's Guild work like around
    // here?" is the clerks' alone): Willem and Merila "Tell me about the Adventurers Guild.", the cook, barkeeper and
    // server "Tell me about the Guild Hall."; each a top-level choice like the clerks' About, in the second block at
    // 0x1800-0x180F (merged 0x9000-). The lines keep their IDs and voice files: a file is named for the topic's first 15
    // characters, "AGHallClerkTopi", the same for every one of these topics.
    var aboutOf = new Dictionary<string, DialogTopic>();
    InIds(0x1800, 0x1810, "the about questions", () =>
    {
        foreach (var g in staffDlg.GetProperty("aboutTopics").EnumerateObject().Where(g => !g.Name.StartsWith("_")))
        {
            var b = NewBranch("About" + g.Name);
            var t = NewTopic(b, "About" + g.Name, g.Value.GetProperty("prompt").GetString()!);
            b.StartingTopic.SetTo(t.FormKey);
            foreach (var n in g.Value.GetProperty("npcs").EnumerateArray()) aboutOf.Add(n.GetString()!, t);
        }
        return 0;
    });
    var tauntModel = vanilla.SelectMany(m => m.DialogTopics).First(t => t.SubtypeName == new RecordType("TAUT"));
    var tauntT = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallClerkTopicTaunt", Priority = tauntModel.Priority, Quest = clerkQuest.ToNullableLink(),
        Category = tauntModel.Category, Subtype = tauntModel.Subtype, SubtypeName = tauntModel.SubtypeName,
    };
    ConditionFloat Member(int v) => GlobalIs(gRegistered, CompareOperator.EqualTo, v);
    ConditionFloat Talking() => new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new IsInDialogueWithPlayerConditionData() };
    // one RANDOM group: each line with its full conditions, after whatever the topic holds
    void StaffPool(DialogTopic t, string npc, List<(string Slot, string Text, Condition[] Conds)> group, float resetHours = 0)
    {
        for (var k = 0; k < group.Count; k++)
        {
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallInfo_{npc}_{group[k].Slot}",
                Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Random | (k == group.Count - 1 ? DialogResponses.Flag.RandomEnd : 0), ResetHours = resetHours },
            };
            info.Responses.Add(new DialogResponse { Text = group[k].Text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            foreach (var c in group[k].Conds) info.Conditions.Add(c.DeepCopy());
            if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
            t.Responses.Add(info);
            staffLines.Add(($"{npc}:{group[k].Slot}", npc, info.FormKey.ID, group[k].Text, t.EditorID!));
        }
    }
    void Person(JsonProperty person)
    {
        var npc = person.Name;
        var who = Hall(npc);
        var mine = person.Value.EnumerateObject().Select(l => (Slot: l.Name, Stem: l.Name.TrimEnd("0123456789".ToCharArray()), Text: l.Value.GetString()!)).ToList();
        var at = At(who);
        var member = at.Concat(new Condition[] { Member(1), Talking() }).ToArray();
        List<(string, string, Condition[])> Lines(string stem, IEnumerable<Condition> conds) =>
            mine.Where(l => l.Stem == stem).Select(l => (l.Slot, l.Text, conds.ToArray())).ToList();
        // (a resident, Caralion, has no shift: only helloOn/helloOff need one)
        var shift = sched.GetProperty("npcs").GetProperty(npc).GetProperty("blocks").EnumerateArray()
            .Where(b => b.GetProperty("do").GetString() is "lean" or "work").Select(b => (From: b.GetProperty("at").GetInt32(), To: b.GetProperty("at").GetInt32() + b.GetProperty("hours").GetInt32()))
            .DefaultIfEmpty((From: -1, To: -1)).First();
        if (shift.From < 0 && mine.Any(l => l.Stem is "helloOn" or "helloOff")) throw new Exception($"staff_dialogue.json: {npc} has on/off-shift lines but no shift in schedules.json");
        var (on, off) = shift.To <= 24
            ? (new Condition[] { Hour(CompareOperator.GreaterThanOrEqualTo, shift.From), Hour(CompareOperator.LessThan, shift.To) },
               new Condition[] { Hour(CompareOperator.LessThan, shift.From, true), Hour(CompareOperator.GreaterThanOrEqualTo, shift.To) })
            : (new Condition[] { Hour(CompareOperator.GreaterThanOrEqualTo, shift.From, true), Hour(CompareOperator.LessThan, shift.To - 24) },
               new Condition[] { Hour(CompareOperator.GreaterThanOrEqualTo, shift.To - 24), Hour(CompareOperator.LessThan, shift.From) });
        StaffPool(helloT, npc, Lines("helloNew", at.Concat(new Condition[] { Member(0), Talking() })));
        if (mine.Any(l => l.Stem == "helloLow"))   // Willem: ranks E and D, each higher rank's own line, and the any-rank lines, one group
            StaffPool(helloT, npc, Lines("helloLow", member.Append(GlobalIs(gRank, CompareOperator.LessThanOrEqualTo, 1)))
                .Concat(new[] { ("rankC", 2), ("rankB", 3), ("rankA", 4), ("rankS", 5) }.SelectMany(r => Lines(r.Item1, member.Append(GlobalIs(gRank, CompareOperator.EqualTo, r.Item2)))))
                .Concat(Lines("anyRank", member)).ToList());
        if (mine.Any(l => l.Stem == "hello")) StaffPool(helloT, npc, Lines("hello", member));
        if (mine.Any(l => l.Stem == "helloOn"))
        {
            StaffPool(helloT, npc, Lines("helloOn", member.Concat(on)));
            StaffPool(helloT, npc, Lines("helloOff", member.Concat(off)));
        }
        StaffPool(byeT, npc, Lines("goodbye", at));
        if (aboutOf.TryGetValue(npc, out var aboutT)) StaffPool(aboutT, npc, Lines("about", at));
        else foreach (var _ in Lines("about", at)) NewKey();   // no answer for them (Caralion): the IDs stay reserved
        StaffPool(idleT, npc, Lines("idle", at.Concat(Idling(npc))), 4);
        if (mine.Any(l => l.Stem == "taunt")) StaffPool(tauntT, npc, Lines("taunt", at.Take(1)));
    }
    foreach (var person in staffDlg.GetProperty("lines").EnumerateObject()) Person(person);
    mod.DialogTopics.Add(tauntT);
    CheckTakes(staffLines.Select(l => (l.Key, l.Id)));
    Console.WriteLine($"staff lines: {staffLines.Count} for {staffDlg.GetProperty("lines").EnumerateObject().Count()} staff");
    foreach (var v in staffDlg.GetProperty("voiceTypes").EnumerateObject()) MakeVoice(v.Name, v.Value.GetString()!);
    File.WriteAllText(Path.Combine(npcsDir, "build", "staff_lines.json"), JsonSerializer.Serialize(staffLines.Select(l => new { key = l.Key, npc = l.Clerk,
        voice = VoiceOf(l.Clerk), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));

    // The three followers' standard lines and their own voice types (follower_dialogue.json),
    // in an ID block of their own (0x1900-0x19FF, merged 0x9100-) so nothing else moves whether or not they
    // are built. Built only once they go live ("live": true, or AG_FOLLOWER_VOICES=1 for the recording build): their own
    // voice type takes them off vanilla's follower voice lists until the DLL adds the new voices to them, and a voice type
    // with no files leaves them silent. A live build with any file missing holds them out, and the merge's hold gate stops.
    var followerPath = Path.Combine(npcsDir, "follower_dialogue.json");
    if (File.Exists(followerPath))
    {
        var fDlg = JsonDocument.Parse(File.ReadAllText(followerPath)).RootElement;
        var live = Environment.GetEnvironmentVariable("AG_FOLLOWER_VOICES") == "1" || (fDlg.TryGetProperty("live", out var lv) && lv.GetBoolean());
        if (!live) Console.WriteLine("followers' lines and voices: not live (follower_dialogue.json \"live\"; AG_FOLLOWER_VOICES=1 to build them for recording)");
        else
        {
            var before = staffLines.Count;
            InIds(0x1900, 0x1A00, "the followers' lines", () =>
            {
                foreach (var v in fDlg.GetProperty("voiceTypes").EnumerateObject()) ownVoice[v.Name] = v.Value.GetString()!;
                foreach (var person in fDlg.GetProperty("lines").EnumerateObject()) Person(person);
                foreach (var v in fDlg.GetProperty("voiceTypes").EnumerateObject()) MakeVoice(v.Name, v.Value.GetString()!);
                return 0;
            });
            var mineF = staffLines.Skip(before).ToList();
            // a voice file is named as vanilla names one: quest and topic cut to 25 characters together, the INFO's ID, the part
            string FollowerFile(string topic, uint id)
            {
                var (q, t) = (clerkQuest.EditorID!, topic);
                if (q.Length + t.Length > 25) { q = q[..10]; t = t[..Math.Min(t.Length, 25 - q.Length)]; }
                return $"{q}_{t}_{id:X8}_1.fuz".ToLowerInvariant();
            }
            File.WriteAllText(Path.Combine(npcsDir, "build", "follower_lines.json"), JsonSerializer.Serialize(mineF.Select(l => new { key = l.Key, npc = l.Clerk,
                voice = VoiceOf(l.Clerk), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
            var fMissing = mineF.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", hall.ModKey.FileName, VoiceOf(l.Clerk),
                FollowerFile(l.Topic, l.Id))));
            if (fMissing > 0 && Environment.GetEnvironmentVariable("AG_FOLLOWER_VOICES") != "1")
                Console.WriteLine($"WARNING followers' lines held out of this build: {fMissing} of {mineF.Count} voice files not in build/Sound yet");
            Console.WriteLine($"followers' lines: {mineF.Count} for {fDlg.GetProperty("lines").EnumerateObject().Count()} followers");

            // THE FOLLOWERS' OWN FOLLOWER DIALOGUE. Their own voice
            // types cost them every follower choice wherever a dialogue mod ties vanilla's follower lines to exact voice types
            // (Relationship Dialogue Overhaul does, for every humanoid line). So, as Sofia, Inigo and Lucien do, they get their own
            // follower quest: a copy of each vanilla follower topic and branch they speak in (same prompt, type, priority), holding
            // their recorded vanilla lines (vanilla_lines.json, DialogueFollower and DialogueFavorGeneric) as INFOs of ours: the
            // winning vanilla INFO with its voice-type tests swapped for GetIsID, its links pointed at our copies, and its
            // fragment done by AGHallFollowerTIF through vanilla's follower quest (so NFF still takes over). The DLL no longer adds
            // their voices to the Orc/Rough/Neutral follower lists (GuildHall.cpp), so vanilla's own follower topics never match
            // them and no choice appears twice. Spoken from the recorded takes (copyOf, no credits). Fixed IDs 0x1A80-0x1AFF
            // (merged 0x9280-0x92FF); held out until every copied file is in build/Sound (AG_FOLLOWER_VOICES=1 builds them).
            var vPath = Path.Combine(npcsDir, "..", "..", "hall-private", "npcs", "vanilla_lines.json");
            var folk = fDlg.GetProperty("voiceTypes").EnumerateObject().Select(v => v.Name).ToHashSet();
            var skyrimKey = ModKey.FromFileName("Skyrim.esm");
            var cmdSrc = JsonDocument.Parse(File.ReadAllText(vPath)).RootElement.GetProperty("lines").EnumerateArray()
                .Where(l => folk.Contains(l.GetProperty("npc").GetString()!) && l.GetProperty("plugin").GetString() == "Skyrim.esm"
                            && l.GetProperty("vanillaTopic").GetString() is "DialogueFollower" or "DialogueFavorGeneric")
                .Select(l => (Key: l.GetProperty("key").GetString()!, Npc: l.GetProperty("npc").GetString()!, Text: l.GetProperty("text").GetString()!,
                              Info: new FormKey(skyrimKey, Convert.ToUInt32(l.GetProperty("key").GetString()!.Split(':')[2], 16))))
                .ToList();
            var wanted = cmdSrc.Select(s => s.Info).ToHashSet();
            var topicOf = new Dictionary<FormKey, FormKey>();
            foreach (var t in vanilla[0].DialogTopics)
                foreach (var r in t.Responses)
                    if (wanted.Contains(r.FormKey)) topicOf[r.FormKey] = t.FormKey;
            // the player's words for each choice topic (Skyrim.esm keeps them in its strings files; these are vanilla's own)
            var prompts = new Dictionary<uint, string>
            {
                [0x0B0EE6] = "Follow me. I need your help.", [0x075083] = "Follow me.", [0x075084] = "Wait here.",
                [0x060020] = "I need to trade some things with you.", [0x026E0E] = "I need you to do something.",
                [0x026DFF] = "Yes. Let me show you.", [0x026DFD] = "No. Never mind.", [0x05C80C] = "It's time for us to part ways.",
            };
            // what vanilla's fragment in each choice topic does (Skyrim.esm's TIF__ sources, one action per topic)
            var actions = new Dictionary<uint, string>
            {
                [0x0B0EE6] = "Fragment_Recruit", [0x075083] = "Fragment_Follow", [0x075084] = "Fragment_Wait", [0x060020] = "Fragment_Trade",
                [0x026E0E] = "Fragment_FavorStart", [0x026DFD] = "Fragment_FavorEnd", [0x05C80C] = "Fragment_Dismiss",
            };
            var dialogueFollower = new FormKey(skyrimKey, 0x0750BA);
            var raceLists = new[] { 0x0D8E1Eu, 0x0D23AEu, 0x0D23ACu }.Select(i => new FormKey(skyrimKey, i)).ToHashSet();   // VoicesFollowerOrc / Rough / Neutral
            var maleKhajiit = new FormKey(skyrimKey, 0x013AEC);   // the MaleKhajiit voice type: vanilla's Khajiit followers' own lines test it exactly
            var followerVoice = new Dictionary<string, FormKey> {
                ["AGHallResidentOrc"] = new FormKey(skyrimKey, 0x0D8E1E), ["AGHallResidentRanger"] = new FormKey(skyrimKey, 0x0D23AE), ["AGHallResidentScout"] = maleKhajiit };
            var dismissed = Ed<IFactionGetter>("DismissedFollowerFaction").FormKey;
            // their road helmets (outfits kept, gaps filled), matching what each wears
            // (none for Zhasim or Ylva: a helmet looked wrong on both)
            var helmets = new Dictionary<string, string> { ["AGHallResidentOrc"] = "ArmorOrcishHelmet" };
            var cmdLines = new List<(string Key, string Npc, uint Id, string Text, string Topic, string? CopyOf)>();   // CopyOf null: a new line, recorded
            var myTopics = new Dictionary<FormKey, DialogTopic>();
            var myBranches = new Dictionary<FormKey, DialogBranch>();
            Quest? fQuest = null;
            var fInfos = new List<(DialogResponses Mine, IDialogResponsesGetter Src)>();
            InIds(0x1A80, 0x1B00, "the followers' own follower dialogue", () =>
            {
                var vq = cache.Resolve<IQuestGetter>(dialogueFollower);
                fQuest = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallFollowerQuest", Flags = Quest.Flag.StartGameEnabled, Priority = vq.Priority };
                foreach (var s in cmdSrc)
                {
                    if (!topicOf.TryGetValue(s.Info, out var tKey)) throw new Exception($"followers' dialogue: {s.Key} names no INFO of Skyrim.esm");
                    var src = cache.Resolve<IDialogResponsesGetter>(s.Info);   // the winning vanilla version (a DLC may fix one)
                    // only the lines the race follower lists let them speak: the rest (idles such as "Don't get too far ahead.")
                    // test no voice and still play from vanilla, in their voice. Any other voice test is a case to look at first
                    var voiceTests = src.Conditions.Select(c => c.Data).OfType<GetIsVoiceTypeConditionData>().Select(d => d.VoiceTypeOrList.Link.FormKey).ToList();
                    if (voiceTests.Count == 0) continue;
                    if (voiceTests.Any(v => !raceLists.Contains(v) && v != maleKhajiit)) throw new Exception($"followers' dialogue: {s.Key} tests a voice other than the follower voices ({string.Join(", ", voiceTests)})");
                    // each speaks what vanilla gives a follower of their voice: Zhasim the MaleKhajiit lines ("Khajiit will
                    // follow."), not the Neutral list's, as a vanilla Khajiit follower does
                    if (!voiceTests.Contains(followerVoice[s.Npc])) continue;
                    if (!myTopics.TryGetValue(tKey, out var mt))
                    {
                        var vt = cache.Resolve<IDialogTopicGetter>(tKey);
                        mt = vt.Duplicate(NewKey());
                        mt.Responses.Clear();
                        mt.EditorID = "AGHallFollower" + (vt.EditorID ?? $"{vt.SubtypeName}{tKey.ID:X6}");
                        mt.Quest.SetTo(fQuest);
                        var choice = vt.Subtype == DialogTopic.SubtypeEnum.Custom && vt.Name != null;   // (the favor's blocking topic has none: the NPC opens it)
                        if (choice && !prompts.TryGetValue(tKey.ID, out var pr)) throw new Exception($"followers' dialogue: no prompt for choice topic {vt.EditorID}");
                        mt.Name = choice ? prompts[tKey.ID] : null;
                        if (!vt.Branch.IsNull)
                        {
                            if (!myBranches.TryGetValue(vt.Branch.FormKey, out var mb))
                            {
                                var vb = cache.Resolve<IDialogBranchGetter>(vt.Branch.FormKey);
                                mb = vb.Duplicate(NewKey());
                                mb.EditorID = "AGHallFollower" + (vb.EditorID ?? $"Branch{vb.FormKey.ID:X6}");
                                mb.Quest.SetTo(fQuest);
                                myBranches[vt.Branch.FormKey] = mb;
                            }
                            mt.Branch.SetTo(mb);
                        }
                        myTopics[tKey] = mt;
                    }
                    var said = src.Responses.Count > 0 ? src.Responses : src.ResponseData.IsNull ? src.Responses : cache.Resolve<IDialogResponsesGetter>(src.ResponseData.FormKey).Responses;
                    if (said.Count != 1) throw new Exception($"followers' dialogue: {s.Key} speaks {said.Count} responses; only one was recorded");
                    if (said[0].Text.String != s.Text) throw new Exception($"followers' dialogue: {s.Key} says '{said[0].Text.String}' in vanilla, '{s.Text}' recorded");
                    var mine = src.Duplicate(NewKey());
                    mine.EditorID = $"AGHallFollower_{s.Npc}_{s.Info.ID:X6}";
                    mine.PreviousDialog.Clear();
                    mine.ResponseData.Clear();
                    mine.Responses.Clear();
                    var resp = said[0].DeepCopy(); resp.ResponseNumber = 1; mine.Responses.Add(resp);
                    // swap the voice tests for "is this NPC"; one inside an OR group would change the group's meaning
                    var conds = mine.Conditions.ToList();
                    for (var k = 0; k < conds.Count; k++)
                        if (conds[k].Data is GetIsVoiceTypeConditionData && (conds[k].Flags.HasFlag(Condition.Flag.OR) || (k > 0 && conds[k - 1].Flags.HasFlag(Condition.Flag.OR))))
                            throw new Exception($"followers' dialogue: {s.Key} tests a voice type inside an OR group");
                    mine.Conditions.Clear();
                    var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(Hall(s.Npc).FormKey);
                    mine.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId });
                    foreach (var c in conds) if (c.Data is not GetIsVoiceTypeConditionData) mine.Conditions.Add(c);
                    // vanilla's recruit lines test GetRelationshipRank with no target (Skyrim.esm stores 0); name the player
                    foreach (var c in mine.Conditions)
                        if (c.Data is GetRelationshipRankConditionData rr && rr.TargetNpc.Link.IsNull)
                            rr.TargetNpc.Link.SetTo(new FormKey(skyrimKey, 0x14));
                    // vanilla's fragment, done by ours on the same side of the line (begin or end)
                    if (src.VirtualMachineAdapter is { } vmad && (vmad.Scripts.Count > 0 || vmad.ScriptFragments != null))
                    {
                        if (!actions.TryGetValue(tKey.ID, out var frag)) throw new Exception($"followers' dialogue: {s.Key} has a fragment in a topic with no known action");
                        var onEnd = vmad.ScriptFragments?.OnEnd != null;
                        var sf = new ScriptFragments { FileName = "AGHallFollowerTIF" };
                        var piece = new ScriptFragment { ScriptName = "AGHallFollowerTIF", FragmentName = frag };
                        if (onEnd) sf.OnEnd = piece; else sf.OnBegin = piece;
                        mine.VirtualMachineAdapter = new DialogResponsesAdapter
                        {
                            Scripts = { new ScriptEntry { Name = "AGHallFollowerTIF", Properties = {
                                new ScriptObjectProperty { Name = "pDialogueFollower", Object = new FormLink<ISkyrimMajorRecordGetter>(dialogueFollower), Flags = ScriptProperty.Flag.Edited },
                                new ScriptObjectProperty { Name = "DismissedFollowerFaction", Object = new FormLink<ISkyrimMajorRecordGetter>(dismissed), Flags = ScriptProperty.Flag.Edited } } } },
                            ScriptFragments = sf,
                        };
                        // the road helmet, on at recruiting and off at dismissal (AGHallFollowerTIF), for those who wear one
                        if (helmets.TryGetValue(s.Npc, out var helm))
                            mine.VirtualMachineAdapter.Scripts[0].Properties.Add(new ScriptObjectProperty { Name = "Helmet",
                                Object = new FormLink<ISkyrimMajorRecordGetter>(Ed<IArmorGetter>(helm).FormKey), Flags = ScriptProperty.Flag.Edited });
                    }
                    else mine.VirtualMachineAdapter = null;
                    mt.Responses.Add(mine);
                    fInfos.Add((mine, src));
                    cmdLines.Add(($"{s.Npc}:follower:{s.Info.ID:X6}", s.Npc, mine.FormKey.ID, s.Text, mt.EditorID!, s.Key));
                }
                // links and branch starts pointed at our copies (a link to a topic we did not copy would leave our quest)
                foreach (var (mine, src) in fInfos)
                {
                    mine.LinkTo.Clear();
                    foreach (var l in src.LinkTo)
                    {
                        if (!myTopics.TryGetValue(l.FormKey, out var to)) throw new Exception($"followers' dialogue: {mine.EditorID} links to {l.FormKey}, which has no copy");
                        mine.LinkTo.Add(new FormLink<IDialogTopicGetter>(to.FormKey));
                    }
                }
                foreach (var (vKey, mb) in myBranches)
                {
                    var start = cache.Resolve<IDialogBranchGetter>(vKey).StartingTopic.FormKey;
                    if (!myTopics.TryGetValue(start, out var st)) throw new Exception($"followers' dialogue: branch {mb.EditorID} starts at {start}, which has no copy");
                    mb.StartingTopic.SetTo(st);
                }
                // WHO THEY FOLLOW (follower_dialogue.json "followGate"): Guild members only, at least
                // one rank below their own. Vanilla's "Follow me. I need your help." stays; its accept line (the one with the
                // recruit fragment) gets the bar, and beside it a refusal for each way of falling short, with the accept's own
                // vanilla conditions so it shows exactly when the accept would have. Built last, so no ID above moves.
                var recruitTopic = new FormKey(skyrimKey, 0x0B0EE6);
                if (fDlg.TryGetProperty("followGate", out var gate))
                {
                    if (!myTopics.TryGetValue(recruitTopic, out var rt)) throw new Exception("followers' dialogue: no copy of \"Follow me. I need your help.\" to gate");
                    foreach (var g in gate.EnumerateObject())
                    {
                        var accepts = fInfos.Where(f => rt.Responses.Contains(f.Mine) && f.Mine.Conditions.Any(c => c.Data is GetIsIDConditionData id && id.Object.Link.FormKey == Hall(g.Name).FormKey)
                                                         && f.Mine.VirtualMachineAdapter?.ScriptFragments is { } sf && (sf.OnBegin ?? sf.OnEnd)?.FragmentName == "Fragment_Recruit").ToList();
                        if (accepts.Count != 1) throw new Exception($"followers' dialogue: {g.Name} has {accepts.Count} recruit lines in \"Follow me. I need your help.\" (the gate expects one)");
                        var acc = accepts[0].Mine;
                        if (acc.Conditions.Count > 0 && acc.Conditions[^1].Flags.HasFlag(Condition.Flag.OR)) throw new Exception($"followers' dialogue: {acc.EditorID} ends in an OR group; the gate would join it");
                        var vanillaConds = acc.Conditions.Select(c => c.DeepCopy()).ToList();
                        var minRank = g.Value.GetProperty("minRank").GetInt32();
                        acc.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
                        if (minRank > 0) acc.Conditions.Add(GlobalIs(gRank, CompareOperator.GreaterThanOrEqualTo, minRank));
                        void Refuse(string slot, string text, params Condition[] bar)
                        {
                            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallFollower_{g.Name}_follow{char.ToUpper(slot[0])}{slot[1..]}", Flags = acc.Flags?.DeepCopy() };
                            info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
                            info.Conditions.AddRange(vanillaConds.Select(c => c.DeepCopy()));
                            info.Conditions.AddRange(bar);
                            rt.Responses.Add(info);
                            cmdLines.Add(($"{g.Name}:new:followRefuse{char.ToUpper(slot[0])}{slot[1..]}1", g.Name, info.FormKey.ID, text, rt.EditorID!, null));
                        }
                        Refuse("new", g.Value.GetProperty("notMember").GetString()!, GlobalIs(gRegistered, CompareOperator.EqualTo, 0));
                        if (minRank > 0)
                            Refuse("rank", g.Value.GetProperty("lowRank").GetString()!, GlobalIs(gRegistered, CompareOperator.EqualTo, 1), GlobalIs(gRank, CompareOperator.LessThan, minRank));
                    }
                }
                return 0;
            });
            string CmdFile(string q, string tp, uint id)
            {
                if (q.Length + tp.Length > 25) { q = q[..10]; tp = tp[..Math.Min(tp.Length, 25 - q.Length)]; }
                return $"{q}_{tp}_{id:X8}_1.fuz".ToLowerInvariant();
            }
            File.WriteAllText(Path.Combine(npcsDir, "build", "follower_cmd_lines.json"), JsonSerializer.Serialize(cmdLines.Select(l => new { key = l.Key, npc = l.Npc,
                voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", quest = fQuest!.EditorID, topic = l.Topic, text = l.Text, copyOf = l.CopyOf }), new JsonSerializerOptions { WriteIndented = true }));
            var cMissing = cmdLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", hall.ModKey.FileName, VoiceOf(l.Npc), CmdFile(fQuest!.EditorID!, l.Topic, l.Id))));
            if (cMissing > 0 && Environment.GetEnvironmentVariable("AG_FOLLOWER_VOICES") != "1")
                Console.WriteLine($"WARNING followers' own follower dialogue held out of this build: {cMissing} of {cmdLines.Count} voice files not in build/Sound yet");
            else
            {
                mod.Quests.Add(fQuest!);
                foreach (var b in myBranches.Values) mod.DialogBranches.Add(b);
                foreach (var t in myTopics.Values) mod.DialogTopics.Add(t);
            }
            Console.WriteLine($"followers' own follower dialogue: {cmdLines.Count} lines in {myTopics.Count} topics, {myBranches.Count} branches ({string.Join(", ", myTopics.Values.Select(t => t.EditorID))})");
        }
    }
    // The followers' contracts away (away_dialogue.json; SCHEDULES.md "Away on contract"):
    // a global per follower, 1 while away (the away quest's script sets it); "Have you seen ...?", a top-level choice shown
    // only then, answered by the clerks; and one idle per absentee from whoever would notice. Their own ID block
    // (0x1A00-0x1A7F, merged 0x9200-); built once live ("live", or AG_AWAY_BUILD=1 for the recording build).
    var awayPath = Path.Combine(npcsDir, "away_dialogue.json");
    if (File.Exists(awayPath))
    {
        var aDlg = JsonDocument.Parse(File.ReadAllText(awayPath)).RootElement;
        var aLive = Environment.GetEnvironmentVariable("AG_AWAY_BUILD") == "1" || (aDlg.TryGetProperty("live", out var al) && al.GetBoolean());
        if (!aLive) Console.WriteLine("contracts away: not live (away_dialogue.json \"live\"; AG_AWAY_BUILD=1 to build them for recording)");
        else
        {
            var beforeA = staffLines.Count;
            InIds(0x1A00, 0x1A80, "the contracts away", () =>
            {
                var gAway = new Dictionary<string, FormKey>();
                foreach (var w in aDlg.GetProperty("away").EnumerateObject())
                {
                    var g = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = w.Value.GetProperty("global").GetString()!, Data = 0 };
                    mod.Globals.Add(g);
                    gAway[w.Name] = g.FormKey;
                }
                foreach (var ch in aDlg.GetProperty("choices").EnumerateObject())
                {
                    var who = ch.Value.GetProperty("who").GetString()!;
                    var b = NewBranch(ch.Name);
                    var t = NewTopic(b, ch.Name, ch.Value.GetProperty("prompt").GetString()!);
                    b.StartingTopic.SetTo(t.FormKey);
                    foreach (var ans in aDlg.GetProperty("answers").EnumerateObject())
                        if (ans.Value.TryGetProperty(ch.Name, out var tx))
                            StaffPool(t, ans.Name, new() { ($"away{ch.Name}", tx.GetString()!, At(Hall(ans.Name)).Append(GlobalIs(gAway[who], CompareOperator.EqualTo, 1))
                                .Append(GlobalIs(gRegistered, CompareOperator.EqualTo, 1)).ToArray()) });   // members only
                }
                foreach (var idl in aDlg.GetProperty("idles").EnumerateObject())
                    StaffPool(idleT, idl.Name, new() { ("awayIdle", idl.Value.GetProperty("text").GetString()!,
                        At(Hall(idl.Name)).Concat(Idling(idl.Name)).Append(GlobalIs(gAway[idl.Value.GetProperty("about").GetString()!], CompareOperator.EqualTo, 1)).ToArray()) }, 4);
                // the quest that sends them out and brings them back (AGHallAwayScript, src/hall/papyrus): start-game, its script
                // given each follower's placed reference, away global, bunk marker and leaving weekday, the hall's cells, GameHour
                var days = new Dictionary<string, int> { ["Sundas"] = 0, ["Morndas"] = 1, ["Tirdas"] = 2, ["Middas"] = 3, ["Turdas"] = 4, ["Fredas"] = 5, ["Loredas"] = 6 };
                var folk = new ScriptObjectListProperty { Name = "Folk", Flags = ScriptProperty.Flag.Edited };
                var globs = new ScriptObjectListProperty { Name = "AwayGlobals", Flags = ScriptProperty.Flag.Edited };
                var homes = new ScriptObjectListProperty { Name = "HomeMarkers", Flags = ScriptProperty.Flag.Edited };
                var leave = new ScriptIntListProperty { Name = "LeaveDays", Flags = ScriptProperty.Flag.Edited };
                var cells = new ScriptObjectListProperty { Name = "HallCells", Flags = ScriptProperty.Flag.Edited };
                foreach (var w in aDlg.GetProperty("away").EnumerateObject())
                {
                    var npcEd = w.Value.GetProperty("npc").GetString()!;
                    var placed = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == npcEd + "Ref").FormKey;
                    folk.Objects.Add(new ScriptObjectProperty { Object = new FormLink<ISkyrimMajorRecordGetter>(placed) });
                    globs.Objects.Add(new ScriptObjectProperty { Object = new FormLink<ISkyrimMajorRecordGetter>(gAway[w.Name]) });
                    if (!hallNamed.TryGetValue(npcEd + "Marker", out var home)) throw new Exception($"contracts away: the hall has no {npcEd}Marker to bring {w.Name} back to");
                    homes.Objects.Add(new ScriptObjectProperty { Object = new FormLink<ISkyrimMajorRecordGetter>(home) });
                    leave.Data.Add(days[w.Value.GetProperty("leaves").GetString()!.Split(' ')[0]]);
                }
                foreach (var c in hallCells) cells.Objects.Add(new ScriptObjectProperty { Object = new FormLink<ISkyrimMajorRecordGetter>(c) });
                // everyone placed in the hall, whom the same timer frees from ambient scenes that never end (AGHallNative.StuckScenes)
                var hallFolk = new ScriptObjectListProperty { Name = "HallFolk", Flags = ScriptProperty.Flag.Edited };
                foreach (var r in cell.Persistent.OfType<PlacedNpc>().Where(r => (r.EditorID ?? "").StartsWith("AGHall") && r.EditorID!.EndsWith("Ref")))
                    hallFolk.Objects.Add(new ScriptObjectProperty { Object = new FormLink<ISkyrimMajorRecordGetter>(r.FormKey) });
                Console.WriteLine($"contracts away: {hallFolk.Objects.Count} hall people watched for stuck scenes");
                var awayQ = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallAwayQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 10 };
                awayQ.VirtualMachineAdapter = new QuestAdapter
                {
                    Scripts = { new ScriptEntry { Name = "AGHallAwayScript", Properties = { folk, globs, homes, leave, cells, hallFolk,
                        new ScriptObjectProperty { Name = "GameHour", Object = new FormLink<ISkyrimMajorRecordGetter>(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x38)), Flags = ScriptProperty.Flag.Edited } } } },
                };
                mod.Quests.Add(awayQ);
                return 0;
            });
            var mineA = staffLines.Skip(beforeA).ToList();
            File.WriteAllText(Path.Combine(npcsDir, "build", "away_lines.json"), JsonSerializer.Serialize(mineA.Select(l => new { key = l.Key, npc = l.Clerk,
                voice = VoiceOf(l.Clerk), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
            string AwayFile(string topic, uint id)
            {
                var (q, t) = (clerkQuest.EditorID!, topic);
                if (q.Length + t.Length > 25) { q = q[..10]; t = t[..Math.Min(t.Length, 25 - q.Length)]; }
                return $"{q}_{t}_{id:X8}_1.fuz".ToLowerInvariant();
            }
            var aMissing = mineA.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", hall.ModKey.FileName, VoiceOf(l.Clerk), AwayFile(l.Topic, l.Id))));
            if (aMissing > 0 && Environment.GetEnvironmentVariable("AG_AWAY_BUILD") != "1")
                Console.WriteLine($"WARNING contracts away held out of this build: {aMissing} of {mineA.Count} voice files not in build/Sound yet");
            Console.WriteLine($"contracts away: {mineA.Count} lines, {aDlg.GetProperty("choices").EnumerateObject().Count()} choices");
        }
    }
}

// The Guild conversations (guild_talk.json): one top-level branch for Willem, Merila and
// the clerks. An answer offers its own follow-ups and "Let's talk about something else.", which goes up one level; an
// answer with no follow-ups offers the list it was picked from again (the first build mixed
// every follow-up in with the choices above it). The back choice's records come after every group's, so adding them moved
// nothing; until each of its replies is approved and recorded the old links stay. An answer longer than vanilla's 150 characters is several responses in one INFO, each with its own voice file. Anyone can
// ask at any hour, the clerks too (only the counter itself keeps hours); a node's "gate" narrows that.
// Own ID block (0x1000 here, 0x8800 merged), so nothing
// above moves these IDs. Held out of the plugin until each voice file is in build/Sound, as the staff's were; AG_TALK_BUILD=1
// builds them regardless. A merge writes talk_lines.json, whose IDs name the voice files, whether or not they are held out.
// The same builder makes the staff's own conversations (staff_talk.json, staff_talk_export.py) in a block of their own
// after room 5's: those always take the back choice (no old links to keep), and add rank steps ('rank', the lowest rank
// that hears the answer), their locked replies below it ('lock', after the list it came from) and
// 'needs' (a resident who must be alive).
var lateQuests = new List<(GetQuestCompletedConditionData Data, string Quest, DialogResponses Info)>();
var lateGlobals = new List<(GetGlobalValueConditionData Data, string Global, DialogResponses Info)>();
void BuildTalk(string talkPath, uint block, string what, string linesName, bool staff)
{
    if (!File.Exists(talkPath)) return;
    next = Math.Max(next, block);
    var gMissivesIn = new FormKey(agEsp, 0xFDB);   // AG_MissivesInstalledGlobal: the DLL, from MissiveWatch::Active()
    var gNoticesIn = new FormKey(agEsp, 0xFDC);    // AG_NoticeBoardInstalledGlobal: the DLL, from NoticeWatch::Active()
    Condition[] Installed(string version) => version switch
    {
        "" => Array.Empty<Condition>(),
        "both" => new Condition[] { GlobalIs(gMissivesIn, CompareOperator.EqualTo, 1), GlobalIs(gNoticesIn, CompareOperator.EqualTo, 1) },
        "missives" => new Condition[] { GlobalIs(gMissivesIn, CompareOperator.EqualTo, 1), GlobalIs(gNoticesIn, CompareOperator.EqualTo, 0) },
        "notices" => new Condition[] { GlobalIs(gMissivesIn, CompareOperator.EqualTo, 0), GlobalIs(gNoticesIn, CompareOperator.EqualTo, 1) },
        "none" => new Condition[] { GlobalIs(gMissivesIn, CompareOperator.EqualTo, 0), GlobalIs(gNoticesIn, CompareOperator.EqualTo, 0) },
        _ => throw new Exception($"guild_talk.json: unknown version {version}"),
    };
    Condition Gate(string g) => g switch
    {
        "member" => GlobalIs(gRegistered, CompareOperator.EqualTo, 1),
        "belowS" => GlobalIs(gRank, CompareOperator.LessThan, 5),
        _ => throw new Exception($"{what}: unknown gate {g}"),
    };
    string? OpenedBy(JsonElement n) => n.GetProperty("says").EnumerateObject().SelectMany(w => w.Value.EnumerateObject())
        .Select(v => v.Name).FirstOrDefault(v => v.StartsWith("opened:"))?[7..];
    Condition QuestDone(string quest, bool done, DialogResponses info)
    {
        var q = new GetQuestCompletedConditionData();
        // one of the hall's own quests (Nessa's Steady Hands) is built later in this run: linked before the write, with whileOpen's
        if (quest.StartsWith("AGHall")) lateQuests.Add((q, quest, info));
        else q.Quest.Link.SetTo(Ed<IQuestGetter>(quest).FormKey);
        return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = done ? 1 : 0, Data = q };
    }
    // rank steps: AG_PlayerRankGlobal 0..5 = E..S
    int RankOf(string r) => "EDCBAS".IndexOf(r) is var i and >= 0 ? i : throw new Exception($"{what}: unknown rank {r}");
    string? RankAt(JsonElement n) => n.TryGetProperty("rank", out var r) && r.ValueKind == JsonValueKind.String ? r.GetString() : null;
    // needs: a resident alive (GetDead == 0 on his placed ref)
    Condition Alive(string ed)
    {
        var d = new GetDeadConditionData { RunOnType = Condition.RunOnType.Reference };
        d.Reference.SetTo(cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == ed + "Ref").FormKey);
        return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d };
    }
    IEnumerable<Condition> Needs(JsonElement n) => n.TryGetProperty("needs", out var nd) ? nd.EnumerateArray().Select(x => Alive(x.GetString()!)) : Array.Empty<Condition>();
    // whileOpen: quests that must not be completed yet (Cassius on Caralion: dead or his quest complete, no choice).
    // A quest built later in this run (AGHallCaralionQuest) is linked just before the write, in LinkLateQuests.
    IEnumerable<Condition> WhileOpen(JsonElement n, DialogResponses info) => n.TryGetProperty("whileOpen", out var wo) ? wo.EnumerateArray().Select(x =>
    {
        var d = new GetQuestCompletedConditionData();
        lateQuests.Add((d, x.GetString()!, info));
        return (Condition)new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d };
    }).ToList() : Array.Empty<Condition>();
    // until: a global that ends the choice once it is 1 (Nessa's bow, AGHallNessaQuestDoneGlobal: gone once her quest is done).
    // The global is made later in this run, so it is linked just before the write, with lateQuests.
    IEnumerable<Condition> Until(JsonElement n, DialogResponses info)
    {
        if (!n.TryGetProperty("until", out var un)) return Array.Empty<Condition>();
        var d = new GetGlobalValueConditionData();
        lateGlobals.Add((d, un.GetString()!, info));
        return new Condition[] { new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d } };
    }
    var talkBranches = new List<DialogBranch>();
    var talkTopics = new List<DialogTopic>();
    var talkLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic)>();
    var backLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic)>();
    var backTopicsAll = new List<DialogTopic>();
    var talkLinks = new List<(DialogResponses Info, Func<bool, List<DialogTopic>> Links)>();   // filled once we know whether the back choice ships
    var talkGroups = new List<Action>();
    foreach (var group in JsonDocument.Parse(File.ReadAllText(talkPath)).RootElement.GetProperty("groups").EnumerateArray())
    {
        var stem = group.GetProperty("stem").GetString()!;
        var nodes = group.GetProperty("nodes").EnumerateArray().ToList();
        string? Parent(JsonElement n) => n.GetProperty("parent").GetString();
        string Id(JsonElement n) => n.GetProperty("id").GetString()!;
        JsonElement Node(string id) => nodes.Single(x => Id(x) == id);
        var root = nodes.Single(n => Parent(n) == null);
        // "trunk": "<ids block>": a node of the group that is a choice of its own in the NPC's list, not under the group's top
        // (Nessa's bow): its own top-level branch, in that block so no other ID moves; it and its follow-ups keep their IDs
        bool IsTrunk(JsonElement n) => n.TryGetProperty("trunk", out _);
        string? Up(JsonElement n) => IsTrunk(n) ? null : Parent(n);
        var hasBack = group.TryGetProperty("back", out var back);
        var backTopics = new Dictionary<string, DialogTopic>();
        var branch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallTalkBranch{stem}", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel,
        };
        talkBranches.Add(branch);
        var topics = nodes.ToDictionary(Id, n => new DialogTopic(BlockOf(n) is { } tb ? KeyIn(tb) : NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallTalk{Id(n)}", Name = n.GetProperty("prompt").GetString(), Priority = 50, Branch = branch.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
            Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
        });
        branch.StartingTopic.SetTo(topics[Id(root)].FormKey);
        foreach (var tn in nodes.Where(IsTrunk))
        {
            var tb = new DialogBranch(KeyIn(Convert.ToUInt32(tn.GetProperty("trunk").GetString(), 16)), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallTalkBranch{stem}{Id(tn)}", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel,
            };
            tb.StartingTopic.SetTo(topics[Id(tn)].FormKey);
            topics[Id(tn)].Branch = tb.ToNullableLink();
            talkBranches.Add(tb);
        }
        IEnumerable<string> Children(string id) => nodes.Where(n => Parent(n) == id && !IsTrunk(n)).Select(Id);
        // a list of choices: those under x, and below the top the back choice to the list x was picked from ("^" + that node)
        // (from the top answer, "^*": back to the NPC's own list; "*" is that list, which offers nothing of ours)
        List<string> Menu(string x) => x == "*" ? new List<string>() : Children(x).Concat(Up(Node(x)) is { } up ? new[] { "^" + up } : new[] { "^*" }).ToList();
        // after an answer: its own follow-ups, or with none the list it was picked from. "noRepeat": that list without the
        // question just answered, for one that makes no sense asked twice in a row (Nessa's EL2c: its answer leads on)
        bool NoRepeat(JsonElement n) => n.TryGetProperty("noRepeat", out var nr) && nr.GetBoolean();
        List<string> After(JsonElement n) => Children(Id(n)).Any() || Up(n) == null ? Menu(Id(n)) : Menu(Up(n)!).Where(o => !NoRepeat(n) || o != Id(n)).ToList();
        List<DialogTopic> Resolve(IEnumerable<string> offer) => offer.Select(o => o[0] == '^' ? backTopics[o[1..]] : topics[o]).ToList();
        // the old links (before the back choice): its own follow-ups first, then the choices it came from
        List<string> Offers(JsonElement n)
        {
            var offer = Children(Id(n)).ToList();
            for (var at = Up(n); at != null; at = Up(nodes.Single(x => Id(x) == at)))
            {
                offer.AddRange(Children(at).Where(c => !offer.Contains(c)));
                if (at == Id(root) || offer.Count > 1) break;
            }
            return offer;
        }
        foreach (var n in nodes)
        {
            var t = topics[Id(n)];
            var gates = n.GetProperty("gate").EnumerateArray().Select(g => Gate(g.GetString()!)).ToList();
            foreach (var who in n.GetProperty("says").EnumerateObject())
                foreach (var version in who.Value.EnumerateObject())
                {
                    var suffix = version.Name == "" ? "" : version.Name.StartsWith("opened:") ? ".opened" : $".{version.Name}";
                    // "openedIds": an "opened:" answer added after the node's others were recorded takes its ID in that block,
                    // so no later line of the tree moves (Margot's MA3 after Nessa's quest)
                    var vKey = version.Name.StartsWith("opened:") && n.TryGetProperty("openedIds", out var oi) ? KeyIn(Convert.ToUInt32(oi.GetString(), 16))
                        : BlockOf(n) is { } ib ? KeyIn(ib) : NewKey();
                    var info = new DialogResponses(vKey, SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{who.Name}_talk_{Id(n)}{suffix.Replace('.', '_')}", Flags = new DialogResponseFlags() };
                    var part = 0;
                    foreach (var text in version.Value.EnumerateArray().Select(p => p.GetString()!))
                    {
                        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = (byte)++part });
                        talkLines.Add(($"{who.Name}:talk:{Id(n)}{suffix}#{part}", who.Name, info.FormKey.ID, part, text, t.EditorID!));
                    }
                    info.Conditions.AddRange(At(Hall(who.Name)));
                    foreach (var g in gates) info.Conditions.Add(g.DeepCopy());
                    // "opened:<quest>": the answer once that quest is completed, at any rank (Ghrulek's GH3 and The Cursed Tribe);
                    // the node's other answers then wait for it to be not completed
                    if (version.Name.StartsWith("opened:")) info.Conditions.Add(QuestDone(version.Name[7..], true, info));
                    else
                    {
                        info.Conditions.AddRange(Installed(version.Name));
                        if (OpenedBy(n) is { } oq) info.Conditions.Add(QuestDone(oq, false, info));
                    }
                    info.Conditions.AddRange(Needs(n));
                    info.Conditions.AddRange(WhileOpen(n, info));
                    info.Conditions.AddRange(Until(n, info));
                    // "site": a topic for one hall site only (2: Solitude), so its choice shows only there
                    if (n.TryGetProperty("site", out var st)) info.Conditions.Add(AtSite(st.GetInt32()));
                    if (RankAt(n) is { } rank && !version.Name.StartsWith("opened:")) info.Conditions.Add(GlobalIs(gRank, CompareOperator.GreaterThanOrEqualTo, RankOf(rank)));
                    var node = n;
                    talkLinks.Add((info, withBack => withBack && hasBack ? Resolve(After(node)) : Offers(node).Select(o => topics[o]).ToList()));
                    if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
                    t.Responses.Add(info);
                }
            // a locked reply taken out after it was recorded: "lock": ["<npc>", ...] keeps its ID, one per speaker, so no later
            // line of the tree moves (recorded voice files are named by ID); no record is made
            if (n.TryGetProperty("lock", out var lr) && lr.ValueKind == JsonValueKind.Array && BlockOf(n) is null)
                foreach (var _ in lr.EnumerateArray()) NewKey();
            // below its rank: the locked reply, in the same topic, and the list it was picked from again
            if (n.TryGetProperty("lock", out var lk) && lk.ValueKind == JsonValueKind.Object)
                foreach (var who in lk.EnumerateObject())
                {
                    // "lockIds": a locked reply added after the tree was recorded takes its ID in that block, so no later line moves
                    // (Nessa's EL2c below rank C)
                    var lKey = n.TryGetProperty("lockIds", out var li) ? KeyIn(Convert.ToUInt32(li.GetString(), 16)) : BlockOf(n) is { } lb ? KeyIn(lb) : NewKey();
                    var info = new DialogResponses(lKey, SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{who.Name}_talk_{Id(n)}lock", Flags = new DialogResponseFlags() };
                    var part = 0;
                    foreach (var text in who.Value.EnumerateArray().Select(p => p.GetString()!))
                    {
                        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = (byte)++part });
                        talkLines.Add(($"{who.Name}:talk:{Id(n)}lock#{part}", who.Name, info.FormKey.ID, part, text, t.EditorID!));
                    }
                    info.Conditions.AddRange(At(Hall(who.Name)));
                    foreach (var g in gates) info.Conditions.Add(g.DeepCopy());
                    info.Conditions.AddRange(Needs(n));
                    info.Conditions.AddRange(WhileOpen(n, info));
                    info.Conditions.Add(GlobalIs(gRank, CompareOperator.LessThan, RankOf(RankAt(n) ?? throw new Exception($"{what}: {Id(n)} has a lock but no rank"))));
                    if (OpenedBy(n) is { } lq) info.Conditions.Add(QuestDone(lq, false, info));   // (no lock once the quest has opened it)
                    var from = Parent(n) ?? throw new Exception($"{what}: the root {Id(n)} cannot be locked");
                    talkLinks.Add((info, _ => Resolve(Menu(from).Where(o => !NoRepeat(n) || o != Id(n)))));
                    if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
                    t.Responses.Add(info);
                }
        }
        talkTopics.AddRange(topics.Values);
        // the back choice, one topic per list it returns to, each speaker's reply in it; made after every group's records
        if (hasBack) talkGroups.Add(() =>
        {
            var ups = new HashSet<string>();
            var todo = new Queue<string>(nodes.SelectMany(After));
            while (todo.Count > 0)
            {
                var o = todo.Dequeue();
                if (o[0] != '^' || !ups.Add(o[1..])) continue;
                foreach (var x in Menu(o[1..])) todo.Enqueue(x);
            }
            foreach (var x in nodes.Select(Id).Where(ups.Contains))
            {
                uint? bb = Node(x).TryGetProperty("backIds", out var bi) ? Convert.ToUInt32(bi.GetString(), 16) : null;
                FormKey BackKey() => bb is { } v ? KeyIn(v) : NewKey();
                var t = new DialogTopic(BackKey(), SkyrimRelease.SkyrimSE)
                {
                    EditorID = $"AGHallTalkBack{x}", Name = back.GetProperty("prompt").GetString(), Priority = 50, Branch = branch.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
                    Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
                };
                foreach (var who in back.GetProperty("says").EnumerateObject())
                {
                    var text = who.Value.GetString()!;
                    var info = new DialogResponses(BackKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{who.Name}_talk_back{x}", Flags = new DialogResponseFlags() };
                    info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
                    backLines.Add(($"{who.Name}:talk:back{x}#1", who.Name, info.FormKey.ID, 1, text, t.EditorID!));
                    info.Conditions.AddRange(At(Hall(who.Name)));
                    var to = x;
                    talkLinks.Add((info, _ => Resolve(Menu(to))));
                    if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
                    t.Responses.Add(info);
                }
                backTopics[x] = t;
                backTopicsAll.Add(t);
            }
            // back from the top answer: the same choice and reply, linking nowhere, so the game shows the NPC's own list again;
            // in its own block (topNext), so the IDs of every record made before it stay as they were
            if (ups.Contains("*"))
            {
                var t = new DialogTopic(Key(topNext++), SkyrimRelease.SkyrimSE)
                {
                    EditorID = $"AGHallTalkBackTop{stem}", Name = back.GetProperty("prompt").GetString(), Priority = 50, Branch = branch.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
                    Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
                };
                foreach (var who in back.GetProperty("says").EnumerateObject())
                {
                    var text = who.Value.GetString()!;
                    var info = new DialogResponses(Key(topNext++), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{who.Name}_talk_backTop{stem}", Flags = new DialogResponseFlags() };
                    info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
                    backLines.Add(($"{who.Name}:talk:backTop{stem}#1", who.Name, info.FormKey.ID, 1, text, t.EditorID!));
                    info.Conditions.AddRange(At(Hall(who.Name)));
                    if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
                    t.Responses.Add(info);
                }
                backTopics["*"] = t;
                backTopicsAll.Add(t);
                if (topNext > 0x1800) throw new Exception($"the talks' back-from-the-top ran to 0x{topNext:X}, past its block's end at 0x1800");
            }
        });
    }
    foreach (var g in talkGroups) g();
    CheckTakes(talkLines.Concat(backLines).Select(l => (l.Key, l.Id)));
    string TalkFile(string topic, uint id, int part)
    {
        var (q, t) = (clerkQuest.EditorID!, topic);
        if (q.Length + t.Length > 25) { q = q[..10]; t = t[..Math.Min(t.Length, 25 - q.Length)]; }
        return $"{q}_{t}_{id:X8}_{part}.fuz".ToLowerInvariant();
    }
    uint Merged(uint id) => id >= 0x8000 ? id : idBase + id;
    int Missing(IEnumerable<(string Key, string Npc, uint Id, int Part, string Text, string Topic)> lines) =>
        lines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc), TalkFile(l.Topic, Merged(l.Id), l.Part))));
    var forced = Environment.GetEnvironmentVariable("AG_TALK_BUILD") == "1";
    var talkMissing = Missing(talkLines);
    var backMissing = Missing(backLines);
    // (the staff's talks: the back choice always, and its replies count with the rest, so nothing ships half voiced)
    var withBack = backLines.Count > 0 && (staff || backMissing == 0 || forced);
    if (staff) { talkMissing += backMissing; backMissing = 0; }
    foreach (var (info, links) in talkLinks) foreach (var t in links(withBack)) info.LinkTo.Add(new FormLink<IDialogTopicGetter>(t.FormKey));
    if (talkMissing == 0 || forced)
    {
        foreach (var b in talkBranches) mod.DialogBranches.Add(b);
        foreach (var t in talkTopics) mod.DialogTopics.Add(t);
        if (withBack) foreach (var t in backTopicsAll) mod.DialogTopics.Add(t);
        Console.WriteLine($"{what}: {talkTopics.Count} topics, {talkLines.Count} spoken parts; back choice: " +
            (withBack ? $"{backTopicsAll.Count} topics, {backLines.Count} replies" : backLines.Count == 0 ? "none approved yet, old links" : $"held, {backMissing} of {backLines.Count} voice files missing, old links"));
    }
    else Console.WriteLine($"WARNING {what} held out of this build: {talkMissing} of {talkLines.Count + (staff ? backLines.Count : 0)} voice files not in build/Sound yet");
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", linesName), JsonSerializer.Serialize(talkLines.Concat(backLines).Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", response = l.Part, quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
}
BuildTalk(Path.Combine(npcsDir, "guild_talk.json"), 0x1000u, "guild talk", "talk_lines.json", false);

// Room 5 as the player's home (BACKLOG.md, plans/room5-home.md). Willem sells Caralion's old room
// once Caralion is gone: dead, or AGHallCaralionGoneGlobal set by his own quest when he leaves Skyrim (not written yet).
// Then any spouse can be asked to live at the hall: AG's own topic beside vanilla's house choices, answered in vanilla's
// own recorded move lines, so no vanilla record is overridden (Spouses Can Live Everywhere and Hearthfire Multiple
// Adoptions both replace RelationshipMarriageFIN's script). A spouse from outside goes into AGHallHomeQuest's alias (room 5
// by night, the hall by day); the hall's own folk keep their routines and only sleep in room 5. Whichever, the packages
// read FIN's SpouseCurrentHome, which the move sets to 99 and vanilla overwrites when it moves the spouse to a house, so
// they let go by themselves. Own ID block (0x1400 here, 0x8C00 merged). Held out until npcs/room5.json is approved and
// Willem's lines are recorded (AG_TALK_BUILD=1 builds it regardless); the spouse's side needs no recording.
var room5Path = Path.Combine(npcsDir, "room5.json");
if (File.Exists(room5Path))
{
    next = Math.Max(next, 0x1400u);
    var r5 = JsonDocument.Parse(File.ReadAllText(room5Path)).RootElement;
    var forced5 = Environment.GetEnvironmentVariable("AG_TALK_BUILD") == "1";
    var approved5 = r5.GetProperty("approved").GetBoolean() || forced5;
    var skyrim = ModKey.FromFileName("Skyrim.esm");
    var playerRef = new FormKey(skyrim, 0x14);
    ConditionFloat C(ConditionData d, CompareOperator op, float v, bool or = false) =>
        new() { CompareOperator = op, ComparisonValue = v, Data = d, Flags = or ? Condition.Flag.OR : 0 };
    ConditionData OnRef(ConditionData d, FormKey r) { d.RunOnType = Condition.RunOnType.Reference; d.Reference.SetTo(r); return d; }
    FormKey RefOf(string npcEd) => cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == npcEd + "Ref").FormKey;
    FormKey HallRef(string ed) => hallNamed.TryGetValue(ed, out var k) ? k : throw new Exception($"room 5: {ed} is not in the hall's plugin");
    var fin = Ed<IQuestGetter>("RelationshipMarriageFIN");
    var married = Ed<IFactionGetter>("PlayerMarriedFaction");
    ConditionData AtHall() { var d = new GetVMQuestVariableConditionData { VariableName = "::SpouseCurrentHome_var" }; d.Quest.Link.SetTo(fin.FormKey); return d; }
    ConditionData InFaction(FormKey f) { var d = new GetInFactionConditionData(); d.Faction.Link.SetTo(f); return d; }

    var gGone = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionGoneGlobal", Data = 0 };
    mod.Globals.Add(gGone);
    var folk = new FormList(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallFolkList" };
    foreach (var n in sched.GetProperty("npcs").EnumerateObject()) folk.Items.Add(new FormLink<ISkyrimMajorRecordGetter>(Hall(n.Name).FormKey));
    mod.FormLists.Add(folk);
    var homeQuest = new Quest(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallHomeQuest", Name = "Guild Hall Home", Flags = Quest.Flag.StartGameEnabled, Priority = 60,
    };
    mod.Quests.Add(homeQuest);

    // the spouse's packages: by night the double bed (near reference, as Hearthfire's room-scale homes), by day the hall
    // around the tavern; both only while FIN's SpouseCurrentHome says the hall
    var bed = HallRef("AGHallBedRoom5");   // (room 5 is one double bed from the start, Caralion's)
    Package SpousePkg(string kind, string ed, FormKey at, uint radius, int hour, int hours)
    {
        var pk = (Package)pkgSrc[kind].Duplicate(NewKey());
        pk.EditorID = ed; pk.Conditions.Clear(); pk.OwnerQuest.Clear();   // (no vanilla owner quest on a copy: see Make1)
        pk.ScheduleHour = (sbyte)hour; pk.ScheduleMinute = (sbyte)(hour < 0 ? -1 : 0); pk.ScheduleDurationInMinutes = hours * 60;
        pk.ScheduleDayOfWeek = Package.DayOfWeek.Any;
        ((PackageDataLocation)pk.Data[0]).Location = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(at) }, Radius = radius };
        pk.Conditions.Add(C(AtHall(), CompareOperator.EqualTo, 99));
        mod.Packages.Add(pk);
        return pk;
    }
    var sleep5 = SpousePkg("sleep", "AGHallHomeSpouseSleep22", bed, 150, 22, 8);
    var day5 = SpousePkg("leisure", "AGHallHomeSpouseHall", HallRef("AGHallSpotTavern"), 1500, -1, 0);
    var spouseAlias = new QuestAlias { ID = 0, Name = "Spouse", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved };
    spouseAlias.PackageData.Add(sleep5.ToLink<IPackageGetter>());
    spouseAlias.PackageData.Add(day5.ToLink<IPackageGetter>());
    homeQuest.Aliases.Add(spouseAlias);
    homeQuest.NextAliasID = 1;   // (ANAM: every vanilla quest with aliases carries it, and Wrye Bash fails to read one without)
    // the hall's own folk: their own sleep block, in the double, ahead of their usual one, while married and at the hall
    foreach (var n in sched.GetProperty("npcs").EnumerateObject())
    {
        var s = n.Value.GetProperty("blocks").EnumerateArray().First(b => b.GetProperty("do").GetString() == "sleep");
        var pk = SpousePkg("sleep", $"{n.Name}PkgSleepRoom5", bed, 150, s.GetProperty("at").GetInt32(), s.GetProperty("hours").GetInt32());
        pk.Conditions.Add(C(InFaction(married.FormKey), CompareOperator.EqualTo, 1));
        Hall(n.Name).Packages.Insert(0, pk.ToLink<IPackageGetter>());
    }

    // "Let's live at the Guild Hall.": one reply per vanilla marriage voice list, each sharing vanilla's own move reply
    // (RelationshipMarriageFINWhiterunHouse's), so every vanilla spouse answers in their own recorded voice
    var homeBranch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallHomeBranch", Quest = homeQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel,
    };
    var homeTopic = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallHomeTopic", Name = r5.GetProperty("home").GetProperty("prompt").GetString(), Priority = 50,
        Branch = homeBranch.ToNullableLink(), Quest = homeQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    homeBranch.StartingTopic.SetTo(homeTopic.FormKey);
    var adoption = Ed<IQuestGetter>("BYOHRelationshipAdoption");
    foreach (var v in Ed<IDialogTopicGetter>("RelationshipMarriageFINWhiterunHouse").Responses)
    {
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallInfo_home_{v.FormKey.ID:X6}", Flags = new DialogResponseFlags(),
            ResponseData = new FormLinkNullable<IDialogResponsesGetter>(v.ResponseData.FormKeyNullable ?? v.FormKey),
            VirtualMachineAdapter = new DialogResponsesAdapter
            {
                Scripts = { new ScriptEntry { Name = "AG_TIF_HallHomeMove", Properties = {
                    new ScriptObjectProperty { Name = "MarriageFIN", Object = fin.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited },
                    new ScriptObjectProperty { Name = "Spouse", Object = homeQuest.ToLink<ISkyrimMajorRecordGetter>(), Alias = 0, Flags = ScriptProperty.Flag.Edited },
                    new ScriptObjectProperty { Name = "HallFolk", Object = folk.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited } } } },
                ScriptFragments = new ScriptFragments
                {
                    FileName = "AG_TIF_HallHomeMove",
                    OnEnd = new ScriptFragment { ScriptName = "AG_TIF_HallHomeMove", FragmentName = "Fragment_0" },
                },
            },
        };
        foreach (var c in v.Conditions.Where(c => c.Data is IGetIsVoiceTypeConditionDataGetter)) info.Conditions.Add(c.DeepCopy());
        info.Conditions.Add(C(InFaction(married.FormKey), CompareOperator.EqualTo, 1));
        info.Conditions.Add(C(OnRef(InFaction(room5.FormKey), playerRef), CompareOperator.EqualTo, 1));
        info.Conditions.Add(C(AtHall(), CompareOperator.NotEqualTo, 99));
        var running = new GetQuestRunningConditionData(); running.Quest.Link.SetTo(adoption.FormKey);
        info.Conditions.Add(C(running, CompareOperator.EqualTo, 0));   // (Hearthfire's adopted children can't come to the hall)
        if (homeTopic.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(homeTopic.Responses[^1].FormKey);
        homeTopic.Responses.Add(info);
    }

    // Willem: "About Caralion's old room...", once Caralion is gone and while the room isn't the player's
    var w = r5.GetProperty("willem");
    var gm = Hall("AGHallGuildMaster");
    var r5Branch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallRoom5Branch", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel,
    };
    DialogTopic R5Topic(string ed, string prompt) => new(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = ed, Name = prompt, Priority = 50, Branch = r5Branch.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var tOffer = R5Topic("AGHallRoom5Offer", w.GetProperty("offer").GetProperty("prompt").GetString()!);
    var tTake = R5Topic("AGHallRoom5Take", w.GetProperty("take").GetProperty("prompt").GetString()!);
    var tLater = R5Topic("AGHallRoom5Later", w.GetProperty("later").GetProperty("prompt").GetString()!);
    r5Branch.StartingTopic.SetTo(tOffer.FormKey);
    var r5Lines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic)>();
    DialogResponses R5Line(DialogTopic t, string slot, IEnumerable<Condition> extra)
    {
        var text = w.GetProperty(slot).GetProperty("text").GetString()!;
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_AGHallGuildMaster_room5_{slot}", Flags = new DialogResponseFlags() };
        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        info.Conditions.AddRange(At(gm));
        info.Conditions.AddRange(extra);
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
        r5Lines.Add(($"AGHallGuildMaster:room5:{slot}#1", "AGHallGuildMaster", info.FormKey.ID, 1, text, t.EditorID!));
        return info;
    }
    ConditionData PlayerGold() { var d = new GetItemCountConditionData(); d.ItemOrList.Link.SetTo(new FormKey(skyrim, 0xF)); return OnRef(d, playerRef); }
    var dead = OnRef(new GetDeadConditionData(), RefOf("AGHallResidentNoble"));
    var offer = R5Line(tOffer, "offer", new Condition[] { C(dead, CompareOperator.EqualTo, 1, or: true), GlobalIs(gGone.FormKey, CompareOperator.EqualTo, 1),
        C(OnRef(InFaction(room5.FormKey), playerRef), CompareOperator.EqualTo, 0) });
    offer.LinkTo.Add(new FormLink<IDialogTopicGetter>(tTake.FormKey));
    offer.LinkTo.Add(new FormLink<IDialogTopicGetter>(tLater.FormKey));
    var price = r5.GetProperty("price").GetInt32();
    var take = R5Line(tTake, "take", new Condition[] { C(PlayerGold(), CompareOperator.GreaterThanOrEqualTo, price) });
    take.VirtualMachineAdapter = new DialogResponsesAdapter
    {
        Scripts = { new ScriptEntry { Name = "AG_TIF_HallRoom5Buy", Properties = {
            new ScriptObjectProperty { Name = "Gold", Object = new FormLink<ISkyrimMajorRecordGetter>(new FormKey(skyrim, 0xF)), Flags = ScriptProperty.Flag.Edited },
            new ScriptIntProperty { Name = "Price", Data = price, Flags = ScriptProperty.Flag.Edited },
            new ScriptObjectProperty { Name = "Room5Faction", Object = room5.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited },
            new ScriptObjectProperty { Name = "Bed", Object = new FormLink<ISkyrimMajorRecordGetter>(HallRef("AGHallBedRoom5")), Flags = ScriptProperty.Flag.Edited },
            new ScriptObjectProperty { Name = "PlayerBedOwnership", Object = new FormLink<ISkyrimMajorRecordGetter>(new FormKey(skyrim, 0xF2073)), Flags = ScriptProperty.Flag.Edited },
            new ScriptObjectProperty { Name = "Chest", Object = new FormLink<ISkyrimMajorRecordGetter>(HallRef("AGHallChestRoom5")), Flags = ScriptProperty.Flag.Edited } } } },
        ScriptFragments = new ScriptFragments
        {
            FileName = "AG_TIF_HallRoom5Buy",
            OnEnd = new ScriptFragment { ScriptName = "AG_TIF_HallRoom5Buy", FragmentName = "Fragment_0" },
        },
    };
    R5Line(tTake, "nofee", new Condition[] { C(PlayerGold(), CompareOperator.LessThan, price) });
    R5Line(tLater, "later", Array.Empty<Condition>());
    CheckTakes(r5Lines.Select(l => (l.Key, l.Id)));
    string R5File(string topic, uint id) { var (q, t) = (clerkQuest.EditorID!, topic); if (q.Length + t.Length > 25) { q = q[..10]; t = t[..Math.Min(t.Length, 25 - q.Length)]; } return $"{q}_{t}_{id:X8}_1.fuz".ToLowerInvariant(); }
    var r5Missing = r5Lines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc), R5File(l.Topic, l.Id >= 0x8000 ? l.Id : idBase + l.Id))));
    if (approved5)
    {
        mod.DialogBranches.Add(homeBranch); mod.DialogTopics.Add(homeTopic);
        Console.WriteLine($"room 5: the spouse's home, {homeTopic.Responses.Count} replies (vanilla's voices), 2 spouse packages, {folk.Items.Count} hall-folk sleep packages");
    }
    else Console.WriteLine("room 5: the spouse's home held out of this build (npcs/room5.json not approved yet)");
    if (approved5 && (r5Missing == 0 || forced5))
    {
        mod.DialogBranches.Add(r5Branch); foreach (var t in new[] { tOffer, tTake, tLater }) mod.DialogTopics.Add(t);
        Console.WriteLine($"room 5: Willem's sale, {r5Lines.Count} lines");
    }
    else Console.WriteLine($"room 5: Willem's sale held out of this build ({(approved5 ? $"{r5Missing} of {r5Lines.Count} voice files missing" : "not approved yet")})");
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "room5_lines.json"), JsonSerializer.Serialize(r5Lines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", response = l.Part, quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
}

// The staff's own conversations ("Tell me about yourself", members only, rank steps with locked
// replies): the talk builder above, own ID block (0x1600 here, 0x8E00 merged), held out until every voice file is in.
if (next > 0x1600) throw new Exception($"room 5 ran to 0x{next:X}, into the staff talk's block at 0x1600");
BuildTalk(Path.Combine(npcsDir, "staff_talk.json"), 0x1600u, "staff talk", "staff_talk_lines.json", true);

// Nessa at her archery practice (nessa_basement.json): while her archery package runs, "Tell me
// about yourself." is put off ("Now's not a good time.", ahead of her story in its topic), and "What are you doing down
// here?" is asked, answered by whether her own quest is done (AGHallNessaQuestDoneGlobal, for that quest to set). After the
// staff talk's records, ahead of Caralion's quest's block, so no recorded line moves.
var nbPath = Path.Combine(npcsDir, "nessa_basement.json");
if (File.Exists(nbPath))
{
    var nb = JsonDocument.Parse(File.ReadAllText(nbPath)).RootElement;
    var nessaNpc = Hall("AGHallClerkEvening");
    var archery = mod.Packages.First(p => p.EditorID == "AGHallClerkEveningPkg02Archery08");
    ConditionFloat Practising() { var d = new GetIsCurrentPackageConditionData(); d.Package.Link.SetTo(archery.FormKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    var gDone = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallNessaQuestDoneGlobal", Data = 0 };
    mod.Globals.Add(gDone);
    var nbLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic)>();
    DialogResponses NLine(DialogTopic t, string slot, string text)
    {
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_AGHallClerkEvening_{slot}", Flags = new DialogResponseFlags() };
        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        info.Conditions.AddRange(At(nessaNpc));
        info.Conditions.Add(Practising());
        nbLines.Add(($"AGHallClerkEvening:{slot}#1", "AGHallClerkEvening", info.FormKey.ID, 1, text, t.EditorID!));
        return info;
    }
    // "Now's not a good time.": first in her story's opening topic (members only, as the story is)
    var el0 = mod.DialogTopics.FirstOrDefault(t => t.EditorID == "AGHallTalkEL0");
    var busyTopic = el0 ?? new DialogTopic(FormKey.Null, SkyrimRelease.SkyrimSE) { EditorID = "AGHallTalkEL0" };
    var busy = NLine(busyTopic, "talk_EL0busy", nb.GetProperty("busy").GetString()!);
    busy.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
    if (el0 != null)
    {
        el0.Responses.Insert(0, busy);
        if (el0.Responses.Count > 1) el0.Responses[1].PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(busy.FormKey);
    }
    // "What are you doing down here?": a topic of its own, asked only while she practises; members only
    var downBranch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallNessaPracticeBranch", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
    var down = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallNessaPracticeTopic", Name = nb.GetProperty("prompt").GetString(), Priority = 50, Branch = downBranch.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    downBranch.StartingTopic.SetTo(down.FormKey);
    var before = NLine(down, "practice_before", nb.GetProperty("before").GetString()!);
    before.Conditions.Add(GlobalIs(gDone.FormKey, CompareOperator.EqualTo, 0));
    before.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
    down.Responses.Add(before);
    var after = NLine(down, "practice_after", nb.GetProperty("after").GetString()!);
    after.Conditions.Add(GlobalIs(gDone.FormKey, CompareOperator.EqualTo, 1));
    after.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
    after.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(before.FormKey);
    down.Responses.Add(after);
    CheckTakes(nbLines.Select(l => (l.Key, l.Id)));
    if (el0 != null)
    {
        mod.DialogBranches.Add(downBranch); mod.DialogTopics.Add(down);
        Console.WriteLine($"nessa at practice: {nbLines.Count} lines");
    }
    else Console.WriteLine("nessa at practice: held out with the staff talk");
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "nessa_basement_lines.json"), JsonSerializer.Serialize(nbLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", response = l.Part, quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
}
if (next > 0x1700) throw new Exception($"the staff talk ran to 0x{next:X}, into Caralion's quest's block at 0x1700");

// Caralion's quest, The Golden Hand (plans/caralion-quest.md, caralion_quest.json). Own ID
// block (0x1700 here, 0x8F00 merged). The quest script (npcs/papyrus/AGHallCaralionQuestScript.psc) runs the stages; no
// stage fragments: every stage is set by our own scripts, which call the quest script.
// (built by default since 2026-11-04, its scripts written and lines voiced; AG_CARALION_BUILD=0 leaves it out)
var cqPath = Path.Combine(npcsDir, "caralion_quest.json");
if (File.Exists(cqPath) && Environment.GetEnvironmentVariable("AG_CARALION_BUILD") != "0")
{
    next = Math.Max(next, 0x1700u);
    var cq = JsonDocument.Parse(File.ReadAllText(cqPath)).RootElement;
    var cqLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic)>();
    var caralion = Hall("AGHallResidentNoble");
    FormKey NamedRef(string ed) => cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == ed + "Ref").FormKey;
    var quest = new Quest(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallCaralionQuest", Name = cq.GetProperty("name").GetString(), Priority = 70, Type = Quest.TypeEnum.SideQuest,
        Flags = Quest.Flag.RunOnce,
    };
    mod.Quests.Add(quest);
    // Caralion's party: him and his sellswords, who stop fighting when he yields
    var hand = new Faction(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallGoldenHandFaction", Name = "The Golden Hand", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(hand);
    Join(caralion, hand.FormKey);
    // (he was still far too easy) his level the player's, by his record, as vanilla's leveled uniques
    // (Ancano: x1.0, 15-50; Mercer Frey: x1.2, 10-50), so the game works out his spellsword's skills and health at it.
    // Fixed at 10 he fought with One-Handed 34 and 134 health at the player's 48. Capped at 81, not vanilla's 50, so he
    // keeps pace past it
    caralion.Configuration.Level = new PcLevelMult { LevelMult = 1.0f };   // (Mutagen writes the flag from this type)
    caralion.Configuration.CalcMinLevel = 10;
    caralion.Configuration.CalcMaxLevel = 81;
    // Vohd: a vanilla frost troll of its own, unique; its level and stats set by the quest at spawn (player + 10)
    var vohd = (Npc)Ed<INpcGetter>(cq.GetProperty("vohd").GetProperty("base").GetString()!).Duplicate(NewKey());
    vohd.EditorID = "AGHallVohd"; vohd.Name = cq.GetProperty("vohd").GetProperty("name").GetString();
    vohd.Configuration.Flags |= NpcConfiguration.Flag.Unique;
    CreatureFactionsOnly(vohd);
    mod.Npcs.Add(vohd);
    // the sellswords: vanilla's Goldenglow mercenary, its name kept ("Mercenary"); in Caralion's party
    var merc = (Npc)Ed<INpcGetter>(cq.GetProperty("sellsword").GetProperty("base").GetString()!).Duplicate(NewKey());
    merc.EditorID = "AGHallGoldenHandSellsword";
    merc.Factions.Add(new RankPlacement { Faction = hand.ToLink<IFactionGetter>(), Rank = 0 });
    // hired, but dressed as the Golden Hand's men: vanilla's full elven armor outfit and the
    // Thalmor's elven one-handed weapons in place of the Goldenglow mercenary's
    merc.DefaultOutfit = Ed<IOutfitGetter>("ArmorElvenAllOutfit").ToNullableLink();
    var mercWeapon = Ed<ILeveledItemGetter>("TG02MercLItemWeapon1H").FormKey;
    foreach (var e in merc.Items ?? new())
        if (e.Item.Item.FormKey == mercWeapon) e.Item.Item.SetTo(Ed<ILeveledItemGetter>("SublistThalmorWeaponElven1H").FormKey);
    mod.Npcs.Add(merc);
    // Vohd's head: a quest item (no trophy or ingredient keyword, so AG neither buys nor counts it); its model a placeholder
    // until a model is chosen (the vanilla troll skull)
    var skull = Ed<IMiscItemGetter>(cq.GetProperty("head").GetProperty("model").GetString()!);
    var head = new MiscItem(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallVohdHead", Name = cq.GetProperty("head").GetProperty("name").GetString(), Value = 0, Weight = 5,
        Model = skull.Model?.DeepCopy(), ObjectBounds = skull.ObjectBounds.DeepCopy(),
        PickUpSound = skull.PickUpSound.AsNullable(), PutDownSound = skull.PutDownSound.AsNullable(),
        Keywords = new() { Ed<IKeywordGetter>("VendorItemAnimalPart").ToLinkGetter() },   // the creature-part icon, as the trophies (2026-11-07)
    };
    mod.MiscItems.Add(head);
    // where the quest's items (the head, the trophies) are made, disabled, out of sight under the hall's floor, before they go
    // into a creature's inventory
    var anchor = new PlacedObject(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallQuestAnchorMarker", Base = new FormLinkNullable<IPlaceableObjectGetter>(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x3B)),   // XMarker
        Placement = new Placement { Position = new P3Float(0, 0, -2000), Rotation = new P3Float(0, 0, 0) },
    };
    cell.Persistent.Add(anchor);

    // aliases: 0 Caralion, 1 Willem (forced, the hall's refs), 2 Vohd, 3 the head, 4-7 the sellswords, 8 the lair, 9-11 the
    // ambush spots (filled by the script), 12 the player (the load event)
    QuestAlias Ref(uint id, string name, QuestAlias.Flag flags = QuestAlias.Flag.Optional) =>
        new() { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = flags };
    // optional (in game, condemned, he stayed essential): Condemned() clears the alias to lift his
    // protection, and the game refuses to clear a non-optional one ("Cannot clear a non-optional alias")
    var aCaralion = Ref(0, "Caralion", QuestAlias.Flag.Essential | QuestAlias.Flag.AllowReserved | QuestAlias.Flag.Optional);
    aCaralion.ForcedReference = new FormLinkNullable<IPlacedGetter>(NamedRef("AGHallResidentNoble"));
    var aWillem = Ref(1, "Willem", QuestAlias.Flag.AllowReserved);
    aWillem.ForcedReference = new FormLinkNullable<IPlacedGetter>(NamedRef("AGHallGuildMaster"));
    quest.Aliases.Add(aCaralion); quest.Aliases.Add(aWillem);
    var aVohd = Ref(2, "Vohd", QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved);
    quest.Aliases.Add(aVohd);
    quest.Aliases.Add(Ref(3, "VohdHead", QuestAlias.Flag.Optional | QuestAlias.Flag.QuestObject));
    var sellswords = cq.GetProperty("sellswords").GetInt32();
    for (var i = 0; i < sellswords; i++) quest.Aliases.Add(Ref((uint)(4 + i), $"Sellsword{i + 1}", QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved));
    var spotBase = (uint)(4 + sellswords);
    quest.Aliases.Add(Ref(spotBase, "Lair"));
    // Vohd stays about his lair: his template's DefaultSandboxEditorLocation512 keeps him about his home, and an actor made
    // in play has its home where it was made (vanilla's WE07 gives the giants it creates at a marker
    // DefaultSandboxEditorLocation1024). PlaceVohd made him under the hall's floor before it made him at the lair, so a Vohd
    // a save already has walked to the hall. A copy of that package at the lair alias, on his alias; an ID of its own
    InIds(0x1E70u, 0x1E71u, "Vohd's stay at the lair", () =>
    {
        var p = (Package)Ed<IPackageGetter>("DefaultSandboxEditorLocation512").Duplicate(NewKey());
        p.EditorID = "AGHallCaralionPkgVohdLair"; p.Conditions.Clear(); p.OwnerQuest.SetTo(quest.FormKey); p.VirtualMachineAdapter = null;
        var place = p.Data.Values.OfType<PackageDataLocation>().Single();
        place.Location = new LocationTargetRadius
        {
            Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = (int)spotBase }, Radius = place.Location.Radius,
        };
        aVohd.PackageData.Add(p.ToLink<IPackageGetter>());
        mod.Packages.Add(p);
        return p;
    });
    var ambushSpots = cq.GetProperty("spots").GetProperty("ambush").GetArrayLength();
    for (var i = 0; i < ambushSpots; i++) quest.Aliases.Add(Ref(spotBase + 1 + (uint)i, $"Ambush{i + 1}"));
    var playerAliasId = spotBase + 1 + (uint)ambushSpots;
    var aPlayer = Ref(playerAliasId, "Player", QuestAlias.Flag.AllowReserved);
    aPlayer.ForcedReference = new FormLinkNullable<IPlacedGetter>(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14));
    quest.Aliases.Add(aPlayer);
    quest.NextAliasID = playerAliasId + 1;

    // stages (the script sets each, plans/caralion-quest.md): 10 started, 20 the hall scene, 30 Vohd placed, 40 Vohd dead,
    // 50 the head taken (the ambush), 60 Caralion yields, 65 spared, 66 condemned, 70 back to Willem, 80 told of the ambush,
    // 100 done; 25 Willem's word after the scene
    var journal = cq.GetProperty("journal");
    foreach (var s in new ushort[] { 10, 20, 25, 30, 40, 50, 60, 65, 66, 70, 80, 100 })
    {
        var entry = new QuestLogEntry { Flags = s == 100 ? QuestLogEntry.Flag.CompleteQuest : 0 };
        if (journal.TryGetProperty(s.ToString(), out var text)) entry.Entry = text.GetString();
        quest.Stages.Add(new QuestStage { Index = s, LogEntries = { entry } });
    }
    var lairAlias = (int)spotBase;
    foreach (var o in cq.GetProperty("objectives").EnumerateObject())
    {
        var ix = ushort.Parse(o.Name);
        var target = ix switch { 10 or 20 => 2, _ => 1 };   // Vohd (alive, then his body), then Willem
        quest.Objectives.Add(new QuestObjective { Index = ix, DisplayText = o.Value.GetString(),
            Targets = { new QuestObjectiveTarget { AliasID = target } } });
    }

    // the lines: a topic each (scene, custom or player choice), the speaker's INFO with its conditions
    ConditionFloat Stage(CompareOperator op, float v) { var d = new GetStageConditionData(); d.Quest.Link.SetTo(quest.FormKey); return new() { CompareOperator = op, ComparisonValue = v, Data = d }; }
    // Willem's sale of Caralion's old room waits for this quest's end (it was offered before the ambush
    // was reported and the head handed in): the head handed in (100), or the quest not running at all (Caralion dead
    // without it). The offer's own "dead OR gone" stays; ORs bind first, so it reads (dead OR gone) AND (100 OR not running)
    if (mod.DialogTopics.SelectMany(t => t.Responses).FirstOrDefault(r => r.EditorID == "AGHallInfo_AGHallGuildMaster_room5_offer") is { } roomOffer)
    {
        var done = new GetStageDoneConditionData(); done.Quest.Link.SetTo(quest.FormKey); done.Stage = 100;
        var runs = new GetQuestRunningConditionData(); runs.Quest.Link.SetTo(quest.FormKey);
        roomOffer.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = done, Flags = Condition.Flag.OR });
        roomOffer.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = runs });
    }
    DialogTopic Topic(string ed, DialogTopic.CategoryEnum cat, DialogTopic.SubtypeEnum sub, string subName, string? prompt = null, DialogBranch? branch = null)
    {
        var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = ed, Priority = 50, Quest = quest.ToNullableLink(), Category = cat, Subtype = sub, SubtypeName = new RecordType(subName), Name = prompt,
        };
        if (branch != null) t.Branch.SetTo(branch.FormKey);
        mod.DialogTopics.Add(t);
        return t;
    }
    DialogResponses Line(DialogTopic t, string key, string? fragment = null, string? begin = null)
    {
        var l = cq.GetProperty("lines").GetProperty(key);
        var npc = l.GetProperty("npc").GetString()!;
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{npc}_caralionq_{key}", Flags = new DialogResponseFlags() };
        var part = 0;
        foreach (var text in l.GetProperty("parts").EnumerateArray().Select(x => x.GetString()!))   // (split as the talks are: caralion_quest.json)
        {
            info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = (byte)++part });
            cqLines.Add(($"{npc}:caralionq:{key}#{part}", npc, info.FormKey.ID, part, text, t.EditorID!));
        }
        var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(Hall(npc).FormKey);
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId });
        // (in game, his reply played and Willem never came) a line's fragment runs only on its script,
        // and the game makes that script only when the line lists it: every one of Skyrim.esm's 5,540 lines with fragments
        // does, as the promotion trials' (which run in game) do. Caralion's listed none, so none of his fragments ran
        if (fragment != null || begin != null)
            info.VirtualMachineAdapter = new DialogResponsesAdapter
            {
                Scripts = { new ScriptEntry { Name = "AGHallCaralionTIF" } },
                ScriptFragments = new ScriptFragments
                {
                    FileName = "AGHallCaralionTIF",
                    OnBegin = begin == null ? null : new ScriptFragment { ScriptName = "AGHallCaralionTIF", FragmentName = begin },
                    OnEnd = fragment == null ? null : new ScriptFragment { ScriptName = "AGHallCaralionTIF", FragmentName = fragment },
                },
            };
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
        return info;
    }

    // stage 20, the hall: Caralion walks up to the player (a copy of vanilla's bounty collector's force-greet) and complains
    // (C1); its end starts the scene: Willem's contract (W1), Caralion's last word (C2)
    var tC1 = Topic("AGHallCaralionC1", DialogTopic.CategoryEnum.Misc, DialogTopic.SubtypeEnum.ForceGreet, "FRCE");
    tC1.Category = DialogTopic.CategoryEnum.Topic; tC1.Subtype = DialogTopic.SubtypeEnum.Custom; tC1.SubtypeName = new RecordType("CUST");
    var c1 = Line(tC1, "C1");
    c1.Conditions.Add(Stage(CompareOperator.EqualTo, 10));
    // (in game, at stage 10 he walked up but the menu showed his everyday topics) as every vanilla
    // force-greet topic (Aela's C03, Mercer's TG02, Tolfdir's MG05...) C1 sits in a blocking branch of its own, and its
    // line says goodbye, so the scene its fragment starts (its actors pause for dialogue) is not left waiting on his menu,
    // as vanilla's one-line hand-off dunDarklightIllia does. C5 (the shout he Says) gets a plain branch: Skyrim.esm has no
    // topic without one. The branches take IDs of their own (0x1E10, after the Cloudrest armor), so no voiced line moves.
    // (a second test: with the branch blocking, his line played and no window opened, as with the
    // goodbye; the window opened on 11-09, before the branch blocked) the challenge branch no longer blocks: his window
    // opens, with the player's reply (C1r) beside his everyday topics
    // (the Dawnguard recruiter and the courier hold the camera and show the window only once
    // they finish speaking; Caralion's window popped while he spoke) blocking again, as the recruiter's
    // DLC1VQ00 branch is: the same records otherwise (a plain line linking to the player's replies). The no-window fault
    // of 11-10 was the reply with no words (C1r), not the blocking flag
    var (c1Branch, c5Branch) = InIds(0x1E10u, 0x1E20u, "Caralion's branches", () =>
    {
        var b1 = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionChallengeBranch", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
        var b5 = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionShoutBranch", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };   // (the ambush talk since 2026-11-11: C4, then C5)
        mod.DialogBranches.Add(b1); mod.DialogBranches.Add(b5);
        return (b1, b5);
    });
    c1Branch.StartingTopic.SetTo(tC1.FormKey); tC1.Branch.SetTo(c1Branch.FormKey);
    // (in game, with C1 saying goodbye no window opened, and its fragment never ran, so the scene never
    // started) C1 opens his window again, and the player's one reply (C1r, "Is that a threat?") closes it: his
    // answer to it is silent and says goodbye, and its fragment starts the scene, where Willem cuts in (W1). The reply's
    // topic and line take IDs of their own (0x1E20), so no voiced line moves
    InIds(0x1E20u, 0x1E30u, "Caralion's challenge reply", () =>
    {
        var t = Topic("AGHallCaralionC1r", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST",
            cq.GetProperty("lines").GetProperty("C1r").GetProperty("prompt").GetString(), c1Branch);
        var r = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = "AGHallInfo_AGHallResidentNoble_caralionq_C1r", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye },
            VirtualMachineAdapter = new DialogResponsesAdapter
            {
                Scripts = { new ScriptEntry { Name = "AGHallCaralionTIF" } },   // (its fragment runs only on a listed script: Line above)
                ScriptFragments = new ScriptFragments { FileName = "AGHallCaralionTIF", OnEnd = new ScriptFragment { ScriptName = "AGHallCaralionTIF", FragmentName = "Fragment_C1" } },
            },
        };
        // (a third test: his line played and still no window) the game drops a reply whose answer
        // has no words, and Skyrim.esm has none: of 4,482 replies a line links to, every one has words (1,038 more share
        // another line's). So he answers, with Yngvar's vanilla line, voiced as his other lines are
        var c1rText = cq.GetProperty("lines").GetProperty("C1r").GetProperty("text").GetString()!;
        r.Responses.Add(new DialogResponse { Text = c1rText, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        cqLines.Add(("AGHallResidentNoble:caralionq:C1r#1", "AGHallResidentNoble", r.FormKey.ID, 1, c1rText, t.EditorID!));
        var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(Hall("AGHallResidentNoble").FormKey);
        r.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId });
        r.Conditions.Add(Stage(CompareOperator.EqualTo, 10));
        t.Responses.Add(r);
        c1.LinkTo.Add(new FormLink<IDialogTopicGetter>(t.FormKey));
        return t;
    });
    var scene = new Scene(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionScene", Flags = Scene.Flag.ShowAllText, Quest = quest.ToNullableLink() };
    foreach (var id in new uint[] { 0, 1 })
        scene.Actors.Add(new SceneActor { ID = id, Flags = 0, BehaviorFlags = SceneActor.BehaviorFlag.DeathEnd | SceneActor.BehaviorFlag.CombatEnd | SceneActor.BehaviorFlag.DialoguePause });
    // who each speaker looks at (the action's headtrack alias, as vanilla's two-NPC scenes set it: MQSovngardeConv2, 5 looks
    // at 6 and 6 at 5): Willem's W1 is said to Caralion, so he looks at him; Caralion's C2 is said to the player (-1: no
    // alias, the player). With none set, Willem spoke to Caralion while looking at the player
    var sceneLines = new[] { ("W1", 1u, 0), ("C2", 0u, -1) };
    for (var i = 0; i < sceneLines.Length; i++)
    {
        var (key, actor, lookAt) = sceneLines[i];
        var t = Topic($"AGHallCaralion{key}", DialogTopic.CategoryEnum.Scene, DialogTopic.SubtypeEnum.Scene, "SCEN");
        Line(t, key);
        scene.Phases.Add(new ScenePhase { Name = "", Unused = new ScenePhaseUnusedData(), Unused2 = new ScenePhaseUnusedData(), EditorWidth = 200 });
        scene.Actions.Add(new SceneAction { Type = SceneAction.TypeEnum.Dialog, Name = "", ActorID = (int)actor, Index = (uint)(i + 1), StartPhase = (uint)i, EndPhase = (uint)i,
            Topic = new FormLinkNullable<IDialogTopicGetter>(t.FormKey), HeadtrackActorID = lookAt, LoopingMax = 10, LoopingMin = 1, Emotion = Emotion.Neutral, EmotionValue = 0 });
    }
    scene.LastActionIndex = (uint)sceneLines.Length;
    mod.Scenes.Add(scene);
    // 20-50: while the race runs, his idle (in the hall's idle topic, ahead of his everyday idles, at their rate)
    var idleTopic = mod.DialogTopics.First(t => t.EditorID == "AGHallClerkTopicIdle");
    {
        var tmp = Topic("AGHallCaralionC3Holder", DialogTopic.CategoryEnum.Misc, DialogTopic.SubtypeEnum.Idle, "IDLE");
        var c3 = Line(tmp, "C3");
        tmp.Responses.Remove(c3); mod.DialogTopics.Remove(tmp);
        foreach (var x in cqLines.Where(x => x.Topic == tmp.EditorID).ToList()) { cqLines.Remove(x); cqLines.Add((x.Key, x.Npc, x.Id, x.Part, x.Text, idleTopic.EditorID!)); }
        c3.Conditions.AddRange(InHallCells());
        c3.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 20)); c3.Conditions.Add(Stage(CompareOperator.LessThan, 50));
        c3.Conditions.AddRange(Idling("AGHallResidentNoble"));
        c3.Flags!.ResetHours = 4;   // (the hall's idles' rate)
        c3.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>();
        idleTopic.Responses.Insert(0, c3);
        if (idleTopic.Responses.Count > 1) idleTopic.Responses[1].PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(c3.FormKey);
    }
    // 50: the ambush. (in game, his shout, Said by the script, was never heard, and nothing told the
    // player what was happening) a locked talk, as the challenge: he walks up (his force-greet, blocking branch) with C4,
    // the player's one reply "Come and take it." is C5's topic, and his answer is C5 (his order to his men, the same
    // voiced line: its topic keeps its name, so its file does); its end starts the fight, as walking away from C4 does
    var tC5 = Topic("AGHallCaralionC5", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST",
        cq.GetProperty("lines").GetProperty("C5").GetProperty("prompt").GetString(), c5Branch);
    var c5 = Line(tC5, "C5", "Fragment_Attack");
    c5.Flags!.Flags |= DialogResponses.Flag.Goodbye;
    c5.Conditions.Add(Stage(CompareOperator.EqualTo, 50));
    var (tC4, fgAmbush) = InIds(0x1E60u, 0x1E70u, "Caralion's ambush talk", () =>
    {
        var t = Topic("AGHallCaralionC4", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST", null, c5Branch);
        var c4 = Line(t, "C4", null, "Fragment_AmbushTalk");
        c4.Conditions.Add(Stage(CompareOperator.EqualTo, 50));
        c4.LinkTo.Add(new FormLink<IDialogTopicGetter>(tC5.FormKey));
        return (t, ForceGreet("WEBountyCollectorForcegreet", "AGHallCaralionPkgAmbush", t, 50, close: true, run: true));
    });
    c5Branch.StartingTopic.SetTo(tC4.FormKey);
    // 60: he yields (a copy of vanilla's force-greet after bleedout); the player spares him or condemns him. Blocking, as
    // vanilla's DGIntimidateVictory branch (2026-11-09). Walking away from his plea without choosing condemns him:
    // Q4's begin starts the quest watching the dialogue menu close (AGHallCaralionQuestScript.WatchWalkAway)
    var yieldBranch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionYieldBranch", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
    mod.DialogBranches.Add(yieldBranch);
    var tQ4 = Topic("AGHallCaralionQ4", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST", null, yieldBranch);
    yieldBranch.StartingTopic.SetTo(tQ4.FormKey);
    var q4 = Line(tQ4, "Q4", null, "Fragment_Yield");
    q4.Conditions.Add(Stage(CompareOperator.EqualTo, 60));
    foreach (var (key, frag) in new[] { ("Q4a", "Fragment_Spare"), ("Q4b", "Fragment_Condemn") })
    {
        var t = Topic($"AGHallCaralion{key}", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST", cq.GetProperty("lines").GetProperty(key).GetProperty("prompt").GetString(), yieldBranch);
        var r = Line(t, key, frag);
        r.Flags!.Flags |= DialogResponses.Flag.Goodbye;
        r.Conditions.Add(Stage(CompareOperator.EqualTo, 60));
        q4.LinkTo.Add(new FormLink<IDialogTopicGetter>(t.FormKey));
    }
    // 70-80: back at the hall, Willem: the player's account of the ambush (W2t), then the head (W2)
    var willemBranch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionWillemBranch", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
    mod.DialogBranches.Add(willemBranch);
    var tW2t = Topic("AGHallCaralionW2t", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST", cq.GetProperty("lines").GetProperty("W2t").GetProperty("prompt").GetString(), willemBranch);
    willemBranch.StartingTopic.SetTo(tW2t.FormKey);
    var w2t = Line(tW2t, "W2t", "Fragment_Told");
    w2t.Conditions.Add(Stage(CompareOperator.EqualTo, 70));
    var tW2 = Topic("AGHallCaralionW2", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST", cq.GetProperty("lines").GetProperty("W2").GetProperty("prompt").GetString(), willemBranch);
    var w2 = Line(tW2, "W2", "Fragment_HandIn");
    w2.Conditions.Add(Stage(CompareOperator.EqualTo, 80));
    var holds = new GetItemCountConditionData { RunOnType = Condition.RunOnType.Reference }; holds.Reference.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14)); holds.ItemOrList.Link.SetTo(head.FormKey);
    w2.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.GreaterThanOrEqualTo, ComparisonValue = 1, Data = holds });
    w2t.LinkTo.Add(new FormLink<IDialogTopicGetter>(tW2.FormKey));
    foreach (var i in new[] { w2t, w2 }) i.Conditions.InsertRange(1, InHallCells());

    // Caralion's force-greets: walking up to the player in the hall (stage 10) and after his bleedout (stage 60)
    Package ForceGreet(string src, string ed, DialogTopic t, int stage, bool close = false, bool run = false)
    {
        var pk = (Package)Ed<IPackageGetter>(src).Duplicate(NewKey());
        pk.EditorID = ed; pk.Conditions.Clear();
        // (Caralion and Willem stopped across the room from the player) the bounty collector greets from
        // 512 (input 0x4B, "Forcegreet Distance"), about 7 m, and the scene played where he stopped; Helgen Reborn's Balok
        // greets from 200, at arm's length, as these do
        if (close) ((PackageDataLocation)pk.Data[0x4B]).Location.Radius = 200;
        pk.OwnerQuest.SetTo(quest.FormKey);
        pk.VirtualMachineAdapter = null;
        // in the hall he walks up, a noble with a complaint; at the ambush he runs, as the bounty collector does (the
        // player walked right past him at the old spots, so he stands closer and runs)
        pk.PreferredSpeed = run ? Package.Speed.Run : Package.Speed.Walk;
        pk.Conditions.Add(Stage(CompareOperator.EqualTo, stage));
        var topics = pk.Data.Values.OfType<PackageDataTopic>().FirstOrDefault() ?? throw new Exception($"{src}: no topic input");
        topics.Topics.Clear();
        topics.Topics.Add(new TopicReference { Reference = new FormLink<IDialogTopicGetter>(t.FormKey) });
        mod.Packages.Add(pk);
        return pk;
    }
    var fgHall = ForceGreet("WEBountyCollectorForcegreet", "AGHallCaralionPkgChallenge", tC1, 10, close: true);
    fgHall.Conditions.AddRange(InHallCells(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14)));
    var fgYield = ForceGreet("DGForceGreetAfterBleedoutPackage", "AGHallCaralionPkgYield", tQ4, 60);
    // (both Caralion and Willem must be ready and present for the scene) while Caralion walks
    // up (10) and through the scene (20), Willem follows him, as MS11's guard follows Jorleif (a copy of it: within
    // 128-256, accompanying), so the Guildmaster is at hand when he cuts in, and out of his bed or chair whatever his hour;
    // in the scene Caralion holds where he stands, as the Markarth wizard's StayAtCurrentLocation scene package does. The
    // quest script starts the scene only once Willem is beside them (AGHallCaralionQuestScript.Challenged). IDs of their own
    var (pkWillem, pkHold) = InIds(0x1E30u, 0x1E40u, "the challenge scene's places", () =>
    {
        var w = (Package)Ed<IPackageGetter>("MS11GuardFollowJorleif").Duplicate(NewKey());
        w.EditorID = "AGHallCaralionPkgWillemFollow"; w.Conditions.Clear(); w.OwnerQuest.SetTo(quest.FormKey); w.VirtualMachineAdapter = null;
        // the guard's package draws the weapon (flag 0x800000, Weapon Drawn): not his, so Willem does not
        // draw his weapon
        w.Flags &= ~Package.Flag.WeaponDrawn;
        w.Data.Values.OfType<PackageDataTarget>().First().Target = new PackageTargetAlias { Alias = 0 };
        w.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 10));
        w.Conditions.Add(Stage(CompareOperator.LessThan, 30));
        var h = (Package)Ed<IPackageGetter>("dunMarkarthWizard_StayAtCurrentLocationAicantarScene").Duplicate(NewKey());
        h.EditorID = "AGHallCaralionPkgHold"; h.Conditions.Clear(); h.OwnerQuest.SetTo(quest.FormKey); h.VirtualMachineAdapter = null;
        h.Conditions.Add(Stage(CompareOperator.EqualTo, 20));
        mod.Packages.Add(w); mod.Packages.Add(h);
        return (w, h);
    });
    // 25: the scene over, Willem turns to the player and closes it, as vanilla's exchanges end on a talk with the quest's
    // giver: his word (W3), then "One troll head coming right up." (W3a: his "Good hunting.", a
    // vanilla line, since the game drops a reply whose answer has no words; it ends the talk and places Vohd, 30) or
    // "Anything I should be worried about?" (W3q: his answer, then both choices again). Walking away from his window
    // places Vohd too (W3's begin watches the menu, as Q4's does). His force-greet comes first in his alias's list, ahead
    // of his following. IDs of their own (0x1E40)
    var pkWillemWord = InIds(0x1E40u, 0x1E60u, "Willem's word after the scene", () =>
    {
        var wb = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionWillemWordBranch", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };   // (blocking, as the recruiter's: above)
        mod.DialogBranches.Add(wb);
        var tW3 = Topic("AGHallCaralionW3", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST", null, wb);
        wb.StartingTopic.SetTo(tW3.FormKey);
        var w3 = Line(tW3, "W3", null, "Fragment_WillemWord");
        var tW3a = Topic("AGHallCaralionW3a", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST",
            cq.GetProperty("lines").GetProperty("W3a").GetProperty("prompt").GetString(), wb);
        var w3a = Line(tW3a, "W3a", "Fragment_Accepted");
        w3a.Flags!.Flags |= DialogResponses.Flag.Goodbye;
        var tW3q = Topic("AGHallCaralionW3q", DialogTopic.CategoryEnum.Topic, DialogTopic.SubtypeEnum.Custom, "CUST",
            cq.GetProperty("lines").GetProperty("W3q").GetProperty("prompt").GetString(), wb);
        var w3q = Line(tW3q, "W3q");
        foreach (var i in new[] { w3, w3a, w3q }) i.Conditions.Add(Stage(CompareOperator.EqualTo, 25));
        foreach (var i in new[] { w3, w3q }) { i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tW3a.FormKey)); i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tW3q.FormKey)); }
        return ForceGreet("WEBountyCollectorForcegreet", "AGHallCaralionPkgWillemWord", tW3, 25, close: true);
    });
    aWillem.PackageData.Add(pkWillemWord.ToLink<IPackageGetter>());
    aWillem.PackageData.Add(pkWillem.ToLink<IPackageGetter>());
    aCaralion.PackageData.Add(pkHold.ToLink<IPackageGetter>());
    aCaralion.PackageData.Add(fgAmbush.ToLink<IPackageGetter>());
    aCaralion.PackageData.Add(fgHall.ToLink<IPackageGetter>());
    aCaralion.PackageData.Add(fgYield.ToLink<IPackageGetter>());

    // the scripts: the quest's own (the stages), and on the aliases Vohd (his death), the head (taken), Caralion (his
    // bleedout) and the player (each load: Vohd's level set again)
    ScriptObjectProperty Obj(string name, IMajorRecordGetter r) => new() { Name = name, Object = new FormLink<ISkyrimMajorRecordGetter>(r.FormKey), Flags = ScriptProperty.Flag.Edited };
    ScriptObjectProperty AliasProp(string name, int alias) => new() { Name = name, Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias, Flags = ScriptProperty.Flag.Edited };
    var qs = new ScriptEntry { Name = "AGHallCaralionQuestScript", Properties = {
        AliasProp("CaralionAlias", 0), AliasProp("WillemAlias", 1), AliasProp("VohdAlias", 2), AliasProp("HeadAlias", 3), AliasProp("LairAlias", (int)spotBase),
        Obj("VohdBase", vohd), Obj("SellswordBase", merc), Obj("HeadItem", head), Obj("Anchor", anchor), Obj("GoldenHand", hand), Obj("ChallengeScene", scene), Obj("GoneGlobal", mod.Globals.First(g => g.EditorID == "AGHallCaralionGoneGlobal")), Obj("ShoutTopic", tC5),
        Obj("XMarker", Ed<IStaticGetter>("XMarker")),
        new ScriptFloatListProperty { Name = "LairSpot", Data = new ExtendedList<float>(cq.GetProperty("spots").GetProperty("lair").EnumerateArray().Select(x => x.GetSingle())), Flags = ScriptProperty.Flag.Edited },
        new ScriptFloatListProperty { Name = "AmbushSpots", Data = new ExtendedList<float>(cq.GetProperty("spots").GetProperty("ambush").EnumerateArray().SelectMany(a => a.EnumerateArray().Select(x => x.GetSingle()))), Flags = ScriptProperty.Flag.Edited },
        new ScriptIntProperty { Name = "LevelsAbovePlayer", Data = cq.GetProperty("vohd").GetProperty("levelsAbovePlayer").GetInt32(), Flags = ScriptProperty.Flag.Edited },
    } };
    var sellProps = new ScriptObjectListProperty { Name = "SellswordAliases", Flags = ScriptProperty.Flag.Edited };
    for (var i = 0; i < sellswords; i++) sellProps.Objects.Add(new ScriptObjectProperty { Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)(4 + i) });
    var ambushProps = new ScriptObjectListProperty { Name = "AmbushAliases", Flags = ScriptProperty.Flag.Edited };
    for (var i = 0; i < ambushSpots; i++) ambushProps.Objects.Add(new ScriptObjectProperty { Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)(spotBase + 1 + i) });
    qs.Properties.Add(sellProps); qs.Properties.Add(ambushProps);
    // his Cloudrest armor: whatever of it is still in his chest, he puts on for the ambush
    if (cloudrest.Count > 0 && hallRefs.TryGetValue("AGHallChestRoom5", out var cChest))
    {
        var armorProp = new ScriptObjectListProperty { Name = "CloudrestArmor", Flags = ScriptProperty.Flag.Edited };
        foreach (var a in cloudrest) armorProp.Objects.Add(new ScriptObjectProperty { Object = a.ToLink<ISkyrimMajorRecordGetter>() });
        qs.Properties.Add(armorProp);
        qs.Properties.Add(new ScriptObjectProperty { Name = "CaralionChest", Object = new FormLink<ISkyrimMajorRecordGetter>(cChest.FormKey), Flags = ScriptProperty.Flag.Edited });
    }
    else Console.WriteLine("WARNING Caralion's quest: no Cloudrest armor or chest; he fights in his clothes");
    QuestFragmentAlias AliasScript(int alias, string script) => new()
    {
        Property = new ScriptObjectProperty { Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias },
        Scripts = { new ScriptEntry { Name = script } },
    };
    quest.VirtualMachineAdapter = new QuestAdapter
    {
        Scripts = { qs },
        Aliases = { AliasScript(0, "AGHallCaralionAliasCaralion"), AliasScript(2, "AGHallCaralionAliasVohd"), AliasScript(3, "AGHallCaralionAliasHead"), AliasScript((int)playerAliasId, "AGHallCaralionAliasPlayer") },
    };

    // the start, and his death: a start-game quest of its own with Caralion and the player in aliases
    // (AGHallCaralionWatchScript): it starts the quest when the player's party passes his on the leader board; his death
    // before it disbands his party (LeaderBoardEndRival 3), his death after the player condemned him ends it (1)
    var watch = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallCaralionWatch", Flags = Quest.Flag.StartGameEnabled | Quest.Flag.RunOnce, Priority = 10, NextAliasID = 2 };
    var wCaralion = Ref(0, "Caralion", QuestAlias.Flag.AllowReserved);
    wCaralion.ForcedReference = new FormLinkNullable<IPlacedGetter>(NamedRef("AGHallResidentNoble"));
    var wPlayer = Ref(1, "Player", QuestAlias.Flag.AllowReserved);
    wPlayer.ForcedReference = new FormLinkNullable<IPlacedGetter>(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14));
    watch.Aliases.Add(wCaralion); watch.Aliases.Add(wPlayer);
    watch.VirtualMachineAdapter = new QuestAdapter
    {
        Scripts = { new ScriptEntry { Name = "AGHallCaralionWatchScript", Properties = {
            Obj("CaralionQuest", quest),
            new ScriptObjectProperty { Name = "PassedRival", Object = new FormLink<ISkyrimMajorRecordGetter>(new FormKey(agEsp, 0xFDD)), Flags = ScriptProperty.Flag.Edited },
            new ScriptObjectProperty { Name = "CaralionAlias", Object = watch.ToLink<ISkyrimMajorRecordGetter>(), Alias = 0, Flags = ScriptProperty.Flag.Edited } } } },
        Aliases = {
            new QuestFragmentAlias { Property = new ScriptObjectProperty { Object = watch.ToLink<ISkyrimMajorRecordGetter>(), Alias = 0 }, Scripts = { new ScriptEntry { Name = "AGHallCaralionWatchAlias" } } },
            new QuestFragmentAlias { Property = new ScriptObjectProperty { Object = watch.ToLink<ISkyrimMajorRecordGetter>(), Alias = 1 }, Scripts = { new ScriptEntry { Name = "AGHallCaralionWatchPlayer" } } },
        },
    };
    mod.Quests.Add(watch);

    CheckTakes(cqLines.Select(l => (l.Key, l.Id)));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "caralion_lines.json"), JsonSerializer.Serialize(cqLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", response = l.Part, quest = quest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"caralion quest: {quest.Stages.Count} stages, {quest.Aliases.Count} aliases, {cqLines.Count} spoken parts");
    if (next > 0x1760) throw new Exception($"Caralion's quest ran to 0x{next:X}, into the board talk's block at 0x1760");
}

// The party leaderboard in the Guild talk (board_talk.json): new choices under existing
// Guild talk nodes ('under'). Own ID block (0x1760 here, 0x8F60 merged), after Caralion's quest, so no recorded line moves.
// The new choice joins its parent's list the way the talk builder would have put it there: an answer that already had
// follow-ups gains one more (every INFO offering that list offers it), and one that had none now offers it with the back
// choice up a level. Its own answer offers that same list again, as the talk builder's answers do. Held out until every
// voice file is in.
var btPath = Path.Combine(npcsDir, "board_talk.json");
if (File.Exists(btPath))
{
    next = Math.Max(next, 0x1760u);
    var gtNodes = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "guild_talk.json"))).RootElement.GetProperty("groups").EnumerateArray()
        .SelectMany(g => g.GetProperty("nodes").EnumerateArray()).ToDictionary(n => n.GetProperty("id").GetString()!, n => n.GetProperty("parent").GetString());
    var btLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic)>();
    var btTopics = new List<(DialogTopic Topic, string Under)>();
    foreach (var n in JsonDocument.Parse(File.ReadAllText(btPath)).RootElement.GetProperty("nodes").EnumerateArray())
    {
        var id = n.GetProperty("id").GetString()!;
        var under = n.GetProperty("under").GetString()!;
        if (!gtNodes.ContainsKey(under)) throw new Exception($"board talk: {id} is under {under}, which guild_talk.json does not have");
        var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallTalk{id}", Name = n.GetProperty("prompt").GetString(), Priority = 50, Quest = clerkQuest.ToNullableLink(),
            Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
        };
        foreach (var who in n.GetProperty("says").EnumerateObject())
        {
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{who.Name}_talk_{id}", Flags = new DialogResponseFlags() };
            var part = 0;
            foreach (var text in who.Value.EnumerateArray().Select(p => p.GetString()!))
            {
                if (text.Length > 150) throw new Exception($"board talk: {id} part {part + 1} is {text.Length} characters, over vanilla's 150");
                info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = (byte)++part });
                btLines.Add(($"{who.Name}:talk:{id}#{part}", who.Name, info.FormKey.ID, part, text, t.EditorID!));
            }
            if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
            t.Responses.Add(info);
        }
        btTopics.Add((t, under));
    }
    CheckTakes(btLines.Select(l => (l.Key, l.Id)));
    string BtFile(string topic, uint fid, int part)
    {
        var (q, tp) = (clerkQuest.EditorID!, topic);
        if (q.Length + tp.Length > 25) { q = q[..10]; tp = tp[..Math.Min(tp.Length, 25 - q.Length)]; }
        return $"{q}_{tp}_{fid:X8}_{part}.fuz".ToLowerInvariant();
    }
    var btMissing = btLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc),
        BtFile(l.Topic, l.Id >= 0x8000 ? l.Id : idBase + l.Id, l.Part))));
    DialogTopic? Topic(string ed) => mod.DialogTopics.FirstOrDefault(x => x.EditorID == ed);
    var heldTalk = btTopics.Select(b => b.Under).Distinct().Where(u => Topic($"AGHallTalk{u}") == null).ToList();
    if (heldTalk.Count > 0) Console.WriteLine($"WARNING board talk held out: the Guild talk it hangs from is not in this build ({string.Join(", ", heldTalk)})");
    else if (btMissing > 0 && Environment.GetEnvironmentVariable("AG_TALK_BUILD") != "1")
        Console.WriteLine($"WARNING board talk held out of this build: {btMissing} of {btLines.Count} voice files not in build/Sound yet");
    else
    {
        foreach (var (t, under) in btTopics)
        {
            var parentTopic = Topic($"AGHallTalk{under}")!;
            t.Branch = parentTopic.Branch.FormKeyNullable is { } br ? new FormLinkNullable<IDialogBranchGetter>(br) : t.Branch;
            var link = new FormLink<IDialogTopicGetter>(t.FormKey);
            var children = gtNodes.Where(kv => kv.Value == under).Select(kv => kv.Key).ToList();
            List<FormLink<IDialogTopicGetter>> offer;
            if (children.Count > 0)
            {
                // every INFO that offers the list under 'under' (its first follow-up's topic) offers the new choice too
                var first = Topic($"AGHallTalk{children[0]}")!.FormKey;
                foreach (var info in mod.DialogTopics.SelectMany(x => x.Responses).Where(r => r.LinkTo.Any(l => l.FormKey == first)))
                    if (!info.LinkTo.Any(l => l.FormKey == t.FormKey)) info.LinkTo.Add(link);
                offer = parentTopic.Responses[0].LinkTo.Select(l => new FormLink<IDialogTopicGetter>(l.FormKey)).ToList();
            }
            else
            {
                // an answer with no follow-ups had offered the list above it; now it offers its one follow-up and the back
                // choice to that list (or, where the back choice is not built, that list itself, as before)
                var up = gtNodes[under] ?? throw new Exception($"board talk: {under} is a root with no follow-ups");
                var back = Topic($"AGHallTalkBack{up}");
                offer = new List<FormLink<IDialogTopicGetter>> { link };
                if (back != null) offer.Add(new FormLink<IDialogTopicGetter>(back.FormKey));
                else offer.AddRange(parentTopic.Responses[0].LinkTo.Select(l => new FormLink<IDialogTopicGetter>(l.FormKey)));
                foreach (var info in parentTopic.Responses)
                {
                    info.LinkTo.Clear();
                    foreach (var l in offer) info.LinkTo.Add(new FormLink<IDialogTopicGetter>(l.FormKey));
                }
            }
            foreach (var info in t.Responses)
            {
                // who may hear it: as the answer above it, for the same speaker
                var npc = info.EditorID!["AGHallInfo_".Length..^$"_talk_{t.EditorID!["AGHallTalk".Length..]}".Length];
                var from = parentTopic.Responses.FirstOrDefault(r => r.EditorID == $"AGHallInfo_{npc}_talk_{under}")
                    ?? throw new Exception($"board talk: {info.EditorID} has no answer of {npc}'s under {under} to take its conditions from");
                foreach (var c in from.Conditions) info.Conditions.Add(c.DeepCopy());
                foreach (var l in offer) info.LinkTo.Add(new FormLink<IDialogTopicGetter>(l.FormKey));
            }
            mod.DialogTopics.Add(t);
        }
        Console.WriteLine($"board talk: {btTopics.Count} topics, {btLines.Count} spoken parts");
    }
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "board_talk_lines.json"), JsonSerializer.Serialize(btLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", response = l.Part, quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
    if (next > 0x1790) throw new Exception($"the board talk ran to 0x{next:X}, into the board lines' block at 0x1790");
}

// The leaderboard's idles and once-lines (board_lines.json). Own ID block (0x1790 here,
// 0x8F90 merged). Idles: one RANDOM group per NPC in the staff's idle topic, put AHEAD of that NPC's own idles (a topic
// speaks its first group whose conditions pass) and played only within 'near' of the leaderboard's ledger marker; each line
// rolls its chance as the staff's do, so a miss falls through to their usual idles. Once-lines: Say Once, ahead of the
// NPC's hellos, for a member whose party holds that place (AG_LB_PlayerPlaceGlobal). Moving records within a topic keeps
// their IDs. Held out until every voice file is in.
var blPath = Path.Combine(npcsDir, "board_lines.json");
if (File.Exists(blPath))
{
    next = Math.Max(next, 0x1790u);
    var bl = JsonDocument.Parse(File.ReadAllText(blPath)).RootElement;
    var gPlace = new FormKey(agEsp, 0xFDF);   // AG_LB_PlayerPlaceGlobal: the player's party's place on the board, 0 = none
    var blLines = new List<(string Key, string Npc, uint Id, string Text, string Topic)>();
    var blIdles = new List<(string Npc, List<DialogResponses> Infos)>();
    var blOnce = new List<(string Npc, DialogResponses Info)>();
    var idleTopic = mod.DialogTopics.FirstOrDefault(t => t.EditorID == "AGHallClerkTopicIdle");
    var blHello = mod.DialogTopics.FirstOrDefault(t => t.EditorID == clerkHelloEd);
    var anchor = hallNamed.TryGetValue("AGHallLeaderBoardWriteMarker", out var anc) ? anc : (FormKey?)null;
    ConditionFloat Near(float d)
    {
        var c = new GetDistanceConditionData();
        c.Target.Link.SetTo(anchor!.Value);
        return new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = d, Data = c };
    }
    // 'late': lines made after all the others (Marius's, voiced 2026-11-05), so no recorded line's ID moves
    var gRenownLb = new FormKey(agEsp, 0xFDE);   // AG_LB_PartyRenownGlobal: the player's best party's Renown
    var blNear = new Dictionary<string, float>();   // each NPC's 'near', wherever its idles were read from ('idles' or 'late')
    void BlRead(JsonElement bl)
    {
    if (bl.TryGetProperty("idles", out var blIdlesJson))
    foreach (var who in blIdlesJson.EnumerateObject())
    {
        var near = (float)who.Value.GetProperty("near").GetDouble();
        blNear[who.Name] = near;
        var group = who.Value.GetProperty("lines").EnumerateObject().ToList();
        var infos = new List<DialogResponses>();
        for (var k = 0; k < group.Count; k++)
        {
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallInfo_{who.Name}_{group[k].Name}",
                Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Random | (k == group.Count - 1 ? DialogResponses.Flag.RandomEnd : 0), ResetHours = 4 },
            };
            info.Responses.Add(new DialogResponse { Text = group[k].Value.GetString()!, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            infos.Add(info);
            blLines.Add(($"{who.Name}:{group[k].Name}", who.Name, info.FormKey.ID, group[k].Value.GetString()!, "AGHallClerkTopicIdle"));
        }
        blIdles.Add((who.Name, infos));
    }
    if (bl.TryGetProperty("once", out var blOnceJson))
    foreach (var who in blOnceJson.EnumerateObject())
        foreach (var line in who.Value.EnumerateObject())
        {
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallInfo_{who.Name}_{line.Name}", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.SayOnce },
            };
            var text = line.Value.GetProperty("text").GetString()!;
            info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            if (line.Value.TryGetProperty("place", out var place)) info.Conditions.Add(GlobalIs(gPlace, CompareOperator.EqualTo, place.GetInt32()));
            else info.Conditions.Add(GlobalIs(gRenownLb, CompareOperator.GreaterThan, line.Value.GetProperty("renownAbove").GetInt32()));
            blOnce.Add((who.Name, info));
            blLines.Add(($"{who.Name}:{line.Name}", who.Name, info.FormKey.ID, text, clerkHelloEd));
        }
    }
    BlRead(bl);
    if (bl.TryGetProperty("late", out var blLate)) BlRead(blLate);
    CheckTakes(blLines.Select(l => (l.Key, l.Id)));
    var blMissing = blLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc),
        $"{clerkQuest.EditorID![..Math.Min(clerkQuest.EditorID!.Length, 10)]}_{l.Topic[..Math.Min(l.Topic.Length, 15)]}_{(l.Id >= 0x8000 ? l.Id : idBase + l.Id):X8}_1.fuz".ToLowerInvariant())));
    // (the file name: as voicelines.voice_filename, quest and topic cut to 10 + 15 letters when together over 25)
    // put a group ahead of the NPC's own first record in a topic, keeping the topic's PreviousDialog chain
    void AheadOf(DialogTopic t, string npc, string slot, List<DialogResponses> infos)
    {
        var at = t.Responses.ToList().FindIndex(r => (r.EditorID ?? "").StartsWith($"AGHallInfo_{npc}_{slot}"));
        // an NPC with no lines of his own in the topic (Marius: the residents have no idles or hellos yet) gets them at its end
        // (only the board lines' own records of his are in the topic then: nothing of his to go ahead of)
        if (at < 0 && t.Responses.Where(r => (r.EditorID ?? "").StartsWith($"AGHallInfo_{npc}_")).All(r => blLines.Any(l => l.Id == r.FormKey.ID)))
        {
            var last = t.Responses.Count > 0 ? t.Responses[^1].FormKey : (FormKey?)null;
            foreach (var i in infos) { i.PreviousDialog = last is { } l ? new FormLinkNullable<IDialogResponsesGetter>(l) : new FormLinkNullable<IDialogResponsesGetter>(); last = i.FormKey; t.Responses.Add(i); }
            return;
        }
        if (at < 0) throw new Exception($"board lines: {npc} has no {slot} in {t.EditorID} to go ahead of");
        var prev = at > 0 ? t.Responses[at - 1].FormKey : (FormKey?)null;
        foreach (var i in infos) { i.PreviousDialog = prev is { } p ? new FormLinkNullable<IDialogResponsesGetter>(p) : new FormLinkNullable<IDialogResponsesGetter>(); prev = i.FormKey; }
        t.Responses[at].PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(prev!.Value);
        for (var k = 0; k < infos.Count; k++) t.Responses.Insert(at + k, infos[k]);
    }
    if (idleTopic == null || blHello == null || anchor == null)
        Console.WriteLine($"WARNING board lines held out: {(anchor == null ? "the hall has no AGHallLeaderBoardWriteMarker" : "the staff lines are not in this build")}");
    else if (blMissing > 0 && Environment.GetEnvironmentVariable("AG_STAFF_BUILD") != "1")
        Console.WriteLine($"WARNING board lines held out of this build: {blMissing} of {blLines.Count} voice files not in build/Sound yet");
    else
    {
        foreach (var (npc, infos) in blIdles)
        {
            var near = blNear[npc];
            foreach (var i in infos) { foreach (var c in At(Hall(npc)).Concat(Idling(npc))) i.Conditions.Add(c.DeepCopy()); i.Conditions.Add(Near(near)); }
            AheadOf(idleTopic, npc, "idle", infos);   // (after the quest's own idles, as Caralion's C3)
        }
        foreach (var (npc, info) in blOnce)
        {
            var once = new List<Condition>(info.Conditions);
            info.Conditions.Clear();
            foreach (var c in At(Hall(npc))) info.Conditions.Add(c.DeepCopy());
            info.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
            info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new IsInDialogueWithPlayerConditionData() });
            foreach (var c in once) info.Conditions.Add(c);
            AheadOf(blHello, npc, "hello", new List<DialogResponses> { info });
        }
        Console.WriteLine($"board lines: {blIdles.Sum(g => g.Infos.Count)} idles, {blOnce.Count} once-lines");
    }
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "board_lines.json"), JsonSerializer.Serialize(blLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
    if (next > 0x17C0) throw new Exception($"the board lines ran to 0x{next:X}, past their block's end at 0x17C0");
}

// Marius's own talk about the leaderboard (marius_talk.json): the talk
// builder, in the last free IDs (0x17E0-0x17FF, merged 0x8FE0-0x8FFF; the back choice from the top takes topNext's)
if (topNext > 0x17E0) throw new Exception($"the talks' back-from-the-top ran to 0x{topNext:X}, into Marius's talk at 0x17E0");
BuildTalk(Path.Combine(npcsDir, "marius_talk.json"), 0x17E0u, "Marius's talk", "marius_talk_lines.json", true);
// The four adventurers' own conversations (residents_talk.json, residents_talk_export.py), in an
// ID block of their own (0x1B00-0x1BFF, merged 0x9300-0x93FF) so nothing earlier moves; held out until each voice file is in
// build/Sound, as the staff's (AG_TALK_BUILD=1 builds them regardless). Their back-from-the-top takes topNext's next IDs.
if (File.Exists(Path.Combine(npcsDir, "residents_talk.json")))
    InIds(0x1B00u, 0x1C00u, "the adventurers' talks", () => { BuildTalk(Path.Combine(npcsDir, "residents_talk.json"), 0x1B00u, "the adventurers' talks", "residents_talk_lines.json", true); return 0; });

// Banter between the hall's people (banter.json: the staff, the old hands, the adventurers and Caralion's
// rubs, about 30 exchanges), built as the clerks' exchanges are: vanilla's Actor Dialogue event (ADIA) starts a quest when two
// NPCs near each other are free to talk; the quest fills only if they are this pair (Actor1/Actor2 by ID), and its scene plays
// the exchange and ends it. One branch of its own after the clerks', in the hall's cell; one quest node per pair (both alive
// and in the hall), its exchanges picked at random, each once a game day. No hours: a pair only meets where its routines put
// both near each other. Own ID block 0x1C00-0x1DFF (merged 0x9400-0x95FF); held out until every voice file is in build/Sound
// (AG_BANTER_BUILD=1 builds it regardless).
var banterPath = Path.Combine(npcsDir, "banter.json");
if (File.Exists(banterPath))
{
    var banterLines = new List<(string Key, string Npc, uint Id, string Text, string Topic, string Quest)>();
    var bQuests = new List<Quest>(); var bScenes = new List<Scene>(); var bTopics = new List<DialogTopic>(); var bNodes = new List<StoryManagerQuestNode>();
    StoryManagerBranchNode? bBranch = null;
    var bRetired = 0;
    InIds(0x1C00u, 0x1E00u, "the banter", () =>
    {
        var bd = JsonDocument.Parse(File.ReadAllText(banterPath)).RootElement;
        var sample = Ed<IStoryManagerQuestNodeGetter>("RiverwoodSleepingGiantScenes").Conditions[0].Data;   // how vanilla names the event's data
        Condition Present(FormKey placed, ConditionData d, float want) { d.RunOnType = Condition.RunOnType.Reference; d.Reference.SetTo(placed); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = want, Data = d }; }
        bBranch = new StoryManagerBranchNode(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallBanterBranch", MaxConcurrentQuests = 1 };
        bBranch.Parent.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x015FCE));   // the Actor Dialogue event's node
        var chatsBranch = mod.StoryManagerBranchNodes.FirstOrDefault(b => b.EditorID == "AGHallChatsBranch");
        bBranch.PreviousSibling.SetTo(chatsBranch?.FormKey ?? Ed<IStoryManagerBranchNodeGetter>("MainQuestPartyScenes").FormKey);
        var inCell = new GetInCellConditionData { RunOnType = sample.RunOnType, RunOnTypeIndex = sample.RunOnTypeIndex }; inCell.Cell.Link.SetTo(cell.FormKey);
        bBranch.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = inCell });
        var n = 0;
        FormKey? prev = null;
        foreach (var pair in bd.GetProperty("pairs").EnumerateArray())
        {
            var who = pair.GetProperty("npcs").EnumerateArray().Select(x => x.GetString()!).ToArray();
            if (who.Length != 2) throw new Exception("banter.json: a pair is two people");
            var node = new StoryManagerQuestNode(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallBanter{who[0].Replace("AGHall", "").Replace("AGSpike", "")}{who[1].Replace("AGHall", "").Replace("AGSpike", "")}", Flags = StoryManagerQuestNode.Flag.Random };
            node.Parent.SetTo(bBranch.FormKey);
            if (prev is { } p) node.PreviousSibling.SetTo(p);
            foreach (var ed in who)
            {
                var placed = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == ed + "Ref").FormKey;
                node.Conditions.Add(Present(placed, new GetDeadConditionData(), 0));
                var there = new GetInCellConditionData(); there.Cell.Link.SetTo(cell.FormKey);
                node.Conditions.Add(Present(placed, there, 1));
                // not while one of them travels with the player: the scene's packages replace the follow, and the pair's
                // exchange holds whoever stays behind until the other is back
                node.Conditions.Add(Present(placed, new GetPlayerTeammateConditionData(), 0));
            }
            foreach (var ex in pair.GetProperty("exchanges").EnumerateArray())
            {
                n++;
                // an exchange is its lines, or {"lines": [...], "sitting": true}
                var sitting = ex.ValueKind == JsonValueKind.Object && ex.TryGetProperty("sitting", out var st) && st.GetBoolean();
                // "retired": out of play, its records and IDs kept so none after it moves: never on its pair's node, so the
                // event never starts it, and no voice files asked for its lines
                var retired = ex.ValueKind == JsonValueKind.Object && ex.TryGetProperty("retired", out var rt) && rt.GetBoolean();
                var exLines = ex.ValueKind == JsonValueKind.Object ? ex.GetProperty("lines") : ex;
                var q = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallBanter{n}", Priority = 30, Event = new RecordType("ADIA"), NextAliasID = 4 };
                foreach (var (id, name, data) in new[] { (0u, "Actor1", 12626), (1u, "Actor2", 12882) })   // the event's R1 and R2
                {
                    var a = new QuestAlias { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = 0, FindMatchingRefFromEvent = new FindMatchingRefFromEvent { FromEvent = new RecordType("ADIA"), EventData = (GetEventDataConditionData.EventMember)data } };
                    // (is one OR the other: the OR flag on the first only, so the group closes there and "sitting" below is ANDed with
                    // it; with the flag on both, the engine read "either of them OR anyone sitting")
                    for (var w = 0; w < who.Length; w++)
                    {
                        var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(Hall(who[w]).FormKey);
                        a.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId, Flags = w < who.Length - 1 ? Condition.Flag.OR : 0 });
                    }
                    // "sitting": both seated (Marius and Willem's chair: they sit together);
                    // GetSitting 3 = sitting
                    if (sitting) a.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 3, Data = new GetSittingConditionData() });
                    // "whenGlobal": {"<global>": value}: only while that global has that value (Nessa's banter before and after
                    // her quest, on AGHallNessaQuestDoneGlobal)
                    // (the hall's own globals, or AdventurersGuild.esp's by their fixed IDs, as gRank and the rest above: npcgen does
                    // not load that plugin's editor IDs. AG_LB_PassedRival 0xFDD, as LeaderBoard.cpp's kPassedGlobal)
                    if (ex.ValueKind == JsonValueKind.Object && ex.TryGetProperty("whenGlobal", out var wg))
                        foreach (var g in wg.EnumerateObject())
                            a.Conditions.Add(GlobalIs(mod.Globals.FirstOrDefault(x => x.EditorID == g.Name)?.FormKey
                                ?? (g.Name == "AG_LB_PassedRival" ? new FormKey(agEsp, 0xFDD) : throw new Exception($"banter.json: no global {g.Name}")),
                                CompareOperator.EqualTo, g.Value.GetInt32()));
                    // "near": "<marker>": only within 300 of that marker in the hall, where the exchange's cause is in sight
                    // (Merila and Caralion's quarrel over the Golden Hand's score, at the party board)
                    if (ex.ValueKind == JsonValueKind.Object && ex.TryGetProperty("near", out var nr))
                    {
                        var mk = hallNamed.TryGetValue(nr.GetString()!, out var m) ? m : throw new Exception($"banter.json: no {nr.GetString()} in the hall plugin");
                        var dist = new GetDistanceConditionData(); dist.Target.Link.SetTo(mk);
                        a.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 300, Data = dist });
                    }
                    q.Aliases.Add(a);
                }
                for (var k = 0; k < 2; k++)
                    q.Aliases.Add(new QuestAlias { ID = (uint)(2 + k), Name = who[k], Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReuseInQuest, UniqueActor = new FormLinkNullable<INpcGetter>(Hall(who[k]).FormKey) });
                var scene = new Scene(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallBanter{n}Scene", Flags = Scene.Flag.BeginOnQuestStart | Scene.Flag.StopQuestOnEnd | Scene.Flag.ShowAllText, Quest = q.ToNullableLink() };
                foreach (var id in new uint[] { 2, 3 })
                    scene.Actors.Add(new SceneActor { ID = id, Flags = 0, BehaviorFlags = SceneActor.BehaviorFlag.DeathEnd | SceneActor.BehaviorFlag.CombatEnd | SceneActor.BehaviorFlag.DialoguePause });
                var spoken = exLines.EnumerateArray().ToList();
                for (var i = 0; i < spoken.Count; i++)
                {
                    var (npc, text) = (spoken[i][0].GetString()!, spoken[i][1].GetString()!);
                    var actor = Array.IndexOf(who, npc);
                    if (actor < 0) throw new Exception($"banter.json: {npc} speaks in a pair of {who[0]} and {who[1]}");
                    var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
                    {
                        EditorID = $"AGHallBanter{n}Line{i + 1}", Priority = 50, Quest = q.ToNullableLink(),
                        Category = DialogTopic.CategoryEnum.Scene, Subtype = DialogTopic.SubtypeEnum.Scene, SubtypeName = new RecordType("SCEN"),
                    };
                    var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{npc}_banter{n}_{i + 1}", Flags = new DialogResponseFlags() };
                    info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
                    t.Responses.Add(info);
                    bTopics.Add(t);
                    scene.Phases.Add(new ScenePhase { Name = "", Unused = new ScenePhaseUnusedData(), Unused2 = new ScenePhaseUnusedData(), EditorWidth = 200 });
                    scene.Actions.Add(new SceneAction { Type = SceneAction.TypeEnum.Dialog, Name = "", ActorID = 2 + actor, Index = (uint)(i + 1), StartPhase = (uint)i, EndPhase = (uint)i,
                        Topic = new FormLinkNullable<IDialogTopicGetter>(t.FormKey), HeadtrackActorID = -1, LoopingMax = 10, LoopingMin = 1, Emotion = Emotion.Neutral, EmotionValue = 0 });
                    if (!retired) banterLines.Add(($"{npc}:banter{n}_{i + 1}", npc, info.FormKey.ID, text, t.EditorID!, q.EditorID!));
                }
                scene.LastActionIndex = (uint)spoken.Count;
                bQuests.Add(q); bScenes.Add(scene);
                if (retired) { bRetired++; continue; }
                node.Quests.Add(new StoryManagerQuest { Quest = new FormLinkNullable<IQuestGetter>(q.FormKey), HoursUntilReset = 24 });
            }
            bNodes.Add(node);
            prev = node.FormKey;
        }
        return 0;
    });
    CheckTakes(banterLines.Select(l => (l.Key, l.Id)));
    string BanterFile(string q, string tp, uint id)
    {
        if (q.Length + tp.Length > 25) { q = q[..10]; tp = tp[..Math.Min(tp.Length, 25 - q.Length)]; }
        return $"{q}_{tp}_{id:X8}_1.fuz".ToLowerInvariant();
    }
    File.WriteAllText(Path.Combine(npcsDir, "build", "banter_lines.json"), JsonSerializer.Serialize(banterLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", quest = l.Quest, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
    var bMissing = banterLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", hall.ModKey.FileName, VoiceOf(l.Npc), BanterFile(l.Quest, l.Topic, l.Id))));
    if (bMissing > 0 && Environment.GetEnvironmentVariable("AG_BANTER_BUILD") != "1")
        Console.WriteLine($"WARNING the banter held out of this build: {bMissing} of {banterLines.Count} voice files not in build/Sound yet");
    else
    {
        mod.StoryManagerBranchNodes.Add(bBranch!);
        foreach (var x in bNodes) mod.StoryManagerQuestNodes.Add(x);
        foreach (var x in bQuests) mod.Quests.Add(x);
        foreach (var x in bScenes) mod.Scenes.Add(x);
        foreach (var x in bTopics) mod.DialogTopics.Add(x);
    }
    Console.WriteLine($"the banter: {bQuests.Count - bRetired} exchanges between {bNodes.Count} pairs, {banterLines.Count} lines ({bRetired} retired, out of play)");
}
if (next > 0x1800) throw new Exception($"Marius's talk ran to 0x{next:X}, past the NPC block's end (merged 0x8FFF)");

// Marius's training (marius_training.json: One-handed and Block to 75, Two-handed, Light and Heavy
// Armor to 50, gold at vanilla's price, members only). Vanilla's trainer teaches the one skill his class names (CLAS
// Teaches and MaxTrainingLevel), so Marius gets a class of his own, a copy of his combat class, and each skill's reply sets
// the skill and cap on it through AG's DLL before opening vanilla's training menu (AGHallTrainerTIF). In the second block,
// 0x1810-0x183F (merged 0x9010-), so nothing else moves; the dialogue waits for its one voiced reply, as the other talks do.
InIds(0x1810, 0x1840, "Marius's training", () =>
{
    var tr = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "marius_training.json"))).RootElement;
    var marius = Hall("AGHallResidentVeteran");
    var cls = (Class)Ed<IClassGetter>("CombatWarrior1H").Duplicate(NewKey());
    cls.EditorID = "AGHallVeteranClass";
    var first = tr.GetProperty("skills")[0];
    cls.Teaches = (Skill)first.GetProperty("skill").GetInt32();
    cls.MaxTrainingLevel = (byte)first.GetProperty("max").GetInt32();
    mod.Classes.Add(cls);
    marius.Class.SetTo(cls.FormKey);

    var b = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallTrainBranch", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player,
        Flags = DialogBranch.Flag.TopLevel,
    };
    DialogTopic NewT(string stem, string text) => new(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = $"AGHallTrainTopic{stem}", Name = text, Priority = 50, Branch = b.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var ask = NewT("Ask", tr.GetProperty("ask").GetString()!);
    b.StartingTopic.SetTo(ask.FormKey);
    var member = At(marius).Append(GlobalIs(gRegistered, CompareOperator.EqualTo, 1)).ToArray();
    var reply = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallInfo_AGHallResidentVeteran_train1", Flags = new DialogResponseFlags() };
    var replyText = tr.GetProperty("reply").GetString()!;
    reply.Responses.Add(new DialogResponse { Text = replyText, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
    foreach (var c in member) reply.Conditions.Add(c.DeepCopy());
    ask.Responses.Add(reply);
    var skills = new List<DialogTopic>();
    var pickText = tr.GetProperty("pick").GetString()!;
    var pickCopyOf = tr.GetProperty("pickCopyOf").GetString()!;
    var pickLines = new List<(string Key, string Npc, uint Id, string Text, string Topic, string? CopyOf)>();
    var k = 0;
    foreach (var s in tr.GetProperty("skills").EnumerateArray())
    {
        var t = NewT($"Skill{++k}", s.GetProperty("choice").GetString()!);
        // the menu opens when his line ends (vanilla's trainers open it from their reply's script the same way)
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallInfo_AGHallResidentVeteran_trainSkill{k}", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye },
            VirtualMachineAdapter = new DialogResponsesAdapter
            {
                Scripts = { new ScriptEntry { Name = "AGHallTrainerTIF", Properties = {
                    new ScriptIntProperty { Name = "Skill", Data = s.GetProperty("skill").GetInt32(), Flags = ScriptProperty.Flag.Edited },
                    new ScriptIntProperty { Name = "MaxLevel", Data = s.GetProperty("max").GetInt32(), Flags = ScriptProperty.Flag.Edited } } } },
                ScriptFragments = new ScriptFragments
                {
                    FileName = "AGHallTrainerTIF",
                    OnEnd = new ScriptFragment { ScriptName = "AGHallTrainerTIF", FragmentName = "Fragment_0" },
                },
            },
        };
        // one spoken line: an info with no response never shows as a choice; the reply is
        // his recorded vanilla "Of course." (vanilla_lines.json), copied under each info's own name
        info.Responses.Add(new DialogResponse { Text = pickText, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        foreach (var c in member) info.Conditions.Add(c.DeepCopy());
        t.Responses.Add(info);
        reply.LinkTo.Add(t);
        skills.Add(t);
        pickLines.Add(($"AGHallResidentVeteran:train:skill{k}", "AGHallResidentVeteran", info.FormKey.ID, pickText, t.EditorID!, pickCopyOf));
    }
    var trLines = new List<(string Key, string Npc, uint Id, string Text, string Topic, string? CopyOf)> { ("AGHallResidentVeteran:train:train1", "AGHallResidentVeteran", reply.FormKey.ID, replyText, ask.EditorID!, null) };
    trLines.AddRange(pickLines);
    CheckTakes(trLines.Select(l => (l.Key, l.Id)));
    string TrFile(string topic, uint fid)
    {
        var (q, tp) = (clerkQuest.EditorID!, topic);
        if (q.Length + tp.Length > 25) { q = q[..10]; tp = tp[..Math.Min(tp.Length, 25 - q.Length)]; }
        return $"{q}_{tp}_{fid:X8}_1.fuz".ToLowerInvariant();
    }
    var trMissing = trLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc),
        TrFile(l.Topic, l.Id >= 0x8000 ? l.Id : idBase + l.Id))));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "train_lines.json"), JsonSerializer.Serialize(trLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{(l.Id >= 0x8000 ? l.Id : idBase + l.Id):X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text, copyOf = l.CopyOf }), new JsonSerializerOptions { WriteIndented = true }));
    if (trMissing > 0 && Environment.GetEnvironmentVariable("AG_TRAIN_BUILD") != "1")
        Console.WriteLine($"WARNING Marius's training talk held out of this build: {trMissing} of {trLines.Count} voice files not in build/Sound yet (his class is in)");
    else
    {
        mod.DialogBranches.Add(b);
        mod.DialogTopics.Add(ask);
        foreach (var t in skills) mod.DialogTopics.Add(t);
        Console.WriteLine($"Marius's training: {skills.Count} skills, members only");
    }
    return 0;
});

// Cassius's and Brynja's shop: vanilla's "What have you got
// for sale?" lives in DialogueGeneric, whose quest conditions ask for a voice on DefaultNPCVoiceTypes, so it closed for
// them when their own voices went live (2026-11-10; GetIsVoiceType DefaultNPCVoiceTypes 0 on Cassius, read in game).
// Vanilla's prompt as a top-level choice of the hall's own, while the engine says they are trading (GetOffersServicesNow,
// as vanilla's line asks); the reply is vanilla's "Depends. Are you thirsty, hungry, both?", the take each already
// recorded for vanilla's line (copyOf, no credits), and AGHallBarterTIF opens their shop when it ends. In its own block,
// 0x1F40-0x1F4F (merged 0x9740-), so nothing else moves; held out until both copied takes are in, as the other talks are.
InIds(0x1F40u, 0x1F50u, "the tavern's shop", () =>
{
    var b = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallSaleBranch", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player,
        Flags = DialogBranch.Flag.TopLevel,
    };
    var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallSaleTopic", Name = "What have you got for sale?", Priority = 50, Branch = b.ToNullableLink(),
        Quest = clerkQuest.ToNullableLink(), Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom,
        SubtypeName = new RecordType("CUST"),
    };
    b.StartingTopic.SetTo(t.FormKey);
    const string replyText = "Depends. Are you thirsty, hungry, both?";
    var saleLines = new List<(string Key, string Npc, uint Id, string Text, string CopyOf)>();
    foreach (var ed in new[] { "AGHallBarkeeper", "AGHallServer" })
    {
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallInfo_{ed}_sale", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye },
            VirtualMachineAdapter = new DialogResponsesAdapter
            {
                // the script attached as well as named by the fragment, as vanilla's 0xDEE85 and Marius's training lines:
                // a fragment with no attached script has nothing to run on, so the line played and no shop opened (2026-11-12)
                Scripts = { new ScriptEntry { Name = "AGHallBarterTIF" } },
                ScriptFragments = new ScriptFragments
                {
                    FileName = "AGHallBarterTIF",
                    OnEnd = new ScriptFragment { ScriptName = "AGHallBarterTIF", FragmentName = "Fragment_0" },
                },
            },
        };
        info.Responses.Add(new DialogResponse { Text = replyText, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        foreach (var c in At(Hall(ed))) info.Conditions.Add(c.DeepCopy());
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new GetOffersServicesNowConditionData() });
        t.Responses.Add(info);
        saleLines.Add(($"{ed}:sale", ed, info.FormKey.ID, replyText, $"{ed}:vanilla:0DEE85"));
    }
    CheckTakes(saleLines.Select(l => (l.Key, l.Id)));
    string SaleFile(uint fid)
    {
        var (q, tp) = (clerkQuest.EditorID!, t.EditorID!);
        if (q.Length + tp.Length > 25) { q = q[..10]; tp = tp[..Math.Min(tp.Length, 25 - q.Length)]; }
        return $"{q}_{tp}_{fid:X8}_1.fuz".ToLowerInvariant();
    }
    uint Real(uint id) => id >= 0x8000 ? id : idBase + id;
    var saleMissing = saleLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc),
        SaleFile(Real(l.Id)))));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "sale_lines.json"), JsonSerializer.Serialize(saleLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{Real(l.Id):X8}", quest = clerkQuest.EditorID, topic = t.EditorID, text = l.Text, copyOf = l.CopyOf }), new JsonSerializerOptions { WriteIndented = true }));
    if (saleMissing > 0 && Environment.GetEnvironmentVariable("AG_SALE_BUILD") != "1")
        Console.WriteLine($"WARNING the tavern's sale line held out of this build: {saleMissing} of {saleLines.Count} voice files not in build/Sound yet");
    else
    {
        mod.DialogBranches.Add(b);
        mod.DialogTopics.Add(t);
        Console.WriteLine("the tavern's shop: \"What have you got for sale?\" for Cassius and Brynja");
    }
    return 0;
});

// Merila's welcome (merila_welcome.json): once, the first time a member is in the
// hall with her, she walks up and welcomes them, then offers "What's upstairs?", "What's in the basement?" and "That's
// all.". Modelled on the Companions' welcome: a quest of its own (priority over the hall's dialogue quest) whose alias on
// Merila carries a ForceGreet copied from vanilla's C00AelaForceGreet (the player as target, 5000 reach), its topic the
// welcome, in a Blocking branch so clicking her first gives the welcome too. AGHallWelcomeTIF sets AGHallWelcomeDoneGlobal
// as the welcome begins, which ends the package and the welcome for good. Its own block, 0x1F50-0x1F70 (merged 0x9750-);
// held out until its recordings are in (AG_WELCOME_BUILD=1 builds it without them).
var mwPath = Path.Combine(npcsDir, "merila_welcome.json");
if (File.Exists(mwPath)) InIds(0x1F50u, 0x1F70u, "Merila's welcome", () =>
{
    var mw = JsonDocument.Parse(File.ReadAllText(mwPath)).RootElement;
    const string M = "AGHallAssistant";
    var merila = Hall(M);
    var merilaRef = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == M + "Ref").FormKey;
    var playerRef = new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14);
    var gDone = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallWelcomeDoneGlobal", Data = 0 };
    var q = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallWelcomeQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 60 };
    var b = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE)
        { EditorID = "AGHallWelcomeBranch", Quest = q.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
    DialogTopic T(string ed, string? prompt, DialogBranch? br) => new(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = ed, Name = prompt, Priority = 50, Branch = br!.ToNullableLink(), Quest = q.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var tWelcome = T("AGHallWelcomeTopic", null, b);
    b.StartingTopic.SetTo(tWelcome.FormKey);
    var ch = mw.GetProperty("choices");
    var tUp = T("AGHallWelcomeUp", ch.GetProperty("up").GetString(), b);
    var tDown = T("AGHallWelcomeDown", ch.GetProperty("down").GetString(), b);
    var tBye = T("AGHallWelcomeBye", ch.GetProperty("bye").GetString(), b);
    var mwLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic)>();
    DialogResponses Say(DialogTopic t, string slot, bool goodbye)
    {
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE)
            { EditorID = $"AGHallInfo_{M}_welcome_{slot}", Flags = new DialogResponseFlags { Flags = goodbye ? DialogResponses.Flag.Goodbye : 0 } };
        var part = 0;
        foreach (var text in mw.GetProperty(slot).EnumerateArray().Select(x => x.GetString()!))
        {
            if (text.Length > 150) throw new Exception($"Merila's welcome: {slot} part {part + 1} is {text.Length} characters, over vanilla's 150");
            info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = (byte)++part });
            mwLines.Add(($"{M}:welcome:{slot}#{part}", M, info.FormKey.ID, part, text, t.EditorID!));
        }
        foreach (var c in At(merila)) info.Conditions.Add(c.DeepCopy());
        info.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
        t.Responses.Add(info);
        return info;
    }
    var welcome = Say(tWelcome, "welcome", false);
    welcome.Conditions.Add(GlobalIs(gDone.FormKey, CompareOperator.EqualTo, 0));
    welcome.VirtualMachineAdapter = new DialogResponsesAdapter
    {
        Scripts = { new ScriptEntry { Name = "AGHallWelcomeTIF", Properties = { new ScriptObjectProperty { Name = "Done", Object = gDone.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited } } } },
        ScriptFragments = new ScriptFragments { FileName = "AGHallWelcomeTIF", OnBegin = new ScriptFragment { ScriptName = "AGHallWelcomeTIF", FragmentName = "Fragment_0" } },
    };
    var up = Say(tUp, "up", false);
    var down = Say(tDown, "down", false);
    Say(tBye, "bye", true);
    // after the welcome all three; after an answer the other and "That's all."
    foreach (var x in new[] { tUp, tDown, tBye }) welcome.LinkTo.Add(new FormLink<IDialogTopicGetter>(x.FormKey));
    foreach (var x in new[] { tDown, tBye }) up.LinkTo.Add(new FormLink<IDialogTopicGetter>(x.FormKey));
    foreach (var x in new[] { tUp, tBye }) down.LinkTo.Add(new FormLink<IDialogTopicGetter>(x.FormKey));

    // the ForceGreet: vanilla's, its topic the welcome; only while she and a member player share a hall cell, she is up and
    // about (her day runs 6 to 22) and the welcome has not begun
    var fg = (Package)Ed<IPackageGetter>("C00AelaForceGreet").Duplicate(NewKey());
    fg.EditorID = "AGHallWelcomeForceGreet";
    fg.VirtualMachineAdapter = null;
    fg.OwnerQuest.SetTo(q.FormKey);
    fg.Conditions.Clear();
    var topicData = new PackageDataTopic();
    topicData.Topics.Add(new TopicReference { Reference = tWelcome.ToLink<IDialogTopicGetter>() });
    fg.Data[7] = topicData;
    // her greeting distance (she started the conversation from too far away): the template's
    // "Forcegreet Distance (Don't change ref, just radius)" input, near the player; vanilla leaves it at the template's 300 (about
    // 4.3 m, read from ForceGreet 0003C1C4), here 150 (about 2 m) so she walks up first
    fg.Data[75] = new PackageDataLocation { Location = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(playerRef) }, Radius = 150 } };
    // her trigger: the template's "Trigger Location (Player here causes forcegreet)" input, near herself; the template's 500
    // (about 7 m) leaves her at the map until the player walks over. 8000 spans the hall's main cell, so she sets off as soon
    // as the package's conditions hold (same cell, member, her hours)
    if (fg.Data.TryGetValue(62, out var trig) && trig is PackageDataLocation tl && tl.Location is LocationTargetRadius tr) tr.Radius = 8000;
    else throw new Exception("Merila's welcome: the ForceGreet has no trigger location input 62");
    fg.Conditions.Add(GlobalIs(gDone.FormKey, CompareOperator.EqualTo, 0));
    fg.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
    fg.Conditions.Add(Hour(CompareOperator.GreaterThanOrEqualTo, 6));
    fg.Conditions.Add(Hour(CompareOperator.LessThan, 22));
    { var d = new GetInSameCellConditionData(); d.Target.Link.SetTo(playerRef); fg.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }); }
    { var d = new GetSleepingConditionData(); fg.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d }); }
    { var d = new IsInCombatConditionData { RunOnType = Condition.RunOnType.Reference }; d.Reference.SetTo(playerRef); fg.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d }); }
    foreach (var c in InHallCells()) fg.Conditions.Add(c);
    var alias = new QuestAlias
    {
        ID = 0, Name = "Merila", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReserved,
        ForcedReference = new FormLinkNullable<IPlacedGetter>(merilaRef),
    };
    alias.PackageData.Add(fg.ToLink<IPackageGetter>());
    q.Aliases.Add(alias);
    q.NextAliasID = 1;
    // her wait (she was half the hall away when the player signed up; she should meet the player as soon as they sign up,
    // or on their first visit if already registered):
    // until the welcome is done, 06:00-22:00, she roams the services nook by the map of Skyrim (the hall's
    // AGHallAssistantMapMarker, a StudyMarker she uses as she wanders), meals included. An alias package after the ForceGreet, so
    // the welcome wins the moment it can run, and none of her own packages' IDs move; made last in this block so nothing moves here
    var mapMarker = hallNamed.TryGetValue("AGHallAssistantMapMarker", out var mm) ? mm : throw new Exception("Merila's wait: AGHallAssistantMapMarker is not in the hall's plugin");
    var wait = (Package)pkgSrc["leisure"].Duplicate(NewKey());
    wait.EditorID = "AGHallWelcomeWait";
    wait.VirtualMachineAdapter = null;
    wait.OwnerQuest.SetTo(q.FormKey);
    wait.Conditions.Clear();
    wait.ScheduleHour = 6; wait.ScheduleMinute = 0; wait.ScheduleDurationInMinutes = 16 * 60;
    wait.ScheduleDayOfWeek = Package.DayOfWeek.Any;
    ((PackageDataLocation)wait.Data[0]).Location = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(mapMarker) }, Radius = 200 };
    // the Sandbox's inputs (measured, see NPCGEN_PROBE_PACKAGES): on 5 idle markers, 7 wandering; off 1 eating, 3 sleeping, 6 sitting,
    // 31 special furniture (the nook's hearth)
    foreach (var (k, on) in new (sbyte, bool)[] { (5, true), (7, true), (1, false), (3, false), (6, false), (31, false) })
        if (wait.Data.TryGetValue(k, out var dv) && dv is PackageDataBool db) db.Data = on;
        else throw new Exception($"Merila's wait: the Sandbox has no input {k}");
    wait.Conditions.Add(GlobalIs(gDone.FormKey, CompareOperator.EqualTo, 0));
    alias.PackageData.Add(wait.ToLink<IPackageGetter>());

    CheckTakes(mwLines.Select(l => (l.Key, l.Id)));
    uint Real(uint id) => id >= 0x8000 ? id : idBase + id;
    string FileOf(uint fid, int part, string topic)
    {
        var (qq, tp) = (q.EditorID!, topic);
        if (qq.Length + tp.Length > 25) { qq = qq[..10]; tp = tp[..Math.Min(tp.Length, 25 - qq.Length)]; }
        return $"{qq}_{tp}_{fid:X8}_{part}.fuz".ToLowerInvariant();
    }
    var missing = mwLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc),
        FileOf(Real(l.Id), l.Part, l.Topic))));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "welcome_lines.json"), JsonSerializer.Serialize(mwLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{Real(l.Id):X8}", response = l.Part, quest = q.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
    if (missing > 0 && Environment.GetEnvironmentVariable("AG_WELCOME_BUILD") != "1")
        Console.WriteLine($"WARNING Merila's welcome held out of this build: {missing} of {mwLines.Count} voice files not in build/Sound yet");
    else
    {
        mod.Globals.Add(gDone); mod.Quests.Add(q); mod.DialogBranches.Add(b);
        foreach (var x in new[] { tWelcome, tUp, tDown, tBye }) mod.DialogTopics.Add(x);
        mod.Packages.Add(fg); mod.Packages.Add(wait);
        Console.WriteLine($"Merila's welcome: {mwLines.Count} lines, once, on the first visit as a member");
    }
    return 0;
});

// The Jarl's request (mq102_dialogue.json): in Before the Storm's council scene (Skyrim.esm MQ102DragonsreachScene2) the
// DLL (JarlRequest.cpp) points Balgruuf's "Irileth, send a detachment to Riverwood at once." at AGHallJarlOrderTopic, so
// he sends word to the Guild instead. The vanilla scene and topic records stay untouched. His line plays in a voice made
// from his own lines, filed under his voice type; AGHallFlagTIF sets AGHallJarlAskedGlobal as it begins. Willem then
// greets the player with jarlWord once, member or not: ahead of his hellos, while asked and not yet said, and his
// AGHallFlagTIF sets AGHallJarlWordSaidGlobal. Its own block, 0x1F70-0x1F90 (merged 0x9770-); the topic is first, at a
// fixed ID the DLL reads (0x9770 merged). Riverwood site only: the DLL swaps the line only there, and Willem's word is
// conditioned on the site global. Held out until its recordings are in (AG_JARL_BUILD=1 builds it without them).
var jrPath = Path.Combine(npcsDir, "mq102_dialogue.json");
if (File.Exists(jrPath)) InIds(0x1F70u, 0x1F90u, "the Jarl's request", () =>
{
    var jr = JsonDocument.Parse(File.ReadAllText(jrPath)).RootElement;
    var skyrim = ModKey.FromFileName("Skyrim.esm");
    const string B = "BalgruuftheGreater", W = "AGHallGuildMaster";
    // vanilla's line it stands in for: its topic (a Scene topic of MQ102's) and its one INFO, for the topic's kind and the emotion
    var vTopic = cache.Resolve<IDialogTopicGetter>(new FormKey(skyrim, 0x0D50BD));
    var vInfo = vTopic.Responses.FirstOrDefault(r => r.FormKey.ID == 0x0D50C8) ?? throw new Exception("the Jarl's request: Skyrim.esm 0D50BD has no INFO 0D50C8");
    var vResp = vInfo.Responses.First();
    var balgruuf = cache.Resolve<INpcGetter>(new FormKey(skyrim, 0x013BBD));
    var tOrder = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)   // first: the DLL's fixed ID
    {
        EditorID = "AGHallJarlOrderTopic", Priority = vTopic.Priority, Category = vTopic.Category, Subtype = vTopic.Subtype,
        SubtypeName = vTopic.SubtypeName,
    };
    var q = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallJarlRequest", Flags = Quest.Flag.StartGameEnabled, Priority = 60 };
    tOrder.Quest = q.ToNullableLink();
    var gAsked = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallJarlAskedGlobal", Data = 0 };
    var gSaid = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallJarlWordSaidGlobal", Data = 0 };
    DialogResponsesAdapter SetsOnBegin(GlobalShort g) => new()
    {
        Scripts = { new ScriptEntry { Name = "AGHallFlagTIF", Properties = { new ScriptObjectProperty { Name = "Flag", Object = g.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited } } } },
        ScriptFragments = new ScriptFragments { FileName = "AGHallFlagTIF", OnBegin = new ScriptFragment { ScriptName = "AGHallFlagTIF", FragmentName = "Fragment_0" } },
    };
    var jrLines = new List<(string Key, string Npc, string Voice, uint Id, int Part, string Text, string Topic)>();
    DialogResponses Lines(string slot, string npc, string voice, DialogTopic topic, Emotion emo, uint emoValue)
    {
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{npc}_{slot}" };
        var part = 0;
        foreach (var text in jr.GetProperty(slot).EnumerateArray().Select(x => x.GetString()!))
        {
            if (text.Length > 150) throw new Exception($"the Jarl's request: {slot} part {part + 1} is {text.Length} characters, over vanilla's 150");
            info.Responses.Add(new DialogResponse { Text = text, Emotion = emo, EmotionValue = emoValue, ResponseNumber = (byte)++part });
            jrLines.Add(($"{npc}:mq102:{slot}#{part}", npc, voice, info.FormKey.ID, part, text, topic.EditorID!));
        }
        return info;
    }
    // Balgruuf's order: said only by him (the scene's speaker), with vanilla's line's emotion
    var order = Lines("jarlOrder", B, cache.Resolve<IVoiceTypeGetter>(balgruuf.Voice.FormKey).EditorID!, tOrder, vResp.Emotion, vResp.EmotionValue);
    { var d = new GetIsIDConditionData(); d.Object.Link.SetTo(balgruuf.FormKey); order.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }); }
    order.VirtualMachineAdapter = SetsOnBegin(gAsked);
    tOrder.Responses.Add(order);
    // Willem's word: his greeting, once, ahead of his hellos in the hall's hello topic (member or not)
    var helloTopic = mod.DialogTopics.FirstOrDefault(t => t.EditorID == clerkHelloEd);
    var word = Lines("jarlWord", W, VoiceOf(W), helloTopic ?? tOrder, Emotion.Neutral, 50);
    foreach (var c in At(Hall(W))) word.Conditions.Add(c.DeepCopy());
    word.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new IsInDialogueWithPlayerConditionData() });
    word.Conditions.Add(GlobalIs(gAsked.FormKey, CompareOperator.EqualTo, 1));
    word.Conditions.Add(GlobalIs(gSaid.FormKey, CompareOperator.EqualTo, 0));
    word.Conditions.Add(AtSite(1));   // the hall next to Riverwood: a save moved to another site since keeps his word unsaid
    word.VirtualMachineAdapter = SetsOnBegin(gSaid);

    CheckTakes(jrLines.Select(l => (l.Key, l.Id)));
    uint Real(uint id) => id >= 0x8000 ? id : idBase + id;
    string FileOf(uint fid, int part, string quest, string topic)
    {
        var (qq, tp) = (quest, topic);
        if (qq.Length + tp.Length > 25) { qq = qq[..10]; tp = tp[..Math.Min(tp.Length, 25 - qq.Length)]; }
        return $"{qq}_{tp}_{fid:X8}_{part}.fuz".ToLowerInvariant();
    }
    string QuestOf(string topic) => topic == clerkHelloEd ? clerkQuest.EditorID! : q.EditorID!;
    var missing = jrLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", l.Voice,
        FileOf(Real(l.Id), l.Part, QuestOf(l.Topic), l.Topic))));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "mq102_lines.json"), JsonSerializer.Serialize(jrLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = l.Voice, info = $"{Real(l.Id):X8}", response = l.Part, quest = QuestOf(l.Topic), topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
    if (helloTopic == null)
        Console.WriteLine("WARNING the Jarl's request held out: the staff lines (Willem's hellos) are not in this build");
    else if (missing > 0 && Environment.GetEnvironmentVariable("AG_JARL_BUILD") != "1")
        Console.WriteLine($"WARNING the Jarl's request held out of this build: {missing} of {jrLines.Count} voice files not in build/Sound yet");
    else
    {
        // ahead of Willem's first hello (his helloNew group opens his lines in the topic)
        var at = helloTopic.Responses.ToList().FindIndex(r => (r.EditorID ?? "").StartsWith($"AGHallInfo_{W}_hello"));
        if (at < 0) throw new Exception($"the Jarl's request: {W} has no hello in {clerkHelloEd} to go ahead of");
        word.PreviousDialog = at > 0 ? new FormLinkNullable<IDialogResponsesGetter>(helloTopic.Responses[at - 1].FormKey) : new FormLinkNullable<IDialogResponsesGetter>();
        helloTopic.Responses[at].PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(word.FormKey);
        helloTopic.Responses.Insert(at, word);
        mod.Globals.Add(gAsked); mod.Globals.Add(gSaid); mod.Quests.Add(q); mod.DialogTopics.Add(tOrder);
        Console.WriteLine($"the Jarl's request: Balgruuf's order ({order.Responses.Count} parts) and Willem's word, once{(missing > 0 ? $" ({missing} voice files missing: AG_JARL_BUILD)" : "")}");
    }
    return 0;
});

// The promotion trials (trial_quests.json; plans/promotion-trial.md in the hall's notes).
// Their own ID block, 0x2000-0x21FF here (merged 0x9800-0x99FF, the hall session's grant 2026-11-05). The first
// records sit at fixed IDs the DLL reads (GuildHall.cpp): 0x2000 the trials' global (AG's MCM toggle, kept by the DLL),
// 0x2001 their dialogue quest, 0x2002-0x2006 the five quests (D ... S), 0x2007-0x200B the five creatures, 0x200C-0x2010
// the five trophies. Willem's two topics ("I'm ready for my trial." / "It's done. Here's the trophy.") are their dialogue
// quest's; the clerks' trial lines go AHEAD of their own in AGHallClerkTopicPromote, and Willem's trial W0 ahead of his
// guild-talk W0, each of theirs given a trials-off condition (the NPC session's records, not its code). Held out until every
// voice file is in (AG_TRIAL_BUILD=1 forces it in, =0 leaves it out); build/trial_lines.json is written either way, so the
// lines can be recorded under their real names. A part said twice is one take ("copyOf"): every brief is said after
// Willem's intro (the first trial) and on its own; the clerk's done line is followed by her recorded promote line.
var trPath = Path.Combine(npcsDir, "trial_quests.json");
if (File.Exists(trPath) && Environment.GetEnvironmentVariable("AG_TRIAL_BUILD") != "0")
{
    var tq = JsonDocument.Parse(File.ReadAllText(trPath)).RootElement;
    var trLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic, string Quest, string? CopyOf)>();
    var trAdd = new List<Action>();   // what joins the plugin, once the build includes the trials
    var skyrim = ModKey.FromFileName("Skyrim.esm");
    var trWillem = Hall("AGHallGuildMaster");
    FormKey RefOf(string ed) => cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == ed + "Ref").FormKey;
    var trials = tq.GetProperty("trials").EnumerateArray().ToList();
    InIds(0x2000u, 0x2200u, "the promotion trials", () =>
    {
        // the fixed IDs first, in the DLL's order
        var gTrials = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallTrialsGlobal", Data = 1 };
        var dlgQuest = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallTrials", Flags = Quest.Flag.StartGameEnabled, Priority = 60 };
        var quests = trials.Select(t => new Quest(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = t.GetProperty("quest").GetString(), Name = t.GetProperty("name").GetString(), Priority = 70, Type = Quest.TypeEnum.SideQuest,
        }).ToList();
        var creatures = trials.Select(t =>
        {
            var c = t.GetProperty("creature");
            var src = Ed<INpcGetter>(c.GetProperty("base").GetString()!);
            var n = (Npc)src.Duplicate(NewKey());
            n.EditorID = $"AGHallTrialCreature{t.GetProperty("rank").GetString()}";
            n.Configuration.Flags |= NpcConfiguration.Flag.Unique;
            CreatureFactionsOnly(n);
            // a template's stats would win over ours: the copy keeps its own (Dawnguard's copies carry the same numbers)
            if (!n.Template.IsNull) n.Configuration.TemplateFlags &= ~NpcConfiguration.TemplateFlag.Stats;
            n.Configuration.HealthOffset = (short)(n.Configuration.HealthOffset + c.GetProperty("healthAdd").GetInt32());
            if (c.TryGetProperty("spellsAdd", out var sp))
            {
                n.ActorEffect ??= new ExtendedList<IFormLinkGetter<ISpellRecordGetter>>();
                foreach (var x in sp.EnumerateArray()) n.ActorEffect.Add(Ed<ISpellGetter>(x.GetString()!).ToLink<ISpellRecordGetter>());
            }
            if (c.TryGetProperty("aggressive", out var ag) && ag.GetBoolean()) n.AIData.Aggression = Aggression.Aggressive;
            Console.WriteLine($"trials: {n.EditorID} from {src.EditorID}: health offset {n.Configuration.HealthOffset}, template {(n.Template.IsNull ? "none" : n.Template.FormKey.ToString())} ({n.Configuration.TemplateFlags})");
            return n;
        }).ToList();
        var trophies = trials.Select(t =>
        {
            var src = Ed<IMiscItemGetter>(t.GetProperty("trophy").GetProperty("model").GetString()!);
            return new MiscItem(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallTrialTrophy{t.GetProperty("rank").GetString()}", Name = t.GetProperty("trophy").GetProperty("name").GetString(),
                Value = 0, Weight = src.Weight, Model = src.Model?.DeepCopy(), ObjectBounds = src.ObjectBounds.DeepCopy(),
                PickUpSound = src.PickUpSound.AsNullable(), PutDownSound = src.PutDownSound.AsNullable(),
                // (the inventory picks a misc item's icon by its keywords, and
                // with none a trophy showed the fallback box) the creature-part icon, as hagraven claws and vanilla's heads carry
                Keywords = new() { Ed<IKeywordGetter>("VendorItemAnimalPart").ToLinkGetter() },
            };
        }).ToList();
        var gIntro = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallTrialIntroGlobal", Data = 0 };
        // where the trophy is made, disabled, before it goes into the creature's inventory: Caralion's anchor under the hall's floor, else our own
        var anchorRef = cell.Persistent.OfType<PlacedObject>().FirstOrDefault(r => r.EditorID == "AGHallQuestAnchorMarker");
        PlacedObject? ownAnchor = null;
        if (anchorRef == null)
        {
            ownAnchor = new PlacedObject(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = "AGHallTrialAnchorMarker", Base = new FormLinkNullable<IPlaceableObjectGetter>(new FormKey(skyrim, 0x3B)),
                Placement = new Placement { Position = new P3Float(0, 0, -2000), Rotation = new P3Float(0, 0, 0) },
            };
            anchorRef = ownAnchor;
        }

        ConditionFloat StageOf(Quest q, CompareOperator op, float v, bool or = false)
        { var d = new GetStageConditionData(); d.Quest.Link.SetTo(q.FormKey); return new() { CompareOperator = op, ComparisonValue = v, Data = d, Flags = or ? Condition.Flag.OR : 0 }; }
        ConditionFloat Running(Quest q, bool yes)
        { var d = new GetQuestRunningConditionData(); d.Quest.Link.SetTo(q.FormKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = yes ? 1 : 0, Data = d }; }
        ConditionFloat Completed(FormKey q, bool yes)
        { var d = new GetQuestCompletedConditionData(); d.Quest.Link.SetTo(q); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = yes ? 1 : 0, Data = d }; }
        ConditionFloat Holds(MiscItem item)
        {
            var d = new GetItemCountConditionData { RunOnType = Condition.RunOnType.Reference }; d.Reference.SetTo(new FormKey(skyrim, 0x14)); d.ItemOrList.Link.SetTo(item.FormKey);
            return new() { CompareOperator = CompareOperator.GreaterThanOrEqualTo, ComparisonValue = 1, Data = d };
        }
        ConditionFloat IsWillem() { var d = new GetIsIDConditionData(); d.Object.Link.SetTo(trWillem.FormKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
        ConditionFloat TrialsOn(bool on) => GlobalIs(gTrials.FormKey, CompareOperator.EqualTo, on ? 1 : 0);

        // each trial: aliases 0 Willem, 1-2 the clerks (the hall's refs), 3 the creature, 4 its trophy, 5 its spot, 6 the player
        QuestAlias Alias(uint id, string name, QuestAlias.Flag flags) => new() { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = flags };
        for (var i = 0; i < trials.Count; i++)
        {
            var t = trials[i]; var q = quests[i];
            var aW = Alias(0, "Willem", QuestAlias.Flag.AllowReserved); aW.ForcedReference = new FormLinkNullable<IPlacedGetter>(RefOf("AGHallGuildMaster"));
            q.Aliases.Add(aW);
            for (var k = 0; k < clerkIds.Length; k++)
            {
                var a = Alias((uint)(1 + k), clerkIds[k], QuestAlias.Flag.AllowReserved | QuestAlias.Flag.Optional);
                a.ForcedReference = new FormLinkNullable<IPlacedGetter>(RefOf(clerkIds[k]));
                q.Aliases.Add(a);
            }
            q.Aliases.Add(Alias(3, "Creature", QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved));
            q.Aliases.Add(Alias(4, "Trophy", QuestAlias.Flag.Optional | QuestAlias.Flag.QuestObject));
            q.Aliases.Add(Alias(5, "Spot", QuestAlias.Flag.Optional));
            var aP = Alias(6, "Player", QuestAlias.Flag.AllowReserved); aP.ForcedReference = new FormLinkNullable<IPlacedGetter>(new FormKey(skyrim, 0x14));
            q.Aliases.Add(aP);
            q.NextAliasID = 7;
            // A creature that flies (the S trial's dragon) circles its spot until it sees the player, as vanilla's quest dragons
            // circle a marker (Mirmulnir at the Western Watchtower, the burial mounds): left to its own AI it flies off across
            // the map, the quest's marker with it. A copy of Mirmulnir's MQ104DragonOrbitFort (vanilla's usual circle: 3000 to
            // 8000 out, 4000 up; MQ206's High Hrothgar circle is 12000-16000) on the creature's alias, its place the spot alias (5);
            // one ID per trial at the top of the block, so no other record's ID moves
            if (t.GetProperty("creature").TryGetProperty("orbit", out var orbitOn) && orbitOn.GetBoolean())
            {
                var rank = t.GetProperty("rank").GetString();
                var orbit = InIds(0x21F0u + (uint)i, 0x21F1u + (uint)i, "the trial creature's orbit", () => (Package)Ed<IPackageGetter>("MQ104DragonOrbitFort").Duplicate(NewKey()));
                orbit.EditorID = $"AGHallTrial{rank}PkgOrbit"; orbit.Conditions.Clear(); orbit.OwnerQuest.SetTo(q.FormKey); orbit.VirtualMachineAdapter = null;
                var place = orbit.Data.Values.OfType<PackageDataLocation>().First();
                place.Location = new LocationTargetRadius
                {
                    Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = 5 }, Radius = place.Location.Radius,
                };
                q.Aliases.First(a => a.ID == 3).PackageData.Add(orbit.ToLink<IPackageGetter>());
                trAdd.Add(() => mod.Packages.Add(orbit));
                Console.WriteLine($"trials: {orbit.EditorID} circles the spot (radius {place.Location.Radius}; " +
                    string.Join(", ", orbit.Data.Values.OfType<PackageDataFloat>().Select(f => f.Data.ToString("0"))) + ")");
            }
            // The others stay about their spot. With no package of its own a creature keeps about its home (vanilla's
            // DefaultMasterPackage), and an actor made in play has its home where it was made (vanilla's WE07 gives the giants
            // it creates at a marker DefaultSandboxEditorLocation1024). PlaceCreature made the creature under the hall's floor
            // before it made it at the spot, so one a save already has walked to the hall. A copy of
            // DefaultSandboxEditorLocation512 at the spot alias (5) on the creature's alias; one ID per trial below the orbit's
            else
            {
                var rank = t.GetProperty("rank").GetString();
                var stay = InIds(0x21E0u + (uint)i, 0x21E1u + (uint)i, "the trial creature's stay", () => (Package)Ed<IPackageGetter>("DefaultSandboxEditorLocation512").Duplicate(NewKey()));
                stay.EditorID = $"AGHallTrial{rank}PkgStay"; stay.Conditions.Clear(); stay.OwnerQuest.SetTo(q.FormKey); stay.VirtualMachineAdapter = null;
                var place = stay.Data.Values.OfType<PackageDataLocation>().Single();
                place.Location = new LocationTargetRadius
                {
                    Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = 5 }, Radius = place.Location.Radius,
                };
                q.Aliases.First(a => a.ID == 3).PackageData.Add(stay.ToLink<IPackageGetter>());
                trAdd.Add(() => mod.Packages.Add(stay));
                Console.WriteLine($"trials: {stay.EditorID} keeps the creature about its spot (radius {place.Location.Radius})");
            }
            var journal = t.GetProperty("journal");
            foreach (var st in new ushort[] { 10, 15, 20, 30, 40, 50, 100 })
            {
                if (!journal.TryGetProperty(st.ToString(), out var text)) continue;
                var entry = new QuestLogEntry { Flags = st == 100 ? QuestLogEntry.Flag.CompleteQuest : 0, Entry = text.GetString() };
                q.Stages.Add(new QuestStage { Index = st, LogEntries = { entry } });
            }
            foreach (var o in t.GetProperty("objectives").EnumerateObject())
            {
                var ix = ushort.Parse(o.Name);
                var obj = new QuestObjective { Index = ix, DisplayText = o.Value.GetString() };
                foreach (var alias in ix switch { 20 or 30 => new[] { 3 }, 50 => new[] { 1, 2 }, _ => new[] { 0 } })
                    obj.Targets.Add(new QuestObjectiveTarget { AliasID = alias });
                q.Objectives.Add(obj);
            }
            ScriptObjectProperty Obj(string name, FormKey k) => new() { Name = name, Object = new FormLink<ISkyrimMajorRecordGetter>(k), Flags = ScriptProperty.Flag.Edited };
            ScriptObjectProperty AliasProp(string name, int alias) => new() { Name = name, Object = q.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias, Flags = ScriptProperty.Flag.Edited };
            var c = t.GetProperty("creature");
            var qs = new ScriptEntry { Name = "AGHallTrialQuestScript", Properties = {
                new ScriptIntProperty { Name = "RankIndex", Data = t.GetProperty("rankIndex").GetInt32(), Flags = ScriptProperty.Flag.Edited },
                Obj("CreatureBase", creatures[i].FormKey), Obj("TrophyItem", trophies[i].FormKey), Obj("Anchor", anchorRef.FormKey),
                Obj("XMarker", Ed<IStaticGetter>("XMarker").FormKey), Obj("IntroGlobal", gIntro.FormKey),
                AliasProp("CreatureAlias", 3), AliasProp("TrophyAlias", 4), AliasProp("SpotAlias", 5),
                new ScriptFloatListProperty { Name = "Spot", Data = new ExtendedList<float>(t.GetProperty("spot").EnumerateArray().Select(x => x.GetSingle())), Flags = ScriptProperty.Flag.Edited },
            } };
            if (c.TryGetProperty("armorAdd", out var arm)) qs.Properties.Add(new ScriptFloatProperty { Name = "ArmorAdd", Data = arm.GetSingle(), Flags = ScriptProperty.Flag.Edited });
            // how far from its spot the creature may be before it has strayed (the script's default otherwise; the orbiting dragon's own)
            if (t.TryGetProperty("strayDistance", out var stray)) qs.Properties.Add(new ScriptFloatProperty { Name = "StrayDistance", Data = stray.GetSingle(), Flags = ScriptProperty.Flag.Edited });
            if (c.TryGetProperty("headless", out var hl)) qs.Properties.Add(Obj("HeadlessBase", Ed<INpcGetter>(hl.GetString()!).FormKey));
            QuestFragmentAlias AliasScript(int alias, string script) => new()
            {
                Property = new ScriptObjectProperty { Object = q.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias },
                Scripts = { new ScriptEntry { Name = script } },
            };
            q.VirtualMachineAdapter = new QuestAdapter
            {
                Scripts = { qs },
                Aliases = { AliasScript(3, "AGHallTrialAliasCreature"), AliasScript(4, "AGHallTrialAliasTrophy"), AliasScript(6, "AGHallTrialAliasPlayer") },
            };
        }

        // the lines
        DialogResponsesAdapter Tif(string fragment, ScriptProperty prop) => new()
        {
            Scripts = { new ScriptEntry { Name = "AGHallTrialTIF", Properties = { prop } } },
            ScriptFragments = new ScriptFragments { FileName = "AGHallTrialTIF", OnEnd = new ScriptFragment { ScriptName = "AGHallTrialTIF", FragmentName = fragment } },
        };
        ScriptObjectProperty TrialProp(Quest q) => new() { Name = "Trial", Object = q.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited };
        ScriptObjectListProperty TrialsProp()
        {
            var p = new ScriptObjectListProperty { Name = "Trials", Flags = ScriptProperty.Flag.Edited };
            foreach (var q in quests) p.Objects.Add(new ScriptObjectProperty { Object = q.ToLink<ISkyrimMajorRecordGetter>() });
            return p;
        }
        DialogResponses Info(string ed, string npc, string keyStem, IEnumerable<(string Text, string? CopyOf)> parts, string topic, string quest)
        {
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = ed, Flags = new DialogResponseFlags() };
            var part = 0;
            foreach (var (text, copyOf) in parts)
            {
                if (text.Length > 150) throw new Exception($"trials: {ed} part {part + 1} is {text.Length} characters, over vanilla's 150");
                info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = (byte)++part });
                trLines.Add(($"{keyStem}#{part}", npc, info.FormKey.ID, part, text, topic, quest, copyOf));
            }
            return info;
        }
        List<string> Parts(JsonElement e) => e.EnumerateArray().Select(x => x.GetString()!).ToList();
        DialogBranch Branch(string ed) => new(NewKey(), SkyrimRelease.SkyrimSE)
            { EditorID = ed, Quest = dlgQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
        DialogTopic Topic(string ed, DialogBranch b, string prompt)
        {
            var x = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = ed, Name = prompt, Priority = 50, Branch = b.ToNullableLink(), Quest = dlgQuest.ToNullableLink(),
                Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
            };
            b.StartingTopic.SetTo(x.FormKey);
            return x;
        }
        void Chain(DialogTopic t, DialogResponses r) { if (t.Responses.Count > 0) r.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey); t.Responses.Add(r); }
        var bStart = Branch("AGHallTrialBranchStart"); var tStart = Topic("AGHallTrialTopicStart", bStart, tq.GetProperty("prompts").GetProperty("trialStart").GetString()!);
        var bHand = Branch("AGHallTrialBranchHandIn"); var tHand = Topic("AGHallTrialTopicHandIn", bHand, tq.GetProperty("prompts").GetProperty("trialHandIn").GetString()!);
        const string W = "AGHallGuildMaster";
        var intro = Parts(tq.GetProperty("willem").GetProperty("intro"));
        string? firstIntro = null;   // the intro is recorded once, under the first trial's INFO
        for (var i = 0; i < trials.Count; i++)
        {
            var t = trials[i]; var q = quests[i]; var rank = t.GetProperty("rank").GetString()!;
            var brief = Parts(t.GetProperty("brief"));
            Condition[] Before() => new Condition[] { IsWillem() }.Concat(InHallCells()).Append(TrialsOn(true))
                .Append(StageOf(q, CompareOperator.GreaterThanOrEqualTo, 10)).Append(StageOf(q, CompareOperator.LessThan, 20)).ToArray();
            FormKey? waits = t.GetProperty("creature").TryGetProperty("waitsFor", out var wf) ? Ed<IQuestGetter>(wf.GetString()!).FormKey : null;
            if (waits is { } mq)
            {
                var ny = Info($"AGHallInfo_{W}_trial_notYet{rank}", W, $"{W}:trial:notYet{rank}",
                    Parts(tq.GetProperty("willem").GetProperty("notYet" + rank)).Select(x => (x, (string?)null)), tStart.EditorID!, dlgQuest.EditorID!);
                ny.Conditions.AddRange(Before()); ny.Conditions.Add(Completed(mq, false));
                ny.VirtualMachineAdapter = Tif("Fragment_NotYet", TrialProp(q));
                Chain(tStart, ny);
            }
            var briefKey = $"{W}:trial:brief{rank}";
            var withIntro = Info($"AGHallInfo_{W}_trial_introBrief{rank}", W, $"{W}:trial:introBrief{rank}",
                intro.Select((x, k) => (x, firstIntro == null ? null : (string?)$"{firstIntro}#{k + 1}"))
                     .Concat(brief.Select((x, k) => (x, (string?)$"{briefKey}#{k + 1}"))), tStart.EditorID!, dlgQuest.EditorID!);
            firstIntro ??= $"{W}:trial:introBrief{rank}";
            withIntro.Conditions.AddRange(Before()); withIntro.Conditions.Add(GlobalIs(gIntro.FormKey, CompareOperator.EqualTo, 0));
            if (waits is { } mq2) withIntro.Conditions.Add(Completed(mq2, true));
            withIntro.VirtualMachineAdapter = Tif("Fragment_Brief", TrialProp(q));
            Chain(tStart, withIntro);
            var alone = Info($"AGHallInfo_{W}_trial_brief{rank}", W, briefKey, brief.Select(x => (x, (string?)null)), tStart.EditorID!, dlgQuest.EditorID!);
            alone.Conditions.AddRange(Before());
            if (waits is { } mq3) alone.Conditions.Add(Completed(mq3, true));
            alone.VirtualMachineAdapter = Tif("Fragment_Brief", TrialProp(q));
            Chain(tStart, alone);
            var done = Info($"AGHallInfo_{W}_trial_done{rank}", W, $"{W}:trial:done{rank}", Parts(t.GetProperty("done")).Select(x => (x, (string?)null)), tHand.EditorID!, dlgQuest.EditorID!);
            done.Conditions.Add(IsWillem()); done.Conditions.AddRange(InHallCells()); done.Conditions.Add(TrialsOn(true));
            done.Conditions.Add(StageOf(q, CompareOperator.EqualTo, 40)); done.Conditions.Add(Holds(trophies[i]));
            done.VirtualMachineAdapter = Tif("Fragment_HandIn", TrialProp(q));
            Chain(tHand, done);
        }
        // the clerks: ahead of their own lines in AGHallClerkTopicPromote ("I'd like to apply for promotion."), with the same
        // conditions (who, where, on shift, registered, eligible) and the trial's own
        var tPromote = mod.DialogTopics.FirstOrDefault(x => x.EditorID == "AGHallClerkTopicPromote");
        var tW0 = mod.DialogTopics.FirstOrDefault(x => x.EditorID == "AGHallTalkW0");
        var clerkTexts = clerkDlg.GetProperty("topics");
        var clerkInfos = new List<(DialogResponses Theirs, List<DialogResponses> Mine)>();
        foreach (var clerk in clerkIds)
        {
            var theirs = tPromote?.Responses.FirstOrDefault(r => r.EditorID == $"AGHallInfo_{clerk}_promoteAsk");
            var lines = tq.GetProperty("clerks").GetProperty(clerk);
            var ask = Info($"AGHallInfo_{clerk}_trial_ask", clerk, $"{clerk}:trial:ask", Parts(lines.GetProperty("trialAsk")).Select(x => (x, (string?)null)), "AGHallClerkTopicPromote", clerkQuest.EditorID!);
            var done = Info($"AGHallInfo_{clerk}_trial_done", clerk, $"{clerk}:trial:done",
                Parts(lines.GetProperty("trialDone")).Select(x => (x, (string?)null)).Append((clerkTexts.GetProperty(clerk).GetProperty("promote").GetString()!, (string?)$"{clerk}:promote")),
                "AGHallClerkTopicPromote", clerkQuest.EditorID!);
            done.Flags!.Flags |= DialogResponses.Flag.Goodbye;
            // the trial is done and already applied for: the player's line says so (the INFO's own prompt, RNAM, as vanilla does)
            done.Prompt = tq.GetProperty("prompts").GetProperty("clerkReady").GetString()!;
            ask.VirtualMachineAdapter = Tif("Fragment_Ask", TrialsProp());
            done.VirtualMachineAdapter = Tif("Fragment_Done", TrialsProp());
            if (theirs == null) continue;
            foreach (var x in new[] { ask, done }) foreach (var cnd in theirs.Conditions) x.Conditions.Add(cnd.DeepCopy());
            ask.Conditions.Add(TrialsOn(true));
            foreach (var q in quests) ask.Conditions.Add(Running(q, false));
            done.Conditions.Add(TrialsOn(true));
            for (var k = 0; k < quests.Count; k++) done.Conditions.Add(StageOf(quests[k], CompareOperator.EqualTo, 50, or: k < quests.Count - 1));
            clerkInfos.Add((theirs, new List<DialogResponses> { done, ask }));
        }
        // Willem's W0 with the trials on, ahead of his own: the approved first part, then his recorded others (their takes)
        var theirW0 = tW0?.Responses.FirstOrDefault(r => r.EditorID == $"AGHallInfo_{W}_talk_W0");
        var w0 = Info($"AGHallInfo_{W}_trial_W0", W, $"{W}:trial:W0", Parts(tq.GetProperty("willem").GetProperty("W0")).Select(x => (x, (string?)null))
            .Concat((theirW0?.Responses.Skip(1) ?? Enumerable.Empty<DialogResponse>()).Select(r => (r.Text!.String!, (string?)$"{W}:talk:W0#{r.ResponseNumber}"))), "AGHallTalkW0", clerkQuest.EditorID!);
        if (theirW0 != null)
        {
            foreach (var cnd in theirW0.Conditions) w0.Conditions.Add(cnd.DeepCopy());
            w0.Conditions.Add(TrialsOn(true));
            foreach (var l in theirW0.LinkTo) w0.LinkTo.Add(new FormLink<IDialogTopicGetter>(l.FormKey));
            w0.Flags!.Flags = theirW0.Flags?.Flags ?? 0;
        }

        // into the plugin, when the build includes them
        trAdd.Add(() =>
        {
            mod.Globals.Add(gTrials); mod.Globals.Add(gIntro);
            mod.Quests.Add(dlgQuest); foreach (var q in quests) mod.Quests.Add(q);
            foreach (var n in creatures) mod.Npcs.Add(n);
            foreach (var x in trophies) mod.MiscItems.Add(x);
            if (ownAnchor != null) cell.Persistent.Add(ownAnchor);
            mod.DialogBranches.Add(bStart); mod.DialogBranches.Add(bHand);
            mod.DialogTopics.Add(tStart); mod.DialogTopics.Add(tHand);
            // ahead of their record in its topic, keeping the topic's PreviousDialog chain; theirs then waits for trials off
            void Ahead(DialogTopic t, DialogResponses theirs, List<DialogResponses> mine)
            {
                var at = t.Responses.IndexOf(theirs);
                var prev = at > 0 ? t.Responses[at - 1].FormKey : (FormKey?)null;
                foreach (var m in mine) { m.PreviousDialog = prev is { } p ? new FormLinkNullable<IDialogResponsesGetter>(p) : new FormLinkNullable<IDialogResponsesGetter>(); prev = m.FormKey; }
                theirs.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(prev!.Value);
                for (var k = 0; k < mine.Count; k++) t.Responses.Insert(at + k, mine[k]);
                theirs.Conditions.Add(TrialsOn(false));
            }
            foreach (var (theirs, mine) in clerkInfos) Ahead(tPromote!, theirs, mine);
            if (theirW0 != null) Ahead(tW0!, theirW0, new List<DialogResponses> { w0 });
            if (clerkInfos.Count < clerkIds.Length) Console.WriteLine("WARNING trials: the clerks' promote lines are not in this build: their trial lines left out");
            if (theirW0 == null) Console.WriteLine("WARNING trials: Willem's guild-talk W0 is not in this build: his trial W0 left out");
        });
        return 0;
    });
    CheckTakes(trLines.Select(l => (l.Key, l.Id)));
    string TrFile(string quest, string topic, uint fid, int part)
    {
        var (q, tp) = (quest, topic);
        if (q.Length + tp.Length > 25) { q = q[..Math.Min(q.Length, 10)]; tp = tp[..Math.Min(tp.Length, 25 - q.Length)]; }
        return $"{q}_{tp}_{fid:X8}_{part}.fuz".ToLowerInvariant();
    }
    var trMissing = trLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc),
        TrFile(l.Quest, l.Topic, l.Id >= 0x8000 ? l.Id : idBase + l.Id, l.Part))));
    if (trMissing > 0 && Environment.GetEnvironmentVariable("AG_TRIAL_BUILD") != "1")
        Console.WriteLine($"WARNING promotion trials held out of this build: {trMissing} of {trLines.Count} voice files not in build/Sound yet");
    else
    {
        foreach (var a in trAdd) a();
        Console.WriteLine($"promotion trials: {trials.Count} quests, {trLines.Count} spoken parts ({trLines.Count(l => l.CopyOf != null)} reuse a take){(trMissing > 0 ? $", {trMissing} voice files missing (AG_TRIAL_BUILD=1)" : "")}");
    }
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "trial_lines.json"), JsonSerializer.Serialize(trLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{(l.Id >= 0x8000 ? l.Id : idBase + l.Id):X8}", response = l.Part, quest = l.Quest, topic = l.Topic, text = l.Text, copyOf = l.CopyOf }),
        new JsonSerializerOptions { WriteIndented = true }));
}

// merged, only what ships: not the audition's candidate faces, nor the hair and colours no one wears (their IDs stay
// reserved, so every shipped record keeps its ID)
if (merge)
{
    var gone = mod.Npcs.Where(n => n.FormKey.ID >= 0x8000 && (n.EditorID ?? "").StartsWith("AGHallFaceCandidate")).Select(n => n.FormKey).ToList();
    foreach (var k in gone) mod.Npcs.Remove(k);
    var worn = new HashSet<FormKey>();
    void Wear(FormKey k)
    {
        if (!worn.Add(k) || !mod.HeadParts.TryGetValue(k, out var hp)) return;
        foreach (var x in hp.ExtraParts) Wear(x.FormKey);
    }
    foreach (var n in mod.Npcs) foreach (var h in n.HeadParts) Wear(h.FormKey);
    // ... and the High Poly Head twin of a worn part ("00KLH_" + its editor ID, the Guild Master's beard): worn when the DLL swaps it in
    var twinOf = mod.HeadParts.Where(h => (h.EditorID ?? "").StartsWith("00KLH_")).ToDictionary(h => h.EditorID!["00KLH_".Length..], h => h.FormKey);
    foreach (var k in worn.ToList())
        if (mod.HeadParts.TryGetValue(k, out var hp) && twinOf.TryGetValue(hp.EditorID ?? "", out var tw)) Wear(tw);
    var hairGone = mod.HeadParts.Where(h => h.FormKey.ID >= 0x8000 && !worn.Contains(h.FormKey)).Select(h => h.FormKey).ToList();
    foreach (var k in hairGone) mod.HeadParts.Remove(k);
    var colours = mod.Npcs.Select(n => n.HairColor.FormKeyNullable).Where(k => k != null).Select(k => k!.Value).ToHashSet();
    var colourGone = mod.Colors.Where(c => c.FormKey.ID >= 0x8000 && !colours.Contains(c.FormKey)).Select(c => c.FormKey).ToList();
    foreach (var k in colourGone) mod.Colors.Remove(k);
    Console.WriteLine($"merge: left out {gone.Count} audition faces, {hairGone.Count} unworn head parts, {colourGone.Count} unworn hair colours");
}
next = Math.Max(next, hairNext);
next = Math.Max(next, topNext);
// Each of the hall folk wears an outfit record of our own holding the vanilla outfit's pieces, as Willem's does: installs
// re-point vanilla's shared outfits at leveled sets of their own (2026-12-23: one install's outfit mod gave Marius a fur hat
// and a blue tunic for farm clothes 03; another's swaps Ylva's hunter outfit), and a person's clothes are part
// of their look. The pieces themselves stay vanilla's, so a texture replacer or a stats fix still reaches them. (Ghrulek's
// stronghold Orc outfit is vanilla's leveled lists, iron to Orcish by level: kept as they are.) Own IDs, 0x9FA0-0x9FAF
// (spike 0x27A0-0x27AF), one per person in this fixed order, so none moves when another is added.
InIds(0x27A0u, 0x27B0u, "the hall folk's own outfits", () =>
{
    foreach (var ed in new[] { "AGHallClerkDay", "AGHallClerkEvening", "AGHallAssistant", "AGHallBarkeeper", "AGHallCook", "AGHallServer",
        "AGHallResidentOrc", "AGHallResidentRanger", "AGHallResidentScout", "AGHallResidentVeteran", "AGHallResidentNoble", "AGHallGoldenHandSellsword" })
    {
        var n = mod.Npcs.First(x => x.EditorID == ed);
        var from = cache.Resolve<IOutfitGetter>(n.DefaultOutfit.FormKey);   // (a vanilla outfit: an own one would not resolve here)
        var own = new Outfit(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"{ed}Outfit", Items = new() };
        foreach (var i in from.Items ?? new List<IFormLinkGetter<IOutfitTargetGetter>>()) own.Items.Add(new FormLink<IOutfitTargetGetter>(i.FormKey));
        mod.Outfits.Add(own);
        n.DefaultOutfit.SetTo(own.FormKey);
        recipes.Add(new { editorId = ed, outfit = own.EditorID, from = from.EditorID });
    }
    return 0;
});

// Each face of our own has a second record, never placed, that only carries it: the High Poly Head set of the baked faces
// is baked for these (bake_faces.sh), the vanilla set for the people themselves, so both sets ship in one folder. Where
// High Poly Head is loaded, AG's DLL points each person's face NPC at their record here (Faces.cpp; the game takes a face's
// files from its root face NPC, as a templated NPC takes its template's) and swaps both to High Poly Head's head parts.
// The records hold the vanilla parts: High Poly Head is never a master. Own IDs, 0x9F90-0x9F9F (spike 0x2790-0x279F,
// 2026-12-21), one per face in this fixed order, so none moves when another is added; hph_faces.json pairs them for the DLL.
{
    var hphFaced = new[] { "AGHallClerkDay", "AGHallClerkEvening", "AGHallGuildMaster", "AGHallAssistant", "AGHallBarkeeper", "AGHallCook",
        "AGHallServer", "AGHallResidentOrc", "AGHallResidentRanger", "AGHallResidentScout", "AGHallResidentVeteran", "AGHallResidentNoble",
        "AGHallGoldenHandSellsword" };
    var pairs = InIds(0x2790u, 0x27A0u, "the High Poly Head face records", () =>
    {
        var list = new List<(string Ed, FormKey Npc, FormKey Face)>();
        foreach (var ed in hphFaced)
        {
            var n = mod.Npcs.First(x => x.EditorID == ed);
            var d = n.Duplicate(NewKey());
            d.EditorID = ed + "HphFace";
            d.Name = null; d.ShortName = null;
            d.VirtualMachineAdapter = null;
            d.Template.Clear(); d.Configuration.TemplateFlags = 0;
            d.Packages.Clear(); d.Factions.Clear(); d.Items = null; d.Perks = null; d.ActorEffect = null; d.Keywords = null;
            d.DefaultOutfit.Clear(); d.SleepingOutfit.Clear();
            mod.Npcs.Add(d);
            list.Add((ed, n.FormKey, d.FormKey));
        }
        return list;
    });
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "hph_faces.json"), JsonSerializer.Serialize(
        pairs.Select(p => new { ed = p.Ed, npc = $"{p.Npc.ID:X8}", face = $"{p.Face.ID:X8}" }), new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"High Poly Head face records: {pairs.Count} ({pairs[0].Face.ID:X}-{pairs[^1].Face.ID:X})");
}
// The lived-in pass (2026-11-17): each staff member's and resident's trunk holds a little of their own, from their bios, in a
// container of its own (the hall's chest duplicated: never respawning, owned as the chest is); the guild's and the player's
// chests (bunks 6-8) stay on the shared empty one. Caralion's keeps the Cloudrest set, lock, key and persistence, and gains a
// few things after it (his ambush moves only the four Cloudrest pieces). Own IDs (0x2200 here, 0x9A00 merged), after every other
// block, so no other record's ID moves.
InIds(0x2200u, 0x2240u, "the trunks", () =>
{
    ContainerEntry E<T>(string ed, int n = 1) where T : class, IItemGetter, IMajorRecordGetter
        => new ContainerEntry { Item = new ContainerItem { Item = new FormLink<IItemGetter>(Ed<T>(ed).FormKey), Count = n } };
    var trunks = new (string Chest, string Ed, ContainerEntry[] Items)[] {
        ("AGHallChestRoom3b", "AGHallTrunkNessa", new[] { E<IArmorGetter>("ClothesFarmClothes03"), E<IArmorGetter>("ClothesFarmBoots02"),
            E<IAmmunitionGetter>("IronArrow", 24), E<IMiscItemGetter>("Gold001", 100) }),       // her first job's kit; the fee, saved
        ("AGHallChestRoom3", "AGHallTrunkMargot", new[] { E<IArmorGetter>("ClothesFineClothes02"), E<IArmorGetter>("ClothesFineBoots01"),
            E<IIngredientGetter>("Lavender", 3), E<IIngredientGetter>("ElvesEar", 2), E<IMiscItemGetter>("Gold001", 60) }),   // the good dress; her mother's herbs
        ("AGHallChestRoom4", "AGHallTrunkMerila", new[] { E<IIngestibleGetter>("DLC2Sujamma"), E<IMiscItemGetter>("Quill01", 2),
            E<IMiscItemGetter>("PaperRoll", 3), E<IArmorGetter>("ClothesFarmClothes01"), E<IMiscItemGetter>("Gold001", 40) }),   // sujamma for bad days
        ("AGHallChestRoom7", "AGHallTrunkBrynja", new[] { E<IArmorGetter>("ClothesFarmClothes02"), E<IArmorGetter>("ClothesFineClothes01"),
            E<IWeaponGetter>("IronDagger"), E<IMiscItemGetter>("Gold001", 75) }),            // two dresses, a farm knife, her savings
        ("AGHallChestRoom6", "AGHallTrunkHenriette", new[] { E<IArmorGetter>("ClothesFarmClothes04"), E<IIngredientGetter>("SaltPile", 3),
            E<IMiscItemGetter>("Gold001", 30) }),
        ("AGHallChestBunk1", "AGHallTrunkGhrulek", new[] { E<IMiscItemGetter>("IngotOrichalcum", 3), E<IIngestibleGetter>("FoodMead", 3),
            E<IMiscItemGetter>("Gold001", 50) }),
        ("AGHallChestBunk2", "AGHallTrunkYlva", new[] { E<IAmmunitionGetter>("SteelArrow", 30), E<IMiscItemGetter>("WolfPelt", 2),
            E<IMiscItemGetter>("Gold001", 150) }),                                           // so she never sleeps in the snow again
        ("AGHallChestBunk3", "AGHallTrunkZhasim", new[] { E<IMiscItemGetter>("Lockpick", 6), E<IMiscItemGetter>("PaperRoll", 2),
            E<IMiscItemGetter>("Gold001", 40) }),
        ("AGHallChestBunk4", "AGHallTrunkMarius", new[] { E<IArmorGetter>("ArmorImperialShield"), E<IMiscItemGetter>("Gold001", 120) }),   // his card winnings
        ("AGHallChestBunk5", "AGHallTrunkCassius", new[] { E<IIngestibleGetter>("WEDL03CyrodilicBrandy"), E<IMiscItemGetter>("Gold001", 70) }),
    };
    if (!merge) { Console.WriteLine("WARNING the trunks: only the merged build fills them; the spike plugin leaves the chests as they are"); return 0; }
    // Henriette's: the kitchen key she kept the twenty-five years the hall stood shut (it opens nothing now; the doors were changed)
    var kitchenKey = (Key)Ed<IKeyGetter>("RiftenSnowShodHouseKey").Duplicate(NewKey());
    kitchenKey.EditorID = "AGHallHenrietteKitchenKey"; kitchenKey.Name = "Old Kitchen Key"; kitchenKey.VirtualMachineAdapter = null;
    mod.Keys.Add(kitchenKey);
    var hallObjs = mod.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).Where(c => hallCells.Contains(c.FormKey))
        .SelectMany(c => c.Persistent.Concat(c.Temporary).OfType<PlacedObject>()).ToList();
    foreach (var (chest, ed, items) in trunks)
    {
        if (!hallRefs.TryGetValue(chest, out var cr)) throw new Exception($"the trunks: no chest named {chest} in the hall");
        var box = (Container)cache.Resolve<IContainerGetter>(cr.Base.FormKey).Duplicate(NewKey());
        box.EditorID = ed; box.Flags &= ~Container.Flag.Respawns; box.Items = new(items);
        if (ed == "AGHallTrunkHenriette")
            box.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = new FormLink<IItemGetter>(kitchenKey.FormKey), Count = 1 } });
        mod.Containers.Add(box);
        hallObjs.First(o => o.FormKey == cr.FormKey).Base.SetTo(box.FormKey);
    }
    // Caralion's: what his family's money buys, after the Cloudrest set
    var cBox = mod.Containers.FirstOrDefault(c => c.EditorID == "AGHallCaralionChest");
    if (cBox is null) throw new Exception("the trunks: Caralion's chest (AGHallCaralionChest) is not in this build");
    cBox.Items!.Add(E<IArmorGetter>("ClothesFineClothes01")); cBox.Items.Add(E<IArmorGetter>("JewelryRingSilver"));
    cBox.Items.Add(E<IMiscItemGetter>("Gold001", 200));
    return 0;
});
// Nessa's quest, Steady Hands (steady_hands.json; tools/hall-private/plans/nessa-quest.md). Own IDs (0x22C0 here, 0x9AC0
// merged), after the bow trunk's branch (0x2280), so no other record's ID moves. The quest is the block's first record:
// AdventurersGuild.dll finds it at 0x9AC0 (her first hit, GuildHall::SteadyHandsHit). Every stage is set by the quest's
// own script (src/hall/papyrus/AGHallSteadyHandsQuestScript.psc), from its aliases' events and the lines' fragments.
var shPath = Path.Combine(npcsDir, "steady_hands.json");
if (File.Exists(shPath)) InIds(0x22C0u, 0x2380u, "Steady Hands", () =>
{
    var sh = JsonDocument.Parse(File.ReadAllText(shPath)).RootElement;
    var shLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic, string Quest, string? CopyOf)>();
    var skyrim = ModKey.FromFileName("Skyrim.esm");
    FormKey Sky(string hex) => new(skyrim, Convert.ToUInt32(hex, 16));
    const string ness = "AGHallClerkEvening";
    var nessaNpc = Hall(ness);
    var emb = sh.GetProperty("embershard");
    var quest = new Quest(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallSteadyHandsQuest", Name = sh.GetProperty("name").GetString(), Priority = 70, Type = Quest.TypeEnum.SideQuest,
        Flags = Quest.Flag.RunOnce,
    };
    mod.Quests.Add(quest);
    // her SkyrimNet bio's after version reads this faction (rank 1 once the quest is done)
    var changed = new Faction(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallNessaChangedFaction", Name = "Nessa after Embershard", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(changed);
    // aliases: 0 Nessa (forced, her placed ref), 1 the player, 2 the chief (the script fills it), 3 the mine's map marker
    QuestAlias Ref(uint id, string name, QuestAlias.Flag flags) => new() { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = flags };
    var aNessa = Ref(0, "Nessa", QuestAlias.Flag.Essential | QuestAlias.Flag.AllowReserved | QuestAlias.Flag.Optional);
    aNessa.ForcedReference = new FormLinkNullable<IPlacedGetter>(ClerkRef(ness));
    var aPlayer = Ref(1, "Player", QuestAlias.Flag.AllowReserved);
    aPlayer.ForcedReference = new FormLinkNullable<IPlacedGetter>(new FormKey(skyrim, 0x14));
    var aChief = Ref(2, "Chief", QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved);
    var aMine = Ref(3, "Mine", QuestAlias.Flag.AllowReserved);
    aMine.ForcedReference = new FormLinkNullable<IPlacedGetter>(Sky(emb.GetProperty("mapMarker").GetString()!));
    quest.Aliases.Add(aNessa); quest.Aliases.Add(aPlayer); quest.Aliases.Add(aChief); quest.Aliases.Add(aMine);
    quest.NextAliasID = 4;
    // stages: 10 accepted, 15 in the mine without her, 20 both in the mine (the chief placed), 30 the chief dead, 35 the
    // fighting over (her talk), 100 done (at the talk's end, in the mine)
    var journal = sh.GetProperty("journal");
    foreach (var st in new ushort[] { 10, 15, 20, 30, 35, 100 })
    {
        var entry = new QuestLogEntry { Flags = st == 100 ? QuestLogEntry.Flag.CompleteQuest : 0 };
        if (journal.TryGetProperty(st.ToString(), out var text)) entry.Entry = text.GetString();
        quest.Stages.Add(new QuestStage { Index = st, LogEntries = { entry } });
    }
    foreach (var o in sh.GetProperty("objectives").EnumerateObject())
    {
        var ix = ushort.Parse(o.Name);
        var obj = new QuestObjective { Index = ix, DisplayText = o.Value.GetString() };
        int? target = ix switch { 10 => 3, 20 => 2, _ => null };   // the mine, then the chief
        if (target is { } t) obj.Targets.Add(new QuestObjectiveTarget { AliasID = t });
        quest.Objectives.Add(obj);
    }
    ConditionFloat Stage(CompareOperator op, float v) { var d = new GetStageConditionData(); d.Quest.Link.SetTo(quest.FormKey); return new() { CompareOperator = op, ComparisonValue = v, Data = d }; }
    ConditionFloat IsNessa() { var d = new GetIsIDConditionData(); d.Object.Link.SetTo(nessaNpc.FormKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    DialogTopic Topic(string ed, Quest owner, string? prompt, DialogBranch? branch, float priority = 50)
    {
        var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = ed, Priority = priority, Quest = owner.ToNullableLink(), Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom,
            SubtypeName = new RecordType("CUST"), Name = prompt,
        };
        if (branch != null) t.Branch.SetTo(branch.FormKey);
        mod.DialogTopics.Add(t);
        return t;
    }
    DialogResponses Say(DialogTopic t, string key, string[] parts, string? onEnd = null, string? onBegin = null, bool goodbye = false, string?[]? copyOf = null)
    {
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{ness}_steadyq_{key.Replace(':', '_')}", Flags = new DialogResponseFlags { Flags = goodbye ? DialogResponses.Flag.Goodbye : 0 } };
        for (var i = 0; i < parts.Length; i++)
        {
            info.Responses.Add(new DialogResponse { Text = parts[i], Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = (byte)(i + 1) });
            shLines.Add(($"{ness}:steadyq:{key}#{i + 1}", ness, info.FormKey.ID, i + 1, parts[i], t.EditorID!, t.Quest.FormKey == quest.FormKey ? quest.EditorID! : clerkQuest.EditorID!, copyOf?[i]));
        }
        info.Conditions.Add(IsNessa());
        if (onEnd != null || onBegin != null)
            info.VirtualMachineAdapter = new DialogResponsesAdapter
            {
                Scripts = { new ScriptEntry { Name = "AGHallSteadyHandsTIF", Properties = {
                    new ScriptObjectProperty { Name = "SteadyHands", Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited } } } },
                ScriptFragments = new ScriptFragments
                {
                    FileName = "AGHallSteadyHandsTIF",
                    OnBegin = onBegin == null ? null : new ScriptFragment { ScriptName = "AGHallSteadyHandsTIF", FragmentName = onBegin },
                    OnEnd = onEnd == null ? null : new ScriptFragment { ScriptName = "AGHallSteadyHandsTIF", FragmentName = onEnd },
                },
            };
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
        return info;
    }
    string Text(string key) => sh.GetProperty("lines").GetProperty(key).GetProperty("text").GetString()!;
    string Prompt(string key) => sh.GetProperty("lines").GetProperty(key).GetProperty("prompt").GetString()!;

    // the start: "Do you think you're ready to try again?" (EL2c, rank C, the bow trunk) offers the player's N1; her answer N2
    // (the Solitude twin at site 2) says goodbye and starts the quest. Only while the quest has never run
    var trunk = mod.DialogBranches.FirstOrDefault(b => b.EditorID == "AGHallTalkBranchSelfNessaEL2b");
    var el2c = mod.DialogTopics.SelectMany(t => t.Responses).FirstOrDefault(r => r.EditorID == $"AGHallInfo_{ness}_talk_EL2c");
    var tN1 = Topic("AGHallSteadyHandsN1", clerkQuest, Prompt("N1"), trunk);
    foreach (var (key, site) in new[] { ("N2", false), ("N2:solitude", true) })
    {
        var r = Say(tN1, key, new[] { Text(key) }, onEnd: "Fragment_Start", goodbye: true);
        var neverRan = new GetStageDoneConditionData(); neverRan.Quest.Link.SetTo(quest.FormKey); neverRan.Stage = 10;
        r.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = neverRan });
        r.Conditions.Add(AtSite(2, site));
    }
    if (el2c != null) el2c.LinkTo.Insert(0, new FormLink<IDialogTopicGetter>(tN1.FormKey));
    else Console.WriteLine("WARNING Steady Hands: EL2c's answer is not in this build (the staff talk held out?); nothing offers N1");

    // her first hit in the mine (FK), Said by the script: a topic above combat chatter, in a branch of its own (Skyrim.esm has
    // no topic without one) with no flags, as vanilla's Say lines are (WIAddItem03SayBranch, MQ101FriendPickpocketSay): never
    // in the player's list. (Blocking, as it was, took over every talk with her for the whole quest, with nothing after it.)
    var fkBranch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallSteadyHandsShotBranch", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = 0 };
    mod.DialogBranches.Add(fkBranch);
    var tFK = Topic("AGHallSteadyHandsFK", quest, null, fkBranch, 100);
    fkBranch.StartingTopic.SetTo(tFK.FormKey);
    var fk = Say(tFK, "FK", new[] { Text("FK") });
    fk.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 10)); fk.Conditions.Add(Stage(CompareOperator.LessThan, 30));

    // the chief dead and the fighting over (35, the script's, once neither she nor the player has been in combat for a
    // few seconds): she walks up (a force-greet, its own blocking branch) and the talk runs as one tree: F1; the player's
    // one reply FCa and her answer; the player's choice of FCb or FCc and her answer; the player's last question (N4's
    // prompt) and her answer N4, which says goodbye and ends the quest. Walking away at any point ends it too
    var fcBranch = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallSteadyHandsTalkBranch", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
    mod.DialogBranches.Add(fcBranch);
    var tF1 = Topic("AGHallSteadyHandsF1", quest, null, fcBranch);
    fcBranch.StartingTopic.SetTo(tF1.FormKey);
    var f1 = Say(tF1, "F1", new[] { Text("F1") }, onBegin: "Fragment_Talk");
    f1.Conditions.Add(Stage(CompareOperator.EqualTo, 35));
    // (made in the order they always were, topic then line, so their IDs and recorded files stay; N4 is made at the end of
    // this section, after every other record)
    var fcInfos = new Dictionary<string, DialogResponses>();
    foreach (var key in new[] { "FCa", "FCb", "FCc" })
    {
        var t = Topic($"AGHallSteadyHands{key}", quest, Prompt(key), fcBranch);
        var r = Say(t, key, new[] { Text(key) });
        r.Conditions.Add(Stage(CompareOperator.EqualTo, 35));
        fcInfos[key] = r;
        (key == "FCa" ? f1 : fcInfos["FCa"]).LinkTo.Add(new FormLink<IDialogTopicGetter>(t.FormKey));
    }
    var fg = (Package)Ed<IPackageGetter>("WEBountyCollectorForcegreet").Duplicate(NewKey());
    fg.EditorID = "AGHallSteadyHandsPkgTalk"; fg.Conditions.Clear(); fg.OwnerQuest.SetTo(quest.FormKey); fg.VirtualMachineAdapter = null;
    ((PackageDataLocation)fg.Data[0x4B]).Location.Radius = 200;
    fg.Conditions.Add(Stage(CompareOperator.EqualTo, 35));
    // and only out of combat, she and the player both (a bandit who turns up after 35 is fought first)
    fg.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = new IsInCombatConditionData() });
    { var d = new IsInCombatConditionData { RunOnType = Condition.RunOnType.Reference }; d.Reference.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14)); fg.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d }); }
    var fgTopics = fg.Data.Values.OfType<PackageDataTopic>().First();
    fgTopics.Topics.Clear(); fgTopics.Topics.Add(new TopicReference { Reference = new FormLink<IDialogTopicGetter>(tF1.FormKey) });
    mod.Packages.Add(fg);
    // she follows the player from the start to the end (the Companions' radiant questgiver's package, as vanilla's companion
    // on a dungeon run)
    var follow = (Package)Ed<IPackageGetter>("CR14QuestgiverFollowPlayer").Duplicate(NewKey());
    follow.EditorID = "AGHallSteadyHandsPkgFollow"; follow.Conditions.Clear(); follow.OwnerQuest.SetTo(quest.FormKey); follow.VirtualMachineAdapter = null;
    // the follow distances of vanilla's follow template (FollowerPackageTemplate: 128, 256), not the Companions' 300 and 500:
    // she stood behind her counter until the player was some 5 m off
    ((PackageDataFloat)follow.Data[1]).Data = 128; ((PackageDataFloat)follow.Data[2]).Data = 256;
    follow.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 10)); follow.Conditions.Add(Stage(CompareOperator.LessThan, 100));
    mod.Packages.Add(follow);
    aNessa.PackageData.Add(fg.ToLink<IPackageGetter>());
    aNessa.PackageData.Add(follow.ToLink<IPackageGetter>());

    // an archer's combat style (her bow and arrows for the road are the script's, at the start, and she keeps them; the
    // practice's hunting bow and iron arrows are taken back after each practice)
    var gear = sh.GetProperty("gear");
    nessaNpc.CombatStyle.SetTo(Ed<ICombatStyleGetter>(gear.GetProperty("combatStyle").GetString()!).FormKey);

    // the scripts
    ScriptObjectProperty Obj(string name, FormKey k) => new() { Name = name, Object = new FormLink<ISkyrimMajorRecordGetter>(k), Flags = ScriptProperty.Flag.Edited };
    ScriptObjectProperty AliasProp(string name, int alias) => new() { Name = name, Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias, Flags = ScriptProperty.Flag.Edited };
    var done = mod.Globals.FirstOrDefault(g => g.EditorID == "AGHallNessaQuestDoneGlobal") ?? throw new Exception("Steady Hands: no AGHallNessaQuestDoneGlobal");
    var hallLoc = hall.Locations.FirstOrDefault(l => l.EditorID == "AGHall2Location");
    if (hallLoc == null) Console.WriteLine("WARNING Steady Hands: the hall plugin has no AGHall2Location; the quest ends on the hall's cells only");
    var hallCellList = new FormList(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallSteadyHandsHallCells" };
    foreach (var c in hallCells) hallCellList.Items.Add(new FormLink<ISkyrimMajorRecordGetter>(c));
    mod.FormLists.Add(hallCellList);
    var qs = new ScriptEntry { Name = "AGHallSteadyHandsQuestScript", Properties = {
        AliasProp("NessaAlias", 0), AliasProp("PlayerAlias", 1), AliasProp("ChiefAlias", 2),
        Obj("MineLocation", Sky(emb.GetProperty("location").GetString()!)), Obj("MineCell", Sky(emb.GetProperty("cell").GetString()!)),
        Obj("BossSpot", Sky(emb.GetProperty("bossSpot").GetString()!)), Obj("ChiefBase", Ed<ILeveledNpcGetter>(emb.GetProperty("chief").GetString()!).FormKey),
        Obj("ShotTopic", tFK.FormKey), Obj("DoneGlobal", done.FormKey), Obj("ChangedFaction", changed.FormKey),
        Obj("FollowerFaction", Ed<IFactionGetter>("PotentialFollowerFaction").FormKey), Obj("HallCells", hallCellList.FormKey),
        Obj("Bow", Ed<IWeaponGetter>(gear.GetProperty("bow").GetString()!).FormKey), Obj("Arrows", Ed<IAmmunitionGetter>(gear.GetProperty("arrows").GetString()!).FormKey),
        new ScriptIntProperty { Name = "ArrowCount", Data = gear.GetProperty("arrowCount").GetInt32(), Flags = ScriptProperty.Flag.Edited },
    } };
    if (hallLoc != null) qs.Properties.Add(Obj("HallLocation", hallLoc.FormKey));
    QuestFragmentAlias AliasScript(int alias, string script) => new()
    {
        Property = new ScriptObjectProperty { Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias },
        Scripts = { new ScriptEntry { Name = script } },
    };
    quest.VirtualMachineAdapter = new QuestAdapter
    {
        Scripts = { qs },
        Aliases = { AliasScript(0, "AGHallSteadyHandsAliasNessa"), AliasScript(1, "AGHallSteadyHandsAliasPlayer"), AliasScript(2, "AGHallSteadyHandsAliasChief") },
    };

    // after the quest: two of her hall idles give way to new ones (AGHallNessaQuestDoneGlobal), in the same random group
    var idleT = mod.DialogTopics.FirstOrDefault(t => t.EditorID == "AGHallClerkTopicIdle");
    foreach (var idle in sh.GetProperty("after").GetProperty("idles").EnumerateObject())
    {
        var replaces = idle.Value.GetProperty("replaces").GetString();
        var old = idleT?.Responses.FirstOrDefault(r => r.Conditions.Any(c => c.Data is GetIsIDConditionData id && id.Object.Link.FormKey == nessaNpc.FormKey)
                                                       && r.Responses.Count == 1 && r.Responses[0].Text.String == replaces);
        if (idleT == null || old == null) { Console.WriteLine($"WARNING Steady Hands: no idle '{replaces}' to replace"); continue; }
        var text = idle.Value.GetProperty("text").GetString()!;
        var mine = old.Duplicate(NewKey());
        mine.EditorID = $"AGHallInfo_{ness}_steadyq_{idle.Name}";
        mine.Responses.Clear();
        mine.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        mine.Conditions.Add(GlobalIs(done.FormKey, CompareOperator.EqualTo, 1));
        old.Conditions.Add(GlobalIs(done.FormKey, CompareOperator.EqualTo, 0));
        // the random group's end moves to the new line when the old one closed it
        if (old.Flags!.Flags.HasFlag(DialogResponses.Flag.RandomEnd)) old.Flags.Flags &= ~DialogResponses.Flag.RandomEnd;
        else mine.Flags!.Flags &= ~DialogResponses.Flag.RandomEnd;
        var at = idleT.Responses.IndexOf(old);
        mine.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(old.FormKey);
        idleT.Responses.Insert(at + 1, mine);
        if (at + 2 < idleT.Responses.Count) idleT.Responses[at + 2].PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(mine.FormKey);
        shLines.Add(($"{ness}:steadyq:{idle.Name}#1", ness, mine.FormKey.ID, 1, text, idleT.EditorID!, clerkQuest.EditorID!, null));
    }
    // "What happened?" (EL2a) after the quest: its first part as it was (the same take), its second the new line
    var el2aT = mod.DialogTopics.FirstOrDefault(t => t.EditorID == "AGHallTalkEL2a");
    var el2a = el2aT?.Responses.FirstOrDefault(r => r.EditorID == $"AGHallInfo_{ness}_talk_EL2a");
    if (el2aT != null && el2a != null)
    {
        var after = el2a.Duplicate(NewKey());
        after.EditorID = $"AGHallInfo_{ness}_steadyq_EL2a2";
        var first = el2a.Responses[0].Text.String!;
        var second = sh.GetProperty("after").GetProperty("EL2a2").GetString()!;
        after.Responses.Clear();
        after.Responses.Add(new DialogResponse { Text = first, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        after.Responses.Add(new DialogResponse { Text = second, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 2 });
        after.Conditions.Add(GlobalIs(done.FormKey, CompareOperator.EqualTo, 1));
        el2a.Conditions.Add(GlobalIs(done.FormKey, CompareOperator.EqualTo, 0));
        var at = el2aT.Responses.IndexOf(el2a);
        after.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(el2a.PreviousDialog.FormKeyNullable);
        el2a.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(after.FormKey);
        el2aT.Responses.Insert(at, after);
        shLines.Add(($"{ness}:steadyq:EL2a2#1", ness, after.FormKey.ID, 1, first, el2aT.EditorID!, clerkQuest.EditorID!, $"{ness}:talk:EL2a#1"));
        shLines.Add(($"{ness}:steadyq:EL2a2#2", ness, after.FormKey.ID, 2, second, el2aT.EditorID!, clerkQuest.EditorID!, null));
    }
    else Console.WriteLine("WARNING Steady Hands: no EL2a answer in this build; its after-quest version is left out");

    // the talk's last step: the player's question after FCb or FCc, and her answer N4 (goodbye; its end completes the quest).
    // Made here, after every other record of the section, so no recorded line's ID moves
    var tN4 = Topic("AGHallSteadyHandsN4", quest, Prompt("N4"), fcBranch);
    var n4 = Say(tN4, "N4", new[] { Text("N4") }, onEnd: "Fragment_Done", goodbye: true);
    n4.Conditions.Add(Stage(CompareOperator.EqualTo, 35));
    foreach (var key in new[] { "FCb", "FCc" }) fcInfos[key].LinkTo.Add(new FormLink<IDialogTopicGetter>(tN4.FormKey));

    // after the talk (100) she walks off home, as a dismissed vanilla follower walks back to her editor location; no actor can
    // path into the hall, so she walks toward Riverwood (its map marker, steady_hands.json "home") and the quest's script moves
    // her to her place in the hall once the player cannot see her, then stops the quest
    var walk = (Package)Ed<IPackageGetter>("SolitudeBardsCollegeClassPanteaIngeAttend8x4").Duplicate(NewKey());
    walk.EditorID = "AGHallSteadyHandsPkgWalkHome"; walk.Conditions.Clear(); walk.OwnerQuest.SetTo(quest.FormKey); walk.VirtualMachineAdapter = null;
    walk.ScheduleMonth = follow.ScheduleMonth; walk.ScheduleDayOfWeek = follow.ScheduleDayOfWeek; walk.ScheduleDate = follow.ScheduleDate;
    walk.ScheduleHour = follow.ScheduleHour; walk.ScheduleMinute = follow.ScheduleMinute; walk.ScheduleDurationInMinutes = follow.ScheduleDurationInMinutes;
    walk.Data.Values.OfType<PackageDataLocation>().First().Location = new LocationTargetRadius
    {
        Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(Sky(sh.GetProperty("home").GetString()!)) }, Radius = 512,
    };
    walk.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 100));
    mod.Packages.Add(walk);
    aNessa.PackageData.Add(walk.ToLink<IPackageGetter>());

    CheckTakes(shLines.Select(l => (l.Key, l.Id)));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "steady_hands_lines.json"), JsonSerializer.Serialize(shLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", response = l.Part, quest = l.Quest, topic = l.Topic, text = l.Text, copyOf = l.CopyOf }),
        new JsonSerializerOptions { WriteIndented = true, DefaultIgnoreCondition = System.Text.Json.Serialization.JsonIgnoreCondition.WhenWritingNull }));
    Console.WriteLine($"steady hands: {quest.Stages.Count} stages, {quest.Aliases.Count} aliases, {shLines.Count} spoken parts; quest at 0x{quest.FormKey.ID:X}");
    return 0;
});

// Guild Secrets, the Hero quest (guild_secrets.json; tools/hall-private/plans/HERO_QUEST.md). Own IDs (0x2400 here, 0x9C00
// merged), after Nessa's follower block. Its first two records sit at fixed IDs AdventurersGuild.dll reads: 0x9C00 the
// quest (the DLL starts it once the player is rank S), 0x9C01 AGHallAllStampsGlobal (1 while the player's card carries all
// nine hold stamps; the DLL keeps it). Every stage is set by the quest's own script (AGHallGuildSecretsQuestScript.psc),
// from the lines' fragments, its aliases' events and its own polling while Willem walks.
var gsPath = Path.Combine(npcsDir, "guild_secrets.json");
if (File.Exists(gsPath)) InIds(0x2400u, 0x2600u, "Guild Secrets", () =>
{
    var gs = JsonDocument.Parse(File.ReadAllText(gsPath)).RootElement;
    var gsLines = new List<(string Key, string Npc, uint Id, int Part, string Text, string Topic, string Quest, string? CopyOf)>();
    var skyrim = ModKey.FromFileName("Skyrim.esm");
    const string W = "AGHallGuildMaster";
    var willemNpc = Hall(W);
    var quest = new Quest(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallGuildSecretsQuest", Name = gs.GetProperty("name").GetString(), Priority = 70, Type = Quest.TypeEnum.SideQuest,
        Flags = Quest.Flag.RunOnce,
    };
    mod.Quests.Add(quest);
    var gAll = new GlobalShort(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallAllStampsGlobal", Data = 0 };
    mod.Globals.Add(gAll);
    var msg = new Message(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallTombLockedMessage", Description = gs.GetProperty("message").GetString()!, Flags = Message.Flag.MessageBox,
        MenuButtons = { new MessageButton { Text = "Ok" } },
    };
    mod.Messages.Add(msg);
    // who knows the secret: Willem joins at rank 1 when he tells the player (WC0), rank 2 once the player is Hero. His
    // SkyrimNet bio and the knowledge pack's (CHIM's) secret read it (merged 0x9C03, named in chim.json)
    var told = new Faction(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallGuildSecretsToldFaction", Name = "Guild Secrets: told", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(told);

    // the hall's references: the Guild Master, Vodahmin (a placed NPC in the barrow), the secret door, the ward, the tomb's load
    // door and Willem's three spots (basement_gen.py)
    var willemRef = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == W + "Ref").FormKey;
    var vodahminRef = hall.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).SelectMany(c => c.Persistent.Concat(c.Temporary))
        .OfType<IPlacedNpcGetter>().FirstOrDefault(r => r.EditorID == "AGHall2VodahminRef")?.FormKey ?? throw new Exception("Guild Secrets: no AGHall2VodahminRef in the hall's plugin");
    FormKey HallObj(string ed) => hallNamed.TryGetValue(ed, out var k) ? k : throw new Exception($"Guild Secrets: {ed} is not in the hall's plugin");
    var secretDoor = HallObj("AGHall2SecretDoor"); var ward = HallObj("AGHall2Ward"); var tombDoor = HallObj("AGHall2BarrowDoorDown");
    var doorMarker = HallObj("AGHallGSDoorMarker"); var wardMarker = HallObj("AGHallGSWardMarker"); var waitMarker = HallObj("AGHallGSWaitMarker");

    // aliases: 0 Willem, 1 the player, 2 Vodahmin (his death ends the fight)
    QuestAlias Ref(uint id, string name, QuestAlias.Flag flags, FormKey forced)
    {
        var a = new QuestAlias { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = flags };
        a.ForcedReference = new FormLinkNullable<IPlacedGetter>(forced);
        return a;
    }
    var aWillem = Ref(0, "Willem", QuestAlias.Flag.AllowReserved, willemRef);
    var aPlayer = Ref(1, "Player", QuestAlias.Flag.AllowReserved, new FormKey(skyrim, 0x14));
    var aVodahmin = Ref(2, "Vodahmin", QuestAlias.Flag.AllowReserved | QuestAlias.Flag.Optional, vodahminRef);
    quest.Aliases.Add(aWillem); quest.Aliases.Add(aPlayer); quest.Aliases.Add(aVodahmin);
    quest.NextAliasID = 3;
    // stages: 10 earning the stamps, 20 talk to Willem, 30 he walks the player to the secret door, 32 the door open (he walks in to
    // the ward's pedestal; his talk there), 33 the player gone to prepare (he waits there), 35 "I'm ready." (the ward drops where he
    // stands), 40 the ward down (Vodahmin), 50 Vodahmin dead (the report), 100 Hero
    var journal = gs.GetProperty("journal");
    foreach (var st in new ushort[] { 10, 20, 30, 32, 33, 35, 40, 50, 100 })
    {
        var entry = new QuestLogEntry { Flags = st == 100 ? QuestLogEntry.Flag.CompleteQuest : 0 };
        if (journal.TryGetProperty(st.ToString(), out var text)) entry.Entry = text.GetString();
        quest.Stages.Add(new QuestStage { Index = st, LogEntries = { entry } });
    }
    foreach (var o in gs.GetProperty("objectives").EnumerateObject())
    {
        var ix = ushort.Parse(o.Name);
        var obj = new QuestObjective { Index = ix, DisplayText = o.Value.GetString() };
        int? target = ix switch { 20 or 30 or 31 or 50 => 0, 40 => 2, _ => null };   // Willem; Vodahmin; the stamps have no one place
        if (target is { } t) obj.Targets.Add(new QuestObjectiveTarget { AliasID = t });
        quest.Objectives.Add(obj);
    }
    ConditionFloat Stage(CompareOperator op, float v) { var d = new GetStageConditionData(); d.Quest.Link.SetTo(quest.FormKey); return new() { CompareOperator = op, ComparisonValue = v, Data = d }; }
    ConditionFloat IsWillem() { var d = new GetIsIDConditionData(); d.Object.Link.SetTo(willemNpc.FormKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    ConditionFloat Var(string name, float v) { var d = new GetVMQuestVariableConditionData { VariableName = $"::{name}_var" }; d.Quest.Link.SetTo(quest.FormKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = v, Data = d }; }
    ConditionFloat AllStamps(float v) { var d = new GetGlobalValueConditionData(); d.Global.Link.SetTo(gAll.FormKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = v, Data = d }; }
    DialogBranch Branch(string ed, bool blocking)
    {
        var b = new DialogBranch(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = ed, Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player,
            Flags = blocking ? DialogBranch.Flag.Blocking : DialogBranch.Flag.TopLevel };
        mod.DialogBranches.Add(b);
        return b;
    }
    DialogTopic Topic(string ed, string? prompt, DialogBranch? branch, float priority = 50)
    {
        var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
        {
            EditorID = ed, Priority = priority, Quest = quest.ToNullableLink(), Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom,
            SubtypeName = new RecordType("CUST"), Name = prompt,
        };
        if (branch != null) { t.Branch.SetTo(branch.FormKey); if (branch.StartingTopic.IsNull) branch.StartingTopic.SetTo(t.FormKey); }
        mod.DialogTopics.Add(t);
        return t;
    }
    string Text(string key) => gs.GetProperty("lines").GetProperty(key).GetProperty("text").GetString()!;
    string Prompt(string key) => gs.GetProperty("lines").GetProperty(key).GetProperty("prompt").GetString()!;
    DialogResponses Say(DialogTopic t, string key, string? onEnd = null, string? onBegin = null, bool goodbye = false, DialogResponses? template = null)
    {
        var info = template != null ? (DialogResponses)template.Duplicate(NewKey()) : new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE);
        info.EditorID = $"AGHallInfo_{W}_guildsecrets_{key}";
        info.Flags = new DialogResponseFlags { Flags = goodbye ? DialogResponses.Flag.Goodbye : 0 };
        info.Responses.Clear(); info.PreviousDialog.Clear(); info.LinkTo.Clear();
        info.Responses.Add(new DialogResponse { Text = Text(key), Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        gsLines.Add(($"{W}:guildsecrets:{key}#1", W, info.FormKey.ID, 1, Text(key), t.EditorID!, (t.Quest.FormKey == quest.FormKey ? quest.EditorID : mod.Quests.First(q => q.FormKey == t.Quest.FormKey).EditorID)!, null));
        if (template == null) info.Conditions.Add(IsWillem());
        if (onEnd != null || onBegin != null)
            info.VirtualMachineAdapter = new DialogResponsesAdapter
            {
                Scripts = { new ScriptEntry { Name = "AGHallGuildSecretsTIF", Properties = {
                    new ScriptObjectProperty { Name = "GuildSecrets", Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited } } } },
                ScriptFragments = new ScriptFragments
                {
                    FileName = "AGHallGuildSecretsTIF",
                    OnBegin = onBegin == null ? null : new ScriptFragment { ScriptName = "AGHallGuildSecretsTIF", FragmentName = onBegin },
                    OnEnd = onEnd == null ? null : new ScriptFragment { ScriptName = "AGHallGuildSecretsTIF", FragmentName = onEnd },
                },
            };
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
        return info;
    }

    // the S trial's hand-in (its dialogue quest's "It's done. Here's the trophy."): W_doneS in two versions by the card's
    // stamps, in its place; the recorded one is taken out of the topic (made as before, so no ID in the trials' block moves)
    var tHand = mod.DialogTopics.FirstOrDefault(t => t.Responses.Any(r => r.EditorID == $"AGHallInfo_{W}_trial_doneS"));
    if (tHand != null)
    {
        var old = tHand.Responses.First(r => r.EditorID == $"AGHallInfo_{W}_trial_doneS");
        var at = tHand.Responses.IndexOf(old);
        var made = new List<DialogResponses>();
        foreach (var (key, all) in new[] { ("W_doneS_all", 1f), ("W_doneS_missing", 0f) })
        {
            var r = Say(tHand, key, template: old);
            tHand.Responses.Remove(r);
            r.VirtualMachineAdapter = old.VirtualMachineAdapter?.DeepCopy();
            r.Conditions.Add(AllStamps(all));
            made.Add(r);
        }
        tHand.Responses.RemoveAt(at);
        tHand.Responses.InsertRange(at, made);
        for (var i = 0; i < tHand.Responses.Count; i++)
            if (i == 0) tHand.Responses[i].PreviousDialog.Clear(); else tHand.Responses[i].PreviousDialog.SetTo(tHand.Responses[i - 1].FormKey);
    }
    else Console.WriteLine("WARNING Guild Secrets: the S trial's hand-in is not in this build (the trials held out?); W_doneS stays as recorded");

    // stage 20: "You wanted to see me?" (WB1): he leads the way (goodbye: the talk ends and he walks)
    var tGS20 = Topic("AGHallGuildSecretsGS20", Prompt("WB1"), Branch("AGHallGuildSecretsBranchGS20", false));
    var wb1 = Say(tGS20, "WB1", onEnd: "Fragment_Follow", goodbye: true);
    wb1.Conditions.Add(Stage(CompareOperator.EqualTo, 20));
    // stage 32, the secret door open, by the ward's pedestal: he starts it (WC0, a force-greet, once), then one line after another
    // in order: "Who was this priest?" (WC1a), "Why are you showing me this now?" (WC1b), and then a choice of its
    // own, "I'm ready." (WC2: goodbye, the ward drops) or "I need to prepare for this first." (WC3, made after the routines below:
    // goodbye, stage 33, he waits there; his greeting then is WC4). The order is the links alone: no flag is read, as a fragment's
    // flag is set after the menu that would read it is drawn. Only the first question is on his menu by itself (32 and 33): a
    // player who walks away mid-talk, or comes back prepared, goes through the three again
    var tWC0 = Topic("AGHallGuildSecretsWC0", null, Branch("AGHallGuildSecretsBranchDoor", true));
    var wc0 = Say(tWC0, "WC0", onBegin: "Fragment_DoorTalk");
    wc0.Conditions.Add(Stage(CompareOperator.EqualTo, 32)); wc0.Conditions.Add(Var("SaidWC0", 0));
    var tC1a = Topic("AGHallGuildSecretsGSC1a", Prompt("WC1a"), Branch("AGHallGuildSecretsBranchC1a", false));
    var wc1a = Say(tC1a, "WC1a");
    wc1a.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 32)); wc1a.Conditions.Add(Stage(CompareOperator.LessThan, 34));
    var bC1b = Branch("AGHallGuildSecretsBranchC1b", false); bC1b.Flags = 0;   // (only after WC1a: not on his menu by itself)
    var tC1b = Topic("AGHallGuildSecretsGSC1b", Prompt("WC1b"), bC1b);
    var wc1b = Say(tC1b, "WC1b");
    wc1b.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 32)); wc1b.Conditions.Add(Stage(CompareOperator.LessThan, 34));
    var bC2 = Branch("AGHallGuildSecretsBranchC2", false); bC2.Flags = 0;   // (only after WC1b)
    var tC2 = Topic("AGHallGuildSecretsGSC2", Prompt("WC2"), bC2);
    var wc2 = Say(tC2, "WC2", onEnd: "Fragment_Ready", goodbye: true);
    wc2.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 32)); wc2.Conditions.Add(Stage(CompareOperator.LessThan, 35));
    wc0.LinkTo.Add(new FormLink<IDialogTopicGetter>(tC1a.FormKey));
    wc1a.LinkTo.Add(new FormLink<IDialogTopicGetter>(tC1b.FormKey));
    wc1b.LinkTo.Add(new FormLink<IDialogTopicGetter>(tC2.FormKey));
    // stage 40, by the gate: his greeting (WD), above his own
    var tHello = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallGuildSecretsHello", Priority = 50, Quest = quest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Misc, Subtype = DialogTopic.SubtypeEnum.Hello, SubtypeName = new RecordType("HELO"),
    };
    mod.DialogTopics.Add(tHello);
    var wd = Say(tHello, "WD");
    wd.Conditions.Add(Stage(CompareOperator.EqualTo, 40));
    // stage 50, the player back up the stair: he starts it (WE0, a force-greet, once); "Vodahmin is dead." (WE1); "I'm just glad
    // it's over. What's next?" (WE2: Hero, goodbye). In order by the links alone (2026-11-21: WE2 waited on a flag WE1's fragment
    // set, after the menu that would show WE2 was drawn, so the talk ended there); "Vodahmin is dead." is on his menu by itself
    // too, for a player who walks away, and the rest follows from it
    var tWE0 = Topic("AGHallGuildSecretsWE0", null, Branch("AGHallGuildSecretsBranchReturn", true));
    var we0 = Say(tWE0, "WE0", onBegin: "Fragment_Return");
    we0.Conditions.Add(Stage(CompareOperator.EqualTo, 50)); we0.Conditions.Add(Var("SaidWE0", 0));
    var tGS50 = Topic("AGHallGuildSecretsGS50", Prompt("WE1"), Branch("AGHallGuildSecretsBranchGS50", false));
    var we1 = Say(tGS50, "WE1");
    we1.Conditions.Add(Stage(CompareOperator.EqualTo, 50));
    var bGS51 = Branch("AGHallGuildSecretsBranchGS51", false); bGS51.Flags = 0;   // (only after WE1)
    var tGS51 = Topic("AGHallGuildSecretsGS51", Prompt("WE2"), bGS51);
    var we2 = Say(tGS51, "WE2", onEnd: "Fragment_Hero", goodbye: true);
    we2.Conditions.Add(Stage(CompareOperator.EqualTo, 50));
    we0.LinkTo.Add(new FormLink<IDialogTopicGetter>(tGS50.FormKey));
    we1.LinkTo.Add(new FormLink<IDialogTopicGetter>(tGS51.FormKey));

    // his packages, on his alias, first match wins: walk to the secret door, which the quest unlocks for him (30: a travel
    // package), and in to the pedestal to wait; his talk by the ward's pedestal (32, a force-greet, once: he is there and so is the player); standing by the
    // pedestal (32-33: he walks in to it once the door is open, and waits there while the player prepares); walking to it if
    // he has strayed (35); waiting by the gate (40-50), with the force-greet when the player comes back up (50, once)
    Package Dup(string vanilla, string ed)
    {
        var p = (Package)Ed<IPackageGetter>(vanilla).Duplicate(NewKey());
        p.EditorID = ed; p.Conditions.Clear(); p.OwnerQuest.SetTo(quest.FormKey); p.VirtualMachineAdapter = null;
        mod.Packages.Add(p);
        return p;
    }
    LocationTargetRadius At(FormKey marker, uint radius) => new() { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(marker) }, Radius = radius };
    // (no escort) he walks to the secret door's marker: vanilla's travel package (Cidhna Mine's, as his
    // walk to the pedestal; no preferred speed, so he walks); there the quest unlocks and opens the door and he walks in to the
    // pedestal and waits for the player. (Esbern's escort, copied before, had his "run" speed and stood before it set off.)
    var escort = Dup("CidhnaMineUrzogaTraveltoMarker2ScenePackage", "AGHallGuildSecretsPkgEscort");
    ((PackageDataLocation)escort.Data[0]).Location = At(doorMarker, 64);
    escort.Conditions.Add(Stage(CompareOperator.EqualTo, 30));
    Package Greet(string ed, DialogTopic topic, params ConditionFloat[] when)
    {
        var fg = Dup("WEBountyCollectorForcegreet", ed);
        ((PackageDataLocation)fg.Data[0x4B]).Location.Radius = 400;
        foreach (var c in when) fg.Conditions.Add(c);
        var ts = fg.Data.Values.OfType<PackageDataTopic>().First();
        ts.Topics.Clear(); ts.Topics.Add(new TopicReference { Reference = new FormLink<IDialogTopicGetter>(topic.FormKey) });
        return fg;
    }
    var heAtWard = new GetDistanceConditionData(); heAtWard.Target.Link.SetTo(wardMarker);
    var playerIn = new GetDistanceConditionData { RunOnType = Condition.RunOnType.Reference }; playerIn.Reference.SetTo(new FormKey(skyrim, 0x14)); playerIn.Target.Link.SetTo(wardMarker);
    var fgDoor = Greet("AGHallGuildSecretsPkgDoorTalk", tWC0, Stage(CompareOperator.EqualTo, 32), Var("SaidWC0", 0),
        new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 64, Data = heAtWard },   // (he talked from up to 150 short of his spot by the crystal)
        new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 220, Data = playerIn });   // (2026-11-21: 450 reached up the stairs; 220 is the room's floor at their foot)
    // (one place to wait) he walks in to his marker before the pedestal and stands there (vanilla's travel
    // package, as above), not a sandbox round it
    var atDoor = Dup("CidhnaMineUrzogaTraveltoMarker2ScenePackage", "AGHallGuildSecretsPkgAtWard");
    ((PackageDataLocation)atDoor.Data[0]).Location = At(wardMarker, 0);
    atDoor.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 32)); atDoor.Conditions.Add(Stage(CompareOperator.LessThan, 35));
    var toWard = Dup("CidhnaMineUrzogaTraveltoMarker2ScenePackage", "AGHallGuildSecretsPkgToWard");
    ((PackageDataLocation)toWard.Data[0]).Location = At(wardMarker, 0);
    toWard.Conditions.Add(Stage(CompareOperator.EqualTo, 35));
    var near = new GetDistanceConditionData { RunOnType = Condition.RunOnType.Reference }; near.Reference.SetTo(new FormKey(skyrim, 0x14)); near.Target.Link.SetTo(waitMarker);
    var fgReturn = Greet("AGHallGuildSecretsPkgReturnTalk", tWE0, Stage(CompareOperator.EqualTo, 50), Var("SaidWE0", 0),
        new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 700, Data = near });
    var wait = Dup("DA16ErandurPostSandbox", "AGHallGuildSecretsPkgWait");
    ((PackageDataLocation)wait.Data[0]).Location = At(waitMarker, 96);
    wait.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 40)); wait.Conditions.Add(Stage(CompareOperator.LessThan, 100));
    foreach (var p in new[] { escort, fgDoor, atDoor, toWard, fgReturn, wait }) aWillem.PackageData.Add(p.ToLink<IPackageGetter>());

    // while he leads the way and waits below (30-99), his hall idles and goodbyes (the board, "No heroics, now.") stay unsaid:
    // each gets "this quest before 30, or done" (OR binds first: its other conditions AND that pair)
    var quiet = 0;
    foreach (var r in mod.DialogTopics.SelectMany(t => t.Responses).Where(r => r.EditorID is { } e &&
             System.Text.RegularExpressions.Regex.IsMatch(e, $"^AGHallInfo_{W}_(idle\\d+|goodbye\\d+|boardIdle\\d*)$")))
    {
        var before = Stage(CompareOperator.LessThan, 30); before.Flags = Condition.Flag.OR;
        r.Conditions.Add(before); r.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 100)); quiet++;
    }

    // the scripts: the quest's (with its five flags the lines read), its aliases', the lines' fragments, and the tomb door's
    ScriptObjectProperty Obj(string name, FormKey k) => new() { Name = name, Object = new FormLink<ISkyrimMajorRecordGetter>(k), Flags = ScriptProperty.Flag.Edited };
    ScriptObjectProperty AliasProp(string name, int alias) => new() { Name = name, Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias, Flags = ScriptProperty.Flag.Edited };
    var qs = new ScriptEntry { Name = "AGHallGuildSecretsQuestScript", Properties = {
        AliasProp("WillemAlias", 0), AliasProp("PlayerAlias", 1), AliasProp("VodahminAlias", 2),
        Obj("SecretDoor", secretDoor), Obj("Ward", ward), Obj("WardCrystal", HallObj("AGHall2WardCrystal")), Obj("TombDoor", tombDoor),
        Obj("DoorMarker", doorMarker), Obj("WardMarker", wardMarker), Obj("WaitMarker", waitMarker),
        Obj("AllStampsGlobal", gAll.FormKey), Obj("WardOffSound", Ed<ISoundGetter>("MAGWardDrop").FormKey), Obj("ToldFaction", told.FormKey),
    } };
    QuestFragmentAlias AliasScript(int alias, string script) => new()
    {
        Property = new ScriptObjectProperty { Object = quest.ToLink<ISkyrimMajorRecordGetter>(), Alias = (short)alias },
        Scripts = { new ScriptEntry { Name = script } },
    };
    quest.VirtualMachineAdapter = new QuestAdapter
    {
        Scripts = { qs },
        Aliases = { AliasScript(1, "AGHallGuildSecretsAliasPlayer"), AliasScript(2, "AGHallGuildSecretsAliasVodahmin") },
    };
    // the tomb's load door: blocked, with its message, until the ward is down (AGHallTombDoor); in the merged plugin only
    if (merge)
    {
        var door = mod.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(s => s.Cells).SelectMany(c => c.Persistent.Concat(c.Temporary))
            .OfType<PlacedObject>().FirstOrDefault(r => r.FormKey == tombDoor) ?? throw new Exception("Guild Secrets: the tomb's load door is not in the merged plugin");
        door.VirtualMachineAdapter ??= new VirtualMachineAdapter();
        door.VirtualMachineAdapter.Scripts.Add(new ScriptEntry { Name = "AGHallTombDoor", Properties = { Obj("GuildSecrets", quest.FormKey), Obj("LockedMessage", msg.FormKey) } });
    }

    // (2026-11-20, second round) "I need to prepare for this first." and his greeting while he waits: made last, so no ID above
    // moves (the recorded lines' voice files are named by them)
    var bC3 = Branch("AGHallGuildSecretsBranchC3", false); bC3.Flags = 0;   // (only after WC1b)
    var tC3 = Topic("AGHallGuildSecretsGSC3", Prompt("WC3"), bC3);
    var wc3 = Say(tC3, "WC3", onEnd: "Fragment_Prepare", goodbye: true);
    wc3.Conditions.Add(Stage(CompareOperator.GreaterThanOrEqualTo, 32)); wc3.Conditions.Add(Stage(CompareOperator.LessThan, 35));
    wc1b.LinkTo.Add(new FormLink<IDialogTopicGetter>(tC3.FormKey));
    var wc4 = Say(tHello, "WC4");
    wc4.Conditions.Add(Stage(CompareOperator.EqualTo, 33));
    // (2026-11-21) while he waits for the player to come and talk (20) he stands at his spot on the dais (vanilla's travel
    // package, as his walks below), not on his routine's bar stool: in four runs he was seated when "Follow me." set 30, got up,
    // and never set off for the secret door (a reset AI left him standing; a disable and enable, his state rebuilt where he
    // stood, set him walking at once). Vanilla's quest-givers who lead the player wait standing, not in furniture
    var waitTalk = Dup("CidhnaMineUrzogaTraveltoMarker2ScenePackage", "AGHallGuildSecretsPkgWaitToTalk");
    ((PackageDataLocation)waitTalk.Data[0]).Location = At(HallObj("AGHallSpotDais"), 64);
    waitTalk.Conditions.Add(Stage(CompareOperator.EqualTo, 20));
    aWillem.PackageData.Add(waitTalk.ToLink<IPackageGetter>());

    CheckTakes(gsLines.Select(l => (l.Key, l.Id)));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "guild_secrets_lines.json"), JsonSerializer.Serialize(gsLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", response = l.Part, quest = l.Quest, topic = l.Topic, text = l.Text, copyOf = l.CopyOf }),
        new JsonSerializerOptions { WriteIndented = true, DefaultIgnoreCondition = System.Text.Json.Serialization.JsonIgnoreCondition.WhenWritingNull }));
    Console.WriteLine($"guild secrets: {quest.Stages.Count} stages, {quest.Objectives.Count} objectives, {gsLines.Count} spoken parts, {quiet} of Willem's idles/goodbyes quiet during it; quest at 0x{quest.FormKey.ID:X}, global at 0x{gAll.FormKey.ID:X}");
    return 0;
});

// Nessa as a follower once Steady Hands is done (plans/nessa-quest.md, fourth round). Her own follower quest, as the three
// followers' (AGHallFollowerQuest): a copy of each vanilla follower topic and branch she speaks in, holding her recorded
// vanilla lines (vanilla_lines.json) as INFOs of ours with the voice tests swapped for "is Nessa", except where her own
// answers (steady_hands.json after.follower) take the place of vanilla's: agreeing to follow (RA1, RA2, one at random) and
// parting ways (RP). Every line also needs the quest done (AGHallNessaQuestDoneGlobal); no follow gate (the quest needs rank
// C). Own IDs 0x2380-0x23FF (merged 0x9B80-), after Steady Hands'; held out until every voice file is in build/Sound.
if (File.Exists(shPath)) InIds(0x2380u, 0x2400u, "Nessa as a follower", () =>
{
    const string ness = "AGHallClerkEvening";
    var sh = JsonDocument.Parse(File.ReadAllText(shPath)).RootElement;
    var own = sh.GetProperty("after").GetProperty("follower");
    var skyrim = ModKey.FromFileName("Skyrim.esm");
    var done = mod.Globals.FirstOrDefault(g => g.EditorID == "AGHallNessaQuestDoneGlobal") ?? throw new Exception("Nessa as a follower: no AGHallNessaQuestDoneGlobal");
    var nessaKey = Hall(ness).FormKey;
    var vPath = Path.Combine(npcsDir, "..", "..", "hall-private", "npcs", "vanilla_lines.json");
    var src = JsonDocument.Parse(File.ReadAllText(vPath)).RootElement.GetProperty("lines").EnumerateArray()
        .Where(l => l.GetProperty("npc").GetString() == ness && l.GetProperty("plugin").GetString() == "Skyrim.esm"
                    && l.GetProperty("vanillaTopic").GetString() is "DialogueFollower" or "DialogueFavorGeneric")
        .Select(l => (Key: l.GetProperty("key").GetString()!, Text: l.GetProperty("text").GetString()!,
                      Info: new FormKey(skyrim, Convert.ToUInt32(l.GetProperty("key").GetString()!.Split(':')[2], 16))))
        .ToList();
    var wanted = src.Select(s => s.Info).ToHashSet();
    var topicOf = new Dictionary<FormKey, FormKey>();
    foreach (var t in vanilla[0].DialogTopics)
        foreach (var r in t.Responses)
            if (wanted.Contains(r.FormKey)) topicOf[r.FormKey] = t.FormKey;
    // the player's words and vanilla's fragment action for each choice topic, as for the three followers
    var prompts = new Dictionary<uint, string>
    {
        [0x0B0EE6] = "Follow me. I need your help.", [0x075083] = "Follow me.", [0x075084] = "Wait here.",
        [0x060020] = "I need to trade some things with you.", [0x026E0E] = "I need you to do something.",
        [0x026DFF] = "Yes. Let me show you.", [0x026DFD] = "No. Never mind.", [0x05C80C] = "It's time for us to part ways.",
    };
    var actions = new Dictionary<uint, string>
    {
        [0x0B0EE6] = "Fragment_Recruit", [0x075083] = "Fragment_Follow", [0x075084] = "Fragment_Wait", [0x060020] = "Fragment_Trade",
        [0x026E0E] = "Fragment_FavorStart", [0x026DFD] = "Fragment_FavorEnd", [0x05C80C] = "Fragment_Dismiss",
    };
    var dialogueFollower = new FormKey(skyrim, 0x0750BA);
    var dismissed = Ed<IFactionGetter>("DismissedFollowerFaction").FormKey;
    var nQuest = new Quest(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallNessaFollowerQuest", Flags = Quest.Flag.StartGameEnabled, Priority = cache.Resolve<IQuestGetter>(dialogueFollower).Priority,
    };
    var lines = new List<(string Key, uint Id, string Text, string Topic, string? CopyOf)>();   // CopyOf null: a new line, to record
    var myTopics = new Dictionary<FormKey, DialogTopic>();
    var myBranches = new Dictionary<FormKey, DialogBranch>();
    var infos = new List<(DialogResponses Mine, IDialogResponsesGetter Src)>();
    ConditionFloat IsNessa() { var d = new GetIsIDConditionData(); d.Object.Link.SetTo(nessaKey); return new() { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    foreach (var s in src)
    {
        if (!topicOf.TryGetValue(s.Info, out var tKey)) throw new Exception($"Nessa as a follower: {s.Key} names no INFO of Skyrim.esm");
        var v = cache.Resolve<IDialogResponsesGetter>(s.Info);
        // a line with no voice test plays from vanilla in her voice as it is (the idles such as "Don't get too far ahead.")
        if (!v.Conditions.Any(c => c.Data is GetIsVoiceTypeConditionData)) continue;
        if (!myTopics.TryGetValue(tKey, out var mt))
        {
            var vt = cache.Resolve<IDialogTopicGetter>(tKey);
            mt = vt.Duplicate(NewKey());
            mt.Responses.Clear();
            mt.EditorID = "AGHallNessaFollower" + (vt.EditorID ?? $"{vt.SubtypeName}{tKey.ID:X6}");
            mt.Quest.SetTo(nQuest);
            var choice = vt.Subtype == DialogTopic.SubtypeEnum.Custom && vt.Name != null;
            if (choice && !prompts.ContainsKey(tKey.ID)) throw new Exception($"Nessa as a follower: no prompt for choice topic {vt.EditorID}");
            mt.Name = choice ? prompts[tKey.ID] : null;
            if (!vt.Branch.IsNull)
            {
                if (!myBranches.TryGetValue(vt.Branch.FormKey, out var mb))
                {
                    var vb = cache.Resolve<IDialogBranchGetter>(vt.Branch.FormKey);
                    mb = vb.Duplicate(NewKey());
                    mb.EditorID = "AGHallNessaFollower" + (vb.EditorID ?? $"Branch{vb.FormKey.ID:X6}");
                    mb.Quest.SetTo(nQuest);
                    myBranches[vt.Branch.FormKey] = mb;
                }
                mt.Branch.SetTo(mb);
            }
            myTopics[tKey] = mt;
        }
        var said = v.Responses.Count > 0 ? v.Responses : v.ResponseData.IsNull ? v.Responses : cache.Resolve<IDialogResponsesGetter>(v.ResponseData.FormKey).Responses;
        if (said.Count != 1) throw new Exception($"Nessa as a follower: {s.Key} speaks {said.Count} responses; only one was recorded");
        if (said[0].Text.String != s.Text) throw new Exception($"Nessa as a follower: {s.Key} says '{said[0].Text.String}' in vanilla, '{s.Text}' recorded");
        var conds = v.Conditions.ToList();
        for (var k = 0; k < conds.Count; k++)
            if (conds[k].Data is GetIsVoiceTypeConditionData && (conds[k].Flags.HasFlag(Condition.Flag.OR) || (k > 0 && conds[k - 1].Flags.HasFlag(Condition.Flag.OR))))
                throw new Exception($"Nessa as a follower: {s.Key} tests a voice type inside an OR group");
        var frag = v.VirtualMachineAdapter is { } vmad && (vmad.Scripts.Count > 0 || vmad.ScriptFragments != null)
            ? (actions.TryGetValue(tKey.ID, out var fa) ? fa : throw new Exception($"Nessa as a follower: {s.Key} has a fragment in a topic with no known action"))
            : null;
        var onEnd = v.VirtualMachineAdapter?.ScriptFragments?.OnEnd != null;
        // her own answers in place of vanilla's accept (RA1, RA2) and dismissal (RP)
        var swap = frag switch { "Fragment_Recruit" => new[] { "RA1", "RA2" }, "Fragment_Dismiss" => new[] { "RP" }, _ => null };
        foreach (var slot in (swap ?? new string?[] { null }))
        {
            var mine = v.Duplicate(NewKey());
            mine.EditorID = slot == null ? $"AGHallNessaFollower_{s.Info.ID:X6}" : $"AGHallNessaFollower_{slot}";
            mine.PreviousDialog.Clear();
            mine.ResponseData.Clear();
            mine.Responses.Clear();
            var resp = said[0].DeepCopy(); resp.ResponseNumber = 1;
            if (slot != null) resp.Text = own.GetProperty(slot).GetString()!;
            mine.Responses.Add(resp);
            mine.Conditions.Clear();
            mine.Conditions.Add(IsNessa());
            mine.Conditions.Add(GlobalIs(done.FormKey, CompareOperator.EqualTo, 1));
            foreach (var c in conds) if (c.Data is not GetIsVoiceTypeConditionData) mine.Conditions.Add(c.DeepCopy());
            foreach (var c in mine.Conditions)
                if (c.Data is GetRelationshipRankConditionData rr && rr.TargetNpc.Link.IsNull) rr.TargetNpc.Link.SetTo(new FormKey(skyrim, 0x14));
            if (frag != null)
            {
                var sf = new ScriptFragments { FileName = "AGHallFollowerTIF" };
                var piece = new ScriptFragment { ScriptName = "AGHallFollowerTIF", FragmentName = frag };
                if (onEnd) sf.OnEnd = piece; else sf.OnBegin = piece;
                mine.VirtualMachineAdapter = new DialogResponsesAdapter
                {
                    Scripts = { new ScriptEntry { Name = "AGHallFollowerTIF", Properties = {
                        new ScriptObjectProperty { Name = "pDialogueFollower", Object = new FormLink<ISkyrimMajorRecordGetter>(dialogueFollower), Flags = ScriptProperty.Flag.Edited },
                        new ScriptObjectProperty { Name = "DismissedFollowerFaction", Object = new FormLink<ISkyrimMajorRecordGetter>(dismissed), Flags = ScriptProperty.Flag.Edited } } } },
                    ScriptFragments = sf,
                };
            }
            else mine.VirtualMachineAdapter = null;
            // two accepts: one at random (the last of the group closes it)
            if (swap is { Length: > 1 })
            {
                mine.Flags ??= new DialogResponseFlags();
                mine.Flags.Flags |= DialogResponses.Flag.Random;
                if (slot == swap[^1]) mine.Flags.Flags |= DialogResponses.Flag.RandomEnd;
            }
            mt.Responses.Add(mine);
            infos.Add((mine, v));
            lines.Add((slot == null ? $"{ness}:follower:{s.Info.ID:X6}" : $"{ness}:steadyq:{slot}", mine.FormKey.ID, resp.Text.String!, mt.EditorID!, slot == null ? s.Key : null));
        }
    }
    foreach (var (mine, v) in infos)
    {
        mine.LinkTo.Clear();
        foreach (var l in v.LinkTo)
        {
            if (!myTopics.TryGetValue(l.FormKey, out var to)) throw new Exception($"Nessa as a follower: {mine.EditorID} links to {l.FormKey}, which has no copy");
            mine.LinkTo.Add(new FormLink<IDialogTopicGetter>(to.FormKey));
        }
    }
    foreach (var (vKey, mb) in myBranches)
    {
        var start = cache.Resolve<IDialogBranchGetter>(vKey).StartingTopic.FormKey;
        if (!myTopics.TryGetValue(start, out var st)) throw new Exception($"Nessa as a follower: branch {mb.EditorID} starts at {start}, which has no copy");
        mb.StartingTopic.SetTo(st);
    }
    foreach (var slot in new[] { "RA1", "RA2", "RP" })
        if (!lines.Any(l => l.Key == $"{ness}:steadyq:{slot}")) throw new Exception($"Nessa as a follower: no vanilla line of hers for {slot} to take the place of");
    // her lines on the road (steady_hands.json after.road), after the lines above so their IDs stay. As vanilla's Teldryn
    // Sero's hireling comments (DLC2HirelingQuestIdles): Idle lines while she follows (a teammate), the player not sneaking,
    // at most one an hour of game time (a next-allowed time each line's begin sets, AGHallNessaRoadNextGlobal, as
    // HirelingCommentNextAllowed). A place line by its location's keyword, as his are (any dungeon; a draugr crypt; one in
    // the Reach by GetInCurrentLoc ReachHoldLocation, as vanilla's hold lines are); the travel lines outdoors, out of towns
    // and cities. After a fight (CombatToNormal): one fight in three. Back at the hall: one of three, once, as she walks in
    // with the player (AGHallNessaRoadScript, from the player's location change)
    var road = sh.GetProperty("after").GetProperty("road");
    var playerKey = new FormKey(skyrim, 0x14);
    var hallLocKey = hall.Locations.FirstOrDefault(l => l.EditorID == "AGHall2Location")?.FormKey ?? throw new Exception("Nessa's road lines: the hall plugin has no AGHall2Location");
    var gNext = new GlobalFloat(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallNessaRoadNextGlobal", Data = 0 };
    var vIdle = vanilla[0].DialogTopics.First(t => t.Subtype == DialogTopic.SubtypeEnum.Idle);
    var vAfter = vanilla[0].DialogTopics.First(t => t.Subtype == DialogTopic.SubtypeEnum.CombatToNormal);
    DialogTopic RoadTopic(IDialogTopicGetter like, string ed)
    {
        var t = like.Duplicate(NewKey());
        t.Responses.Clear(); t.EditorID = ed; t.Quest.SetTo(nQuest); t.Name = null; t.Branch.Clear(); t.Priority = 50;
        return t;
    }
    var tIdle = RoadTopic(vIdle, "AGHallNessaRoadIdle");
    var tAfter = RoadTopic(vAfter, "AGHallNessaRoadAfterFight");
    var tHall = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallNessaRoadHall", Priority = 50, Quest = nQuest.ToNullableLink(), Category = DialogTopic.CategoryEnum.Topic,
        Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var roadTopics = new[] { tIdle, tAfter, tHall };
    ConditionFloat Is(ConditionData d, float v, CompareOperator op = CompareOperator.EqualTo) => new() { CompareOperator = op, ComparisonValue = v, Data = d };
    ConditionData LocHas(string kw) { var d = new LocationHasKeywordConditionData(); d.Keyword.Link.SetTo(Ed<IKeywordGetter>(kw).FormKey); return d; }
    ConditionData InLoc(string loc) { var d = new GetInCurrentLocConditionData(); d.Location.Link.SetTo(Ed<ILocationGetter>(loc).FormKey); return d; }
    void RoadLine(DialogTopic t, string slot, IEnumerable<Condition> extra, bool idle)
    {
        var text = road.EnumerateObject().Select(g => g.Value.TryGetProperty(slot, out var x) ? x.GetString() : null).First(x => x != null)!;
        var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallNessaRoad_{slot}", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Random } };
        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        info.Conditions.Add(IsNessa());
        info.Conditions.Add(GlobalIs(done.FormKey, CompareOperator.EqualTo, 1));
        info.Conditions.Add(Is(new GetPlayerTeammateConditionData(), 1));
        if (idle)
        {
            var next = new GetGlobalValueConditionData(); next.Global.Link.SetTo(gNext.FormKey);
            info.Conditions.Add(new ConditionGlobal { CompareOperator = CompareOperator.LessThan, ComparisonValue = new FormLink<IGlobalGetter>(Ed<IGlobalGetter>("GameDaysPassed").FormKey), Data = next });
            var sneak = new IsSneakingConditionData { RunOnType = Condition.RunOnType.Reference }; sneak.Reference.SetTo(playerKey);
            info.Conditions.Add(Is(sneak, 0));
            info.Flags.ResetHours = 0.5f;   // (Teldryn's)
            info.VirtualMachineAdapter = new DialogResponsesAdapter
            {
                Scripts = { new ScriptEntry { Name = "AGHallNessaRoadTIF", Properties = {
                    new ScriptObjectProperty { Name = "RoadQuest", Object = nQuest.ToLink<ISkyrimMajorRecordGetter>(), Flags = ScriptProperty.Flag.Edited } } } },
                ScriptFragments = new ScriptFragments { FileName = "AGHallNessaRoadTIF", OnBegin = new ScriptFragment { ScriptName = "AGHallNessaRoadTIF", FragmentName = "Fragment_Said" } },
            };
        }
        info.Conditions.AddRange(extra);
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
        lines.Add(($"{ness}:road:{slot}", info.FormKey.ID, text, t.EditorID!, null));
    }
    // the places first (more than one may hold: a Reach crypt is a crypt and a dungeon; each one of a random group)
    RoadLine(tIdle, "PRC", new Condition[] { Is(LocHas("LocTypeDraugrCrypt"), 1), Is(InLoc("ReachHoldLocation"), 1) }, true);
    RoadLine(tIdle, "PBF", new Condition[] { Is(LocHas("LocTypeDraugrCrypt"), 1) }, true);
    foreach (var slot in new[] { "DG1", "DG2", "DG3" })
        RoadLine(tIdle, slot, new Condition[] { Is(LocHas("LocTypeDungeon"), 1) }, true);
    foreach (var slot in new[] { "TR1", "TR2", "TR3", "TR4" })
        RoadLine(tIdle, slot, new Condition[] { Is(new IsInInteriorConditionData(), 0), Is(LocHas("LocTypeCity"), 0), Is(LocHas("LocTypeTown"), 0) }, true);
    foreach (var slot in new[] { "AF1", "AF2", "AF3" })
        RoadLine(tAfter, slot, new Condition[] { Is(new GetRandomPercentConditionData(), 33, CompareOperator.LessThan) }, false);
    foreach (var slot in new[] { "HR", "HR2", "HR3" })
        RoadLine(tHall, slot, Array.Empty<Condition>(), false);
    foreach (var t in roadTopics) t.Responses[^1].Flags!.Flags |= DialogResponses.Flag.RandomEnd;
    // the quest's script and its two aliases: Nessa (for the hall line) and the player (where they go)
    nQuest.Aliases.Add(new QuestAlias { ID = 0, Name = "Nessa", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReserved | QuestAlias.Flag.Optional,
        ForcedReference = new FormLinkNullable<IPlacedGetter>(ClerkRef(ness)) });
    nQuest.Aliases.Add(new QuestAlias { ID = 1, Name = "Player", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReserved,
        ForcedReference = new FormLinkNullable<IPlacedGetter>(playerKey) });
    nQuest.NextAliasID = 2;
    ScriptObjectProperty RObj(string name, FormKey k) => new() { Name = name, Object = new FormLink<ISkyrimMajorRecordGetter>(k), Flags = ScriptProperty.Flag.Edited };
    nQuest.VirtualMachineAdapter = new QuestAdapter
    {
        Scripts = { new ScriptEntry { Name = "AGHallNessaRoadScript", Properties = {
            new ScriptObjectProperty { Name = "NessaAlias", Object = nQuest.ToLink<ISkyrimMajorRecordGetter>(), Alias = 0, Flags = ScriptProperty.Flag.Edited },
            RObj("DoneGlobal", done.FormKey), RObj("NextAllowed", gNext.FormKey), RObj("GameDaysPassed", Ed<IGlobalGetter>("GameDaysPassed").FormKey),
            RObj("HallLocation", hallLocKey), RObj("HallTopic", tHall.FormKey) } } },
        Aliases = { new QuestFragmentAlias { Property = new ScriptObjectProperty { Object = nQuest.ToLink<ISkyrimMajorRecordGetter>(), Alias = 1 },
            Scripts = { new ScriptEntry { Name = "AGHallNessaRoadPlayer" } } } },
    };
    string FileOf(string q, string tp, uint id)
    {
        if (q.Length + tp.Length > 25) { q = q[..10]; tp = tp[..Math.Min(tp.Length, 25 - q.Length)]; }
        return $"{q}_{tp}_{id:X8}_1.fuz".ToLowerInvariant();
    }
    CheckTakes(lines.Select(l => (l.Key, l.Id)));
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "nessa_follower_lines.json"), JsonSerializer.Serialize(lines.Select(l => new { key = l.Key, npc = ness,
        voice = VoiceOf(ness), info = $"{l.Id:X8}", quest = nQuest.EditorID, topic = l.Topic, text = l.Text, copyOf = l.CopyOf }),
        new JsonSerializerOptions { WriteIndented = true, DefaultIgnoreCondition = System.Text.Json.Serialization.JsonIgnoreCondition.WhenWritingNull }));
    var missing = lines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", hall.ModKey.FileName, VoiceOf(ness), FileOf(nQuest.EditorID!, l.Topic, l.Id))));
    if (missing > 0 && Environment.GetEnvironmentVariable("AG_FOLLOWER_VOICES") != "1")
        Console.WriteLine($"WARNING Nessa as a follower held out of this build: {missing} of {lines.Count} voice files not in build/Sound yet");
    else
    {
        mod.Quests.Add(nQuest);
        foreach (var b in myBranches.Values) mod.DialogBranches.Add(b);
        foreach (var t in myTopics.Values) mod.DialogTopics.Add(t);
        mod.Globals.Add(gNext);
        foreach (var t in roadTopics) mod.DialogTopics.Add(t);
    }
    Console.WriteLine($"Nessa as a follower: {lines.Count} lines in {myTopics.Count + roadTopics.Length} topics, {myBranches.Count} branches");
    return 0;
});
// Visiting adventurers (2.0, tools/hall-private/plans/visiting-adventurers.md, decided 2026-11-20): random adventurers who
// come in at the front door, read the Guild Board, stop at the counter while a clerk is on shift, eat and sit in the
// tavern, and walk out again. Made fresh each visit and deleted after, by the DLL (Visitors.cpp), at most four at a time.
// Their own block, 0x2600-0x267F here (0x9E00-0x9E7F merged, the hall session's grant, 2026-11-20); the DLL finds them by
// these IDs, so their order is fixed: the two factions, the eight steps' packages, the base.
InIds(0x2600u, 0x267Fu, "the visiting adventurers", () =>
{
    // the way out: the front door's outside half, a persistent ref in Tamriel's persistent cell (the hall's Hall2.cs)
    var frontDoorOut = hall.Worldspaces.Select(w => w.TopCell).Where(c => c != null).SelectMany(c => c!.Persistent.Concat(c.Temporary))
        .FirstOrDefault(r => r.EditorID == "AGHall2FrontDoorOut")?.FormKey;
    // who is a visitor (the DLL adds them at spawn): friendly to the Guild's own faction, not of it, so the hall's owned
    // beds and goods are not theirs
    var visitor = new Faction(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallVisitorFaction", Name = "Visiting adventurers", Flags = Faction.FactionFlag.HiddenFromPC };
    visitor.Relations.Add(new Relation { Target = new FormLink<IRelatableGetter>(guildFaction.FormKey), Reaction = CombatReaction.Friend });
    // not allied to itself: allies help each other in any fight, so onlookers would join a challenge on the challenger's side
    // the foes they attack on sight, as vanilla's Vigilants of Stendarr do theirs (VigilantOfStendarrFaction: Enemy to
    // vampires, necromancers, hagravens, skeletons, with Aggressive on the NPC): the engine starts the fight, no script.
    // Never werewolves (the Companions), the Volkihar court (DLC1VampireFaction: the player may join it), the Thalmor,
    // giants or mammoths; a vampire or werewolf player is in VampirePCFaction / PlayerWerewolfFaction, not on this list
    foreach (var foe in adventurerFoes)
        visitor.Relations.Add(new Relation { Target = new FormLink<IRelatableGetter>(Ed<IFactionGetter>(foe).FormKey), Reaction = CombatReaction.Enemy });
    mod.Factions.Add(visitor);
    // which step of the visit they are on: its rank picks the package (the DLL sets it and re-evaluates their AI), as
    // skyrim-alife drives its squads by a faction rank
    var stage = new Faction(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallVisitorStageFaction", Name = "Visiting adventurer: step", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(stage);
    ConditionFloat AtStep(int rank)
    {
        var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(stage.FormKey);
        return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = rank, Data = d };
    }
    // one package per step, any time of day (schedule -1), ahead of the template's default list: 1-3 the Guild Board's
    // three reading spots, 4 and 5 the counter's customer spots facing the day and the evening clerk, 6 a meal in the
    // tavern, 7 sitting about there, 8 out through the front door
    var steps = new List<Package>();
    Package Step(int rank, string kind, string ed, string where, float? radius = null, bool noSpecial = false)
    {
        var known = where == "AGHall2FrontDoorOut" ? frontDoorOut : hallNamed.TryGetValue(where, out var w) ? w : (FormKey?)null;
        if (known is null)
        {
            // a spot the hall has not placed yet: the step walks to the great hall instead, and the build says so
            Console.WriteLine($"WARNING visitors: {where} is not in the hall plugin yet; step {rank} walks to AGHallSpotGreatHall");
            kind = "walkto"; known = hallNamed["AGHallSpotGreatHall"]; radius = 300;
        }
        var pk = (Package)pkgSrc[kind].Duplicate(NewKey());
        pk.EditorID = ed;
        pk.Conditions.Clear(); pk.OwnerQuest.Clear();
        pk.ScheduleHour = -1; pk.ScheduleMinute = -1; pk.ScheduleDurationInMinutes = 0; pk.ScheduleDayOfWeek = Package.DayOfWeek.Any;
        if (kind is "lean" or "use")
            pk.Data.Values.OfType<PackageDataTarget>().First().Target = new PackageTargetSpecificReference { Reference = new FormLink<IPlacedGetter>(known.Value) };
        else if (kind == "walkto")
            pk.Data.Values.OfType<PackageDataLocation>().First().Location = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(known.Value) }, Radius = (uint)(radius ?? 64) };
        else
            ((PackageDataLocation)pk.Data[0]).Location = new LocationTargetRadius { Target = new LocationTarget { Link = new FormLink<IPlacedGetter>(known.Value) }, Radius = (uint)(radius ?? 450) };
        if (noSpecial && pk.Data.TryGetValue(31, out var sp) && sp is PackageDataBool spb) spb.Data = false;   // Sandbox: Allow Special Furniture
        pk.Conditions.Add(AtStep(rank));
        mod.Packages.Add(pk);
        steps.Add(pk);
        return pk;
    }
    Step(1, "use", "AGHallVisitorPkgBoard1", "AGHallGuildBoardReadMarker1");
    Step(2, "use", "AGHallVisitorPkgBoard2", "AGHallGuildBoardReadMarker2");
    Step(3, "use", "AGHallVisitorPkgBoard3", "AGHallGuildBoardReadMarker3");
    Step(4, "lean", "AGHallVisitorPkgCounterDay", "AGHallVisitorCounterDayLean");
    Step(5, "lean", "AGHallVisitorPkgCounterEve", "AGHallVisitorCounterEveLean");
    Step(6, "eat", "AGHallVisitorPkgEat", "AGHallSpotTavern");
    Step(7, "leisure", "AGHallVisitorPkgTavern", "AGHallSpotTavern", noSpecial: true);
    Step(8, "walkto", "AGHallVisitorPkgLeave", "AGHall2FrontDoorOut");
    // the visitor: vanilla's road adventurer (LvlWEAdventurer: the nine class lists of WEAdventurerSubChar, 31 faces) with
    // its own name, AI and packages. Not Use Base Data, so the name is this record's "Adventurer", as a generic NPC's base
    // name, which the Real Names mods read and rename from; not Use AI Data or Use AI Packages, so it keeps these
    var src = Ed<INpcGetter>("LvlWEAdventurer");
    var v = src.Duplicate(NewKey());
    v.EditorID = "AGHallVisitor";
    v.Name = "Adventurer";
    v.Configuration.TemplateFlags &= ~(NpcConfiguration.TemplateFlag.BaseData | NpcConfiguration.TemplateFlag.AIData | NpcConfiguration.TemplateFlag.AIPackages);
    // Aggressive and Foolhardy: they attack the visitor faction's enemies on sight and nobody else, and never flee. Helps
    // allies only: a registered player is a friend (the Guild's faction), and a friend helped would be helped in a challenge
    // too; a party tagging along is an ally of the player's (AGAdvTagFaction) and fights beside them. Nothing of the hall's
    // is theirs to take (as the staff's)
    v.AIData.Aggression = Aggression.Aggressive; v.AIData.Confidence = Confidence.Foolhardy;
    v.AIData.Responsibility = Responsibility.NoCrime; v.AIData.Assistance = Assistance.HelpsAllies;
    // a crime against a visitor is a crime against the Guild, whose guests they are; a visitor who attacks the player
    // commits none (vanilla's rule for any attacker)
    v.CrimeFaction.SetTo(guildFaction.FormKey);
    v.Packages.Clear();
    foreach (var p in steps) v.Packages.Add(p.ToLink<IPackageGetter>());
    mod.Npcs.Add(v);
    Console.WriteLine($"visitors: AGHallVisitor {v.FormKey.ID:X} from LvlWEAdventurer ({v.Configuration.TemplateFlags}), {steps.Count} steps, factions {visitor.FormKey.ID:X} {stage.FormKey.ID:X}");

    // On the roads (step two of the plan): the DLL (Roads.cpp) makes the same adventurer on a road ahead of the player and
    // sends him to an inn in the hold, or toward the hall in its own hold. Vanilla's road quests (WERoad06, WERoad07) run
    // their walkers by alias packages: a Travel to a destination alias, then a sandbox there. This quest is their slots: 0 the
    // leader, 1-3 the rare party's others, 4 where they are going; the DLL fills them (ForceRefIntoAlias) and clears them.
    // The step faction's rank picks the package, as at the hall: 9 the leader walks, 10 the others follow him, 11 they have
    // arrived and stay about the place. After the base, so no ID above moves.
    var road = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = "AGHallRoadQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 50, NextAliasID = 5 };
    road.Aliases.Add(new QuestAlias { ID = 0, Name = "Leader", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional });
    for (uint i = 1; i <= 3; i++) road.Aliases.Add(new QuestAlias { ID = i, Name = $"Companion{i}", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional });
    road.Aliases.Add(new QuestAlias { ID = 4, Name = "Destination", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved });
    mod.Quests.Add(road);
    Package Road(IPackageGetter src, string ed, int rank)
    {
        var pk = (Package)src.Duplicate(NewKey());
        pk.EditorID = ed; pk.Conditions.Clear(); pk.OwnerQuest.SetTo(road.FormKey); pk.VirtualMachineAdapter = null;
        pk.ScheduleHour = -1; pk.ScheduleMinute = -1; pk.ScheduleDurationInMinutes = 0; pk.ScheduleDayOfWeek = Package.DayOfWeek.Any;
        pk.Flags &= ~Package.Flag.WeaponDrawn;
        pk.Conditions.Add(AtStep(rank));
        mod.Packages.Add(pk);
        return pk;
    }
    // 9: walk to the destination alias (the visitors' way out: a Bards College student's Travel, no flags)
    var walk = Road(pkgSrc["walkto"], "AGHallRoadPkgTravel", 9);
    walk.Data.Values.OfType<PackageDataLocation>().First().Location = new LocationTargetRadius
    { Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = 4 }, Radius = 256 };
    // 10: the others follow the leader (alias 0), as MS11's guard follows Jorleif, weapon away
    var follow = Road(Ed<IPackageGetter>("MS11GuardFollowJorleif"), "AGHallRoadPkgFollow", 10);
    follow.Data.Values.OfType<PackageDataTarget>().First().Target = new PackageTargetAlias { Alias = 0 };
    // 11: arrived: about the place, sitting, eating and drinking (the residents' leisure, no special furniture)
    var stay = Road(pkgSrc["leisure"], "AGHallRoadPkgStay", 11);
    ((PackageDataLocation)stay.Data[0]).Location = new LocationTargetRadius
    { Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = 4 }, Radius = 600 };
    if (stay.Data.TryGetValue(31, out var sp31) && sp31 is PackageDataBool sp31b) sp31b.Data = false;
    road.Aliases.First(a => a.ID == 0).PackageData.AddRange(new[] { walk.ToLink<IPackageGetter>(), stay.ToLink<IPackageGetter>() });
    foreach (var a in road.Aliases.Where(a => a.ID is >= 1 and <= 3)) a.PackageData.AddRange(new[] { follow.ToLink<IPackageGetter>(), stay.ToLink<IPackageGetter>() });
    Console.WriteLine($"road adventurers: {road.EditorID} {road.FormKey.ID:X}, packages {walk.FormKey.ID:X} {follow.FormKey.ID:X} {stay.FormKey.ID:X}");
    return 0;
});

// Lines to seated visitors, said by a member of staff on shift; the visitor doesn't answer. Vanilla's own server-and-patron
// exchange, WITavernServerPatronSceneA (left without lines in Skyrim.esm), done with lines, and started by the DLL
// (StaffLines.cpp) with a Script Event of the set's keyword when both are free to talk: its first ref must be the staff
// member, on shift, and the second a visitor at the set's step (AGHallVisitorStageFaction rank: 4 the counter facing the day
// clerk, 5 facing the evening clerk, 6 the meal, 7 the tavern; Visitors.cpp's steps), as vanilla's Server and Patron. Its
// scene: the line, looking at them, while they look back. One quest node per speaker, its lines picked at random, each once
// in the set's hours (the node's reset). Each set is held out until every line's voice file is in build/Sound (its
// environment variable builds it regardless). A line may say another line's words again (copyOf): its take is copied, no
// new recording.
//   Brynja's customers (customers.json): on her shift (her work block), turning to face them. Block 0x2680-0x26BF (merged
//     0x9E80-0x9EBF).
//   Cassius's bar (bar_patrons.json): while he leans at the bar (his lean block), to a visitor on one of its stools (vanilla's
//     WoodenBarStool, used nowhere else in the hall); he stays in his lean, head turned to them. Block 0x26C0-0x26FF (merged
//     0x9EC0-0x9EFF).
//   The clerks' counter greetings: Margot (her lean block) to a visitor at the counter facing her, Nessa (hers) to one facing
//     her; each says her three plain greetings to the player (clerk_dialogue.json's business and extra), their takes reused,
//     each once in 8 game hours. Head turned only, as at her lean. Block 0x2700-0x271F Margot's, 0x2720-0x273F Nessa's
//     (merged 0x9F00-0x9F3F).
var patronBranches = new List<string>();   // each set's branch follows the one before
List<(string Name, string Text, string? CopyOf)>? PatronLines(string path) => !File.Exists(path) ? null
    : JsonDocument.Parse(File.ReadAllText(path)).RootElement.GetProperty("lines").EnumerateObject().Select(l => (l.Name, l.Value.GetString()!, (string?)null)).ToList();
void BuildPatrons(List<(string Name, string Text, string? CopyOf)>? source, uint idFrom, uint idTo, string set, string server, string shiftDo, string prefix,
    string linesFile, string env, bool face, int fromStep, int toStep, int resetHours, Action<QuestAlias> patronOnly)
{
    if (source == null) return;
    InIds(idFrom, idTo, set, () =>
    {
        var stage = mod.Factions.First(f => f.EditorID == "AGHallVisitorStageFaction");
        var placed = cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == server + "Ref").FormKey;
        Condition Present(ConditionData d, float want) { d.RunOnType = Condition.RunOnType.Reference; d.Reference.SetTo(placed); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = want, Data = d }; }
        // under the Script Event node, answering only this set's keyword (made last, below, so no ID moves): the DLL
        // (StaffLines.cpp) sends it with the speaker and the visitor, as vanilla's Sovngarde conversations are started
        // (SovngardeSparringNode, MQSovngardeConv2). The Actor Dialogue event it answered before is any plugin's to take:
        // an ambient-scene mod's quests took the speakers and the visitors first, and held them in scenes that never end.
        var branch = new StoryManagerBranchNode(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"{prefix}sBranch", MaxConcurrentQuests = 1 };
        branch.Parent.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x01379A));   // the Script Event node
        // first among its siblings, as the DLCs' own nodes there (and AdventurersGuild.esp's bounty node): it answers only
        // its keyword, so the order is no matter
        branch.PreviousSibling.SetTo(mod.StoryManagerBranchNodes.LastOrDefault(b => patronBranches.Contains(b.EditorID ?? ""))?.FormKey ?? FormKey.Null);
        var node = new StoryManagerQuestNode(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"{prefix}s", Flags = StoryManagerQuestNode.Flag.Random };
        node.Parent.SetTo(branch.FormKey);
        node.Conditions.Add(Present(new GetDeadConditionData(), 0));
        var there = new GetInCellConditionData(); there.Cell.Link.SetTo(cell.FormKey);
        node.Conditions.Add(Present(there, 1));
        node.Conditions.Add(Present(new GetPlayerTeammateConditionData(), 0));
        // the shift, from the speaker's block in schedules.json; one that runs past midnight is from its start OR before its end
        var work = sched.GetProperty("npcs").GetProperty(server).GetProperty("blocks").EnumerateArray().First(b => b.GetProperty("do").GetString() == shiftDo);
        var (from, to) = (work.GetProperty("at").GetInt32(), work.GetProperty("at").GetInt32() + work.GetProperty("hours").GetInt32());
        ConditionFloat Rank(CompareOperator op, int v) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(stage.FormKey); return new ConditionFloat { CompareOperator = op, ComparisonValue = v, Data = d }; }
        var quests = new List<Quest>(); var scenes = new List<Scene>(); var topics = new List<DialogTopic>();
        var lines = new List<(string Key, uint Id, string Text, string Topic, string Quest, string? CopyOf)>();
        var n = 0;
        foreach (var l in source)
        {
            n++;
            var q = new Quest(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"{prefix}{n}", Priority = 30, Event = new RecordType("SCPT"), NextAliasID = 2 };
            var a0 = new QuestAlias { ID = 0, Name = "Server", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReserved, FindMatchingRefFromEvent = new FindMatchingRefFromEvent { FromEvent = new RecordType("SCPT"), EventData = (GetEventDataConditionData.EventMember)12626 } };   // R1, the event's first ref
            var isId = new GetIsIDConditionData(); isId.Object.Link.SetTo(Hall(server).FormKey);
            a0.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isId });
            if (to > 24)
            {   // isId AND (hour >= from OR hour < end): an OR binds to the condition after it
                a0.Conditions.Add(Hour(CompareOperator.GreaterThanOrEqualTo, from, or: true));
                a0.Conditions.Add(Hour(CompareOperator.LessThan, to - 24));
            }
            else
            {
                a0.Conditions.Add(Hour(CompareOperator.GreaterThanOrEqualTo, from));
                if (to < 24) a0.Conditions.Add(Hour(CompareOperator.LessThan, to));
            }
            var a1 = new QuestAlias { ID = 1, Name = "Patron", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.AllowReserved, FindMatchingRefFromEvent = new FindMatchingRefFromEvent { FromEvent = new RecordType("SCPT"), EventData = (GetEventDataConditionData.EventMember)12882 } };   // R2, its second
            a1.Conditions.Add(Rank(CompareOperator.GreaterThanOrEqualTo, fromStep));
            a1.Conditions.Add(Rank(CompareOperator.LessThanOrEqualTo, toStep));
            patronOnly(a1);
            q.Aliases.Add(a0); q.Aliases.Add(a1);
            var scene = new Scene(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"{prefix}{n}Scene", Flags = Scene.Flag.BeginOnQuestStart | Scene.Flag.StopQuestOnEnd | Scene.Flag.ShowAllText, Quest = q.ToNullableLink() };
            foreach (var id in new uint[] { 0, 1 })
                scene.Actors.Add(new SceneActor { ID = id, Flags = 0, BehaviorFlags = SceneActor.BehaviorFlag.DeathEnd | SceneActor.BehaviorFlag.CombatEnd | SceneActor.BehaviorFlag.DialoguePause });
            var t = new DialogTopic(NewKey(), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"{prefix}{n}Line", Priority = 50, Quest = q.ToNullableLink(),
                Category = DialogTopic.CategoryEnum.Scene, Subtype = DialogTopic.SubtypeEnum.Scene, SubtypeName = new RecordType("SCEN"),
            };
            var info = new DialogResponses(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"AGHallInfo_{server}_{l.Name}", Flags = new DialogResponseFlags() };
            info.Responses.Add(new DialogResponse { Text = l.Text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            t.Responses.Add(info);
            topics.Add(t);
            scene.Phases.Add(new ScenePhase { Name = "", Unused = new ScenePhaseUnusedData(), Unused2 = new ScenePhaseUnusedData(), EditorWidth = 200 });
            // as vanilla's: the line looking at the patron (facing them, where 'face'); the patron's action has no line, looking back
            scene.Actions.Add(new SceneAction { Type = SceneAction.TypeEnum.Dialog, Name = "", ActorID = 0, Index = 1, StartPhase = 0, EndPhase = 0, Flags = face ? SceneAction.Flag.FaceTarget : 0,
                Topic = new FormLinkNullable<IDialogTopicGetter>(t.FormKey), HeadtrackActorID = 1, LoopingMax = 10, LoopingMin = 1, Emotion = Emotion.Neutral, EmotionValue = 0 });
            scene.Actions.Add(new SceneAction { Type = SceneAction.TypeEnum.Dialog, Name = "", ActorID = 1, Index = 2, StartPhase = 0, EndPhase = 0,
                HeadtrackActorID = 0, LoopingMax = 10, LoopingMin = 1, Emotion = Emotion.Neutral, EmotionValue = 0 });
            scene.LastActionIndex = 2;
            quests.Add(q); scenes.Add(scene);
            node.Quests.Add(new StoryManagerQuest { Quest = new FormLinkNullable<IQuestGetter>(q.FormKey), HoursUntilReset = resetHours });
            lines.Add(($"{server}:{l.Name}", info.FormKey.ID, l.Text, t.EditorID!, q.EditorID!, l.CopyOf));
        }
        CheckTakes(lines.Select(x => (x.Key, x.Id)));
        // the set's event keyword, after its lines (the DLL finds it by ID: the record after the last line's INFO)
        var keyword = new Keyword(NewKey(), SkyrimRelease.SkyrimSE) { EditorID = $"{prefix}Event" };
        if (keyword.FormKey.ID != lines[^1].Id + 1) throw new Exception($"{set}: the event keyword is {keyword.FormKey.ID:X}, not the record after the last line's INFO");
        branch.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new GetEventDataConditionData
        {
            Function = GetEventDataConditionData.EventFunction.GetIsID,
            Member = GetEventDataConditionData.EventMember.Keyword,
            Record = new FormLink<ISkyrimMajorRecordGetter>(keyword.FormKey),
        } });
        string FileOf(string qe, string tp, uint id)
        {
            if (qe.Length + tp.Length > 25) { qe = qe[..10]; tp = tp[..Math.Min(tp.Length, 25 - qe.Length)]; }
            return $"{qe}_{tp}_{id:X8}_1.fuz".ToLowerInvariant();
        }
        File.WriteAllText(Path.Combine(npcsDir, "build", linesFile), JsonSerializer.Serialize(lines.Select(x => new { key = x.Key, npc = server,
            voice = VoiceOf(server), info = $"{x.Id:X8}", quest = x.Quest, topic = x.Topic, text = x.Text, copyOf = x.CopyOf }), new JsonSerializerOptions { WriteIndented = true }));
        var missing = lines.Count(x => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", hall.ModKey.FileName, VoiceOf(server), FileOf(x.Quest, x.Topic, x.Id))));
        if (missing > 0 && Environment.GetEnvironmentVariable(env) != "1")
            Console.WriteLine($"WARNING {set} held out of this build: {missing} of {lines.Count} voice files not in build/Sound yet");
        else
        {
            mod.StoryManagerBranchNodes.Add(branch); patronBranches.Add(branch.EditorID!);
            mod.StoryManagerQuestNodes.Add(node);
            mod.Keywords.Add(keyword);
            foreach (var x in quests) mod.Quests.Add(x);
            foreach (var x in scenes) mod.Scenes.Add(x);
            foreach (var x in topics) mod.DialogTopics.Add(x);
        }
        Console.WriteLine($"{set}: {lines.Count} lines, event keyword {keyword.EditorID} {keyword.FormKey.ID:X}");
        return 0;
    });
}
// how long each of the staff's lines to visitors rests before it can be said again, in game hours: 4, as the staff's idles
// (2026-12-06, a full tavern near silent at 24 for Brynja's and Cassius's and 8 for the clerks')
const int kVisitorLineRest = 4;
BuildPatrons(PatronLines(Path.Combine(npcsDir, "customers.json")), 0x2680u, 0x26C0u, "Brynja's customers", "AGHallServer", "work", "AGHallCustomer",
    "customers_lines.json", "AG_CUSTOMERS_BUILD", true, 6, 7, kVisitorLineRest, _ => { });
BuildPatrons(PatronLines(Path.Combine(npcsDir, "bar_patrons.json")), 0x26C0u, 0x2700u, "Cassius's bar", "AGHallBarkeeper", "lean", "AGHallBarPatron",
    "bar_patrons_lines.json", "AG_BAR_PATRONS_BUILD", false, 6, 7, kVisitorLineRest, a =>
    {
        var stool = new IsCurrentFurnitureObjConditionData(); stool.Furniture.Link.SetTo(Ed<IFurnitureGetter>("WoodenBarStool").FormKey);
        a.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = stool });
    });
// the clerks' greetings, in the order and names of their player greetings (business_x1, business_x2, business)
List<(string Name, string Text, string? CopyOf)> CounterLines(string clerk)
{
    var c = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "clerk_dialogue.json"))).RootElement.GetProperty("clerks").GetProperty(clerk);
    var said = c.GetProperty("extra").EnumerateArray().Select((x, k) => ($"business_x{k + 1}", x.GetString()!)).Append(("business", c.GetProperty("business").GetString()!));
    return said.Select((x, k) => ($"counter{k + 1}", x.Item2, (string?)$"{clerk}:{x.Item1}")).ToList();
}
BuildPatrons(CounterLines("AGHallClerkDay"), 0x2700u, 0x2720u, "Margot's counter", "AGHallClerkDay", "lean", "AGHallCounterDay",
    "counter_day_lines.json", "AG_COUNTER_BUILD", false, 4, 4, kVisitorLineRest, _ => { });
BuildPatrons(CounterLines("AGHallClerkEvening"), 0x2720u, 0x2740u, "Nessa's counter", "AGHallClerkEvening", "lean", "AGHallCounterEve",
    "counter_eve_lines.json", "AG_COUNTER_BUILD", false, 5, 5, kVisitorLineRest, _ => { });

// The adventurers expansion (tools/hall-private/plans/adventurers-expansion.md): the random adventurers' temperaments,
// lines and trading. Its own block, 0x2800-0x37FF here (0xA000-0xAFFF merged, the hall session's grant, 2026-11-30), in
// sub-blocks of 64 (KeyIn), so a record added to one part moves no other part's IDs, and no recorded line's file name.
// The DLL finds the first records by ID (Visitors.cpp): 0xA000 the temperament faction, 0xA001 the vendor faction (rank E's).
var advPath = Path.Combine(npcsDir, "adventurers_dialogue.json");
if (File.Exists(advPath)) InIds(0x2800u, 0x37FFu, "the adventurers expansion", () =>
{
    var adv = JsonDocument.Parse(File.ReadAllText(advPath)).RootElement;
    var groups = adv.GetProperty("groups");
    string Line(string g, string slot) => groups.GetProperty(g).GetProperty(slot).GetString()!;
    var visitorFaction = mod.Factions.First(f => f.EditorID == "AGHallVisitorFaction");
    var wanderer = new FormKey(agEsp, 0xC80);   // AG_WanderingAdventurerFaction: rank = their Guild rank (Guild.cpp)
    // the temperament: rank 0 Friendly, 1 Coin-minded, 2 Arrogant, 3 Brute, rolled by the DLL when it makes the adventurer
    var temper = new Faction(KeyIn(0x2800u), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvTemperamentFaction", Name = "Adventurer temperament", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(temper);
    // trading, as vanilla's roadside merchants (WEServiceMiscMerchant): a copy of their vendor faction (open 0-24, its
    // location "near self", which a vendor faction needs to count as offering services), our own buy list and chest
    var vendor = (Faction)Ed<IFactionGetter>("WEServiceMiscMerchant").Duplicate(KeyIn(0x2800u));
    vendor.EditorID = "AGAdvVendorFaction"; vendor.Name = "Adventurer trading";
    var quest = new Quest(KeyIn(0x2800u), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvDialogueQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 50 };
    mod.Quests.Add(quest);
    // what they sell: rank E's wares (the stock by rank: below, with D's to A's chests)
    var stock = new Container(KeyIn(0x2800u), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvMerchantChest", Name = "Adventurer's wares", Items = new() };
    // (a piece of loot from a job, of the wares before they went by rank: kept so no record after it moves; no chest holds it)
    var loot = new LeveledItem(KeyIn(0x2800u), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvLootPiece", Entries = new(), Flags = LeveledItem.Flag.CalculateFromAllLevelsLessThanOrEqualPlayer };
    foreach (var l in new[] { "LItemWeaponAny1H", "LItemWeaponAny2H", "LItemArmorLightAll", "LItemArmorHeavyAll", "LItemJewelryAll", "LItemGemsSmall" })
        loot.Entries!.Add(new LeveledItemEntry { Data = new LeveledItemEntryData { Level = 1, Count = 1, Reference = Ed<ILeveledItemGetter>(l).ToLink<IItemGetter>() } });
    mod.LeveledItems.Add(loot);
    mod.Containers.Add(stock);
    var stockRef = new PlacedObject(KeyIn(0x2800u), SkyrimRelease.SkyrimSE)
    {
        // out of sight under the hall's floor, as the hall's own merchant chest (AGHallMerchantChestRef)
        EditorID = "AGAdvMerchantChestRef", Base = stock.ToNullableLink(),
        Placement = new Placement { Position = new P3Float(0, 0, -2100), Rotation = new P3Float(0, 0, 0) },
    };
    cell.Persistent.Add(stockRef);
    // what they buy: potions, creature trophies, weapons and armour, gems and jewellery
    var buys = new FormList(KeyIn(0x2800u), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvVendorBuys" };
    foreach (var k in new[] { "VendorItemPotion", "VendorItemAnimalPart", "VendorItemAnimalHide", "VendorItemWeapon", "VendorItemArmor", "VendorItemGem", "VendorItemJewelry" })
        buys.Items.Add(Ed<IKeywordGetter>(k).ToLink<ISkyrimMajorRecordGetter>());
    mod.FormLists.Add(buys);
    vendor.MerchantContainer.SetTo(stockRef.FormKey);
    vendor.VendorBuySellList.SetTo(buys.FormKey);
    if (vendor.VendorValues != null) vendor.VendorValues.NotSellBuy = false;   // vanilla's list is what they do NOT trade; ours is what they do
    mod.Factions.Add(vendor);

    // More of the block (0x2C80, 0xA480 merged), in a fixed order the DLL reads by ID: the fight-minded faction (rank 0
    // not, 1 would challenge, 2 has met the player: the one roll the challenge and "beat me first" share, Challenge.cpp),
    // the won-over faction (rank 0 rescued, 1 beaten in a lone challenge: asked, they join free, Recruit.cpp), then the
    // vendor factions of ranks D, C, B and A (E's is the vendor faction above), their chests and the chests' references
    FormKey X() => KeyIn(0x2C80u);
    var fightMinded = new Faction(X(), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvFightMindedFaction", Name = "Adventurer fight-minded", Flags = Faction.FactionFlag.HiddenFromPC };
    var wonOver = new Faction(X(), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvWonOverFaction", Name = "Adventurer won over", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(fightMinded); mod.Factions.Add(wonOver);
    var rankLetters = new[] { "D", "C", "B", "A" };
    var vendorsUp = rankLetters.Select(r => { var f = (Faction)Ed<IFactionGetter>("WEServiceMiscMerchant").Duplicate(X()); f.EditorID = $"AGAdvVendorFaction{r}"; f.Name = "Adventurer trading"; return f; }).ToList();
    var chestsUp = rankLetters.Select(r => new Container(X(), SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvMerchantChest{r}", Name = "Adventurer's wares", Items = new() }).ToList();
    var chestRefsUp = rankLetters.Select((r, i) => new PlacedObject(X(), SkyrimRelease.SkyrimSE)
    {
        // beside rank E's, out of sight under the hall's floor
        EditorID = $"AGAdvMerchantChestRef{r}", Base = chestsUp[i].ToNullableLink(),
        Placement = new Placement { Position = new P3Float(100 * (i + 1), 0, -2100), Rotation = new P3Float(0, 0, 0) },
    }).ToList();
    if (fightMinded.FormKey.ID != idBase + 0x2C80u || wonOver.FormKey.ID != idBase + 0x2C81u || vendorsUp[0].FormKey.ID != idBase + 0x2C82u || vendorsUp[^1].FormKey.ID != idBase + 0x2C85u)
        throw new Exception("the fight-minded, won-over and vendor factions moved: the DLL reads them by ID (Challenge.cpp, Recruit.cpp, Visitors.cpp)");
    // The wares by the adventurer's Guild rank, E to A, as vanilla's merchants of different shops: a vendor faction and
    // chest of each rank's own (the DLL puts a trading adventurer in their rank's). The stock is vanilla's own vendor lists,
    // each with its chance of nothing (the *75 lists 1 in 4, *50 1 in 2, *25 3 in 4), so what is on offer varies; of each,
    // a rank holds the vanilla merchant's count x (rank + 1) / 5, rounded, at least one: A a vanilla shop's, E a fifth of
    // it. The counts: what most of vanilla's 19 general goods merchants hold (Belethor's chest: potions 15, arrows 20, soul
    // gems 15, weapons 7, armour 15, jewellery 2, gems 2), and the ingredients what most of its 17 apothecaries hold (15).
    // Restocked by the engine as vanilla's merchant chests are (Respawns)
    // Their trading gold is the chest's gold, by the same rule: vanilla's general goods merchants' 750 (VendorGoldMisc), so
    // E 150 to A 750; and, as in every vanilla shop chest, PerkMasterTraderGold (nothing, or 1000 with the Master Trader perk)
    const int shopGold = 750;
    var wares = new (string List, int Shop)[] { ("LItemMiscVendorPotion50", 15), ("LItemMiscVendorArrows75", 20), ("LItemApothecaryIngredientsCommon75", 15),
        ("LItemMiscVendorSoulGem75", 15), ("LItemMiscVendorWeapon75", 7), ("LItemMiscVendorArmor75", 15), ("LItemMiscVendorJewelry25", 2), ("LItemMiscVendorGems25", 2) };
    void StockRank(Container c, int rank)
    {
        c.Flags |= Container.Flag.Respawns;
        c.Items = new();
        foreach (var (list, shop) in wares)
            c.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = Ed<ILeveledItemGetter>(list).ToLink<IItemGetter>(),
                Count = Math.Max(1, (int)Math.Round(shop * (rank + 1) / 5.0, MidpointRounding.AwayFromZero)) } });
        c.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = Ed<IMiscItemGetter>("Gold001").ToLink<IItemGetter>(), Count = shopGold * (rank + 1) / 5 } });
        c.Items.Add(new ContainerEntry { Item = new ContainerItem { Item = Ed<ILeveledItemGetter>("PerkMasterTraderGold").ToLink<IItemGetter>(), Count = 1 } });
    }
    StockRank(stock, 0);
    var vendorsByRank = new List<Faction> { vendor };
    for (var i = 0; i < rankLetters.Length; i++)
    {
        StockRank(chestsUp[i], i + 1);
        mod.Containers.Add(chestsUp[i]);
        cell.Persistent.Add(chestRefsUp[i]);
        var f = vendorsUp[i];
        f.MerchantContainer.SetTo(chestRefsUp[i].FormKey);
        f.VendorBuySellList.SetTo(buys.FormKey);
        if (f.VendorValues != null) f.VendorValues.NotSellBuy = false;
        mod.Factions.Add(f);
        vendorsByRank.Add(f);
    }
    Console.WriteLine($"adventurers' wares by rank E-A: {string.Join("; ", wares.Select(w => $"{w.List} {string.Join("/", Enumerable.Range(0, 5).Select(r => Math.Max(1, (int)Math.Round(w.Shop * (r + 1) / 5.0, MidpointRounding.AwayFromZero))))}"))}");
    // a registered player (AG_PlayerRankGlobal 0-5); -1 is one the Guild has not registered
    ConditionFloat Registered() => GlobalIs(gRank, CompareOperator.GreaterThanOrEqualTo, 0);

    // the voice types each group is recorded in (adventurers_dialogue.json "voices"): a line tests exactly those, since a
    // voice type with no file would say it in silence
    var voiceList = new Dictionary<string, FormList>();
    foreach (var g in adv.GetProperty("voices").EnumerateObject())
    {
        if (g.Name is "Class" or "Player" or "Voice") continue;   // (the flavour lines' lists: their own block, below)
        var fl = new FormList(KeyIn(0x2800u), SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvVoices{g.Name}" };
        foreach (var v in g.Value.EnumerateArray()) fl.Items.Add(Ed<IVoiceTypeGetter>(v.GetString()!).ToLink<ISkyrimMajorRecordGetter>());
        mod.FormLists.Add(fl);
        voiceList[g.Name] = fl;
    }
    ConditionFloat InFaction(FormKey f) { var d = new GetInFactionConditionData(); d.Faction.Link.SetTo(f); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    ConditionFloat Temper(CompareOperator op, int r) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(temper.FormKey); return new ConditionFloat { CompareOperator = op, ComparisonValue = r, Data = d }; }
    ConditionFloat Voices(string g) { var d = new GetIsVoiceTypeConditionData(); d.VoiceTypeOrList.Link.SetTo(voiceList[g].FormKey); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    ConditionGlobal RankVsPlayer(CompareOperator op) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(wanderer); return new ConditionGlobal { CompareOperator = op, ComparisonValue = gRank.ToLink<IGlobalGetter>(), Data = d }; }
    // in the vendor faction of any rank (ORed)
    Condition[] Trades() => vendorsByRank.Select((f, i) => { var c = InFaction(f.FormKey); if (i < vendorsByRank.Count - 1) c.Flags |= Condition.Flag.OR; return (Condition)c; }).ToArray();
    // who speaks a group's lines: a random adventurer (the visitor faction, which the road's share) of that temperament in
    // one of its recorded voices; the Khajiit set whatever the Khajiit's temperament (Friendly or Coin-minded)
    Condition[] Who(string g) => g switch
    {
        "Friendly" => new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.EqualTo, 0), Voices(g) },
        "Coin" => new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.EqualTo, 1), Voices(g) },
        "Arrogant" => new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.EqualTo, 2), Voices(g) },
        "Brute" => new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.EqualTo, 3), Voices(g) },
        "FriendlyKhajiit" => new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.GreaterThanOrEqualTo, 0), Temper(CompareOperator.LessThanOrEqualTo, 1), Voices(g) },
        // a party in trouble's lines: the same for every temperament, in every recorded voice but the Khajiit's
        "Rescue" => new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.GreaterThanOrEqualTo, 0), Voices(g) },
        _ => throw new Exception($"adventurers: no speaker rule for group {g}"),
    };
    var advLines = new List<(string Key, string Group, uint Id, string Text, string Topic, string Quest)>();
    // who: a speaker rule of its own in place of the group's (Who); edSuffix: a second record of the same line in another
    // topic (its EditorID AGAdvInfo_<group>_<slot>_<suffix>; the same take, packed under each record's own name)
    DialogResponses Info(DialogTopic t, string g, string slot, FormKey key, IEnumerable<Condition> extra, DialogResponses.Flag flags = 0, float resetHours = 0,
        Condition[]? who = null, string? edSuffix = null)
    {
        var text = Line(g, slot);
        var info = new DialogResponses(key, SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvInfo_{g}_{slot}{(edSuffix == null ? "" : "_" + edSuffix)}", Flags = new DialogResponseFlags { Flags = flags, ResetHours = resetHours } };
        info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        info.Conditions.AddRange(who ?? Who(g));
        info.Conditions.AddRange(extra);
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
        advLines.Add(($"{g}:{slot}", g, info.FormKey.ID, text, t.EditorID!, mod.Quests.First(q => q.FormKey == t.Quest.FormKey).EditorID!));
        return info;
    }

    // Greetings: on talking to them, or in passing, as the guards' world greetings: 20 in a hundred. The temperaments' own
    // lines have no rest; the flavour lines added to them below have the idles' guard (after the idles). Each group's lines are a random set; the Arrogant ones by the
    // adventurer's Guild rank against the player's (above / the same / below)
    var hello = new DialogTopic(KeyIn(0x2800u), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGAdvTopicHello", Priority = 50, Quest = quest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Misc, Subtype = DialogTopic.SubtypeEnum.Hello, SubtypeName = new RecordType("HELO"),
    };
    Condition[] Passing() => new Condition[]
    {
        new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new IsInDialogueWithPlayerConditionData(), Flags = Condition.Flag.OR },
        new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 20, Data = new GetRandomPercentConditionData() },
    };
    void Greets(string g, string[] slots)
    {
        for (var i = 0; i < slots.Length; i++)
            Info(hello, g, slots[i], KeyIn(0x2840u), Passing(), DialogResponses.Flag.Random | (i == slots.Length - 1 ? DialogResponses.Flag.RandomEnd : 0));
    }
    Greets("Friendly", new[] { "greet1", "greet2", "greet3" });
    Greets("FriendlyKhajiit", new[] { "greet1", "greet2", "greet3" });
    Greets("Coin", new[] { "greet1", "greet2" });
    Info(hello, "Arrogant", "greetAbove", KeyIn(0x2840u), Passing().Append(RankVsPlayer(CompareOperator.GreaterThan)));
    Info(hello, "Arrogant", "greetSame", KeyIn(0x2840u), Passing().Append(RankVsPlayer(CompareOperator.EqualTo)));
    Info(hello, "Arrogant", "greetBelow", KeyIn(0x2840u), Passing().Append(RankVsPlayer(CompareOperator.LessThan)));
    Greets("Brute", new[] { "greet1", "greet2" });
    // a random party's members (the DLL keeps every adventurer in a party in AGAdvInPartyFaction, Recruit.cpp) have one
    // more greeting, "greetParty", as one more line of their group's set: first in the topic, at the odds of one line of a
    // set one longer (a quarter for a set of three, a third for two, a half for the Arrogant's one greeting by rank).
    // Its own block, 0x2D40 (0xA540 merged): the faction, the greetings, then the party members' refusals (below)
    FormKey PB() => KeyIn(0x2D40u);
    var inParty = new Faction(PB(), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvInPartyFaction", Name = "Adventurer in a party", Flags = Faction.FactionFlag.HiddenFromPC };
    if (inParty.FormKey.ID != idBase + 0x2D40u) throw new Exception("AGAdvInPartyFaction moved: the DLL reads it by ID (Recruit.cpp)");
    mod.Factions.Add(inParty);
    var partyGreets = new List<DialogResponses>();
    foreach (var (g, set) in new[] { ("Friendly", 3), ("FriendlyKhajiit", 3), ("Coin", 2), ("Arrogant", 1), ("Brute", 2) })
        partyGreets.Add(Info(hello, g, "greetParty", PB(), Passing().Concat(new Condition[]
        {
            InFaction(inParty.FormKey),
            new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 100f / (set + 1), Data = new GetRandomPercentConditionData() },
        })));
    hello.Responses.RemoveAll(r => partyGreets.Contains(r));
    hello.Responses.InsertRange(0, partyGreets);
    for (var i = 0; i < hello.Responses.Count; i++)
        hello.Responses[i].PreviousDialog = i == 0 ? new FormLinkNullable<IDialogResponsesGetter>() : new FormLinkNullable<IDialogResponsesGetter>(hello.Responses[i - 1].FormKey);
    // a player the Guild has not registered (AG_PlayerRankGlobal -1) has greetings of their own, one per group
    // ("greetUnregistered", in 0x28C0); until every group has its line none is built and the greetings above stay for
    // everyone, so a non-member is never left with no greeting; once they are, the greetings above are for members only
    var greetGroups = new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant", "Brute" };
    var unregMissing = greetGroups.Where(g => !groups.GetProperty(g).TryGetProperty("greetUnregistered", out _)).ToList();
    if (unregMissing.Count == 0)
    {
        foreach (var i in hello.Responses) i.Conditions.Add(Registered());
        foreach (var g in greetGroups) Info(hello, g, "greetUnregistered", KeyIn(0x28C0u), Passing().Append(GlobalIs(gRank, CompareOperator.EqualTo, -1)));
    }
    else
        Console.WriteLine($"WARNING greetings: no \"greetUnregistered\" line for {string.Join(", ", unregMissing)} in adventurers_dialogue.json; a player not registered is greeted as a member until they are approved");
    mod.DialogTopics.Add(hello);

    // Trading: vanilla's roadside hunters' own question (WE05OrcBranchTopic, "Have anything to trade?"), a top-level choice
    // on any random adventurer, for a registered player. Their answer opens their wares when it ends (AGHallBarterTIF,
    // attached as well as named, as the tavern's shop); a Brute's answer is a refusal, and a party's other members trade.
    var tradeBranch = new DialogBranch(KeyIn(0x2800u), SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchTrade", Quest = quest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
    mod.DialogBranches.Add(tradeBranch);
    var trade = new DialogTopic(KeyIn(0x2800u), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGAdvTopicTrade", Name = Ed<IDialogTopicGetter>("WE05OrcBranchTopic").Name?.String ?? "Have anything to trade?", Priority = 50,
        Branch = tradeBranch.ToNullableLink(), Quest = quest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    tradeBranch.StartingTopic.SetTo(trade.FormKey);
    DialogResponsesAdapter Barter() => new()
    {
        Scripts = { new ScriptEntry { Name = "AGHallBarterTIF" } },
        ScriptFragments = new ScriptFragments { FileName = "AGHallBarterTIF", OnEnd = new ScriptFragment { ScriptName = "AGHallBarterTIF", FragmentName = "Fragment_0" } },
    };
    foreach (var g in new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant" })
    {
        var info = Info(trade, g, "trade", KeyIn(0x2880u), Trades().Append(Registered()), DialogResponses.Flag.Goodbye);
        info.VirtualMachineAdapter = Barter();
    }
    Info(trade, "Brute", "trade", KeyIn(0x2880u), new Condition[] { Registered() });
    mod.DialogTopics.Add(trade);

    // The challenge (plans: "Challenge or duel", "The party fight"): an Arrogant or Brute adventurer walks up to the player
    // (a force-greet, from AGAdvChallengeQuest's Challenger alias) and challenges them; the DLL (Challenge.cpp) picks who,
    // fills the aliases and runs the fight. Its own block, 0x2900 (0xA100 merged), in a fixed order the DLL reads by ID: the
    // quest, the fight's Special Combat faction, the challenger's faction (rank 0 a lone challenger, 1 a party's leader), the
    // state global (0 none, 1 the talk in the wilds, 2 the talk in the Guild Hall, 3 stepping outside, 4 the fight, 5 the
    // end), the challenge's branch and topic, the three replies, the branch and four topics said outside a talk (win, lose,
    // the broken brawl, the draw), the force-greet and the hold at the end. Its lines in 0x2940 (0xA140).
    FormKey C() => KeyIn(0x2900u);
    var (kcQuest, kcFight, kcWho, kcState) = (C(), C(), C(), C());
    var (kcBranch, kcChallenge, kcBrawl, kcFightT, kcWalk) = (C(), C(), C(), C(), C());
    var (kcSaid, kcWin, kcLose, kcCheat, kcDraw) = (C(), C(), C(), C(), C());
    var (kcGreet, kcHold) = (C(), C());
    if (kcQuest.ID != idBase + 0x2900u || kcDraw.ID != idBase + 0x290Du) throw new Exception("the challenge's records moved: the DLL reads them by ID (Challenge.cpp)");
    // aliases: 0 the challenger (force-greet; still at the end), 1 the player, 2-10 the player's party members, 11-14 the
    // challenger and crew; Essential but the challenger's (vanilla's brawl: a knock-down is a bleedout, the yield)
    var cq = new Quest(kcQuest, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvChallengeQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 70, NextAliasID = 15 };
    QuestAlias CAlias(uint id, string name, bool essential) => new() { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference,
        Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved | (essential ? QuestAlias.Flag.Essential : 0) };
    var aChallenger = CAlias(0, "Challenger", false);
    cq.Aliases.Add(aChallenger);
    cq.Aliases.Add(CAlias(1, "Player", true));
    for (uint i = 0; i < 9; i++) cq.Aliases.Add(CAlias(2 + i, $"PartyMember{i + 1}", true));
    for (uint i = 0; i < 4; i++) cq.Aliases.Add(CAlias(11 + i, i == 0 ? "Opponent" : $"OpponentCrew{i}", true));
    mod.Quests.Add(cq);
    // the fight's faction: a copy of vanilla's brawl faction (DGIntimidateFaction, Special Combat: its members fight without
    // a combat alarm, and no one else joins in), our own so vanilla's brawl and its fixes are never touched
    var fightFaction = (Faction)Ed<IFactionGetter>("DGIntimidateFaction").Duplicate(kcFight);
    fightFaction.EditorID = "AGAdvFightFaction";
    if (!fightFaction.Flags.HasFlag(Faction.FactionFlag.SpecialCombat)) throw new Exception("DGIntimidateFaction is not Special Combat: the challenge's fight would raise an alarm");
    mod.Factions.Add(fightFaction);
    var whoFaction = new Faction(kcWho, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvChallengerFaction", Name = "Adventurer challenger", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(whoFaction);
    var gState = new GlobalShort(kcState, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvChallengeState", Data = 0 };
    mod.Globals.Add(gState);
    ConditionFloat StateIs(CompareOperator op, int v) => GlobalIs(gState.FormKey, op, v);
    ConditionFloat Challenging(CompareOperator op = CompareOperator.GreaterThanOrEqualTo, int rank = 0) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(whoFaction.FormKey); return new ConditionFloat { CompareOperator = op, ComparisonValue = rank, Data = d }; }
    // trading is not offered while a challenge is under way
    foreach (var i in trade.Responses) i.Conditions.Add(StateIs(CompareOperator.EqualTo, 0));
    // the challenge's talk: a blocking branch, as Caralion's force-greet talks (its replies linked from the challenge,
    // never on the menu by themselves)
    var cBranch = new DialogBranch(kcBranch, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchChallenge", Quest = cq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
    mod.DialogBranches.Add(cBranch);
    DialogTopic CTopic(FormKey k, string ed, string? words, DialogBranch b) => new(k, SkyrimRelease.SkyrimSE)
    {
        EditorID = ed, Name = words, Priority = 50, Branch = b.ToNullableLink(), Quest = cq.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var tChallenge = CTopic(kcChallenge, "AGAdvTopicChallenge", null, cBranch);
    var tBrawl = CTopic(kcBrawl, "AGAdvTopicBrawl", Line("Choices", "AGAdvBrawl"), cBranch);
    var tFight = CTopic(kcFightT, "AGAdvTopicFight", Line("Choices", "AGAdvFight"), cBranch);
    var tWalk = CTopic(kcWalk, "AGAdvTopicWalk", Line("Choices", "AGAdvWalk"), cBranch);
    cBranch.StartingTopic.SetTo(tChallenge.FormKey);
    // what the challenger says outside a talk (Challenge.cpp, through ObjectReference.Say): a plain branch, as Caralion's
    // shout (no topic in Skyrim.esm is without one)
    var sBranch = new DialogBranch(kcSaid, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchSaid", Quest = cq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = 0 };
    mod.DialogBranches.Add(sBranch);
    var tWin = CTopic(kcWin, "AGAdvTopicWin", null, sBranch);
    var tLose = CTopic(kcLose, "AGAdvTopicLose", null, sBranch);
    var tCheat = CTopic(kcCheat, "AGAdvTopicCheat", null, sBranch);
    var tDraw = CTopic(kcDraw, "AGAdvTopicDraw", null, sBranch);
    sBranch.StartingTopic.SetTo(tWin.FormKey);
    // the replies' fragment (AGAdvChallengeTIF, attached as well as named): the player's choice to the DLL when the
    // challenger's answer ends
    DialogResponsesAdapter Reply(string fragment) => new()
    {
        Scripts = { new ScriptEntry { Name = "AGAdvChallengeTIF" } },
        ScriptFragments = new ScriptFragments { FileName = "AGAdvChallengeTIF", OnEnd = new ScriptFragment { ScriptName = "AGAdvChallengeTIF", FragmentName = fragment } },
    };
    FormKey L() => KeyIn(0x2940u);
    // the challenge, during the talk (state 1 or 2): an Arrogant one looks down on a player they outrank and wants a name
    // off one who outranks them or shares their rank; a Brute just challenges. Each links the two replies: the fight
    // (always party against party, a lone challenger a party of one) or walking away. The brawl's reply (tBrawl) is kept,
    // linked from nothing, so no record after it moves
    var talking = new Condition[] { Challenging(), StateIs(CompareOperator.GreaterThanOrEqualTo, 1), StateIs(CompareOperator.LessThanOrEqualTo, 2) };
    var challenges = new[]
    {
        Info(tChallenge, "Arrogant", "challengeDown", L(), talking.Append(RankVsPlayer(CompareOperator.GreaterThan))),
        Info(tChallenge, "Arrogant", "challengeName", L(), talking.Append(RankVsPlayer(CompareOperator.LessThanOrEqualTo))),
        Info(tChallenge, "Brute", "challenge", L(), talking),
    };
    foreach (var c in challenges)
    {
        c.Conditions.Add(Registered());   // (the DLL challenges only a registered player)
        foreach (var t in new[] { tFight, tWalk }) c.LinkTo.Add(new FormLink<IDialogTopicGetter>(t.FormKey));
    }
    // the replies' answers. The Arrogant takes are recorded in every Brute voice too (the Arrogant voices hold the Brute's),
    // so where the Brute has no line of its own (accepting, the step outside) an Arrogant or Brute challenger says the
    // Arrogant one. The brawl: offered by a lone challenger, or an Arrogant party leader (ORed: lone OR Arrogant); the real
    // fight by a party's leader; in the Guild Hall (state 2) the answer to either is the step outside instead
    var eitherWho = new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.GreaterThanOrEqualTo, 2), Voices("Arrogant") };
    Condition Or(ConditionFloat c) { c.Flags |= Condition.Flag.OR; return c; }
    Condition[] Brawls(int state) => new Condition[] { Challenging(), Or(Challenging(CompareOperator.EqualTo, 0)), Temper(CompareOperator.EqualTo, 2), StateIs(CompareOperator.EqualTo, state) };
    Condition[] Fights(int state) => new Condition[] { Challenging(), StateIs(CompareOperator.EqualTo, state) };
    var replies = new[]
    {
        (Info(tBrawl, "Arrogant", "acceptBrawl", L(), Brawls(1), DialogResponses.Flag.Goodbye, 0, eitherWho), "Fragment_Brawl"),
        (Info(tBrawl, "Arrogant", "outside", L(), Brawls(2), DialogResponses.Flag.Goodbye, 0, eitherWho), "Fragment_Brawl"),
        (Info(tFight, "Arrogant", "acceptFight", L(), Fights(1), DialogResponses.Flag.Goodbye, 0, eitherWho), "Fragment_Fight"),
        (Info(tFight, "Arrogant", "outside", L(), Fights(2), DialogResponses.Flag.Goodbye, 0, eitherWho, "Fight"), "Fragment_Fight"),
        (Info(tWalk, "Arrogant", "jeer", L(), talking, DialogResponses.Flag.Goodbye), "Fragment_Walk"),
        (Info(tWalk, "Brute", "jeer", L(), talking, DialogResponses.Flag.Goodbye), "Fragment_Walk"),
    };
    foreach (var (info, frag) in replies) info.VirtualMachineAdapter = Reply(frag);
    // said at the end, once all are up: the challenger's side won, lost, or (the player's side won a brawl the player broke)
    // the draw; and when the player breaks the brawl. The Brute has no line for those two, and says nothing
    var mine = new Condition[] { Challenging() };
    Info(tWin, "Arrogant", "win", L(), mine);
    Info(tWin, "Brute", "win", L(), mine);
    Info(tLose, "Arrogant", "lose", L(), mine);
    Info(tLose, "Brute", "lose", L(), mine);
    Info(tCheat, "Arrogant", "cheat", L(), mine);
    Info(tDraw, "Arrogant", "draw", L(), mine);
    foreach (var t in new[] { tChallenge, tBrawl, tFight, tWalk, tWin, tLose, tCheat, tDraw }) mod.DialogTopics.Add(t);
    // the walk up: a copy of vanilla's bounty collector's force-greet, from arm's length (200, as Caralion's), while the
    // talk is due (state 1 or 2); then, at the end (5), they hold where they stand while the others get up
    var greet = (Package)Ed<IPackageGetter>("WEBountyCollectorForcegreet").Duplicate(kcGreet);
    greet.EditorID = "AGAdvChallengePkgForceGreet"; greet.Conditions.Clear(); greet.OwnerQuest.SetTo(cq.FormKey); greet.VirtualMachineAdapter = null;
    ((PackageDataLocation)greet.Data[0x4B]).Location.Radius = 200;
    greet.PreferredSpeed = Package.Speed.Walk;
    greet.Conditions.Add(StateIs(CompareOperator.GreaterThanOrEqualTo, 1)); greet.Conditions.Add(StateIs(CompareOperator.LessThanOrEqualTo, 2));
    var greetTopics = greet.Data.Values.OfType<PackageDataTopic>().FirstOrDefault() ?? throw new Exception("WEBountyCollectorForcegreet: no topic input");
    greetTopics.Topics.Clear();
    greetTopics.Topics.Add(new TopicReference { Reference = new FormLink<IDialogTopicGetter>(tChallenge.FormKey) });
    var hold = (Package)Ed<IPackageGetter>("dunMarkarthWizard_StayAtCurrentLocationAicantarScene").Duplicate(kcHold);
    hold.EditorID = "AGAdvChallengePkgHold"; hold.Conditions.Clear(); hold.OwnerQuest.SetTo(cq.FormKey); hold.VirtualMachineAdapter = null;
    hold.Conditions.Add(StateIs(CompareOperator.EqualTo, 5));
    mod.Packages.Add(greet); mod.Packages.Add(hold);
    aChallenger.PackageData.Add(greet.ToLink<IPackageGetter>());
    aChallenger.PackageData.Add(hold.ToLink<IPackageGetter>());
    Console.WriteLine($"adventurers' challenge: quest {cq.FormKey.ID:X}, factions {fightFaction.FormKey.ID:X} ({fightFaction.Flags}, {fightFaction.Relations.Count} relations) {whoFaction.FormKey.ID:X}, state {gState.FormKey.ID:X}, topics {tChallenge.FormKey.ID:X}-{tDraw.FormKey.ID:X}, packages {greet.FormKey.ID:X} {hold.FormKey.ID:X}");

    // Tag along (plans: "Tag along (not a follower)"): a road party led by a Friendly or Coin-minded adventurer, on its way
    // to a dungeon nearby, invites the player along; they lead to the dungeon's edge marker (WERoad06's walk), wait there,
    // then follow the player inside (the Companions' questgiver's Follow package, CR13QuestgiverFollowPlayer) until the
    // Boss is dead, say their piece and move on. The DLL (TagAlong.cpp) picks the dungeon, fills the aliases and moves the
    // state. Its own block, 0x2A00 (0xA200 merged), in a fixed order the DLL reads by ID: the quest, the party's faction
    // (rank 1 the leader, 0 the others; an ally of the player's, as vanilla's DA16ErandurFaction), the state global, the
    // dungeons never picked, the invitation's branch and topics, the branch of the lines said outside a talk (the door,
    // the parting), the end's branch and topic, then the packages. The lines in 0x2A40 (0xA240); the answers to the
    // invitation's accept in 0x2A80 (0xA280), built once adventurers_dialogue.json has them.
    // The state (AGAdvTagState): 0 none, 1 on their way (not met yet), 2 the invitation, 3 the walk with the player, 4
    // declined (on their way alone), 5 at the door waiting for the player, 6 inside (they follow the player), 7 the player
    // left before the Boss was dead (they go on without them), 8 the end (the force-greet), 9 parting (on to an inn), 10 the
    // end's line said in a talk (the player's farewell open; no force-greet).
    FormKey T() => KeyIn(0x2A00u);
    var (ktQuest, ktFaction, ktState, ktExclude) = (T(), T(), T(), T());
    var (ktInviteBranch, ktInvite, ktAccept, ktDecline) = (T(), T(), T(), T());
    var (ktSaid, ktDoor, ktParting, ktDoneBranch, ktDone) = (T(), T(), T(), T(), T());
    var (ktGreetInvite, ktGreetDone, ktTravelEdge, ktSandbox, ktFollowPlayer, ktTravelBoss, ktTravelOnward, ktFollowLeader) = (T(), T(), T(), T(), T(), T(), T(), T());
    // (2026-12-02) the change of mind's branch and topic, its global (1 while a declined party is still on the road), and the
    // job's journal quest ("<Leader>'s Job"), after the rest
    var (ktRejoinBranch, ktRejoin, ktMayRejoin, ktJob) = (T(), T(), T(), T());
    // (2026-12-02) what the leader says now and then on the way and inside (the DLL's Say, on its own timers)
    var (ktOnWay, ktInside) = (T(), T());
    // (2026-12-02) the player's choice to abandon the job: its branch and topic
    var (ktAbandonBranch, ktAbandon) = (T(), T());
    if (ktQuest.ID != idBase + 0x2A00u || ktParting.ID != idBase + 0x2A0Au || ktFollowLeader.ID != idBase + 0x2A14u || ktJob.ID != idBase + 0x2A18u || ktInside.ID != idBase + 0x2A1Au || ktAbandon.ID != idBase + 0x2A1Cu)
        throw new Exception("the tag-along's records moved: the DLL reads them by ID (TagAlong.cpp)");
    // aliases: 0 the leader, 1-3 the others, 4 the dungeon's edge marker, 5 its Boss, 6 where they go when they part (the
    // edge marker, then an inn), 7 the Boss's container. Filled and emptied by the DLL; no alias makes anyone Essential
    var tq = new Quest(ktQuest, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvTagQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 60, NextAliasID = 8 };
    QuestAlias TAlias(uint id, string name) => new() { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved };
    var aLeader = TAlias(0, "Leader");
    tq.Aliases.Add(aLeader);
    var aCrew = new[] { TAlias(1, "Crew1"), TAlias(2, "Crew2"), TAlias(3, "Crew3") };
    tq.Aliases.AddRange(aCrew);
    tq.Aliases.Add(TAlias(4, "EdgeMarker"));
    tq.Aliases.Add(TAlias(5, "Boss"));
    tq.Aliases.Add(TAlias(6, "Onward"));
    tq.Aliases.Add(TAlias(7, "BossContainer"));
    // 8 the dungeon (the DLL fills it as the party sets out): the choices name it, <Alias=Dungeon>
    // (Stores Text: an alias named in text, <Alias=...>, shows "[...]" without it, as vanilla's BQ01 Hold and Jarl have it)
    tq.Aliases.Add(new QuestAlias { ID = 8, Name = "Dungeon", Type = QuestAlias.TypeEnum.Location, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.StoresText });
    tq.NextAliasID = 9;
    mod.Quests.Add(tq);
    var tagFaction = new Faction(ktFaction, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvTagFaction", Name = "Adventurer tagging along", Flags = Faction.FactionFlag.HiddenFromPC };
    tagFaction.Relations.Add(new Relation { Target = new FormLink<IRelatableGetter>(Ed<IFactionGetter>("PlayerFaction").FormKey), Reaction = CombatReaction.Ally });
    mod.Factions.Add(tagFaction);
    var gTag = new GlobalShort(ktState, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvTagState", Data = 0 };
    mod.Globals.Add(gTag);
    // never picked: Broken Oar Grotto (its traps hold NPCs) and Shroud Hearth Barrow (its door loops followers)
    var exclude = new FormList(ktExclude, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvTagExclude" };
    // never picked (2026-12-02: every dungeon that cannot be cleared outside a vanilla quest; a survey of the game's
    // data, hall-private/plans/dungeon_survey_2026-12-02.md): quest-gated (Broken Oar Grotto, Shroud Hearth Barrow), quest-locked doors,
    // rubble or walls (Highpoint Tower's Boss Essential, Kolbjorn Barrow, Nchardak, Folgunthur, Dustman's Cairn, Ashfallow
    // Citadel), quest NPCs or keys (Frostmoon Crag, Redwater Den), Bosses only a quest brings (The Katariah, Dead Men's
    // Respite, Temple of Miraak, Ragnvald, Hob's Fall Cave), and two a party's clear would spoil a quest of (Geirmund's Hall,
    // Halldir's Cairn)
    foreach (var l in new[] { "BrokenOarGrottoLocation", "ShroudHearthBarrowLocation", "DLC2HighpointTowerLocation", "DLC2KolbjornBarrowLocation", "DLC2NchardakLocation", "FolgunthurLocation", "DustmansCairnLocation", "DLC2AshfallowLocation", "DLC2FrostmoonCragLocation", "DLC1RedwaterDenLocation", "KatariahLocation", "DeadMensRespiteLocation", "DLC2TempleOfMiraakLocation", "RagnvaldLocation", "HobsFallCaveLocation", "GeirmundsHallLocation", "HalldirsCairnLocation" }) exclude.Items.Add(Ed<ILocationGetter>(l).ToLink<ISkyrimMajorRecordGetter>());
    mod.FormLists.Add(exclude);
    ConditionFloat TagIs(int v, bool or = false) { var c = GlobalIs(gTag.FormKey, CompareOperator.EqualTo, v); if (or) c.Flags |= Condition.Flag.OR; return c; }
    Condition[] TagIn(params int[] vs) => vs.Select((v, i) => (Condition)TagIs(v, i < vs.Length - 1)).ToArray();
    ConditionFloat Leading() { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(tagFaction.FormKey); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    // the invitation: a blocking branch (its choices reached only by the invitation's Link To), as the challenge's
    var tiBranch = new DialogBranch(ktInviteBranch, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchTagInvite", Quest = tq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
    mod.DialogBranches.Add(tiBranch);
    DialogTopic TTopic(FormKey k, string ed, string? words, DialogBranch b) => new(k, SkyrimRelease.SkyrimSE)
    {
        EditorID = ed, Name = words, Priority = 50, Branch = b.ToNullableLink(), Quest = tq.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var tInvite = TTopic(ktInvite, "AGAdvTopicTagInvite", null, tiBranch);
    var tAccept = TTopic(ktAccept, "AGAdvTopicTagAccept", Line("Choices", "AGAdvTagAccept"), tiBranch);
    var tDecline = TTopic(ktDecline, "AGAdvTopicTagDecline", Line("Choices", "AGAdvTagDecline"), tiBranch);
    tiBranch.StartingTopic.SetTo(tInvite.FormKey);
    // what the leader says outside a talk (TagAlong.cpp, through ObjectReference.Say): a plain branch, as the challenge's
    var tsBranch = new DialogBranch(ktSaid, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchTagSaid", Quest = tq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = 0 };
    mod.DialogBranches.Add(tsBranch);
    var tDoor = TTopic(ktDoor, "AGAdvTopicTagDoor", null, tsBranch);
    var tParting = TTopic(ktParting, "AGAdvTopicTagParting", null, tsBranch);
    tsBranch.StartingTopic.SetTo(tDoor.FormKey);
    // the end: the leader's force-greet once the Boss is dead
    var tdBranch = new DialogBranch(ktDoneBranch, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchTagDone", Quest = tq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
    mod.DialogBranches.Add(tdBranch);
    var tDone = TTopic(ktDone, "AGAdvTopicTagDone", null, tdBranch);
    tdBranch.StartingTopic.SetTo(tDone.FormKey);
    // the fragments (AGAdvTagTIF, attached as well as named): the player's answer, and the end said, to the DLL
    DialogResponsesAdapter TagReply(string fragment) => new()
    {
        Scripts = { new ScriptEntry { Name = "AGAdvTagTIF" } },
        ScriptFragments = new ScriptFragments { FileName = "AGAdvTagTIF", OnEnd = new ScriptFragment { ScriptName = "AGAdvTagTIF", FragmentName = fragment } },
    };
    // the leader's lines: Friendly, Coin-minded, and the one Khajiit set (a Khajiit is Friendly or Coin-minded); only the
    // party's leader (the faction's rank 1) says them
    FormKey TL() => KeyIn(0x2A40u);
    var tagGroups = new[] { "Friendly", "FriendlyKhajiit", "Coin" };
    var inviting = new Condition[] { Leading(), TagIs(2) };
    var invites = new List<DialogResponses>();
    foreach (var g in tagGroups)
    {
        invites.Add(Info(tInvite, g, "invite1", TL(), inviting.Append(Registered()), DialogResponses.Flag.Random));
        invites.Add(Info(tInvite, g, "invite2", TL(), inviting.Append(Registered()), DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd));
    }
    foreach (var g in tagGroups)
        Info(tDecline, g, "decline", TL(), inviting, DialogResponses.Flag.Goodbye).VirtualMachineAdapter = TagReply("Fragment_Decline");
    foreach (var g in tagGroups) Info(tDoor, g, "door", TL(), new Condition[] { Leading() });
    var ending = new Condition[] { Leading(), TagIs(8) };
    foreach (var g in tagGroups)
    {
        // (2026-12-02) no Goodbye: a force-greet opening on a Goodbye line is said as a passing remark, with no talk window (the
        // author's test, twice; Willem's word and the invitation, which open on lines without it, open the window). The
        // player closes the talk, and they part then (TagAlong.cpp)
        Info(tDone, g, "done1", TL(), ending, DialogResponses.Flag.Random).VirtualMachineAdapter = TagReply("Fragment_Done");
        Info(tDone, g, "done2", TL(), ending, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd).VirtualMachineAdapter = TagReply("Fragment_Done");
    }
    foreach (var g in tagGroups) Info(tParting, g, "parting", TL(), new Condition[] { Leading() });
    // (2026-12-02) a change of mind: declined, the player may still catch the leader on the road and join after
    // all ("Changed my mind."), until they reach the dungeon's door (the DLL keeps AGAdvTagMayRejoin at 1 only while they
    // are on their way, declined). A top-level choice of the leader's, the answer a random pair; then the walk with them
    var gRejoin = new GlobalShort(ktMayRejoin, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvTagMayRejoin", Data = 0 };
    mod.Globals.Add(gRejoin);
    var trBranch = new DialogBranch(ktRejoinBranch, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchTagRejoin", Quest = tq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
    mod.DialogBranches.Add(trBranch);
    var tRejoin = TTopic(ktRejoin, "AGAdvTopicTagRejoin", Line("Choices", "AGAdvTagChangeMind"), trBranch);
    trBranch.StartingTopic.SetTo(tRejoin.FormKey);
    var rejoining = new Condition[] { Leading(), TagIs(4), GlobalIs(gRejoin.FormKey, CompareOperator.EqualTo, 1), Registered() };
    foreach (var g in tagGroups)
    {
        Info(tRejoin, g, "tagChangeMind1", TL(), rejoining, DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = TagReply("Fragment_Rejoin");
        Info(tRejoin, g, "tagChangeMind2", TL(), rejoining, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = TagReply("Fragment_Rejoin");
    }
    mod.DialogTopics.Add(tRejoin);
    // (2026-12-02) the leader now and then: on the way ("keep following, not there yet") and inside ("we follow,
    // keep moving"), said by the DLL (TagAlong.cpp's Chatter) outside a talk, out of combat; a random pair each. Built once
    // every leader group has both lines of a kind
    var tOnWay = TTopic(ktOnWay, "AGAdvTopicTagOnWay", null, tsBranch);
    var tInside = TTopic(ktInside, "AGAdvTopicTagInside", null, tsBranch);
    foreach (var (topic, kind, state) in new[] { (tOnWay, "onWay", 3), (tInside, "inside", 6) })
    {
        var missing = tagGroups.Where(g => !groups.GetProperty(g).TryGetProperty(kind + "1", out _) || !groups.GetProperty(g).TryGetProperty(kind + "2", out _)).ToList();
        if (missing.Count > 0) { Console.WriteLine($"WARNING tag along: no {kind}1/{kind}2 lines for {string.Join(", ", missing)}; the leader says nothing {kind}"); continue; }
        foreach (var g in tagGroups)
        {
            Info(topic, g, kind + "1", TL(), new Condition[] { Leading(), TagIs(state) }, DialogResponses.Flag.Random);
            Info(topic, g, kind + "2", TL(), new Condition[] { Leading(), TagIs(state) }, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd);
        }
    }
    mod.DialogTopics.Add(tOnWay);
    mod.DialogTopics.Add(tInside);
    // (2026-12-02) abandoning the job: a top-level choice of the leader's while the player walks with them (led or
    // leading), at the door or inside ("Change of plans. (Abandon job)"); the answer is the leader's own decline line (the same take, under
    // these records' names: _Abandon), and the job is failed (the DLL: the player left)
    if (groups.GetProperty("Choices").TryGetProperty("AGAdvTagAbandon", out var abandonWords))
    {
        var taBranch = new DialogBranch(ktAbandonBranch, SkyrimRelease.SkyrimSE)
            { EditorID = "AGAdvBranchTagAbandon", Quest = tq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
        mod.DialogBranches.Add(taBranch);
        var tAbandon = TTopic(ktAbandon, "AGAdvTopicTagAbandon", abandonWords.GetString(), taBranch);
        taBranch.StartingTopic.SetTo(tAbandon.FormKey);
        foreach (var g in tagGroups)
            Info(tAbandon, g, "decline", TL(), new Condition[] { Leading() }.Concat(TagIn(3, 5, 6, 11)).Append(Registered()), DialogResponses.Flag.Goodbye, 0, null, "Abandon")
                .VirtualMachineAdapter = TagReply("Fragment_Abandon");
        mod.DialogTopics.Add(tAbandon);
    }
    else Console.WriteLine("WARNING tag along: no AGAdvTagAbandon choice in adventurers_dialogue.json; the job cannot be abandoned by talk");
    // the job's journal quest ("<Leader>'s Job"): started by the DLL (AGAdvTag.JobStart) when the player joins,
    // stopped after it ends; the DLL sets its name from the leader's ($AG_TagJobName). Aliases 0 the leader, 1 the dungeon,
    // 2 its edge marker, 3 its Boss, 4 the name's marker. Stages 10 on the way, 20 at the door, 100 done (complete), 200 left (failed); objectives
    // 10 travel (the door), 20 clear (the Boss)
    var tagJournal = adv.GetProperty("journal");
    string JText(string k) => tagJournal.GetProperty(k).GetString()!;
    var job = new Quest(ktJob, SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGAdvTagJob", Name = JText("tagJobName").Replace("{0}", "<Alias=Leader>"), Priority = 60, Type = Quest.TypeEnum.SideQuest, NextAliasID = 5,
    };
    job.Aliases.Add(new QuestAlias { ID = 0, Name = "Leader", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved | QuestAlias.Flag.StoresText });
    job.Aliases.Add(new QuestAlias { ID = 1, Name = "Dungeon", Type = QuestAlias.TypeEnum.Location, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.StoresText });
    job.Aliases.Add(new QuestAlias { ID = 2, Name = "Door", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved });
    job.Aliases.Add(new QuestAlias { ID = 3, Name = "Boss", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved });
    // 4 a marker carrying the leader's name (its display name), so the DLL can name the quest again after a load once the
    // party has gone (the journal's own <Alias=Leader> is the leader, Stores Text)
    job.Aliases.Add(new QuestAlias { ID = 4, Name = "NameHolder", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved });
    foreach (var (st, key, flag) in new (ushort, string, QuestLogEntry.Flag)[] { (10, "tagJobJ10", 0), (20, "tagJobJ20", 0), (100, "tagJobJ100", QuestLogEntry.Flag.CompleteQuest),
                                                                              (200, "tagJobJ200", QuestLogEntry.Flag.FailQuest) })
        job.Stages.Add(new QuestStage { Index = st, LogEntries = { new QuestLogEntry { Flags = flag, Entry = JText(key) } } });
    job.Objectives.Add(new QuestObjective { Index = 10, DisplayText = JText("tagJobO10"), Targets = { new QuestObjectiveTarget { AliasID = 2 } } });
    job.Objectives.Add(new QuestObjective { Index = 20, DisplayText = JText("tagJobO20"), Targets = { new QuestObjectiveTarget { AliasID = 3 } } });
    mod.Quests.Add(job);
    // the answer to "Lead the way.": the approved lines have none yet, and the game drops a reply whose answer has no words;
    // so the accept is linked and answered only once every group has its "accept" line
    var acceptMissing = tagGroups.Where(g => !groups.GetProperty(g).TryGetProperty("accept", out _)).ToList();
    if (acceptMissing.Count == 0)
        foreach (var g in tagGroups)
            Info(tAccept, g, "accept", KeyIn(0x2A80u), inviting, DialogResponses.Flag.Goodbye).VirtualMachineAdapter = TagReply("Fragment_Accept");
    else
        Console.WriteLine($"WARNING tag along: no \"accept\" line for {string.Join(", ", acceptMissing)} in adventurers_dialogue.json; the invitation offers only the decline until they are approved");
    foreach (var i in invites)
    {
        if (acceptMissing.Count == 0) i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tAccept.FormKey));
        i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tDecline.FormKey));
    }
    foreach (var t in new[] { tInvite, tAccept, tDecline, tDoor, tParting, tDone }) mod.DialogTopics.Add(t);
    // the packages, on the aliases by the state. Every copy: our quest's, no script, any time of day, weapon away
    Package TagPkg(string src, FormKey k, string ed, IEnumerable<Condition> when)
    {
        var pk = (Package)Ed<IPackageGetter>(src).Duplicate(k);
        pk.EditorID = ed; pk.Conditions.Clear(); pk.OwnerQuest.SetTo(tq.FormKey); pk.VirtualMachineAdapter = null;
        pk.ScheduleHour = -1; pk.ScheduleMinute = -1; pk.ScheduleDurationInMinutes = 0; pk.ScheduleDayOfWeek = Package.DayOfWeek.Any;
        pk.Flags &= ~Package.Flag.WeaponDrawn;
        pk.Conditions.AddRange(when);
        mod.Packages.Add(pk);
        return pk;
    }
    // out of a fight, the leader and the player both (a force-greet in a dungeon waits for the last foe)
    Condition[] Calm()
    {
        var pcRef = new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14);
        var player = new IsInCombatConditionData { RunOnType = Condition.RunOnType.Reference }; player.Reference.SetTo(pcRef);
        return new Condition[] { new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = new IsInCombatConditionData() },
            new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = player } };
    }
    Package TagGreet(FormKey k, string ed, DialogTopic topic, int state, Package.Speed speed)
    {
        // the challenge's walk up: vanilla's bounty collector's force-greet, from arm's length (200)
        var pk = TagPkg("WEBountyCollectorForcegreet", k, ed, Calm().Prepend(TagIs(state)));
        ((PackageDataLocation)pk.Data[0x4B]).Location.Radius = 200;
        pk.PreferredSpeed = speed;
        var tps = pk.Data.Values.OfType<PackageDataTopic>().FirstOrDefault() ?? throw new Exception("WEBountyCollectorForcegreet: no topic input");
        tps.Topics.Clear();
        tps.Topics.Add(new TopicReference { Reference = new FormLink<IDialogTopicGetter>(topic.FormKey) });
        return pk;
    }
    LocationTargetRadius ToAlias(uint alias, uint radius) => new() { Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = (int)alias }, Radius = radius };
    // the invitation at a walk; the end at the template's run, as Nessa's talk at the end of Steady Hands (the same
    // force-greet, which opens on time there, 2026-12-03)
    var pGreetInvite = TagGreet(ktGreetInvite, "AGAdvTagPkgInvite", tInvite, 2, Package.Speed.Walk);
    var pGreetDone = TagGreet(ktGreetDone, "AGAdvTagPkgDone", tDone, 8, Package.Speed.Run);
    // WERoad06's walk: its Travel to the dungeon's edge marker (on their way, or declined); the walk with the player is the
    // escort below (AGAdvTagPkgEscort)
    var pTravelEdge = TagPkg("WERoad06Travel", ktTravelEdge, "AGAdvTagPkgTravelEdge", TagIn(1, 4));
    ((PackageDataLocation)pTravelEdge.Data[0]).Location = ToAlias(4, 32);
    // WERoad06's wait: its sandbox, about the edge marker (there before the player, there after a decline, waiting for him)
    var pSandbox = TagPkg("DefaultSandboxCurrentLocation1024", ktSandbox, "AGAdvTagPkgWait", TagIn(1, 4, 5));
    ((PackageDataLocation)pSandbox.Data[0]).Location = ToAlias(4, 1024);
    // inside: they follow the player, and stay with him while the leader talks. Nessa's follow in Steady Hands (the
    // Companions' CR14 questgiver's package at vanilla's follower distances, 128 and 256): with CR13's 300 and 500 the leader
    // trailed the player by 1,200 to 2,000 in Embershard (in a test, 2026-12-03)
    var pFollowPlayer = TagPkg("CR14QuestgiverFollowPlayer", ktFollowPlayer, "AGAdvTagPkgFollowPlayer", TagIn(6, 8, 10, 11));
    ((PackageDataFloat)pFollowPlayer.Data[1]).Data = 128; ((PackageDataFloat)pFollowPlayer.Data[2]).Data = 256;
    // the player left before the Boss was dead: they go on to the Boss without him
    var pTravelBoss = TagPkg("WERoad06Travel", ktTravelBoss, "AGAdvTagPkgTravelBoss", new[] { TagIs(7) });
    ((PackageDataLocation)pTravelBoss.Data[0]).Location = ToAlias(5, 256);
    // parting: out to the edge marker, then on to an inn (the DLL moves the Onward alias)
    var pTravelOnward = TagPkg("WERoad06Travel", ktTravelOnward, "AGAdvTagPkgTravelOnward", new[] { TagIs(9) });
    ((PackageDataLocation)pTravelOnward.Data[0]).Location = ToAlias(6, 256);
    // the others follow the leader (as the road's: MS11's guard following Jorleif)
    var pFollowLeader = TagPkg("MS11GuardFollowJorleif", ktFollowLeader, "AGAdvTagPkgFollowLeader", TagIn(1, 2, 3, 4, 7, 9));
    pFollowLeader.Data.Values.OfType<PackageDataTarget>().First().Target = new PackageTargetAlias { Alias = 0 };
    foreach (var p in new[] { pGreetInvite, pGreetDone, pTravelEdge, pSandbox, pFollowPlayer, pTravelBoss, pTravelOnward }) aLeader.PackageData.Add(p.ToLink<IPackageGetter>());
    foreach (var a in aCrew)
        foreach (var p in new[] { pFollowPlayer, pFollowLeader, pSandbox }) a.PackageData.Add(p.ToLink<IPackageGetter>());
    Console.WriteLine($"adventurers' tag along: quest {tq.FormKey.ID:X}, faction {tagFaction.FormKey.ID:X}, state {gTag.FormKey.ID:X}, never {exclude.FormKey.ID:X} ({exclude.Items.Count}), topics {tInvite.FormKey.ID:X}-{tDone.FormKey.ID:X}, packages {pGreetInvite.FormKey.ID:X}-{pFollowLeader.FormKey.ID:X}; accept {(acceptMissing.Count == 0 ? "answered" : "held")}");

    // Recruiting (plans: "Recruit (conditional)"): the player asks a lone random adventurer to join; the DLL (Recruit.cpp)
    // rolls once whether they would (by their Guild rank against the player's), and the answer is by temperament: a
    // Friendly one joins free, a Coin-minded one wants a fee first (the pay choice shows only with the gold), an Arrogant
    // one who wants to fight says "beat me first" (the challenge's lone brawl, Challenge.cpp; won, they join free), the
    // rest refuse, and a refusal is final. On joining, the DLL puts one of AG's own recruit records (below) where the
    // adventurer stands, with their level, name and temperament, and makes it a follower through vanilla's DialogueFollower.
    // Its own block, 0x2B00 (0xA300 merged), in a fixed order the DLL reads by ID: the quest, the roll's faction (rank 0
    // refuses, 1 agrees, 2 wants a fight first, 3 beaten and joining, 4 asked and answered: the ask shows no more), the
    // recruits' faction (on AG's recruit records), the fee and the place globals, the ask's branch and topic, the choices'
    // branch and its four topics (pay, not now, the brawl, walk away), the branch and topic of the line said after the
    // brawl, and the package of a dismissed recruit. Its lines in 0x2B40 (0xA340); the answers to the pay and "not now"
    // choices in 0x2B80 (0xA380), built once adventurers_dialogue.json has them. The recruit records from 0x3000 (0xA800).
    FormKey R() => KeyIn(0x2B00u);
    var (krQuest, krRoll, krRecruits, krFee, krPlace) = (R(), R(), R(), R(), R());
    var (krAskBranch, krAsk, krChoiceBranch, krPay, krNo, krBrawl, krWalk) = (R(), R(), R(), R(), R(), R(), R());
    var (krSaid, krBeaten, krHall) = (R(), R(), R());
    if (krQuest.ID != idBase + 0x2B00u || krPlace.ID != idBase + 0x2B04u || krBeaten.ID != idBase + 0x2B0Du || krHall.ID != idBase + 0x2B0Eu)
        throw new Exception("the recruiting's records moved: the DLL reads them by ID (Recruit.cpp)");
    var rq = new Quest(krQuest, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRecruitQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 50 };
    mod.Quests.Add(rq);
    var rollFaction = new Faction(krRoll, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRecruitFaction", Name = "Adventurer asked to join", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(rollFaction);
    // AG's recruits: friendly to the Guild's own faction (as the hall's visitors), so the hall they stay in between jobs
    // is no stranger's
    var recruitsFaction = new Faction(krRecruits, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRecruitsFaction", Name = "Adventurer recruits", Flags = Faction.FactionFlag.HiddenFromPC };
    recruitsFaction.Relations.Add(new Relation { Target = new FormLink<IRelatableGetter>(guildFaction.FormKey), Reaction = CombatReaction.Friend });
    mod.Factions.Add(recruitsFaction);
    // the fee of the one being talked to (the DLL sets it as the talk opens), shown in the pay choice as vanilla's hireling
    // price is ("<Global=HirelingGold>", HirelingQuest's Text Display Globals); the place: 0 no brawl here, 1 the wilds, 2
    // the Guild Hall (both step outside), set as the talk opens by the challenge's own rule
    var gFee = new GlobalShort(krFee, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRecruitFee", Data = 0 };
    var gPlace = new GlobalShort(krPlace, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRecruitPlace", Data = 0 };
    mod.Globals.Add(gFee); mod.Globals.Add(gPlace);
    rq.TextDisplayGlobals.Add(new FormLink<IGlobalGetter>(gFee.FormKey));
    ConditionFloat Asked(CompareOperator op, int v) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(rollFaction.FormKey); return new ConditionFloat { CompareOperator = op, ComparisonValue = v, Data = d }; }
    ConditionFloat NotIn(FormKey f) { var d = new GetInFactionConditionData(); d.Faction.Link.SetTo(f); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = d }; }
    // the player's follower place free, as vanilla's own recruit lines test it (PlayerFollowerCount 0; a follower framework
    // keeps it 0 while it has room): every answer that leads to joining waits for it, so nobody joins over a follower
    var followerCount = Ed<IGlobalGetter>("PlayerFollowerCount").FormKey;
    ConditionFloat SlotFree() => GlobalIs(followerCount, CompareOperator.EqualTo, 0);
    // who answers: a random adventurer of that group (Who), not one challenging the player or in a tag-along; or one of
    // AG's recruits (a Coin-minded one dismissed more than a day ago: a new hire, as vanilla's hirelings)
    Condition[] Lone(string g) => Who(g).Concat(new Condition[] { NotIn(whoFaction.FormKey), NotIn(tagFaction.FormKey), NotIn(wonOver.FormKey) }).ToArray();
    Condition[] Recruited(string g, int t) => new Condition[] { InFaction(recruitsFaction.FormKey), Temper(CompareOperator.EqualTo, t), Voices(g) };
    var raBranch = new DialogBranch(krAskBranch, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchRecruitAsk", Quest = rq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
    var rcBranch = new DialogBranch(krChoiceBranch, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchRecruitChoice", Quest = rq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = 0 };
    var rsBranch = new DialogBranch(krSaid, SkyrimRelease.SkyrimSE)
        { EditorID = "AGAdvBranchRecruitSaid", Quest = rq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = 0 };
    mod.DialogBranches.Add(raBranch); mod.DialogBranches.Add(rcBranch); mod.DialogBranches.Add(rsBranch);
    DialogTopic RTopic(FormKey k, string ed, string? words, DialogBranch b) => new(k, SkyrimRelease.SkyrimSE)
    {
        EditorID = ed, Name = words, Priority = 50, Branch = b.ToNullableLink(), Quest = rq.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var payWords = Line("Choices", "AGAdvRecruitPay");
    if (!payWords.Contains("<fee>")) throw new Exception("AGAdvRecruitPay has no <fee> for the fee to be shown in");
    var tAsk = RTopic(krAsk, "AGAdvTopicRecruitAsk", Line("Choices", "AGAdvRecruitAsk"), raBranch);
    var tPay = RTopic(krPay, "AGAdvTopicRecruitPay", payWords.Replace("<fee>", "<Global=AGAdvRecruitFee>"), rcBranch);
    var tNo = RTopic(krNo, "AGAdvTopicRecruitNo", Line("Choices", "AGAdvRecruitNo"), rcBranch);
    var tRBrawl = RTopic(krBrawl, "AGAdvTopicRecruitBrawl", Line("Choices", "AGAdvFight"), rcBranch);
    var tRWalk = RTopic(krWalk, "AGAdvTopicRecruitWalk", Line("Choices", "AGAdvWalk"), rcBranch);
    var tBeaten = RTopic(krBeaten, "AGAdvTopicRecruitBeaten", null, rsBranch);
    raBranch.StartingTopic.SetTo(tAsk.FormKey); rcBranch.StartingTopic.SetTo(tPay.FormKey); rsBranch.StartingTopic.SetTo(tBeaten.FormKey);
    // the fragments (AGAdvRecruitTIF, attached as well as named): the answer said, to the DLL
    DialogResponsesAdapter RecruitReply(string fragment) => new()
    {
        Scripts = { new ScriptEntry { Name = "AGAdvRecruitTIF" } },
        ScriptFragments = new ScriptFragments { FileName = "AGAdvRecruitTIF", OnEnd = new ScriptFragment { ScriptName = "AGAdvRecruitTIF", FragmentName = fragment } },
    };
    FormKey RL() => KeyIn(0x2B40u);
    // the answers to "Want to join me?": yes (free), the fee, "beat me first", and the refusals; each only to the roll's own
    // rank, so a refusal is final (the DLL sets rank 4 once it is said and the ask shows no more)
    Info(tAsk, "Friendly", "joinYes", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 1), SlotFree() }, DialogResponses.Flag.Goodbye, 0, Lone("Friendly"))
        .VirtualMachineAdapter = RecruitReply("Fragment_Join");
    Info(tAsk, "FriendlyKhajiit", "joinYes", RL(), new Condition[] { Temper(CompareOperator.EqualTo, 0), Asked(CompareOperator.EqualTo, 1), SlotFree() }, DialogResponses.Flag.Goodbye,
        0, Lone("FriendlyKhajiit")).VirtualMachineAdapter = RecruitReply("Fragment_Join");
    var fees = new List<DialogResponses>
    {
        Info(tAsk, "Coin", "joinFee", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 1), SlotFree() }, 0, 0, Lone("Coin")),
        Info(tAsk, "FriendlyKhajiit", "joinFee", RL(), new Condition[] { Temper(CompareOperator.EqualTo, 1), Asked(CompareOperator.EqualTo, 1), SlotFree() }, 0, 0, Lone("FriendlyKhajiit")),
        Info(tAsk, "Coin", "joinFee", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 1), SlotFree() }, 0, 0, Recruited("Coin", 1), "Rehire"),
        Info(tAsk, "FriendlyKhajiit", "joinFee", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 1), SlotFree() }, 0, 0, Recruited("FriendlyKhajiit", 1), "Rehire"),
    };
    var beatMe = Info(tAsk, "Arrogant", "joinBeatMe", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 2), SlotFree() }, 0, 0, Lone("Arrogant"));
    foreach (var g in new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant" })
    {
        var no = new Condition[] { Asked(CompareOperator.EqualTo, 0) };
        Info(tAsk, g, "joinNo1", RL(), no, DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye, 0, Lone(g)).VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
        Info(tAsk, g, "joinNo2", RL(), no, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye, 0, Lone(g)).VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
    }
    // a random party's member (the roll's rank 5, Recruit.cpp; a Brute's answers below) is asked too and refuses, staying with their
    // party: a refusal as final as the others. In the party block (0x2D40, after the greetings)
    foreach (var g in new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant" })
    {
        var inP = new Condition[] { Asked(CompareOperator.EqualTo, 5) };
        Info(tAsk, g, "joinParty1", PB(), inP, DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye, 0, Lone(g)).VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
        Info(tAsk, g, "joinParty2", PB(), inP, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye, 0, Lone(g)).VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
    }
    // a party's leader (rank 6, a random party's or a named party's) always refuses: it is their own party. After the
    // members' refusals in the party block
    foreach (var g in new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant" })
    {
        var lead = new Condition[] { Asked(CompareOperator.EqualTo, 6) };
        Info(tAsk, g, "joinLead1", PB(), lead, DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye, 0, Lone(g)).VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
        Info(tAsk, g, "joinLead2", PB(), lead, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye, 0, Lone(g)).VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
    }
    // a party's member who would leave their party for the player (rank 7, Recruit.cpp: half a lone one's odds, never an
    // Arrogant one): a Friendly one joins free, a Coin-minded one wants a fee first (the DLL doubles it), with the same pay
    // and "not now" choices as a lone one's fee
    Info(tAsk, "Friendly", "joinPartyYes", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 7), SlotFree() }, DialogResponses.Flag.Goodbye, 0, Lone("Friendly"))
        .VirtualMachineAdapter = RecruitReply("Fragment_Join");
    Info(tAsk, "FriendlyKhajiit", "joinPartyYes", PB(), new Condition[] { Temper(CompareOperator.EqualTo, 0), Asked(CompareOperator.EqualTo, 7), SlotFree() }, DialogResponses.Flag.Goodbye,
        0, Lone("FriendlyKhajiit")).VirtualMachineAdapter = RecruitReply("Fragment_Join");
    fees.Add(Info(tAsk, "Coin", "joinPartyFee", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 7), SlotFree() }, 0, 0, Lone("Coin")));
    fees.Add(Info(tAsk, "FriendlyKhajiit", "joinPartyFee", PB(), new Condition[] { Temper(CompareOperator.EqualTo, 1), Asked(CompareOperator.EqualTo, 7), SlotFree() }, 0, 0,
        Lone("FriendlyKhajiit")));
    // a Brute the player's side beat in a challenge (any but a party's leader; Recruit.cpp's BruteBeaten, rolled once at a party
    // member's odds): rank 8 joins free, rank 9 refuses, final. The last of the party block
    Info(tAsk, "Brute", "joinBeatenYes", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 8), SlotFree() }, DialogResponses.Flag.Goodbye, 0, Lone("Brute"))
        .VirtualMachineAdapter = RecruitReply("Fragment_Join");
    Info(tAsk, "Brute", "joinBeatenNo", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 9) }, DialogResponses.Flag.Goodbye, 0, Lone("Brute"))
        .VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
    // "beat me first": the challenge's fight, offered where it may happen (the place global 1 the wilds, 2 the Guild Hall,
    // where the answer is the step outside) and while no challenge is under way; walking away gets the jeer. The same
    // Arrogant takes as the challenge's, under these records' own names (tRBrawl keeps its name: its ID never moves)
    var beatMeWho = Lone("Arrogant");
    ConditionFloat PlaceIs(int v) => GlobalIs(gPlace.FormKey, CompareOperator.EqualTo, v);
    Info(tRBrawl, "Arrogant", "acceptFight", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 2), PlaceIs(1), StateIs(CompareOperator.EqualTo, 0), SlotFree() }, DialogResponses.Flag.Goodbye, 0, beatMeWho, "Recruit")
        .VirtualMachineAdapter = RecruitReply("Fragment_Brawl");
    Info(tRBrawl, "Arrogant", "outside", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 2), PlaceIs(2), StateIs(CompareOperator.EqualTo, 0), SlotFree() }, DialogResponses.Flag.Goodbye, 0, beatMeWho, "Recruit")
        .VirtualMachineAdapter = RecruitReply("Fragment_Brawl");
    Info(tRWalk, "Arrogant", "jeer", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 2) }, DialogResponses.Flag.Goodbye, 0, beatMeWho, "Recruit")
        .VirtualMachineAdapter = RecruitReply("Fragment_Walk");
    beatMe.LinkTo.Add(new FormLink<IDialogTopicGetter>(tRBrawl.FormKey));
    beatMe.LinkTo.Add(new FormLink<IDialogTopicGetter>(tRWalk.FormKey));
    // a lone fight-minded Brute not yet beaten (the roll's rank 2, Recruit.cpp: the challenge's own roll) answers "Want to
    // join me?" with the challenge: its own line and the same two replies, the fight (won, the beaten Brute's roll, Recruit.cpp's
    // BruteBeaten) or walking away (the jeer; the ask stays open). Accepting is the Arrogant take, as in the challenge (the
    // Arrogant voices hold the Brute's). After the beaten Brute's answers in the party block
    var bruteMe = Info(tAsk, "Brute", "challenge", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 2), SlotFree() }, 0, 0, Lone("Brute"), "Recruit");
    Info(tRBrawl, "Arrogant", "acceptFight", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 2), PlaceIs(1), StateIs(CompareOperator.EqualTo, 0), SlotFree() }, DialogResponses.Flag.Goodbye, 0, Lone("Brute"), "RecruitBrute")
        .VirtualMachineAdapter = RecruitReply("Fragment_Brawl");
    Info(tRBrawl, "Arrogant", "outside", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 2), PlaceIs(2), StateIs(CompareOperator.EqualTo, 0), SlotFree() }, DialogResponses.Flag.Goodbye, 0, Lone("Brute"), "RecruitBrute")
        .VirtualMachineAdapter = RecruitReply("Fragment_Brawl");
    Info(tRWalk, "Brute", "jeer", PB(), new Condition[] { Asked(CompareOperator.EqualTo, 2) }, DialogResponses.Flag.Goodbye, 0, Lone("Brute"), "Recruit")
        .VirtualMachineAdapter = RecruitReply("Fragment_Walk");
    bruteMe.LinkTo.Add(new FormLink<IDialogTopicGetter>(tRBrawl.FormKey));
    bruteMe.LinkTo.Add(new FormLink<IDialogTopicGetter>(tRWalk.FormKey));
    // a Brute's refusals (Recruit.cpp: rank 5 a party's member, 6 its leader, 0 a lone one who does not want the fight): the
    // Arrogant takes, recorded in every Brute voice, each set a random one of its own. After the challenge's answers in the
    // party block
    foreach (var (rank, slots) in new[] { (5, new[] { "joinParty1", "joinParty2", "joinParty3", "joinParty4" }), (6, new[] { "joinLead1", "joinLead2", "joinLead3" }),
        (0, new[] { "joinNo1", "joinNo2", "joinNo3" }) })
        for (var s = 0; s < slots.Length; s++)
            Info(tAsk, "Arrogant", slots[s], PB(), new Condition[] { Asked(CompareOperator.EqualTo, rank), Registered() },
                DialogResponses.Flag.Random | (s == slots.Length - 1 ? DialogResponses.Flag.RandomEnd : 0) | DialogResponses.Flag.Goodbye, 0, Lone("Brute"), "Brute")
                .VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
    // won: the line said after the fight (Recruit.cpp, through ObjectReference.Say), then they join
    Info(tBeaten, "Arrogant", "joinBeaten", RL(), new Condition[] { Asked(CompareOperator.EqualTo, 3) });
    // the answers to "Here's your fee." and "Not right now.": the approved lines have none yet, and the game drops a reply
    // whose answer has no words; so each choice is linked and answered only once every group that asks a fee has its line
    // (joinPaid, said only while the player carries the fee; joinNotNow)
    var feeGroups = new[] { "Coin", "FriendlyKhajiit" };
    var paidMissing = feeGroups.Where(g => !groups.GetProperty(g).TryGetProperty("joinPaid", out _)).ToList();
    var notNowMissing = feeGroups.Where(g => !groups.GetProperty(g).TryGetProperty("joinNotNow", out _)).ToList();
    void Answers(DialogTopic t, string slot, string fragment, Condition[] extra)
    {
        foreach (var g in feeGroups)
        {
            Info(t, g, slot, KeyIn(0x2B80u), extra.Concat(new Condition[] { Temper(CompareOperator.EqualTo, 1), Or(Asked(CompareOperator.EqualTo, 1)), Asked(CompareOperator.EqualTo, 7) }),
                DialogResponses.Flag.Goodbye, 0, Lone(g))
                .VirtualMachineAdapter = RecruitReply(fragment);
            Info(t, g, slot, KeyIn(0x2B80u), extra.Append(Asked(CompareOperator.EqualTo, 1)), DialogResponses.Flag.Goodbye, 0, Recruited(g, 1), "Rehire")
                .VirtualMachineAdapter = RecruitReply(fragment);
        }
    }
    if (paidMissing.Count == 0) Answers(tPay, "joinPaid", "Fragment_Pay", new[] { Gold(gFee.FormKey, true), SlotFree() });
    else Console.WriteLine($"WARNING recruiting: no \"joinPaid\" line (the answer to \"{payWords}\") for {string.Join(", ", paidMissing)} in adventurers_dialogue.json; the fee is asked with no way to pay until they are approved");
    if (notNowMissing.Count == 0) Answers(tNo, "joinNotNow", "Fragment_NotNow", Array.Empty<Condition>());
    else Console.WriteLine($"WARNING recruiting: no \"joinNotNow\" line (the answer to \"{Line("Choices", "AGAdvRecruitNo")}\") for {string.Join(", ", notNowMissing)} in adventurers_dialogue.json; held until they are approved");
    foreach (var f in fees)
    {
        if (paidMissing.Count == 0) f.LinkTo.Add(new FormLink<IDialogTopicGetter>(tPay.FormKey));
        if (notNowMissing.Count == 0) f.LinkTo.Add(new FormLink<IDialogTopicGetter>(tNo.FormKey));
    }
    foreach (var t in new[] { tAsk, tPay, tNo, tRBrawl, tRWalk, tBeaten }) mod.DialogTopics.Add(t);
    // recruiting needs a registered player: "Want to join me?" shows for no one else
    foreach (var i in tAsk.Responses) i.Conditions.Add(Registered());
    // a dismissed recruit (no longer the player's teammate) goes to the Guild Hall and stays about its tavern as a regular
    // between jobs: the hall visitors' own tavern package, on every recruit's alias
    var hallPkg = (Package)(mod.Packages.FirstOrDefault(p => p.EditorID == "AGHallVisitorPkgTavern") ?? throw new Exception("no AGHallVisitorPkgTavern for the recruits' hall package")).Duplicate(krHall);
    hallPkg.EditorID = "AGAdvRecruitPkgHall"; hallPkg.Conditions.Clear(); hallPkg.OwnerQuest.SetTo(rq.FormKey); hallPkg.VirtualMachineAdapter = null;
    hallPkg.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = new GetPlayerTeammateConditionData() });
    mod.Packages.Add(hallPkg);
    // a recruit's answer to "It's time for us to part ways." (vanilla's DialogueFollower dismissal topic), in place of vanilla's
    // "I'm heading home if you need me.": they wait at the Guild Hall a week, then leave for good (Recruit.cpp, kStayDays).
    // Their voices are vanilla's, so vanilla's own answers match them and the choice is vanilla's: these INFOs go into that
    // topic (an override holding only them, no vanilla INFO copied), first in it, each group a random pair. Each takes the
    // conditions and flags of vanilla's answer for the Neutral follower voices, its voice test swapped for the recruit's,
    // and dismisses as vanilla's does (AGHallFollowerTIF.Fragment_Dismiss, through vanilla's follower quest). Block 0x2DC0
    // (0xA5C0 merged); built once every group has both lines
    var dismissGroups = new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant", "Brute" };
    var dismissMissing = dismissGroups.Where(g => !groups.GetProperty(g).TryGetProperty("dismiss1", out _) || !groups.GetProperty(g).TryGetProperty("dismiss2", out _)).ToList();
    if (dismissMissing.Count == 0)
    {
        var skyrimEsm = ModKey.FromFileName("Skyrim.esm");
        var dTopicKey = new FormKey(skyrimEsm, 0x05C80C);
        var neutralList = new FormKey(skyrimEsm, 0x0D23AC);   // VoicesFollowerNeutral
        var vKeys = vanilla[0].DialogTopics.First(x => x.FormKey == dTopicKey).Responses
            .Where(r => r.Conditions.Any(c => c.Data is GetIsVoiceTypeConditionData v && v.VoiceTypeOrList.Link.FormKey == neutralList)).Select(r => r.FormKey).ToList();
        if (vKeys.Count != 1) throw new Exception($"recruits' dismissal: {vKeys.Count} vanilla answers for the Neutral follower voices in the dismissal topic, expected one");
        var vInfo = cache.Resolve<IDialogResponsesGetter>(vKeys[0]);   // the winning version
        var vConds = vInfo.Conditions.ToList();
        for (var k = 0; k < vConds.Count; k++)
            if (vConds[k].Data is GetIsVoiceTypeConditionData && (vConds[k].Flags.HasFlag(Condition.Flag.OR) || (k > 0 && vConds[k - 1].Flags.HasFlag(Condition.Flag.OR))))
                throw new Exception("recruits' dismissal: vanilla's answer tests a voice inside an OR group");
        var vFrag = vInfo.VirtualMachineAdapter?.ScriptFragments ?? throw new Exception("recruits' dismissal: vanilla's answer has no fragment");
        var dTopic = (DialogTopic)cache.ResolveContext<IDialogTopic, IDialogTopicGetter>(dTopicKey).GetOrAddAsOverride(mod);
        dTopic.Responses.Clear();
        var dismissedFaction = Ed<IFactionGetter>("DismissedFollowerFaction").FormKey;
        var tempers = new Dictionary<string, int> { ["Friendly"] = 0, ["Coin"] = 1, ["Arrogant"] = 2, ["Brute"] = 3 };
        foreach (var g in dismissGroups)
            for (var i = 1; i <= 2; i++)
            {
                var slot = $"dismiss{i}";
                var text = Line(g, slot);
                var flags = ((vInfo.Flags?.Flags ?? 0) & ~(DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd)) | DialogResponses.Flag.Random | (i == 2 ? DialogResponses.Flag.RandomEnd : 0);
                var info = new DialogResponses(KeyIn(0x2DC0u), SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvInfo_{g}_{slot}", Flags = new DialogResponseFlags { Flags = flags, ResetHours = 0 } };
                info.Responses.Add(new DialogResponse { Text = text, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
                info.Conditions.AddRange(g == "FriendlyKhajiit"
                    ? new Condition[] { InFaction(recruitsFaction.FormKey), Temper(CompareOperator.GreaterThanOrEqualTo, 0), Temper(CompareOperator.LessThanOrEqualTo, 1), Voices(g) }
                    : Recruited(g, tempers[g]));
                foreach (var c in vConds) if (c.Data is not GetIsVoiceTypeConditionData) info.Conditions.Add(c.DeepCopy());
                var piece = new ScriptFragment { ScriptName = "AGHallFollowerTIF", FragmentName = "Fragment_Dismiss" };
                var sf = new ScriptFragments { FileName = "AGHallFollowerTIF" };
                if (vFrag.OnEnd != null) sf.OnEnd = piece; else sf.OnBegin = piece;
                info.VirtualMachineAdapter = new DialogResponsesAdapter
                {
                    Scripts = { new ScriptEntry { Name = "AGHallFollowerTIF", Properties = {
                        new ScriptObjectProperty { Name = "pDialogueFollower", Object = new FormLink<ISkyrimMajorRecordGetter>(new FormKey(skyrimEsm, 0x0750BA)), Flags = ScriptProperty.Flag.Edited },
                        new ScriptObjectProperty { Name = "DismissedFollowerFaction", Object = new FormLink<ISkyrimMajorRecordGetter>(dismissedFaction), Flags = ScriptProperty.Flag.Edited } } } },
                    ScriptFragments = sf,
                };
                if (dTopic.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(dTopic.Responses[^1].FormKey);
                dTopic.Responses.Add(info);
                advLines.Add(($"{g}:{slot}", g, info.FormKey.ID, text, dTopic.EditorID!, cache.Resolve<IQuestGetter>(dTopic.Quest.FormKey).EditorID!));
            }
        Console.WriteLine($"recruits' dismissal: {dTopic.Responses.Count} answers in {dTopic.EditorID} (vanilla's {vInfo.FormKey.ID:X6} for the rest)");
    }
    else Console.WriteLine($"WARNING recruiting: no dismissal lines (dismiss1, dismiss2) for {string.Join(", ", dismissMissing)} in adventurers_dialogue.json; recruits answer with vanilla's until they are approved");
    // AG's recruit records: four unique NPCs per vanilla adventurer kind (LvlWEAdventurer's leaves), each templated on its
    // kind for looks and voice (Traits), gear (Inventory), spells, attacks, AI and keywords, so the recruit looks and
    // fights as the adventurer did; a plain NPC record (no leveled list, so no temporary base): its own name, a fixed level
    // the DLL sets, the kind's class (auto-calculated stats), and the follower factions (PotentialFollowerFaction, so vanilla's
    // follower dialogue and follower frameworks take them). Unique and Protected, as vanilla's hirelings. In the kinds'
    // FormID order from 0x3000, appended, so no record moves; the quest's alias i holds record i. Copies 1 and 2 of every
    // kind first, then (2026-12-01) copies 3 and 4 of every kind after them, so the first 86 keep their IDs and aliases
    var kinds = new List<INpcGetter>();
    void Leaves(FormKey k)
    {
        if (cache.TryResolve<ILeveledNpcGetter>(k, out var l)) { foreach (var e in l.Entries ?? new List<ILeveledNpcEntryGetter>()) if (e.Data != null) Leaves(e.Data.Reference.FormKey); }
        else if (cache.TryResolve<INpcGetter>(k, out var n) && kinds.All(x => x.FormKey != n.FormKey)) kinds.Add(n);
    }
    Leaves(Ed<INpcGetter>("LvlWEAdventurer").Template.FormKey);
    kinds.Sort((a, b) => a.FormKey.ID.CompareTo(b.FormKey.ID));
    INpcGetter Effective(INpcGetter n, NpcConfiguration.TemplateFlag flag)
    {
        for (var i = 0; i < 8 && n.Configuration.TemplateFlags.HasFlag(flag) && cache.TryResolve<INpcGetter>(n.Template.FormKey, out var t); i++) n = t;
        return n;
    }
    var potential = Ed<IFactionGetter>("PotentialFollowerFaction").FormKey;
    var current = Ed<IFactionGetter>("CurrentFollowerFaction").FormKey;
    var recruitNpcs = new List<Npc>();
    foreach (var (lo, hi) in new[] { (1, 2), (3, 4) })
    foreach (var kind in kinds)
        for (var n = lo; n <= hi; n++)
        {
            var r = kind.Duplicate(KeyRun(0x3000u, 0x780u));   // (to 0x377F: 0x3780 is the rescued's answers, 0x37C0 the class idles' guard block)
            r.EditorID = $"AGAdvRecruit{(kind.EditorID ?? $"{kind.FormKey.ID:X6}").Replace("WEAdventurer", "")}{n}";
            r.Name = "Adventurer";
            r.Template.SetTo(kind.FormKey);
            r.Configuration.TemplateFlags = NpcConfiguration.TemplateFlag.Traits | NpcConfiguration.TemplateFlag.Inventory | NpcConfiguration.TemplateFlag.SpellList |
                NpcConfiguration.TemplateFlag.AttackData | NpcConfiguration.TemplateFlag.AIData | NpcConfiguration.TemplateFlag.DefPackList |
                NpcConfiguration.TemplateFlag.Keywords | NpcConfiguration.TemplateFlag.ModelAnimation;
            r.Configuration.Flags = (kind.Configuration.Flags & NpcConfiguration.Flag.Female) | NpcConfiguration.Flag.Unique | NpcConfiguration.Flag.Protected | NpcConfiguration.Flag.AutoCalcStats;
            r.Configuration.Level = new NpcLevel { Level = 1 };
            r.Class.SetTo(Effective(kind, NpcConfiguration.TemplateFlag.Stats).Class.FormKey);
            r.Factions.Clear();
            Join(r, potential);
            Join(r, current, -1);
            Join(r, recruitsFaction.FormKey);
            r.Packages.Clear(); r.VirtualMachineAdapter = null; r.CrimeFaction.Clear();
            r.Items = null; r.ActorEffect = null; r.Keywords = null;
            mod.Npcs.Add(r);
            recruitNpcs.Add(r);
        }
    for (var i = 0; i < recruitNpcs.Count; i++)
    {
        var a = new QuestAlias { ID = (uint)i, Name = $"Recruit{i:00}", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved };
        a.PackageData.Add(hallPkg.ToLink<IPackageGetter>());
        rq.Aliases.Add(a);
    }
    rq.NextAliasID = (uint)recruitNpcs.Count;
    // (2026-12-04: a recruit came out in other clothes) the recruit record's gear is its kind's (Inventory above),
    // rolled again for the reference put in the adventurer's place; the DLL (Recruit.cpp, KeepGear) gives the recruit this bare
    // outfit (as Papyrus SetOutfit: kept in the save) and the adventurer's own gear, worn as they wore it. In the recruiting
    // block, after its last
    var bareOutfit = new Outfit(R(), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRecruitOutfitBare" };
    if (bareOutfit.FormKey.ID != idBase + 0x2B0Fu) throw new Exception("the recruits' bare outfit moved: the DLL reads it by ID (Recruit.cpp)");
    mod.Outfits.Add(bareOutfit);
    Console.WriteLine($"adventurers' recruiting: quest {rq.FormKey.ID:X} ({rq.Aliases.Count} aliases), factions {rollFaction.FormKey.ID:X} {recruitsFaction.FormKey.ID:X}, globals {gFee.FormKey.ID:X} {gPlace.FormKey.ID:X}, topics {tAsk.FormKey.ID:X}-{tBeaten.FormKey.ID:X}, package {hallPkg.FormKey.ID:X}; {recruitNpcs.Count} recruit records for {kinds.Count} kinds, {recruitNpcs[0].FormKey.ID:X}-{recruitNpcs[^1].FormKey.ID:X}; pay {(paidMissing.Count == 0 ? "answered" : "held")}, not now {(notNowMissing.Count == 0 ? "answered" : "held")}");

    // A party in trouble (plans: "4. Other ideas", "A party in trouble"): of the road's groups the DLL (Rescue.cpp, from
    // Roads.cpp) puts some in trouble: the group and its attackers placed ahead out of sight, facing each other, both
    // unaggressive (vanilla's WEScript.pacifyAlias) until the player comes within hearing; then the fight (aggression up and
    // StartCombat, WEScript.makeAliasAggressiveAndAttackPlayer) and one of them calls for help. The player helped and they
    // won: a survivor comes up (a force-greet) and thanks the player as the DLL hands over the gift; a lone adventurer
    // rescued or a sole survivor, never a Brute, may be asked "Why don't you join me?" and joins free (Recruit.cpp). Then
    // the survivors walk on to an inn. The two sides' factions are copies of vanilla's WEEnemiesFactionA and B (its world
    // encounters' two sides, each the other's enemy); the attackers are the actors vanilla's world encounters create, by
    // kind. Its own block, 0x2C00 (0xA400 merged), in a fixed order the DLL reads by ID: the quest, the adventurers'
    // faction (rank 0 one of them, 1 the one who thanks, 2 the one who thanks and may be asked to join), the attackers'
    // faction, the state global, the branch and topic said outside a talk (the call), the thanks' branch and topic, the
    // ask's branch and topic, the five packages, then the attackers' lists: outlaws, the Reach's outlaws, undead and
    // vampires, mages and witches, the holds, each hold's beasts (a list of lists in the holds' order), and the holds'
    // own lists. Its lines in 0x2C40 (0xA440).
    // The state (AGAdvRescueState): 0 none, 1 the standoff, 2 the fight, 3 the thanks (the force-greet), 4 on to an inn,
    // 5 there (or, with no inn, about where they are).
    FormKey SR() => KeyIn(0x2C00u);
    var (ksQuest, ksFaction, ksFoes, ksState) = (SR(), SR(), SR(), SR());
    var (ksSaid, ksCall, ksThanksBranch, ksThanks, ksAskBranch, ksAsk) = (SR(), SR(), SR(), SR(), SR(), SR());
    var (ksHold, ksGreet, ksOnward, ksFollow, ksStay) = (SR(), SR(), SR(), SR(), SR());
    var (ksOutlaws, ksOutlawsReach, ksUndead, ksMages, ksHolds, ksBeasts) = (SR(), SR(), SR(), SR(), SR(), SR());
    if (ksQuest.ID != idBase + 0x2C00u || ksCall.ID != idBase + 0x2C05u || ksOutlaws.ID != idBase + 0x2C0Fu || ksBeasts.ID != idBase + 0x2C14u)
        throw new Exception("the rescue's records moved: the DLL reads them by ID (Rescue.cpp)");
    // aliases: 0 the leader (after the fight, the one who thanks), 1-3 the others, 4-9 and 11-14 the attackers, 10 where
    // they walk on to. Filled and emptied by the DLL (the attackers by AGAdvRescue.PlaceFoe); no alias makes anyone Essential
    var sq = new Quest(ksQuest, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRescueQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 60, NextAliasID = 15 };
    QuestAlias SAlias(uint id, string name) => new() { ID = id, Name = name, Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved };
    var sAdv = new[] { SAlias(0, "Leader"), SAlias(1, "Adventurer1"), SAlias(2, "Adventurer2"), SAlias(3, "Adventurer3") };
    // (attackers 7-10, for the strength budget's at most ten, appended after "Onward" as aliases 11-14: no alias ID moves)
    var sFoes = Enumerable.Range(1, 10).Select(i => SAlias((uint)(i <= 6 ? 3 + i : 4 + i), $"Foe{i}")).ToArray();
    sq.Aliases.AddRange(sAdv); sq.Aliases.AddRange(sFoes.Take(6)); sq.Aliases.Add(SAlias(10, "Onward")); sq.Aliases.AddRange(sFoes.Skip(6));
    mod.Quests.Add(sq);
    var weA = Ed<IFactionGetter>("WEEnemiesFactionA"); var weB = Ed<IFactionGetter>("WEEnemiesFactionB");
    if (!weA.Relations.Any(r => r.Target.FormKey == weB.FormKey && r.Reaction == CombatReaction.Enemy) || !weB.Relations.Any(r => r.Target.FormKey == weA.FormKey && r.Reaction == CombatReaction.Enemy))
        throw new Exception("WEEnemiesFactionA and B are not each other's enemies: the rescue's two sides would not fight");
    var rescueFaction = (Faction)weB.Duplicate(ksFaction);
    rescueFaction.EditorID = "AGAdvRescueFaction"; rescueFaction.Name = "Adventurer in trouble"; rescueFaction.Flags |= Faction.FactionFlag.HiddenFromPC;
    var foeFaction = (Faction)weA.Duplicate(ksFoes);
    foeFaction.EditorID = "AGAdvRescueFoeFaction"; foeFaction.Name = "Adventurers' attackers"; foeFaction.Flags |= Faction.FactionFlag.HiddenFromPC;
    rescueFaction.Relations.Clear(); foeFaction.Relations.Clear();
    rescueFaction.Relations.Add(new Relation { Target = new FormLink<IRelatableGetter>(foeFaction.FormKey), Reaction = CombatReaction.Enemy });
    foeFaction.Relations.Add(new Relation { Target = new FormLink<IRelatableGetter>(rescueFaction.FormKey), Reaction = CombatReaction.Enemy });
    mod.Factions.Add(rescueFaction); mod.Factions.Add(foeFaction);
    var gRescue = new GlobalShort(ksState, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRescueState", Data = 0 };
    mod.Globals.Add(gRescue);
    ConditionFloat RescueIs(CompareOperator op, int v) => GlobalIs(gRescue.FormKey, op, v);
    ConditionFloat InTrouble(CompareOperator op, int rank) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(rescueFaction.FormKey); return new ConditionFloat { CompareOperator = op, ComparisonValue = rank, Data = d }; }
    // the call, said outside a talk (Rescue.cpp, through ObjectReference.Say): a plain branch, as the challenge's; the
    // thanks: the force-greet's blocking branch; the ask: a top-level choice
    var ssBranch = new DialogBranch(ksSaid, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvBranchRescueSaid", Quest = sq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = 0 };
    var stBranch = new DialogBranch(ksThanksBranch, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvBranchRescueThanks", Quest = sq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.Blocking };
    var saBranch = new DialogBranch(ksAskBranch, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvBranchRescueAsk", Quest = sq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
    mod.DialogBranches.Add(ssBranch); mod.DialogBranches.Add(stBranch); mod.DialogBranches.Add(saBranch);
    DialogTopic STopic(FormKey k, string ed, string? words, DialogBranch b) => new(k, SkyrimRelease.SkyrimSE)
    {
        EditorID = ed, Name = words, Priority = 50, Branch = b.ToNullableLink(), Quest = sq.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    var tCall = STopic(ksCall, "AGAdvTopicRescueCall", null, ssBranch);
    var tThanks = STopic(ksThanks, "AGAdvTopicRescueThanks", null, stBranch);
    var tRescueAsk = STopic(ksAsk, "AGAdvTopicRescueAsk", Line("Choices", "rescueAsk"), saBranch);
    ssBranch.StartingTopic.SetTo(tCall.FormKey); stBranch.StartingTopic.SetTo(tThanks.FormKey); saBranch.StartingTopic.SetTo(tRescueAsk.FormKey);
    // the fragments (AGAdvRescueTIF, attached as well as named): the gift as the thanks begin, the join as the yes ends
    DialogResponsesAdapter RescueReply(string fragment, bool begin)
    {
        var frag = new ScriptFragment { ScriptName = "AGAdvRescueTIF", FragmentName = fragment };
        return new()
        {
            Scripts = { new ScriptEntry { Name = "AGAdvRescueTIF" } },
            ScriptFragments = begin ? new ScriptFragments { FileName = "AGAdvRescueTIF", OnBegin = frag } : new ScriptFragments { FileName = "AGAdvRescueTIF", OnEnd = frag },
        };
    }
    // the lines: the same texts for every voice (Rescue), the Khajiit's own (FriendlyKhajiit); two versions of each, a
    // random pair. The call: any of the group, as the fight starts. The thanks: the one who thanks (rank 1 or 2), during
    // the thanks. The yes: the one who may be asked (rank 2, set by the DLL only for a lone adventurer or a sole survivor
    // who is not a Brute), never a Brute by temperament too, from the thanks on, with the player's follower place free (as
    // recruiting's joining answers). Rank 3, the rescued as they move on (Rescue.cpp), says none of these
    FormKey SL() => KeyIn(0x2C40u);
    var rescueGroups = new[] { "Rescue", "FriendlyKhajiit" };
    var calling = new Condition[] { InTrouble(CompareOperator.GreaterThanOrEqualTo, 0), InTrouble(CompareOperator.LessThanOrEqualTo, 2), RescueIs(CompareOperator.EqualTo, 2) };
    var thanking = new Condition[] { InTrouble(CompareOperator.GreaterThanOrEqualTo, 1), InTrouble(CompareOperator.LessThanOrEqualTo, 2), RescueIs(CompareOperator.EqualTo, 3) };
    // (and won over, as the DLL keeps them: every recruit record of their kind taken since the thanks, it lets them go and
    // they refuse as anyone does, Recruit.cpp; the rescue's own ask goes with it, never a yes that joins no one)
    var joining = new Condition[] { InTrouble(CompareOperator.EqualTo, 2), InFaction(wonOver.FormKey), Temper(CompareOperator.LessThanOrEqualTo, 2), RescueIs(CompareOperator.GreaterThanOrEqualTo, 3), SlotFree() };
    foreach (var g in rescueGroups)
    {
        Info(tCall, g, "callHelp1", SL(), calling, DialogResponses.Flag.Random);
        Info(tCall, g, "callHelp2", SL(), calling, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd);
    }
    foreach (var g in rescueGroups)
    {
        // (Goodbye: the thanks' topic has no words of its own, and while the thanks last the menu offered it back as "...",
        // the thanks again and again; "Why don't you join me?" is asked in the next talk)
        Info(tThanks, g, "thanks1", SL(), thanking, DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = RescueReply("Fragment_Thanks", true);
        Info(tThanks, g, "thanks2", SL(), thanking, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = RescueReply("Fragment_Thanks", true);
    }
    foreach (var g in rescueGroups)
    {
        Info(tRescueAsk, g, "joinYes1", SL(), joining, DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = RescueReply("Fragment_Join", false);
        Info(tRescueAsk, g, "joinYes2", SL(), joining, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = RescueReply("Fragment_Join", false);
    }
    foreach (var i in tRescueAsk.Responses) i.Conditions.Add(Registered());   // (recruiting needs a registered player)
    foreach (var t in new[] { tCall, tThanks, tRescueAsk }) mod.DialogTopics.Add(t);
    // Won over (AGAdvWonOverFaction, kept on the adventurer by the DLL for as long as they exist): a lone adventurer or a
    // sole survivor rescued (rank 0), or a lone challenger the player beat (rank 1), never a Brute, answers "Want to join
    // me?" yes, with no roll and no fee (the plain answers keep out of their way: Lone). The DLL holds the roll's rank at
    // 1 while a recruit record of their kind is free, else 4 (the ask does not show). The rescued say the rescue's own yes
    // (the Rescue lines, the Khajiit's), except while the rescue's own ask is open to them (the one who may join, the
    // thanks on); the beaten say the line after "beat me first". In 0x2BC0 (0xA3C0)
    ConditionFloat WonOverAs(int r) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(wonOver.FormKey); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = r, Data = d }; }
    FormKey RR() => KeyIn(0x2BC0u);
    Condition[] Respect(int how) => new Condition[] { WonOverAs(how), Asked(CompareOperator.EqualTo, 1), SlotFree(), NotIn(whoFaction.FormKey), NotIn(tagFaction.FormKey), Registered() };
    Condition[] RescueAskClosed() => new Condition[] { Or(RescueIs(CompareOperator.LessThan, 3)), InTrouble(CompareOperator.NotEqualTo, 2) };
    foreach (var g in rescueGroups)
    {
        var rescued = Respect(0).Concat(RescueAskClosed()).Append(Temper(CompareOperator.LessThanOrEqualTo, 2)).ToArray();
        Info(tAsk, g, "joinYes1", RR(), rescued, DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye, 0, null, "Respect").VirtualMachineAdapter = RecruitReply("Fragment_Join");
        Info(tAsk, g, "joinYes2", RR(), rescued, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye, 0, null, "Respect").VirtualMachineAdapter = RecruitReply("Fragment_Join");
    }
    Info(tAsk, "Arrogant", "joinBeaten", RR(), Respect(1), DialogResponses.Flag.Goodbye, 0, null, "Respect").VirtualMachineAdapter = RecruitReply("Fragment_Join");
    // "You already have someone": with the player's follower place taken, the answers that lead to joining (the yes, the
    // fee, "beat me first", the won-over and the rescued yes) are hidden; in their place, vanilla's own answer to its recruit
    // topic (DialogueFavorGenericFollowBranchTopic 0B0EE6), said as vanilla says it (PlayerFollowerCount == 1, Goodbye) and
    // played from vanilla's own recording (each INFO shares the vanilla INFO's response, its DNAM, as the hall's move
    // reply does). Each in the adventurer voices that have its recording: Skyrim - Voices_en0.bsa's
    // sound\voice\skyrim.esm\<voice>\dialoguefa_dialoguefavorge_<info>_1.fuz, and for FemaleCommoner, MaleCommoner,
    // MaleCondescending and MaleSoldier the takes of vanilla's follower lines shipped with the hall under vanilla's own file
    // names (follower_lines_adv.json). Nothing changes on either answer: the roll stays as it was. Its own block, 0x2CC0
    // (0xA4C0 merged): per vanilla INFO in this order, its voice list, then the recruit topic's answer and the rescue's
    FormKey AL() => KeyIn(0x2CC0u);
    var alreadyLines = new (uint Info, string[] Voices)[]
    {
        (0x05C829, new[] { "MaleEvenToned", "FemaleEvenToned", "FemaleCommoner", "MaleCommoner", "MaleCondescending", "FemaleElfHaughty", "MaleElfHaughty" }),   // VoicesFollowerNeutral's (the elf voices' takes ship with the hall)
        (0x0D8DE6, new[] { "MaleNord", "FemaleDarkElf", "MaleDarkElf", "MaleSoldier" }),                                   // VoicesFollowerRough's
        (0x0D8DE3, new[] { "MaleKhajiit" }),
        (0x0D8DE4, new[] { "MaleArgonian" }),
        (0x0D8DE5, new[] { "FemaleOrc", "MaleOrc" }),                                                                       // VoicesFollowerOrc's
        (0x0FE6F7, new[] { "FemaleNord" }),                                                                                 // (vanilla's for one FemaleNord NPC)
    };
    var advVoices = adv.GetProperty("voices").EnumerateObject().SelectMany(g => g.Value.EnumerateArray().Select(v => v.GetString()!)).Distinct().ToList();
    var unvoiced = advVoices.Where(v => !alreadyLines.Any(a => a.Voices.Contains(v))).ToList();
    if (unvoiced.Count > 0) Console.WriteLine($"WARNING recruiting: no vanilla \"already have someone\" recording in {string.Join(", ", unvoiced)}; those adventurers still hide the ask with a follower");
    ConditionFloat FollowerTaken() => GlobalIs(followerCount, CompareOperator.EqualTo, 1);
    DialogResponses Already(DialogTopic t, uint vanilla, string where, FormList voices, IEnumerable<Condition> conds)
    {
        var info = new DialogResponses(AL(), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGAdvInfoAlready_{vanilla:X6}_{where}", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye },
            ResponseData = new FormLinkNullable<IDialogResponsesGetter>(new FormKey(ModKey.FromFileName("Skyrim.esm"), vanilla)),
        };
        var vt = new GetIsVoiceTypeConditionData(); vt.VoiceTypeOrList.Link.SetTo(voices.FormKey);
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = vt });
        info.Conditions.AddRange(conds);
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
        return info;
    }
    foreach (var (vanillaInfo, voices) in alreadyLines)
    {
        var fl = new FormList(AL(), SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvVoicesAlready{vanillaInfo:X6}" };
        foreach (var v in voices.Where(advVoices.Contains)) fl.Items.Add(Ed<IVoiceTypeGetter>(v).ToLink<ISkyrimMajorRecordGetter>());
        mod.FormLists.Add(fl);
        // "Want to join me?": a random adventurer or one of AG's recruits whose roll agrees or wants a fight first (the won-over
        // included: the DLL holds theirs at 1), never a Brute, not challenging or tagging along
        Already(tAsk, vanillaInfo, "Recruit", fl, new Condition[]
        {
            Or(InFaction(visitorFaction.FormKey)), InFaction(recruitsFaction.FormKey), Temper(CompareOperator.LessThanOrEqualTo, 2),
            Or(Asked(CompareOperator.EqualTo, 1)), Or(Asked(CompareOperator.EqualTo, 2)), Asked(CompareOperator.EqualTo, 7), NotIn(whoFaction.FormKey), NotIn(tagFaction.FormKey),
            FollowerTaken(), Registered(),
        });
        // "Why don't you join me?": the one the rescue's yes is for (rank 2, from the thanks on), never a Brute
        Already(tRescueAsk, vanillaInfo, "Rescue", fl, new Condition[]
        {
            InFaction(visitorFaction.FormKey), InTrouble(CompareOperator.EqualTo, 2), InFaction(wonOver.FormKey), Temper(CompareOperator.LessThanOrEqualTo, 2),
            RescueIs(CompareOperator.GreaterThanOrEqualTo, 3), FollowerTaken(), Registered(),
        });
    }
    Console.WriteLine($"adventurers' \"already have someone\": {alreadyLines.Length} vanilla answers in {alreadyLines.Sum(a => a.Voices.Length)} voices, both asks");
    // the packages, on the aliases by the state. Every copy: our quest's, no script, any time of day
    Package RescuePkg(string src, FormKey k, string ed, IEnumerable<Condition> when)
    {
        var pk = (Package)Ed<IPackageGetter>(src).Duplicate(k);
        pk.EditorID = ed; pk.Conditions.Clear(); pk.OwnerQuest.SetTo(sq.FormKey); pk.VirtualMachineAdapter = null;
        pk.ScheduleHour = -1; pk.ScheduleMinute = -1; pk.ScheduleDurationInMinutes = 0; pk.ScheduleDayOfWeek = Package.DayOfWeek.Any;
        pk.Conditions.AddRange(when);
        mod.Packages.Add(pk);
        return pk;
    }
    // the standoff (1), and the others while the one who thanks talks (3): where they stand (the challenge's hold)
    var pRescueHold = RescuePkg("dunMarkarthWizard_StayAtCurrentLocationAicantarScene", ksHold, "AGAdvRescuePkgHold",
        new Condition[] { Or(RescueIs(CompareOperator.EqualTo, 1)), RescueIs(CompareOperator.EqualTo, 3) });
    // the thanks: the challenge's walk up (vanilla's bounty collector's force-greet, from arm's length), out of a fight
    var pRescueGreet = RescuePkg("WEBountyCollectorForcegreet", ksGreet, "AGAdvRescuePkgThanks", Calm().Prepend(RescueIs(CompareOperator.EqualTo, 3)));
    ((PackageDataLocation)pRescueGreet.Data[0x4B]).Location.Radius = 200;
    pRescueGreet.PreferredSpeed = Package.Speed.Walk;
    pRescueGreet.Flags &= ~Package.Flag.WeaponDrawn;
    var rgTopics = pRescueGreet.Data.Values.OfType<PackageDataTopic>().FirstOrDefault() ?? throw new Exception("WEBountyCollectorForcegreet: no topic input");
    rgTopics.Topics.Clear();
    rgTopics.Topics.Add(new TopicReference { Reference = new FormLink<IDialogTopicGetter>(tThanks.FormKey) });
    // on to the inn (4): WERoad06's Travel to the Onward alias; the others follow the leader (the road's: MS11's guard
    // following Jorleif); there (5): about the place (the tag-along's wait, vanilla's sandbox)
    var pRescueOnward = RescuePkg("WERoad06Travel", ksOnward, "AGAdvRescuePkgOnward", new[] { RescueIs(CompareOperator.EqualTo, 4) });
    ((PackageDataLocation)pRescueOnward.Data[0]).Location = ToAlias(10, 256);
    pRescueOnward.Flags &= ~Package.Flag.WeaponDrawn;
    var pRescueFollow = RescuePkg("MS11GuardFollowJorleif", ksFollow, "AGAdvRescuePkgFollow", new[] { RescueIs(CompareOperator.EqualTo, 4) });
    pRescueFollow.Data.Values.OfType<PackageDataTarget>().First().Target = new PackageTargetAlias { Alias = 0 };
    pRescueFollow.Flags &= ~Package.Flag.WeaponDrawn;
    var pRescueStay = RescuePkg("DefaultSandboxCurrentLocation1024", ksStay, "AGAdvRescuePkgStay", new[] { RescueIs(CompareOperator.EqualTo, 5) });
    ((PackageDataLocation)pRescueStay.Data[0]).Location = ToAlias(10, 1024);
    pRescueStay.Flags &= ~Package.Flag.WeaponDrawn;
    foreach (var p in new[] { pRescueGreet, pRescueHold, pRescueOnward, pRescueStay }) sAdv[0].PackageData.Add(p.ToLink<IPackageGetter>());
    foreach (var a in sAdv.Skip(1))
        foreach (var p in new[] { pRescueHold, pRescueFollow, pRescueStay }) a.PackageData.Add(p.ToLink<IPackageGetter>());
    foreach (var a in sFoes) a.PackageData.Add(pRescueHold.ToLink<IPackageGetter>());
    // the attackers as first built: the actors vanilla's world encounters create (each list names them). The DLL no longer
    // reads these (the strength budget's ladders below replaced them); kept so no later record's ID moves
    FormList NpcList(FormKey k, string ed, params string[] npcs)
    {
        var fl = new FormList(k, SkyrimRelease.SkyrimSE) { EditorID = ed };
        foreach (var n in npcs) fl.Items.Add(Ed<INpcGetter>(n).ToLink<ISkyrimMajorRecordGetter>());
        mod.FormLists.Add(fl);
        return fl;
    }
    // bandits: WEJS09 (a merchant set on by bandits), WEJS22; in the Reach Forsworn as well: WE05, WEJS03 (Forsworn attacking
    // a merchant, the Reach only)
    NpcList(ksOutlaws, "AGAdvRescueOutlaws", "LvlBanditMelee1H", "LvlBanditMissile");
    NpcList(ksOutlawsReach, "AGAdvRescueOutlawsReach", "LvlBanditMelee1H", "LvlBanditMissile", "LvlForswornMelee", "LvlForswornMeleeFemale", "LvlForswornMissile");
    // undead and vampires: the Vigilants' fights, WEDLVigilOfStendarr02 (a vampire) and 03 (skeletons)
    NpcList(ksUndead, "AGAdvRescueUndead", "LvlVampire", "LvlSkeletonMeleeMixed");
    // mages and witches: WE20 (a conjurer), WEJS12 (necromancers), WE18 (a witch)
    NpcList(ksMages, "AGAdvRescueMages", "LvlWarlockConjurer", "LvlWarlockNecromancer", "LvlWitchAny");
    // beasts by region: the predators vanilla places in each hold's wilds (its regional LvlAnimal*Predator lists, wolves,
    // bears, sabre cats, spriggans), each as often as vanilla places it there: one entry per 5% of that hold's. A place is in
    // the hold of the nearest place with a world marker, as the road reads it (Roads.cpp)
    var beastRe = new System.Text.RegularExpressions.Regex("^Lvl(Animal[A-Za-z]*Predator|Wolf|BearAll|SabreCatAll|Spriggan)$");
    var beastNpcs = cache.WinningOverrides<INpcGetter>().Where(n => n.EditorID != null && beastRe.IsMatch(n.EditorID)).ToDictionary(n => n.FormKey, n => n);
    var holdKw = Ed<IKeywordGetter>("LocTypeHold").FormKey;
    ILocationGetter? HoldOfLoc(ILocationGetter? l)
    {
        for (var i = 0; l != null && i < 12; i++)
        {
            if (l.Keywords?.Any(k => k.FormKey == holdKw) == true) return l;
            if (l.ParentLocation.IsNull || !cache.TryResolve<ILocationGetter>(l.ParentLocation.FormKey, out var p)) return null;
            l = p;
        }
        return null;
    }
    var tamriel = new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x3C);
    var holdMarks = new List<(float X, float Y, ILocationGetter Hold)>();
    foreach (var l in cache.WinningOverrides<ILocationGetter>())
        if (HoldOfLoc(l) is { } h && !l.WorldLocationMarkerRef.IsNull && cache.TryResolve<IPlacedGetter>(l.WorldLocationMarkerRef.FormKey, out var wm) && wm.Placement != null)
            holdMarks.Add((wm.Placement.Position.X, wm.Placement.Position.Y, h));
    var placed = new Dictionary<FormKey, Dictionary<FormKey, int>>();
    foreach (var vm in vanilla)
        foreach (var ws in vm.Worldspaces.Where(w => w.FormKey == tamriel))
            foreach (var blk in ws.SubCells)
                foreach (var sb in blk.Items)
                    foreach (var c in sb.Items)
                        foreach (var r in c.Temporary.Concat(c.Persistent).OfType<IPlacedNpcGetter>())
                        {
                            if (!beastNpcs.ContainsKey(r.Base.FormKey) || r.Placement == null || holdMarks.Count == 0) continue;
                            var p = r.Placement.Position;
                            var inHold = holdMarks.MinBy(m => (m.X - p.X) * (m.X - p.X) + (m.Y - p.Y) * (m.Y - p.Y)).Hold.FormKey;
                            if (!placed.TryGetValue(inHold, out var byNpc)) placed[inHold] = byNpc = new();
                            byNpc[r.Base.FormKey] = byNpc.GetValueOrDefault(r.Base.FormKey) + 1;
                        }
    var holdsList = new FormList(ksHolds, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRescueBeastHolds" };
    var beastsList = new FormList(ksBeasts, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvRescueBeasts" };
    var beastSummary = new List<string>();
    var holdBeasts = new List<(FormKey Hold, string HoldEd, List<FormKey> Npcs)>();   // (each hold's list, for its strength ladder below)
    foreach (var (beastHold, byNpc) in placed.OrderBy(x => cache.Resolve<ILocationGetter>(x.Key).EditorID, StringComparer.Ordinal))
    {
        var holdEd = cache.Resolve<ILocationGetter>(beastHold).EditorID!;
        var total = byNpc.Values.Sum();
        var fl = new FormList(SR(), SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvRescueBeasts{holdEd.Replace("HoldLocation", "")}" };
        foreach (var (npc, n) in byNpc.OrderByDescending(x => x.Value).ThenBy(x => x.Key.ID))
            for (var i = 0; i < (int)Math.Round(n * 20.0 / total); i++) fl.Items.Add(new FormLink<ISkyrimMajorRecordGetter>(npc));
        if (fl.Items.Count == 0) throw new Exception($"rescue: no beasts for {holdEd}");
        mod.FormLists.Add(fl);
        holdBeasts.Add((beastHold, holdEd, fl.Items.Select(x => x.FormKey).Distinct().ToList()));
        holdsList.Items.Add(new FormLink<ISkyrimMajorRecordGetter>(beastHold));
        beastsList.Items.Add(fl.ToLink<ISkyrimMajorRecordGetter>());
        beastSummary.Add($"{holdEd.Replace("HoldLocation", "")} {string.Join("/", fl.Items.GroupBy(x => x.FormKey).Select(gr => $"{beastNpcs[gr.Key].EditorID!.Replace("LvlAnimal", "")} {gr.Count()}"))}");
    }
    if (holdsList.Items.Count != 9) throw new Exception($"rescue: beasts found for {holdsList.Items.Count} holds, not Skyrim's nine");
    mod.FormLists.Add(holdsList); mod.FormLists.Add(beastsList);
    // The attackers by strength (plans/adventurers-rescue-scenarios.md, 6b). The DLL asks the engine's own leveled-list
    // routine at the group LEADER's level: a chief from the ladder's chief list (left out when he alone is more than the
    // budget's chiefOver), then the rank and file from its main list, alternating the highest tier at or under that level
    // and the one under it (the lower first, two in three, for vampires), every altMod-th from its second list (a bowman, a
    // necromancer, a Thalmor mage), until their strength reaches k x the group's (guild.json rescue.budget). Every list here
    // is a "highest tier at or under" list (no all-levels flag): vanilla's own where it is one (the bandit chiefs, the
    // Briarhearts, the werewolves), else ours, holding vanilla's per-tier lists or records at vanilla's own entry levels, or
    // at the record's level for a tier vanilla's lists leave out (Forsworn tier 06, the warlocks' tier 07 chiefs, the
    // predators' ladder). Appended in 0x2D00 (0xA500 merged), so no earlier record moves; the DLL finds them through
    // rescue_strength.json, which names them, with every attacker's strength and every adventurer kind's by level.
    // Strength (Lanchester's square law, the plan's section 2 and its scratch model sim.py/budget.py): per actor, effective
    // health x damage per second, health = health / (1 - armour's cut); a group's = (sum of the square roots)^2, a summon
    // counted as one more. Each actor's numbers come from its record at its own level as the model read them: health and
    // skills by the class formula, the expected weapon and armour of its leveled gear, its spell from the model's table.
    FormKey RB() => KeyIn(0x2D00u);
    var rsInv = System.Globalization.CultureInfo.InvariantCulture;
    float RsRound(double x, string f) => float.Parse(x.ToString(f, rsInv), rsInv);
    float RsGmst(string n, float dflt)
    {
        var g = cache.WinningOverrides<IGameSettingGetter>().FirstOrDefault(x => x.EditorID == n);
        return g is IGameSettingFloatGetter f ? f.Data ?? dflt : g is IGameSettingIntGetter i ? i.Data ?? dflt : dflt;
    }
    var rsHpBonus = RsGmst("fNPCHealthLevelBonus", float.NaN); var rsHms = RsGmst("iAVDhmsLevelUp", float.NaN);
    var rsSkillUp = RsGmst("iAVDSkillsLevelUp", float.NaN); var rsSkillStart = RsGmst("iAVDSkillStart", 15f);   // (not in Skyrim.esm: the engine's 15)
    if (float.IsNaN(rsHpBonus) || float.IsNaN(rsHms) || float.IsNaN(rsSkillUp)) throw new Exception("rescue: a level-up game setting is missing from the masters");
    INpcGetter RsVia(INpcGetter n, NpcConfiguration.TemplateFlag f)
    {
        var t = n;
        for (var i = 0; i < 12 && t.Configuration.TemplateFlags.HasFlag(f) && !t.Template.IsNull; i++)
            if (cache.TryResolve<INpcGetter>(t.Template.FormKey, out var tt)) t = tt; else break;
        return t;
    }
    // the record's fixed level; -1 when it is levelled with the player
    int RsLevel(INpcGetter n) => RsVia(n, NpcConfiguration.TemplateFlag.Stats).Configuration.Level is INpcLevelGetter l ? l.Level : -1;
    (float hp, float mp, Dictionary<Skill, float> sk) RsStats(INpcGetter n, int L)
    {
        var st = RsVia(n, NpcConfiguration.TemplateFlag.Stats); var tr = RsVia(n, NpcConfiguration.TemplateFlag.Traits);
        var race = cache.Resolve<IRaceGetter>(tr.Race.FormKey); var cls = cache.Resolve<IClassGetter>(st.Class.FormKey);
        var c = st.Configuration; float hp = race.Starting[BasicStat.Health] + c.HealthOffset, mp = race.Starting[BasicStat.Magicka] + c.MagickaOffset;
        var sk = new Dictionary<Skill, float>();
        if (c.Flags.HasFlag(NpcConfiguration.Flag.AutoCalcStats))
        {
            float wH = cls.StatWeights[BasicStat.Health], wM = cls.StatWeights[BasicStat.Magicka], wS = cls.StatWeights[BasicStat.Stamina], tot = wH + wM + wS;
            var pts = rsHms * (L - 1);
            if (tot > 0) { hp += pts * wH / tot; mp += pts * wM / tot; }
            hp += rsHpBonus * (L - 1);
            var sw = cls.SkillWeights.Values.Sum(x => (float)x);
            foreach (var (s, w) in cls.SkillWeights)
            {
                var boost = new[] { race.SkillBoost0, race.SkillBoost1, race.SkillBoost2, race.SkillBoost3, race.SkillBoost4, race.SkillBoost5, race.SkillBoost6 }
                    .Where(b => b != null).Where(b => (int)b.Skill == (int)s).Sum(b => (float)b.Boost);
                sk[s] = rsSkillStart + boost + (sw > 0 ? rsSkillUp * (L - 1) * w / sw : 0);
            }
        }
        else if (st.PlayerSkills != null)
        {
            hp = race.Starting[BasicStat.Health] + st.PlayerSkills.Health + c.HealthOffset; mp = race.Starting[BasicStat.Magicka] + st.PlayerSkills.Magicka + c.MagickaOffset;
            foreach (var (s, v) in st.PlayerSkills.SkillValues) sk[s] = v + st.PlayerSkills.SkillOffsets[s];
        }
        return (hp, mp, sk);
    }
    // a leveled item list at level L: the expected items (weight, item), as the engine's flags pick them
    List<(double w, T it)> RsItems<T>(FormKey k, int L, int depth = 0) where T : class, ISkyrimMajorRecordGetter
    {
        var res = new List<(double, T)>();
        if (depth > 10) return res;
        if (cache.TryResolve<T>(k, out var it)) { res.Add((1, it)); return res; }
        if (!cache.TryResolve<ILeveledItemGetter>(k, out var li)) return res;
        var ents = (li.Entries ?? new List<ILeveledItemEntryGetter>()).Where(e => e.Data != null && e.Data.Level <= L).ToList();
        if (ents.Count == 0) return res;
        if (li.Flags.HasFlag(LeveledItem.Flag.UseAll)) { foreach (var e in ents) res.AddRange(RsItems<T>(e.Data!.Reference.FormKey, L, depth + 1)); return res; }
        if (!li.Flags.HasFlag(LeveledItem.Flag.CalculateFromAllLevelsLessThanOrEqualPlayer)) { var top = ents.Max(e => e.Data!.Level); ents = ents.Where(e => e.Data!.Level == top).ToList(); }
        double none = li.ChanceNone / 100.0; if (none > 1) none /= 100.0;
        foreach (var e in ents) foreach (var (ww, x) in RsItems<T>(e.Data!.Reference.FormKey, L, depth + 1)) res.Add((ww * (1 - none) / ents.Count, x));
        return res;
    }
    List<(double w, T it)> RsGear<T>(INpcGetter n, int L) where T : class, ISkyrimMajorRecordGetter
    {
        var inv = RsVia(n, NpcConfiguration.TemplateFlag.Inventory);
        var res = new List<(double, T)>();
        foreach (var it in inv.Items ?? new List<IContainerEntryGetter>()) res.AddRange(RsItems<T>(it.Item.Item.FormKey, L));
        if (!inv.DefaultOutfit.IsNull && cache.TryResolve<IOutfitGetter>(inv.DefaultOutfit.FormKey, out var o))
            foreach (var it in o.Items ?? new List<IFormLinkGetter<IOutfitTargetGetter>>()) res.AddRange(RsItems<T>(it.FormKey, L));
        return res;
    }
    // the record's numbers at level L, rounded as the model's tables hold them (health, magicka, weapon, skill, armour)
    (float hp, float mp, string wtype, float wd, float wsp, float wsk, float ar, float arsk, float unarmed, bool armed, bool playable) RsRow(INpcGetter n, int L)
    {
        var (hp, mp, sk) = RsStats(n, L);
        var tr = RsVia(n, NpcConfiguration.TemplateFlag.Traits); var race = cache.Resolve<IRaceGetter>(tr.Race.FormKey);
        var ws = RsGear<IWeaponGetter>(n, L);
        string wtype = "none"; double wd = 0, wsp = 0, wsk = 0;
        if (ws.Count > 0)
        {
            var bows = ws.Where(x => x.it.Data?.AnimationType == WeaponAnimationType.Bow).ToList();
            var melee = ws.Where(x => x.it.Data?.AnimationType != WeaponAnimationType.Bow && x.it.Data?.AnimationType != WeaponAnimationType.Staff && (x.it.BasicStats?.Damage ?? 0) > 0).ToList();
            var pick = bows.Sum(x => x.w) > melee.Sum(x => x.w) ? bows : melee;
            if (pick.Count > 0)
            {
                var tot = pick.Sum(x => x.w);
                wd = pick.Sum(x => x.w * (x.it.BasicStats?.Damage ?? 0)) / tot; wsp = pick.Sum(x => x.w * (x.it.Data?.Speed ?? 1)) / tot;
                var an = pick.GroupBy(x => x.it.Data!.AnimationType).OrderByDescending(g => g.Sum(x => x.w)).First().Key;
                wtype = an.ToString();
                var skill = an == WeaponAnimationType.Bow ? Skill.Archery : an is WeaponAnimationType.TwoHandAxe or WeaponAnimationType.TwoHandSword ? Skill.TwoHanded : Skill.OneHanded;
                wsk = sk.TryGetValue(skill, out var v) ? v : rsSkillStart;
            }
        }
        var arms = RsGear<IArmorGetter>(n, L);
        var ar = arms.Sum(x => x.w * x.it.ArmorRating);
        var heavy = arms.Where(x => x.it.BodyTemplate?.ArmorType == ArmorType.HeavyArmor).Sum(x => x.w * x.it.ArmorRating);
        var light = arms.Where(x => x.it.BodyTemplate?.ArmorType == ArmorType.LightArmor).Sum(x => x.w * x.it.ArmorRating);
        var arType = heavy > light ? "Heavy" : light > 0 ? "Light" : "none";
        double arsk = arType == "Heavy" ? (sk.TryGetValue(Skill.HeavyArmor, out var h) ? h : rsSkillStart) : arType == "Light" ? (sk.TryGetValue(Skill.LightArmor, out var l2) ? l2 : rsSkillStart) : 0;
        return (RsRound(hp, "F0"), RsRound(mp, "F0"), wtype, RsRound(wd, "F1"), RsRound(wsp, "F2"), RsRound(wsk, "F0"), RsRound(ar, "F0"), RsRound(arsk, "F0"),
            race.UnarmedDamage, ws.Count > 0, race.Flags.HasFlag(Race.Flag.Playable));
    }
    // the model's spells (magnitude, kind, cost): fire-and-forget, concentration, a vampire's Drain Life (it heals the vampire)
    var rsSpells = new Dictionary<string, (float Mag, string Kind, float Cost)>
    {
        ["Flames"] = (8, "conc", 14), ["Frostbite"] = (8, "conc", 19), ["Sparks"] = (8, "conc", 16), ["Firebolt"] = (25, "ff", 41), ["IceSpike"] = (25, "ff", 51),
        ["LightningBolt"] = (25, "ff", 60), ["Fireball"] = (40, "ff", 86), ["IceStorm"] = (40, "ff", 95), ["ChainLightning"] = (40, "ff", 124), ["Incinerate"] = (60, "ff", 171),
        ["Thunderbolt"] = (60, "ff", 198),
        ["Drain02"] = (8, "drain", 4), ["Drain03"] = (10, "drain", 5), ["Drain04"] = (12, "drain", 6), ["Drain05"] = (13, "drain", 7), ["Drain06"] = (14, "drain", 8), ["Drain07"] = (15, "drain", 9),
    };
    const double rsDrain = 2.5;   // the model's weight on Drain Life's healing (budget.py DRAIN)
    float RsDr(float ar, float arsk) => Math.Min(0.8f, ar * (1 + 1.5f * Math.Min(100f, arsk) / 100) * 0.0012f);
    RescueUnit RsHumanoid(INpcGetter n, int L, bool dual = false, string? spell = null, RescueUnit? summon = null)
    {
        var r = RsRow(n, L);
        var sk = Math.Min(100f, r.wsk);
        float hit, interval, chance;
        if (r.wtype == "Bow") { hit = (r.wd + 10) * (1 + 2 * sk / 100); interval = 2.5f; chance = 0.6f; }
        else if (r.wtype == "none" || r.wd == 0) { hit = 4 * (1 + 2 * sk / 100); interval = 1.5f; chance = 0.7f; }
        else { hit = r.wd * (1 + 2 * sk / 100); interval = 1.5f / Math.Max(0.5f, r.wsp); chance = 0.7f; if (dual) interval /= 1.6f; }
        return new RescueUnit { Ed = n.EditorID ?? "", Key = n.FormKey, Level = L, Hp = r.hp, Mp = r.mp, Dr = RsDr(r.ar, r.arsk), Hit = hit, Interval = interval, Chance = chance, Spell = spell, Summon = summon };
    }
    RescueUnit RsCreature(INpcGetter n, float bonus = 0)
    {
        var L = RsLevel(n);
        var r = RsRow(n, L);
        return new RescueUnit { Ed = n.EditorID ?? "", Key = n.FormKey, Level = L, Hp = r.hp, Mp = r.mp, Dr = RsDr(r.ar, r.arsk), Hit = r.unarmed + bonus, Interval = 1.5f, Chance = 0.7f };
    }
    double RsPower(RescueUnit u)
    {
        double dps = u.Hit * u.Chance / u.Interval;
        if (u.Spell != null)
        {
            var (mag, kind, _) = rsSpells[u.Spell];
            var sdps = kind == "ff" ? mag * 0.75 / 2.5 : mag * 1.5 * 0.8 / 1.5 * (kind == "drain" ? 2 : 1);
            dps = Math.Max(dps, sdps);
        }
        var p = u.Hp / (1 - u.Dr) * dps;
        return u.Spell != null && rsSpells[u.Spell].Kind == "drain" ? p * rsDrain : p;
    }
    double RsRoot(RescueUnit u) => Math.Sqrt(RsPower(u)) + (u.Summon != null ? Math.Sqrt(RsPower(u.Summon)) : 0);
    // a record's strongest damage spell of the model's table, by name (its own spells and its leveled spell lists at its level)
    string? RsBestSpell(INpcGetter n, int L)
    {
        var names = new List<string>();
        void Walk(FormKey k, int depth)
        {
            if (depth > 8) return;
            if (cache.TryResolve<ISpellGetter>(k, out var s)) { if (s.EditorID != null) names.Add(s.EditorID.Replace("RightHand", "").Replace("LeftHand", "")); return; }
            if (!cache.TryResolve<ILeveledSpellGetter>(k, out var ls)) return;
            var ents = (ls.Entries ?? new List<ILeveledSpellEntryGetter>()).Where(e => e.Data != null && e.Data.Level <= L).ToList();
            if (ents.Count == 0) return;
            if (!ls.Flags.HasFlag(LeveledSpell.Flag.CalculateFromAllLevelsLessThanOrEqualPlayer)) { var top = ents.Max(e => e.Data!.Level); ents = ents.Where(e => e.Data!.Level == top).ToList(); }
            foreach (var e in ents) Walk(e.Data!.Reference.FormKey, depth + 1);
        }
        foreach (var x in RsVia(n, NpcConfiguration.TemplateFlag.SpellList).ActorEffect ?? new List<IFormLinkGetter<ISpellRecordGetter>>()) Walk(x.FormKey, 0);
        return names.Where(x => rsSpells.TryGetValue(x, out var sp) && sp.Kind != "drain").OrderByDescending(x => rsSpells[x].Mag).ThenByDescending(x => rsSpells[x].Cost).FirstOrDefault();
    }
    RescueUnit RsNamed(string ed) => RsCreature(Ed<INpcGetter>(ed));
    // an attacker as the model reads it: vampires drain by tier, the warlocks' spells and atronachs by tier, werewolves' claws
    // by tier, the ice wolf's frost bite, a Thalmor wizard's strongest spell; a creature (no weapon, not a playable race) by
    // its race's unarmed damage; anyone else by their weapon
    RescueUnit RsAttacker(INpcGetter n)
    {
        var ed = n.EditorID ?? "";
        var L = RsLevel(n);
        System.Text.RegularExpressions.Match M(string re) => System.Text.RegularExpressions.Regex.Match(ed, re);
        int T(System.Text.RegularExpressions.Match m) => int.Parse(m.Groups[1].Value);
        System.Text.RegularExpressions.Match m;
        if ((m = M(@"^(?:DLC1)?EncVampire0(\d)")).Success) return RsHumanoid(n, L, spell: T(m) >= 2 ? $"Drain0{T(m)}" : null);
        if ((m = M(@"^EncWarlockAtro0(\d)Boss")).Success) return RsHumanoid(n, L, spell: T(m) >= 6 ? "ChainLightning" : "IceSpike", summon: RsNamed("SummonAtronachStorm"));
        if ((m = M(@"^EncWarlockAtro0(\d)")).Success)
            return RsHumanoid(n, L, spell: T(m) switch { <= 2 => "Flames", 3 => "Firebolt", 4 or 5 => "IceSpike", _ => "ChainLightning" },
                summon: RsNamed(T(m) switch { 1 => "EncSummonFamiliar", 2 or 3 => "SummonAtronachFlame", 4 => "SummonAtronachFrost", _ => "SummonAtronachStorm" }));
        if ((m = M(@"^EncWarlockNecro0(\d)")).Success) return RsHumanoid(n, L, spell: T(m) >= 5 ? "IceStorm" : T(m) >= 2 ? "IceSpike" : "Frostbite");
        if ((m = M(@"^EncWarlockFire0(\d)Boss")).Success) return RsHumanoid(n, L, spell: T(m) >= 6 ? "Incinerate" : T(m) >= 4 ? "Fireball" : "Firebolt");
        if ((m = M(@"^EncWerewolf0(\d)")).Success) return RsCreature(n, T(m) switch { 1 => 0, 2 => 5, 3 => 10, 4 => 15, 5 => 20, _ => 25 });
        if (ed == "EncWolfIce") return RsCreature(n, 15);
        if (M(@"^EncThalmor\d\dMagic").Success) return RsHumanoid(n, L, spell: RsBestSpell(n, L));
        var r = RsRow(n, L);
        return !r.armed && !r.playable ? RsCreature(n) : RsHumanoid(n, L);
    }
    // the lists
    LeveledNpc RsList(string ed, IEnumerable<(short Level, FormKey Ref)> entries)
    {
        var l = new LeveledNpc(RB(), SkyrimRelease.SkyrimSE) { EditorID = ed, Flags = 0, Entries = new() };
        foreach (var (lv, r) in entries.OrderBy(e => e.Level))
            l.Entries.Add(new LeveledNpcEntry { Data = new LeveledNpcEntryData { Level = lv, Count = 1, Reference = new FormLink<INpcSpawnGetter>(r) } });
        mod.LeveledNpcs.Add(l);
        return l;
    }
    List<(short Level, FormKey Ref)> RsEntries(string vanillaEd) =>
        Ed<ILeveledNpcGetter>(vanillaEd).Entries!.Where(e => e.Data != null).Select(e => (e.Data!.Level, e.Data.Reference.FormKey)).ToList();
    // every NPC record a list can give, at any level
    IEnumerable<INpcGetter> RsLeaves(FormKey k, int depth = 0)
    {
        if (depth > 10) yield break;
        // (ours are not in the link cache: the plugin being built)
        if ((cache.TryResolve<ILeveledNpcGetter>(k, out var vl) ? vl : mod.LeveledNpcs.FirstOrDefault(x => x.FormKey == k)) is { } l) { foreach (var e in l.Entries ?? new List<ILeveledNpcEntryGetter>()) if (e.Data != null) foreach (var x in RsLeaves(e.Data.Reference.FormKey, depth + 1)) yield return x; }
        else if (cache.TryResolve<INpcGetter>(k, out var n)) yield return n;
    }
    short RsTopLevel(FormKey k) => (short)RsLeaves(k).Select(RsLevel).Max();
    // a tier vanilla's lists leave out: the next tier's per-tier lists (05 -> 06) at their record's level, as many as the
    // list holds at its top
    IEnumerable<(short, FormKey)> RsNextTier(List<(short Level, FormKey Ref)> list, string from, string to)
    {
        var top = list.Max(e => e.Level);
        foreach (var e in list.Where(e => e.Level == top))
        {
            var next = Ed<ILeveledNpcGetter>(cache.Resolve<ILeveledNpcGetter>(e.Ref).EditorID!.Replace(from, to)).FormKey;
            yield return (RsTopLevel(next), next);
        }
    }
    var lBanditMelee = RsList("AGAdvRescueBanditMelee", RsEntries("LCharBanditMelee1H"));
    var lBanditBow = RsList("AGAdvRescueBanditMissile", RsEntries("LCharBanditMissile"));
    var fMelee = RsEntries("LCharForswornMelee1H"); var fBow = RsEntries("LCharForswornMissile");
    var lForswornMelee = RsList("AGAdvRescueForswornMelee", fMelee.Concat(RsNextTier(fMelee, "05", "06")));
    var lForswornBow = RsList("AGAdvRescueForswornMissile", fBow.Concat(RsNextTier(fBow, "05", "06")));
    // the warlocks' chiefs, as the model leads them: a fire chief to tier 04, from tier 05 a fire or a conjurer chief (two
    // entries at one level: the engine picks either); tier 07's chiefs at their level
    var wFire = RsEntries("LCharWarlockBossFire");
    var wConj = RsEntries("LCharWarlockBossConjurer").Where(e => int.Parse(System.Text.RegularExpressions.Regex.Match(cache.Resolve<ILeveledNpcGetter>(e.Ref).EditorID!, @"Warlock0(\d)Boss").Groups[1].Value) >= 5);
    var w7 = new[] { "LCharWarlock07BossFire", "LCharWarlock07BossConjurer" }.Select(x => Ed<ILeveledNpcGetter>(x).FormKey).Select(k => (RsTopLevel(k), k));
    var lWarlockChief = RsList("AGAdvRescueWarlockChief", wFire.Concat(wConj).Concat(w7));
    var lWarlock = RsList("AGAdvRescueWarlockConjurer", RsEntries("LCharWarlockConjurer"));
    var lNecro = RsList("AGAdvRescueWarlockNecromancer", RsEntries("LCharWarlockNecromancer"));
    var lVampireChief = RsList("AGAdvRescueVampireChief", RsEntries("LCharVampireBoss"));
    var lVampire = RsList("AGAdvRescueVampire", RsEntries("LCharVampire"));
    var lGargoyle = RsList("AGAdvRescueGargoyle", RsEntries("LCharGargoyle"));
    var lThalmorChief = RsList("AGAdvRescueThalmorChief", RsEntries("LCharThalmorMagicBoss"));
    var lThalmor = RsList("AGAdvRescueThalmorMelee", RsEntries("LCharThalmorMelee1H"));
    var lThalmorMage = RsList("AGAdvRescueThalmorMagic", RsEntries("LCharThalmorMagic"));
    // the beasts' chief: the biggest predator at or under the level, then the giants (LCharGiant); their pack: wolves (at
    // LCharWolf's level 1), ice wolves, snowy sabre cats, cave bears, frost trolls. Each at its record's level
    FormKey Npc(string ed) => Ed<INpcGetter>(ed).FormKey;
    (short, FormKey) AtOwn(string ed) => ((short)RsLevel(Ed<INpcGetter>(ed)), Npc(ed));
    var lPredatorChief = RsList("AGAdvRescuePredatorChief", new[] { AtOwn("EncSabreCat"), AtOwn("EncBear"), AtOwn("EncTroll"), AtOwn("EncBearCave"), AtOwn("EncBearSnow"),
        AtOwn("EncTrollFrost"), (RsTopLevel(Ed<ILeveledNpcGetter>("LCharGiant").FormKey), Ed<ILeveledNpcGetter>("LCharGiant").FormKey) });
    var lPack = RsList("AGAdvRescuePack", new[] { (RsEntries("LCharWolf").Where(e => e.Ref == Npc("EncWolf")).Min(e => e.Level), Npc("EncWolf")), AtOwn("EncWolfIce"),
        AtOwn("EncSabreCatSnow"), AtOwn("EncBearCave"), AtOwn("EncTrollFrost") });
    // (AGAdvRescuePredatorChief and AGAdvRescuePack, one ladder for every hold, gave way to each hold's own below; kept so
    // no later record's ID moves)
    // Each hold's beasts: the predators its own list holds (AGAdvRescueBeasts<hold>, above), every record those leveled
    // actors can give, each at the lowest entry level vanilla's own lists give it at, so the leader's level picks the
    // hold's biggest beast at or under it; the chief's list adds the giants (LCharGiant, at their level) where the hold
    // has a giant camp (a LocTypeGiantCamp location in it)
    var campKw = Ed<IKeywordGetter>("LocTypeGiantCamp").FormKey;
    var campHolds = cache.WinningOverrides<ILocationGetter>().Where(l => l.Keywords?.Any(k => k.FormKey == campKw) == true)
        .Select(l => HoldOfLoc(l)?.FormKey).OfType<FormKey>().ToHashSet();
    var giants = Ed<ILeveledNpcGetter>("LCharGiant").FormKey;
    var holdLadders = new List<(FormKey Hold, string Short, FormKey Chief, FormKey Pack)>();
    foreach (var (bHold, holdEd, npcs) in holdBeasts)
    {
        var at = new Dictionary<FormKey, short>();
        foreach (var npc in npcs)
        {
            var n = cache.Resolve<INpcGetter>(npc);
            if (cache.TryResolve<ILeveledNpcGetter>(n.Template.FormKey, out var top))
            {
                foreach (var e in (top.Entries ?? new List<ILeveledNpcEntryGetter>()).Where(e => e.Data != null))
                    foreach (var leaf in RsLeaves(e.Data!.Reference.FormKey))
                        at[leaf.FormKey] = at.TryGetValue(leaf.FormKey, out var lv) ? Math.Min(lv, e.Data.Level) : e.Data.Level;
            }
            else at[n.FormKey] = (short)RsLevel(n);
        }
        var shortName = holdEd.Replace("HoldLocation", "");
        var pack = RsList($"AGAdvRescuePack{shortName}", at.Select(x => (x.Value, x.Key)));
        var chief = campHolds.Contains(bHold) ? RsList($"AGAdvRescueChief{shortName}", at.Select(x => (x.Value, x.Key)).Append((RsTopLevel(giants), giants))).FormKey : pack.FormKey;
        holdLadders.Add((bHold, shortName, chief, pack.FormKey));
    }
    // the ladders: kind 0 outlaws (bandits; in the Reach bandits or Forsworn), 1 beasts (the hold's own; from rank B
    // werewolves too), 2 undead and vampires (vampires with gargoyles, their creatures, beside them: one in two of the rank
    // and file), 3 mages, 4 Thalmor. A ladder with a hold is had only there. A kind's fight is one of its ladders that has
    // attackers at the leader's level, picked evenly
    var vanillaTop = new Func<string, FormKey>(x => { var l = Ed<ILeveledNpcGetter>(x); if (l.Flags.HasFlag(LeveledNpc.Flag.CalculateFromAllLevelsLessThanOrEqualPlayer)) throw new Exception($"rescue: {x} is an all-levels list, not a highest-tier one"); return l.FormKey; });
    var reachHold = Ed<ILocationGetter>("ReachHoldLocation").FormKey;
    var ladders = new List<(string Name, int Kind, FormKey[] Chiefs, FormKey Main, FormKey? Alt, int AltMod, int AltAt, bool LowFirst, FormKey? Hold, int FromRank)>
    {
        ("bandits", 0, new[] { vanillaTop("LCharBanditBoss") }, lBanditMelee.FormKey, lBanditBow.FormKey, 3, 2, false, null, 0),
        ("forsworn", 0, new[] { vanillaTop("LCharForswornBossMelee1H") }, lForswornMelee.FormKey, lForswornBow.FormKey, 3, 2, false, reachHold, 0),
        ("werewolves", 1, new[] { vanillaTop("LCharWerewolfBoss") }, vanillaTop("LCharWerewolf"), null, 0, 0, false, null, 3),
        ("vampires", 2, new[] { lVampireChief.FormKey }, lVampire.FormKey, lGargoyle.FormKey, 2, 1, true, null, 0),
        ("warlocks", 3, new[] { lWarlockChief.FormKey }, lWarlock.FormKey, lNecro.FormKey, 2, 1, false, null, 0),
        ("thalmor", 4, new[] { lThalmorChief.FormKey }, lThalmor.FormKey, lThalmorMage.FormKey, 3, 2, false, null, 0),
    };
    foreach (var h in holdLadders) ladders.Add(("predators", 1, new[] { h.Chief }, h.Pack, null, 0, 0, false, h.Hold, 0));
    string Fk(FormKey k) => $"{k.ModKey.FileName}:{k.ID:X6}";
    // every attacker the ladders can give, at its own (fixed) level
    var rsUnits = new Dictionary<FormKey, RescueUnit>();
    foreach (var ld in ladders)
        foreach (var lk in ld.Chiefs.Append(ld.Main).Concat(ld.Alt is { } a ? new[] { a } : Array.Empty<FormKey>()))
            foreach (var n in RsLeaves(lk))
            {
                if (rsUnits.ContainsKey(n.FormKey)) continue;
                if (RsLevel(n) < 1) throw new Exception($"rescue: {n.EditorID} is levelled with the player; the ladders hold fixed-level tiers only");
                rsUnits[n.FormKey] = RsAttacker(n);
            }
    // every leveled list the ladders reach, ours and vanilla's, for re-running the model on the lists themselves
    var rsAllLists = new List<ILeveledNpcGetter>();
    void RsListsOf(FormKey k, int depth)
    {
        if (depth > 10 || rsAllLists.Any(x => x.FormKey == k)) return;
        ILeveledNpcGetter? l = cache.TryResolve<ILeveledNpcGetter>(k, out var vl) ? vl : mod.LeveledNpcs.FirstOrDefault(x => x.FormKey == k);
        if (l == null) return;
        rsAllLists.Add(l);
        foreach (var e in l.Entries ?? new List<ILeveledNpcEntryGetter>()) if (e.Data != null) RsListsOf(e.Data.Reference.FormKey, depth + 1);
    }
    foreach (var ld in ladders) foreach (var lk in ld.Chiefs.Append(ld.Main).Concat(ld.Alt is { } a ? new[] { a } : Array.Empty<FormKey>())) RsListsOf(lk, 0);
    // the adventurers: each of vanilla's adventurer kinds (LvlWEAdventurer's leaves, by sub-list) at every level a random
    // adventurer can have (1-120: rank A runs up to the S level, at most 120), gear at that level, as the model takes them
    var advClass = new Dictionary<string, string> { ["WEAdventurerBerserkerSubChar"] = "Berserker", ["WEAdventurerDualPoisonerSubChar"] = "Scout",
        ["WEAdventurerRangedConjurerSubChar"] = "Conjurer", ["WEAdventurerWarriorDualSubChar"] = "DualWarrior", ["WEAdventurerWarriorSubChar"] = "Warrior",
        ["WEAdventurerSpellswordSubChar"] = "Spellsword", ["WEAdventurerBrawlerSubChar"] = "Brawler", ["WEAdventurerBattlemageAllSubChar"] = "Battlemage",
        ["WEAdventurerMageShieldStaffAllSubChar"] = "Sorcerer" };
    const int rsMaxLevel = 120;
    var rsAdv = new List<(INpcGetter Npc, string Cls, List<RescueUnit> ByLevel)>();
    foreach (var e in Ed<ILeveledNpcGetter>("WEAdventurerSubChar").Entries!.Where(e => e.Data != null))
    {
        var sub = cache.Resolve<ILeveledNpcGetter>(e.Data!.Reference.FormKey);
        if (!advClass.TryGetValue(sub.EditorID!, out var cls)) throw new Exception($"rescue: {sub.EditorID} is an adventurer kind the model has no class for");
        foreach (var n in RsLeaves(sub.FormKey).DistinctBy(x => x.FormKey))
        {
            var byLevel = new List<RescueUnit>();
            for (var lv = 1; lv <= rsMaxLevel; lv++)
                byLevel.Add(cls switch
                {
                    "Scout" or "DualWarrior" => RsHumanoid(n, lv, dual: true),
                    "Conjurer" => RsHumanoid(n, lv, summon: RsNamed(lv >= 35 ? "SummonAtronachStorm" : lv >= 20 ? "SummonAtronachFrost" : lv >= 10 ? "SummonAtronachFlame" : "EncSummonFamiliar")),
                    "Spellsword" => RsHumanoid(n, lv, spell: "Flames"),
                    "Battlemage" or "Sorcerer" => RsHumanoid(n, lv, spell: lv >= 20 ? "Firebolt" : lv >= 5 ? "Fireball" : "Flames"),
                    _ => RsHumanoid(n, lv),
                });
            rsAdv.Add((n, cls, byLevel));
        }
    }
    // rescue_strength.json (the DLL's: Data/SKSE/Plugins/AdventurersGuild/Hall/, merge_npcs.sh puts it there) and
    // rescue_units.json (the model's numbers behind it, for re-running the fight model; not shipped)
    var rsOpts = new JsonSerializerOptions { WriteIndented = false };
    double R4(double x) => Math.Round(x, 4);
    object UnitStats(RescueUnit u) => new { ed = u.Ed, level = u.Level, hp = u.Hp, dr = R4(u.Dr), hit = R4(u.Hit), interval = R4(u.Interval), chance = u.Chance, mp = u.Mp, spell = u.Spell,
        summon = u.Summon == null ? null : new { ed = u.Summon.Ed, level = u.Summon.Level, hp = u.Summon.Hp, dr = R4(u.Summon.Dr), hit = R4(u.Summon.Hit), interval = R4(u.Summon.Interval), chance = u.Summon.Chance },
        power = R4(RsPower(u)), root = R4(RsRoot(u)) };
    var ladderJson = ladders.Select(l => new { name = l.Name, kind = l.Kind, chiefs = l.Chiefs.Select(Fk).ToArray(), main = Fk(l.Main), alt = l.Alt is { } a ? Fk(a) : null,
        altMod = l.AltMod, altAt = l.AltAt, lowFirst = l.LowFirst, hold = l.Hold is { } hk ? Fk(hk) : null, fromRank = l.FromRank,
        lists = new[] { l.Main }.Concat(l.Chiefs).Concat(l.Alt is { } b ? new[] { b } : Array.Empty<FormKey>()).Distinct().ToDictionary(Fk,
            k => (cache.TryResolve<ILeveledNpcGetter>(k, out var vl) ? vl : mod.LeveledNpcs.First(x => x.FormKey == k)).Entries!.Where(e => e.Data != null)
                .Select(e => new { level = e.Data!.Level, form = Fk(e.Data.Reference.FormKey) }).ToArray()) }).ToList();
    Directory.CreateDirectory(Path.Combine(npcsDir, "build"));
    File.WriteAllText(Path.Combine(npcsDir, "build", "rescue_strength.json"), JsonSerializer.Serialize(new
    {
        about = "A party in trouble: the attackers' ladders and strengths (npcgen). Strength = effective health x damage per second; root = its square root, a summon's added. The DLL adds roots and squares the sum (Lanchester's square law).",
        maxLevel = rsMaxLevel,
        ladders = ladderJson.Select(l => new { l.name, l.kind, l.chiefs, l.main, l.alt, l.altMod, l.altAt, l.lowFirst, l.hold, l.fromRank }),
        units = rsUnits.OrderBy(x => x.Value.Ed, StringComparer.Ordinal).ToDictionary(x => Fk(x.Key), x => new { ed = x.Value.Ed, level = x.Value.Level, power = R4(RsPower(x.Value)), root = R4(RsRoot(x.Value)) }),
        adventurers = rsAdv.OrderBy(x => x.Npc.EditorID, StringComparer.Ordinal).ToDictionary(x => Fk(x.Npc.FormKey), x => new { ed = x.Npc.EditorID, cls = x.Cls, root = x.ByLevel.Select(u => R4(RsRoot(u))).ToArray() }),
    }, rsOpts));
    File.WriteAllText(Path.Combine(npcsDir, "build", "rescue_units.json"), JsonSerializer.Serialize(new
    {
        spells = rsSpells.ToDictionary(x => x.Key, x => new { mag = x.Value.Mag, kind = x.Value.Kind, cost = x.Value.Cost }), drain = rsDrain,
        ladders = ladderJson,
        lists = rsAllLists.ToDictionary(x => Fk(x.FormKey), x => new { ed = x.EditorID, all = x.Flags.HasFlag(LeveledNpc.Flag.CalculateFromAllLevelsLessThanOrEqualPlayer),
            entries = x.Entries!.Where(e => e.Data != null).Select(e => new { level = e.Data!.Level, form = Fk(e.Data.Reference.FormKey) }).ToArray() }),
        units = rsUnits.ToDictionary(x => Fk(x.Key), x => UnitStats(x.Value)),
        adventurers = rsAdv.ToDictionary(x => Fk(x.Npc.FormKey), x => new { ed = x.Npc.EditorID, cls = x.Cls, levels = x.ByLevel.Select(UnitStats).ToArray() }),
    }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"adventurers' rescue: attackers' lists {lBanditMelee.FormKey.ID:X}-{holdLadders.Max(h => Math.Max(h.Chief.ID, h.Pack.ID)):X}; giants in {campHolds.Count} holds; {ladders.Count} ladders, {rsUnits.Count} attacker records, {rsAdv.Count} adventurer kinds x {rsMaxLevel} levels (build/rescue_strength.json)");
    Console.WriteLine($"adventurers' rescue: quest {sq.FormKey.ID:X}, factions {rescueFaction.FormKey.ID:X} {foeFaction.FormKey.ID:X}, state {gRescue.FormKey.ID:X}, topics {tCall.FormKey.ID:X}-{tRescueAsk.FormKey.ID:X}, packages {pRescueHold.FormKey.ID:X}-{pRescueStay.FormKey.ID:X}, lists {ksOutlaws.ID:X}-{ksBeasts.ID:X}; beasts by hold: {string.Join("; ", beastSummary)}");

    // Named parties in the world (plans: named-parties-draft.md; the DLL's NamedParties.cpp). Each party's leader: a unique,
    // Protected record templated on the leader's vanilla adventurer kind (looks, voice, gear, spells, AI data), as the
    // recruit records are; its crew: one record per kind the party's recipe allows, templated the same way (unique, so a
    // crew member's name and level are their own). The DLL places each once, keeps them in the save, and puts them on and off
    // the stage. Their quest's aliases carry their packages, as the road's: party p's members in p*8+0..5 (0 the leader) and
    // where they are going in p*8+6; the step faction's 9 walk there, 10 follow the leader, 11 stay about it, and the hall
    // visit's eight steps (1-8). Blocks of their own: 0x2D80 the faction, the quest and its packages (0xA580 merged), from
    // 0x2E00 the records (0xA600); build/named_parties.json gives the DLL every ID.
    var npSrc = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "named_parties.json"))).RootElement;
    FormKey NB() => KeyIn(0x2D80u);
    var namedFaction = new Faction(NB(), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvNamedFaction", Name = "Named adventuring party", Flags = Faction.FactionFlag.HiddenFromPC };
    if (namedFaction.FormKey.ID != idBase + 0x2D80u) throw new Exception("AGAdvNamedFaction moved: the DLL reads it by ID (NamedParties.cpp)");
    mod.Factions.Add(namedFaction);
    var nq = new Quest(NB(), SkyrimRelease.SkyrimSE) { EditorID = "AGAdvNamedQuest", Flags = Quest.Flag.StartGameEnabled, Priority = 50 };
    mod.Quests.Add(nq);
    var stageKey = mod.Factions.First(f => f.EditorID == "AGHallVisitorStageFaction").FormKey;
    ConditionFloat NStage(int rank)
    {
        var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(stageKey);
        return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = rank, Data = d };
    }
    Package NPkg(string srcEd, string ed, int rank)
    {
        var src = mod.Packages.First(p => p.EditorID == srcEd);
        var pk = (Package)src.Duplicate(NB());
        pk.EditorID = ed; pk.Conditions.Clear(); pk.OwnerQuest.SetTo(nq.FormKey); pk.VirtualMachineAdapter = null;
        pk.ScheduleHour = -1; pk.ScheduleMinute = -1; pk.ScheduleDurationInMinutes = 0; pk.ScheduleDayOfWeek = Package.DayOfWeek.Any;
        pk.Flags &= ~Package.Flag.WeaponDrawn;
        pk.Conditions.Add(NStage(rank));
        mod.Packages.Add(pk);
        return pk;
    }
    // the hall visit's steps, as the visitors' own (their spots are the hall's, fixed)
    var nHall = new[] { "Board1", "Board2", "Board3", "CounterDay", "CounterEve", "Eat", "Tavern", "Leave" }
        .Select((s, i) => NPkg($"AGHallVisitorPkg{s}", $"AGAdvNamedPkg{s}", i + 1)).ToList();
    var npParties = npSrc.GetProperty("parties").EnumerateArray().ToList();
    var npOut = new List<object>();
    var namedNpcs = new List<Npc>();
    var leadersMade = new List<(string Name, Npc Record, INpcGetter Kind)>();
    INpcGetter KindOf(string ed) => kinds.FirstOrDefault(k => k.EditorID == ed) ?? throw new Exception($"named parties: {ed} is not one of LvlWEAdventurer's kinds");
    FormKey NR() => KeyRun(0x2E00u, 0x200u);
    Npc Named(INpcGetter kind, string ed, string name, bool leader)
    {
        var r = kind.Duplicate(NR());
        r.EditorID = ed; r.Name = name;
        r.Template.SetTo(kind.FormKey);
        r.Configuration.TemplateFlags = NpcConfiguration.TemplateFlag.Traits | NpcConfiguration.TemplateFlag.Inventory | NpcConfiguration.TemplateFlag.SpellList |
            NpcConfiguration.TemplateFlag.AttackData | NpcConfiguration.TemplateFlag.AIData | NpcConfiguration.TemplateFlag.Keywords | NpcConfiguration.TemplateFlag.ModelAnimation;
        r.Configuration.Flags = (kind.Configuration.Flags & NpcConfiguration.Flag.Female) | NpcConfiguration.Flag.Unique | NpcConfiguration.Flag.AutoCalcStats |
            (leader ? NpcConfiguration.Flag.Protected : 0);
        r.Configuration.Level = new NpcLevel { Level = 1 };
        r.Class.SetTo(Effective(kind, NpcConfiguration.TemplateFlag.Stats).Class.FormKey);
        r.Factions.Clear();
        Join(r, namedFaction.FormKey);
        r.Packages.Clear(); r.VirtualMachineAdapter = null; r.CrimeFaction.Clear();
        r.Items = null; r.ActorEffect = null; r.Keywords = null;
        mod.Npcs.Add(r);
        namedNpcs.Add(r);
        return r;
    }
    for (var p = 0; p < npParties.Count; p++)
    {
        var party = npParties[p];
        var id = party.GetProperty("id").GetString()!;
        var cap = char.ToUpperInvariant(id[0]) + id[1..];
        uint a0 = (uint)(p * 8);
        for (uint i = 0; i < 6; i++) nq.Aliases.Add(new QuestAlias { ID = a0 + i, Name = i == 0 ? $"{cap}Leader" : $"{cap}Member{i}", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional });
        nq.Aliases.Add(new QuestAlias { ID = a0 + 6, Name = $"{cap}Destination", Type = QuestAlias.TypeEnum.Reference, Flags = QuestAlias.Flag.Optional | QuestAlias.Flag.AllowReserved });
        var walk = NPkg("AGHallRoadPkgTravel", $"AGAdvNamedPkgWalk{cap}", 9);
        walk.Data.Values.OfType<PackageDataLocation>().First().Location = new LocationTargetRadius
        { Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = (int)(a0 + 6) }, Radius = 256 };
        var follow = NPkg("AGHallRoadPkgFollow", $"AGAdvNamedPkgFollow{cap}", 10);
        follow.Data.Values.OfType<PackageDataTarget>().First().Target = new PackageTargetAlias { Alias = (int)a0 };
        var stay = NPkg("AGHallRoadPkgStay", $"AGAdvNamedPkgStay{cap}", 11);
        ((PackageDataLocation)stay.Data[0]).Location = new LocationTargetRadius
        { Target = new LocationFallback { Type = LocationTargetRadius.LocationType.AliasForReference, Data = (int)(a0 + 6) }, Radius = 600 };
        foreach (var al in nq.Aliases.Where(x => x.ID >= a0 && x.ID <= a0 + 5))
        {
            al.PackageData.Add((al.ID == a0 ? walk : follow).ToLink<IPackageGetter>());
            al.PackageData.Add(stay.ToLink<IPackageGetter>());
            foreach (var h in nHall) al.PackageData.Add(h.ToLink<IPackageGetter>());
        }
        var leaderKind = KindOf(party.GetProperty("kind").GetString()!);
        var leader = Named(leaderKind, $"AGAdvNamed{cap}Leader", party.GetProperty("leader").GetString()!, true);
        leadersMade.Add((party.GetProperty("leader").GetString()!, leader, leaderKind));
        var crewRecords = new Dictionary<string, Npc>();
        var crew = new List<List<string>>();
        foreach (var slot in party.GetProperty("crew").EnumerateArray())
        {
            var ids = new List<string>();
            foreach (var k in slot.EnumerateArray())
            {
                var ked = k.GetString()!;
                if (ked == leaderKind.EditorID) throw new Exception($"named parties: {id}'s crew may not be the leader's own kind {ked}");
                if (!crewRecords.TryGetValue(ked, out var rec))
                    crewRecords[ked] = rec = Named(KindOf(ked), $"AGAdvNamed{cap}{ked.Replace("WEAdventurer", "")}", "Adventurer", false);
                ids.Add($"{rec.FormKey.ID:X}");
            }
            crew.Add(ids);
        }
        npOut.Add(new
        {
            id, board = party.GetProperty("board").GetString(), leaderName = party.GetProperty("leader").GetString(), leader = $"{leader.FormKey.ID:X}",
            temper = party.GetProperty("temper").GetInt32(), rank = party.GetProperty("rank").GetInt32(), alias = a0,
            hold = party.GetProperty("hold").GetString(), inns = party.GetProperty("inns").EnumerateArray().Select(x => x.GetString()).ToArray(),
            stops = party.GetProperty("stops").EnumerateArray().Select(x => x.GetString()).ToArray(), crew,
        });
    }
    nq.NextAliasID = (uint)(npParties.Count * 8);
    // each leader's introduction (adventurers_dialogue.json "leaders", by first name): said once, the first time the player
    // talks to them, first in the greetings; in the leader's own voice type, which must be the one their kind gives them.
    // After the records in their run, so no record moves
    var leaderVoice = new Dictionary<string, string>();
    var intros = new List<DialogResponses>();
    var leadersJson = adv.TryGetProperty("leaders", out var lj) ? lj : default;
    foreach (var (lname, lrec, lkind) in leadersMade)
    {
        var lkey = lname.Split(' ')[0].Replace("'", "");
        if (leadersJson.ValueKind != JsonValueKind.Object || !leadersJson.TryGetProperty(lkey, out var lv) || !lv.TryGetProperty("intro", out var introText))
        {
            Console.WriteLine($"WARNING named parties: no introduction for {lname} in adventurers_dialogue.json");
            continue;
        }
        var vt = lv.GetProperty("voice").GetString()!;
        var kindVoice = cache.Resolve<IVoiceTypeGetter>(Effective(lkind, NpcConfiguration.TemplateFlag.Traits).Voice.FormKey).EditorID;
        if (kindVoice != vt) throw new Exception($"named parties: {lname}'s introduction is recorded in {vt}, but their kind {lkind.EditorID} speaks in {kindVoice}");
        var info = new DialogResponses(NR(), SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvInfo_Leader{lkey}_intro", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.SayOnce } };
        info.Responses.Add(new DialogResponse { Text = introText.GetString()!, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
        var isLeader = new GetIsIDConditionData(); isLeader.Object.Link.SetTo(lrec.FormKey);
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isLeader });
        info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new IsInDialogueWithPlayerConditionData() });
        intros.Add(info);
        advLines.Add(($"Leader{lkey}:intro", $"Leader{lkey}", info.FormKey.ID, introText.GetString()!, hello.EditorID!, mod.Quests.First(q => q.FormKey == hello.Quest.FormKey).EditorID!));
        leaderVoice[$"Leader{lkey}"] = vt;
    }
    hello.Responses.InsertRange(0, intros);

    // (2026-12-02) "Got a job you could use some help with?": a choice on any party's leader (the recruit roll's
    // rank 6, a party's leader: a road party's, a hall visit's, a named party's), not one challenging the player, tagging
    // along or in trouble. The DLL rolls once, as the player talks to them (TagAlong.cpp, the ask): AGAdvTagJobAskFaction rank
    // 1 yes (Friendly or Coin-minded, by their rank against the player's; a dungeon within reach), 2 no; the answer said makes
    // it 3, final, and the choice shows no more. A yes offers the tag-along's own two choices, the dungeon named in them (the
    // ask's own accept and decline answers, rank 1); a named party's leader always says no, in their own voice. In the
    // tag-along's blocks (the records after the rest; the lines in 0x2A40, the accepts in 0x2A80, the named leaders' in their run)
    var (ktAskBranch, ktAsk, ktJobAsk) = (T(), T(), T());
    if (ktJobAsk.ID != idBase + 0x2A1Fu) throw new Exception("the job ask's records moved: the DLL reads them by ID (TagAlong.cpp)");
    var jobAsk = new Faction(ktJobAsk, SkyrimRelease.SkyrimSE) { EditorID = "AGAdvTagJobAskFaction", Name = "Adventurer asked for a job", Flags = Faction.FactionFlag.HiddenFromPC };
    mod.Factions.Add(jobAsk);
    ConditionFloat JobAsk(int v) { var d = new GetFactionRankConditionData(); d.Faction.Link.SetTo(jobAsk.FormKey); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = v, Data = d }; }
    var askGroups = new[] { "Friendly", "FriendlyKhajiit", "Coin" };
    var noGroups = new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant", "Brute" };
    var askMissing = askGroups.Where(g => !groups.GetProperty(g).TryGetProperty("jobYes1", out _) || !groups.GetProperty(g).TryGetProperty("jobYes2", out _))
        .Concat(noGroups.Where(g => !groups.GetProperty(g).TryGetProperty("jobNo1", out _) || !groups.GetProperty(g).TryGetProperty("jobNo2", out _))).Distinct().ToList();
    if (!groups.GetProperty("Choices").TryGetProperty("AGAdvTagAskJob", out var askWords)) askMissing.Add("Choices:AGAdvTagAskJob");
    if (askMissing.Count == 0)
    {
        var taskBranch = new DialogBranch(ktAskBranch, SkyrimRelease.SkyrimSE)
            { EditorID = "AGAdvBranchTagAskJob", Quest = tq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
        mod.DialogBranches.Add(taskBranch);
        var tAskJob = TTopic(ktAsk, "AGAdvTopicTagAskJob", askWords.GetString(), taskBranch);
        taskBranch.StartingTopic.SetTo(tAskJob.FormKey);
        var notBusy = new Condition[] { Asked(CompareOperator.EqualTo, 6), NotIn(whoFaction.FormKey), NotIn(tagFaction.FormKey), NotIn(rescueFaction.FormKey), Registered() };
        // the named leaders' refusals first (they are visitors too, and would match a group's), each by GetIsID, in their voice
        foreach (var (lname, lrec, _) in leadersMade)
        {
            var lkey = lname.Split(' ')[0].Replace("'", "");
            if (leadersJson.ValueKind != JsonValueKind.Object || !leadersJson.TryGetProperty(lkey, out var lv) || !lv.TryGetProperty("jobNo", out var noText))
            {
                Console.WriteLine($"WARNING job ask: no \"jobNo\" for {lname}; they answer as their temperament's");
                continue;
            }
            var info = new DialogResponses(NR(), SkyrimRelease.SkyrimSE) { EditorID = $"AGAdvInfo_Leader{lkey}_jobNo", Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Goodbye } };
            info.Responses.Add(new DialogResponse { Text = noText.GetString()!, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            var isLeader = new GetIsIDConditionData(); isLeader.Object.Link.SetTo(lrec.FormKey);
            info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = isLeader });
            info.Conditions.AddRange(notBusy);
            info.VirtualMachineAdapter = TagReply("Fragment_AskNo");
            if (tAskJob.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(tAskJob.Responses[^1].FormKey);
            tAskJob.Responses.Add(info);
            advLines.Add(($"Leader{lkey}:jobNo", $"Leader{lkey}", info.FormKey.ID, noText.GetString()!, tAskJob.EditorID!, tq.EditorID!));
        }
        var yeses = new List<DialogResponses>();
        foreach (var g in askGroups)
        {
            yeses.Add(Info(tAskJob, g, "jobYes1", TL(), notBusy.Append(JobAsk(1)), DialogResponses.Flag.Random));
            yeses.Add(Info(tAskJob, g, "jobYes2", TL(), notBusy.Append(JobAsk(1)), DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd));
        }
        foreach (var g in noGroups)
        {
            Info(tAskJob, g, "jobNo1", TL(), notBusy.Append(JobAsk(2)), DialogResponses.Flag.Random | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = TagReply("Fragment_AskNo");
            Info(tAskJob, g, "jobNo2", TL(), notBusy.Append(JobAsk(2)), DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd | DialogResponses.Flag.Goodbye).VirtualMachineAdapter = TagReply("Fragment_AskNo");
        }
        // the yes's own answers to the two choices: the tag-along's accept and decline lines, on its rank 1 (no tag-along yet)
        foreach (var g in askGroups)
        {
            Info(tAccept, g, "accept", KeyIn(0x2A80u), new Condition[] { JobAsk(1), TagIs(0) }, DialogResponses.Flag.Goodbye, 0, null, "Ask").VirtualMachineAdapter = TagReply("Fragment_AskAccept");
            Info(tDecline, g, "decline", TL(), new Condition[] { JobAsk(1), TagIs(0) }, DialogResponses.Flag.Goodbye, 0, null, "Ask").VirtualMachineAdapter = TagReply("Fragment_AskDecline");
        }
        foreach (var y in yeses)
        {
            y.LinkTo.Add(new FormLink<IDialogTopicGetter>(tAccept.FormKey));
            y.LinkTo.Add(new FormLink<IDialogTopicGetter>(tDecline.FormKey));
        }
        mod.DialogTopics.Add(tAskJob);
        Console.WriteLine($"job ask: \"{askWords.GetString()}\", {tAskJob.Responses.Count} answers; faction {jobAsk.FormKey.ID:X}");
    }
    else Console.WriteLine($"WARNING job ask: held out, no lines yet for {string.Join(", ", askMissing)}");
    // (2026-12-02) the tag-along's leader talked to on the job: his greeting is the "keep going" line of where
    // they are (walking with the player: onWay; at the door or inside: inside), the same takes as the DLL's chatter (_Hello),
    // first of the greetings. Only in a talk: outside one, the DLL's chatter says them. In the accepts' block (0x2A80), after
    // its last
    {
        var jobHellos = new List<DialogResponses>();
        foreach (var (kind, states) in new[] { ("onWay", new[] { 3 }), ("inside", new[] { 5, 6 }) })
            foreach (var g in tagGroups)
            {
                if (!groups.GetProperty(g).TryGetProperty(kind + "1", out _) || !groups.GetProperty(g).TryGetProperty(kind + "2", out _)) continue;
                var when = new Condition[] { Leading(), new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = new IsInDialogueWithPlayerConditionData() } }
                    .Concat(TagIn(states)).Append(Registered()).ToArray();
                jobHellos.Add(Info(hello, g, kind + "1", KeyIn(0x2A80u), when, DialogResponses.Flag.Random, 0, null, "Hello"));
                jobHellos.Add(Info(hello, g, kind + "2", KeyIn(0x2A80u), when, DialogResponses.Flag.Random | DialogResponses.Flag.RandomEnd, 0, null, "Hello"));
            }
        foreach (var h in jobHellos) hello.Responses.Remove(h);
        hello.Responses.InsertRange(0, jobHellos);
        Console.WriteLine($"tag along: {jobHellos.Count} job greetings");
    }
    // (2026-12-02) a party on its way, not yet met, and the player registered with the
    // Guild: the leader walks to the player (the questgiver's follow, as inside), the others after him (their follow of the
    // leader); seen, the DLL has him come up and invite (TagAlong.cpp). Only with the player outdoors: a follow goes through
    // doors. First in the leader's list. In the tag-along's block, after the job ask's records
    {
        var ktApproach = T();
        if (ktApproach.ID != idBase + 0x2A20u) throw new Exception("the tag-along's approach moved");
        var pcRef = new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14);
        var indoors = new IsInInteriorConditionData { RunOnType = Condition.RunOnType.Reference }; indoors.Reference.SetTo(pcRef);
        var pApproach = TagPkg("CR13QuestgiverFollowPlayer", ktApproach, "AGAdvTagPkgApproach",
            new Condition[] { TagIs(1), Registered(), new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = indoors } });
        aLeader.PackageData.Insert(0, pApproach.ToLink<IPackageGetter>());
        Console.WriteLine($"tag along: the approach {pApproach.FormKey.ID:X}");
    }
    // (2026-12-03, in a test) the player's reply to the end's line, "Farewell." (Choices AGAdvTagFarewell): without
    // it the end's talk had no choice but the end's own topic, which said the line again. Answered with the leader's parting
    // line (the same take, under these records' names: _Farewell), the talk closed, and they part (the DLL). Shown in states
    // 8 and 10: the DLL moves the state on to 10 as the end's line is said in a talk, so the force-greet cannot open it again.
    // In the tag-along's block, after the approach; its answers after the job ask's lines
    {
        if (!groups.GetProperty("Choices").TryGetProperty("AGAdvTagFarewell", out var farewellWords))
            throw new Exception("tag along: no AGAdvTagFarewell choice in adventurers_dialogue.json: the end's talk would have no way out");
        var ktFarewell = T();
        if (ktFarewell.ID != idBase + 0x2A21u) throw new Exception("the tag-along's farewell moved");
        var tFarewell = TTopic(ktFarewell, "AGAdvTopicTagFarewell", farewellWords.GetString(), tdBranch);
        foreach (var g in tagGroups)
            Info(tFarewell, g, "parting", TL(), new Condition[] { Leading() }.Concat(TagIn(8, 10)), DialogResponses.Flag.Goodbye, 0, null, "Farewell")
                .VirtualMachineAdapter = TagReply("Fragment_Farewell");
        foreach (var i in tDone.Responses) i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tFarewell.FormKey));
        mod.DialogTopics.Add(tFarewell);
        Console.WriteLine($"tag along: the farewell {tFarewell.FormKey.ID:X}");
    }
    // the walk to the dungeon with the player (state 3): vanilla's Escort (WERoad11's, the road's own): the leader leads to
    // the edge marker and waits while the player is more than its 1024 behind, the others following him. The Escort template
    // has no distance past which the escort goes on alone (EscortPlayerWhenNear, Hadvar's to Riverwood, travels on past
    // 1500), so a party leaving the hall ahead of the player waits for them outside. In the tag-along's block, after the
    // farewell
    {
        var ktEscort = T();
        if (ktEscort.ID != idBase + 0x2A22u) throw new Exception("the tag-along's escort moved");
        var pcRef = new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14);
        var pEscort = TagPkg("WERoad11EscortNoHorse", ktEscort, "AGAdvTagPkgEscort", new Condition[] { TagIs(3) });
        ((PackageDataLocation)pEscort.Data[3]).Location = ToAlias(4, 32);
        ((PackageDataTarget)pEscort.Data[11]).Target = new PackageTargetSpecificReference { Reference = new FormLink<IPlacedGetter>(pcRef) };
        pEscort.PreferredSpeed = Package.Speed.Walk;   // the walk's pace, as the travel it replaces (WERoad11's is a fast walk)
        aLeader.PackageData.Add(pEscort.ToLink<IPackageGetter>());
        Console.WriteLine($"tag along: the escort {pEscort.FormKey.ID:X} (speed {pEscort.PreferredSpeed}, flags {pEscort.Flags}, wait {((PackageDataFloat)pEscort.Data[4]).Data})");
    }
    // the player takes the lead on the walk ("Allow me to lead the way. (Take the lead)", Choices AGAdvTagLead): a top-level
    // choice of the leader's in state 3 only. The answer is the leader's line inside that says the player leads (the same
    // take, under these records' names: _Lead): Friendly's and the Khajiit's inside1, the Coin-minded's inside2. The DLL
    // moves the state to 11, where the leader and the others follow the player (the follow of state 6) until the player goes
    // in. In the tag-along's block, after the escort: the branch, the topic, then the three answers
    {
        if (!groups.GetProperty("Choices").TryGetProperty("AGAdvTagLead", out var leadWords))
            throw new Exception("tag along: no AGAdvTagLead choice in adventurers_dialogue.json");
        var (ktLeadBranch, ktLead) = (T(), T());
        if (ktLead.ID != idBase + 0x2A24u) throw new Exception("the tag-along's lead moved");
        var tlBranch = new DialogBranch(ktLeadBranch, SkyrimRelease.SkyrimSE)
            { EditorID = "AGAdvBranchTagLead", Quest = tq.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player, Flags = DialogBranch.Flag.TopLevel };
        mod.DialogBranches.Add(tlBranch);
        var tLead = TTopic(ktLead, "AGAdvTopicTagLead", leadWords.GetString(), tlBranch);
        tlBranch.StartingTopic.SetTo(tLead.FormKey);
        foreach (var g in tagGroups)
            Info(tLead, g, g == "Coin" ? "inside2" : "inside1", T(), new Condition[] { Leading(), TagIs(3), Registered() }, DialogResponses.Flag.Goodbye, 0, null, "Lead")
                .VirtualMachineAdapter = TagReply("Fragment_Lead");
        mod.DialogTopics.Add(tLead);
        if (tLead.Responses[^1].FormKey.ID != idBase + 0x2A27u) throw new Exception("the tag-along's lead answers moved");
        Console.WriteLine($"tag along: the lead {tLead.FormKey.ID:X} ({tLead.Responses.Count} answers)");
    }
    for (var i = 0; i < hello.Responses.Count; i++)
        hello.Responses[i].PreviousDialog = i == 0 ? new FormLinkNullable<IDialogResponsesGetter>() : new FormLinkNullable<IDialogResponsesGetter>(hello.Responses[i - 1].FormKey);
    File.WriteAllText(Path.Combine(npcsDir, "build", "named_parties.json"), JsonSerializer.Serialize(new
    {
        about = "The named parties (npcgen, from npcs/named_parties.json): every ID merged into the hall's plugin. alias: the party's first alias in AGAdvNamedQuest (leader; +1..+5 the crew; +6 where they are going). crew: per member, the records of the kinds that member may be.",
        faction = $"{namedFaction.FormKey.ID:X}", quest = $"{nq.FormKey.ID:X}",
        rotation = JsonSerializer.Deserialize<object>(npSrc.GetProperty("rotation").GetRawText()), replaceDeadPercent = npSrc.GetProperty("replaceDeadPercent").GetInt32(), roadPercent = npSrc.GetProperty("roadPercent").GetInt32(),
        hallVisit = JsonSerializer.Deserialize<object>(npSrc.GetProperty("hallVisit").GetRawText()), night = JsonSerializer.Deserialize<object>(npSrc.GetProperty("night").GetRawText()),
        parties = npOut,
    }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"named parties: faction {namedFaction.FormKey.ID:X}, quest {nq.FormKey.ID:X} ({nq.Aliases.Count} aliases), {namedNpcs.Count} records {namedNpcs[0].FormKey.ID:X}-{namedNpcs[^1].FormKey.ID:X} (build/named_parties.json)");

    // the lines' voice files: every take is recorded by line (revoice_adventurers.py) and packed under these INFOs' names
    // ---- More of the adventurers' answers, and their flavour lines (2026-12-01) ----
    // Each new answer joins its pool (the approved answers of that kind) as one random set: three refusals, four for a party's
    // member, two of each yes. The flavour lines: greetings by class (fighters, mages, scouts: the vanilla kinds' classes),
    // greetings reacting to the player (rank A or S, the player's party on the Guild's board, Dragonborn), greetings by voice
    // type, each in the greeting sets of the temperaments that may say it; class acceptance lines in the free yes pools; the
    // class idles in an Idle topic of their own. Their own blocks, so no record before them moves: the answers in 0x2980
    // (0xA180 merged), the flavour lines with their voice lists and the idle topic in 0x2AC0 (0xA2C0)
    FormKey VB() => KeyIn(0x2980u);
    FormKey FB() => KeyIn(0x2AC0u);
    DialogResponses Have(DialogTopic t, string ed) => t.Responses.FirstOrDefault(r => r.EditorID == ed) ?? throw new Exception($"adventurers: no {ed} in {t.EditorID}");
    void Relink(DialogTopic t)
    {
        for (var i = 0; i < t.Responses.Count; i++)
            t.Responses[i].PreviousDialog = i == 0 ? new FormLinkNullable<IDialogResponsesGetter>() : new FormLinkNullable<IDialogResponsesGetter>(t.Responses[i - 1].FormKey);
    }
    // the new answers placed right after the last of the pool's, the whole pool one random set (RandomEnd on its last)
    void Pool(DialogTopic t, IReadOnlyList<DialogResponses> have, IReadOnlyList<DialogResponses> add)
    {
        if (add.Count == 0) return;
        foreach (var a in add) t.Responses.Remove(a);
        var at = have.Max(h => t.Responses.IndexOf(h)) + 1;
        t.Responses.InsertRange(at, add);
        var set = have.Concat(add).ToList();
        foreach (var r in set) r.Flags!.Flags = (r.Flags.Flags | DialogResponses.Flag.Random) & ~DialogResponses.Flag.RandomEnd;
        set[^1].Flags!.Flags |= DialogResponses.Flag.RandomEnd;
        Relink(t);
    }
    bool HasLine(string g, string slot) => groups.TryGetProperty(g, out var gg) && gg.TryGetProperty(slot, out _);
    // the class buckets: each vanilla kind's class (its Stats template), by the kind's name
    var bucketClasses = new Dictionary<string, HashSet<FormKey>> { ["Fighter"] = new(), ["Mage"] = new(), ["Scout"] = new() };
    foreach (var k in kinds)
    {
        var ed = k.EditorID ?? "";
        var b = ed.Contains("Scout") ? "Scout" : ed.Contains("Battlemage") || ed.Contains("MageShieldStaff") || ed.Contains("Conjurer") || ed.Contains("Spellsword") ? "Mage" : "Fighter";   // (spellswords: vanilla's CombatMageDestruction, as the battlemages)
        bucketClasses[b].Add(Effective(k, NpcConfiguration.TemplateFlag.Stats).Class.FormKey);
    }
    foreach (var (a, b) in new[] { ("Fighter", "Mage"), ("Fighter", "Scout"), ("Mage", "Scout") })
        if (bucketClasses[a].Overlaps(bucketClasses[b]))
            throw new Exception($"adventurers: a vanilla class is both {a} and {b}: the class lines can't tell them apart ({string.Join(", ", bucketClasses[a].Intersect(bucketClasses[b]).Select(c => cache.TryResolve<IClassGetter>(c, out var cl) ? cl.EditorID : c.ToString()))}; kinds {string.Join(", ", kinds.Where(k => bucketClasses[a].Intersect(bucketClasses[b]).Contains(Effective(k, NpcConfiguration.TemplateFlag.Stats).Class.FormKey)).Select(k => k.EditorID))})");
    Condition[] ClassIs(string b) => bucketClasses[b].Select((c, i) =>
    {
        var d = new GetIsClassConditionData(); d.Class.Link.SetTo(c);
        var cf = new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d };
        if (i < bucketClasses[b].Count - 1) cf.Flags |= Condition.Flag.OR;
        return (Condition)cf;
    }).ToArray();
    string BucketOf(string slot) => slot.Contains("Fighter") ? "Fighter" : slot.Contains("Mage") ? "Mage" : "Scout";
    // the flavour lines' voice lists (the recorded voices of each bucket, and of the player's lines)
    var slotVoices = adv.TryGetProperty("slotVoices", out var sv) ? sv : default;
    FormList VoiceList(string ed, IEnumerable<string> vts)
    {
        var fl = new FormList(FB(), SkyrimRelease.SkyrimSE) { EditorID = ed };
        foreach (var v in vts) fl.Items.Add(Ed<IVoiceTypeGetter>(v).ToLink<ISkyrimMajorRecordGetter>());
        mod.FormLists.Add(fl);
        return fl;
    }
    string[] SlotVoices(string key) => slotVoices.ValueKind == JsonValueKind.Object && slotVoices.TryGetProperty(key, out var a) ? a.EnumerateArray().Select(x => x.GetString()!).ToArray() : throw new Exception($"adventurers: no slotVoices for {key}");
    var bucketVoices = new Dictionary<string, FormList>
    {
        ["Fighter"] = VoiceList("AGAdvVoicesClassFighter", SlotVoices("Class:greetFighter1")),
        ["Mage"] = VoiceList("AGAdvVoicesClassMage", SlotVoices("Class:greetMage1")),
        ["Scout"] = VoiceList("AGAdvVoicesClassScout", SlotVoices("Class:greetScout1")),
    };
    var playerVoices = VoiceList("AGAdvVoicesPlayer", SlotVoices("Player:greetRankHigh"));
    string[] GroupVoices(string g) => adv.GetProperty("voices").GetProperty(g).EnumerateArray().Select(x => x.GetString()!).ToArray();
    ConditionFloat InList(FormList fl) { var d = new GetIsVoiceTypeConditionData(); d.VoiceTypeOrList.Link.SetTo(fl.FormKey); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }
    ConditionFloat VoiceIs(string vt) { var d = new GetIsVoiceTypeConditionData(); d.VoiceTypeOrList.Link.SetTo(Ed<IVoiceTypeGetter>(vt).FormKey); return new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d }; }

    // -- the answers' variants --
    var refuse = RecruitReply("Fragment_Refuse");
    foreach (var g in new[] { "Friendly", "FriendlyKhajiit", "Coin", "Arrogant" })
    {
        if (HasLine(g, "joinNo3"))
        {
            var i = Info(tAsk, g, "joinNo3", VB(), new Condition[] { Asked(CompareOperator.EqualTo, 0), Registered() }, DialogResponses.Flag.Goodbye, 0, Lone(g));
            i.VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
            Pool(tAsk, new[] { Have(tAsk, $"AGAdvInfo_{g}_joinNo1"), Have(tAsk, $"AGAdvInfo_{g}_joinNo2") }, new[] { i });
        }
        var party = new List<DialogResponses>();
        foreach (var s in new[] { "joinParty3", "joinParty4" })
            if (HasLine(g, s))
            {
                var i = Info(tAsk, g, s, VB(), new Condition[] { Asked(CompareOperator.EqualTo, 5), Registered() }, DialogResponses.Flag.Goodbye, 0, Lone(g));
                i.VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
                party.Add(i);
            }
        Pool(tAsk, new[] { Have(tAsk, $"AGAdvInfo_{g}_joinParty1"), Have(tAsk, $"AGAdvInfo_{g}_joinParty2") }, party);
        if (HasLine(g, "joinLead3"))
        {
            var i = Info(tAsk, g, "joinLead3", VB(), new Condition[] { Asked(CompareOperator.EqualTo, 6), Registered() }, DialogResponses.Flag.Goodbye, 0, Lone(g));
            i.VirtualMachineAdapter = RecruitReply("Fragment_Refuse");
            Pool(tAsk, new[] { Have(tAsk, $"AGAdvInfo_{g}_joinLead1"), Have(tAsk, $"AGAdvInfo_{g}_joinLead2") }, new[] { i });
        }
    }
    // the free yes (Friendly; the Khajiit's Friendly one), with the class acceptance lines of the kinds that speak that set
    foreach (var (g, temperCond) in new[] { ("Friendly", (Condition?)null), ("FriendlyKhajiit", Temper(CompareOperator.EqualTo, 0)) })
    {
        var add = new List<DialogResponses>();
        var baseConds = new List<Condition> { Asked(CompareOperator.EqualTo, 1), SlotFree(), Registered() };
        if (temperCond != null) baseConds.Insert(0, temperCond);
        if (HasLine(g, "joinYes2"))
            add.Add(Info(tAsk, g, "joinYes2", VB(), baseConds, DialogResponses.Flag.Goodbye, 0, Lone(g)));
        foreach (var s in new[] { "joinYesFighter", "joinYesMage", "joinYesScout" })
        {
            var b = BucketOf(s);
            if (!SlotVoices($"Class:{s}").Intersect(GroupVoices(g)).Any()) continue;
            add.Add(Info(tAsk, "Class", s, VB(), baseConds.Concat(ClassIs(b)), DialogResponses.Flag.Goodbye, 0, Lone(g).Append(InList(bucketVoices[b])).ToArray(), g));
        }
        foreach (var i in add) i.VirtualMachineAdapter = RecruitReply("Fragment_Join");
        Pool(tAsk, new[] { Have(tAsk, $"AGAdvInfo_{g}_joinYes") }, add);
    }
    // the fee (Coin-minded; the Khajiit's Coin-minded one), and the same for a dismissed recruit hired again; then the pay
    // and not-now choices, as the approved fee lines
    foreach (var (g, temperCond) in new[] { ("Coin", (Condition?)null), ("FriendlyKhajiit", Temper(CompareOperator.EqualTo, 1)) })
    {
        if (!HasLine(g, "joinFee2")) continue;
        var conds = new List<Condition> { Asked(CompareOperator.EqualTo, 1), SlotFree(), Registered() };
        var fee = Info(tAsk, g, "joinFee2", VB(), temperCond == null ? conds : conds.Prepend(temperCond), 0, 0, Lone(g));
        var rehire = Info(tAsk, g, "joinFee2", VB(), conds, 0, 0, Recruited(g, 1), "Rehire");
        foreach (var f in new[] { fee, rehire })
        {
            if (paidMissing.Count == 0) f.LinkTo.Add(new FormLink<IDialogTopicGetter>(tPay.FormKey));
            if (notNowMissing.Count == 0) f.LinkTo.Add(new FormLink<IDialogTopicGetter>(tNo.FormKey));
        }
        Pool(tAsk, new[] { Have(tAsk, $"AGAdvInfo_{g}_joinFee") }, new[] { fee });
        Pool(tAsk, new[] { Have(tAsk, $"AGAdvInfo_{g}_joinFee_Rehire") }, new[] { rehire });
    }
    // a party's member leaving it for the player: free (Friendly), or for the doubled fee (the Khajiit's Coin-minded one)
    foreach (var (g, temperCond) in new[] { ("Friendly", (Condition?)null), ("FriendlyKhajiit", Temper(CompareOperator.EqualTo, 0)) })
        if (HasLine(g, "joinPartyYes2"))
        {
            var conds = new List<Condition> { Asked(CompareOperator.EqualTo, 7), SlotFree(), Registered() };
            var i = Info(tAsk, g, "joinPartyYes2", VB(), temperCond == null ? conds : conds.Prepend(temperCond), DialogResponses.Flag.Goodbye, 0, Lone(g));
            i.VirtualMachineAdapter = RecruitReply("Fragment_Join");
            Pool(tAsk, new[] { Have(tAsk, $"AGAdvInfo_{g}_joinPartyYes") }, new[] { i });
        }
    if (HasLine("FriendlyKhajiit", "joinPartyFee2"))
    {
        var i = Info(tAsk, "FriendlyKhajiit", "joinPartyFee2", VB(), new Condition[] { Temper(CompareOperator.EqualTo, 1), Asked(CompareOperator.EqualTo, 7), SlotFree(), Registered() }, 0, 0, Lone("FriendlyKhajiit"));
        if (paidMissing.Count == 0) i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tPay.FormKey));
        if (notNowMissing.Count == 0) i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tNo.FormKey));
        Pool(tAsk, new[] { Have(tAsk, "AGAdvInfo_FriendlyKhajiit_joinPartyFee") }, new[] { i });
    }
    // (2026-12-05) a party's member the player helped rescue (the rescue faction's rank 3, set by Rescue.cpp as the party
    // moves on) who would leave their party for the player: their own answers, ahead of every party member's, two of each
    // as one random set: free (Friendly; the Khajiit's temperament 0) or the doubled fee (Coin; the Khajiit's temperament
    // 1), with the same pay and not-now choices. Their own block, 0x3780 (0xAF80 merged; the recruit records' run ends before it)
    FormKey RJ() => KeyIn(0x3780u);
    var rescuedAsk = new List<DialogResponses>();
    foreach (var (g, slot, rTemper, fee) in new[] { ("Friendly", "joinRescuedYes", (int?)null, false), ("FriendlyKhajiit", "joinRescuedYes", 0, false),
                                                  ("FriendlyKhajiit", "joinRescuedFee", 1, true), ("Coin", "joinRescuedFee", (int?)null, true) })
    {
        if (!HasLine(g, slot + "1") || !HasLine(g, slot + "2")) { Console.WriteLine($"WARNING recruiting: no {slot}1 and {slot}2 for {g}; the rescued answer as any party member"); continue; }
        var conds = new List<Condition> { InTrouble(CompareOperator.EqualTo, 3), Asked(CompareOperator.EqualTo, 7), SlotFree(), Registered() };
        if (rTemper is int t) conds.Insert(0, Temper(CompareOperator.EqualTo, t));
        for (var n = 1; n <= 2; n++)
        {
            var i = Info(tAsk, g, slot + n, RJ(), conds, DialogResponses.Flag.Random | (n == 2 ? DialogResponses.Flag.RandomEnd : 0) | (fee ? 0 : DialogResponses.Flag.Goodbye), 0, Lone(g));
            if (!fee) i.VirtualMachineAdapter = RecruitReply("Fragment_Join");
            else
            {
                if (paidMissing.Count == 0) i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tPay.FormKey));
                if (notNowMissing.Count == 0) i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tNo.FormKey));
            }
            rescuedAsk.Add(i);
        }
    }
    if (rescuedAsk.Count > 0)
    {
        foreach (var i in rescuedAsk) tAsk.Responses.Remove(i);
        tAsk.Responses.InsertRange(tAsk.Responses.IndexOf(Have(tAsk, "AGAdvInfo_Friendly_joinPartyYes")), rescuedAsk);
        Relink(tAsk);
        var firstParty = new[] { "AGAdvInfo_Friendly_joinPartyYes", "AGAdvInfo_FriendlyKhajiit_joinPartyYes", "AGAdvInfo_Coin_joinPartyFee", "AGAdvInfo_FriendlyKhajiit_joinPartyFee" }
            .Min(e => tAsk.Responses.IndexOf(Have(tAsk, e)));
        if (rescuedAsk.Max(i => tAsk.Responses.IndexOf(i)) > firstParty) throw new Exception("recruiting: the rescued's answers must come before every party member's");
    }
    // the Arrogant: "beat me first" (then the fight or walking away), and the beaten one's yes
    if (HasLine("Arrogant", "joinBeatMe2"))
    {
        var i = Info(tAsk, "Arrogant", "joinBeatMe2", VB(), new Condition[] { Asked(CompareOperator.EqualTo, 2), SlotFree(), Registered() }, 0, 0, Lone("Arrogant"));
        i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tRBrawl.FormKey));
        i.LinkTo.Add(new FormLink<IDialogTopicGetter>(tRWalk.FormKey));
        Pool(tAsk, new[] { Have(tAsk, "AGAdvInfo_Arrogant_joinBeatMe") }, new[] { i });
    }
    if (HasLine("Arrogant", "joinBeaten2"))
    {
        var i = Info(tAsk, "Arrogant", "joinBeaten2", VB(), Respect(1), DialogResponses.Flag.Goodbye, 0, null, "Respect");
        i.VirtualMachineAdapter = RecruitReply("Fragment_Join");
        Pool(tAsk, new[] { Have(tAsk, "AGAdvInfo_Arrogant_joinBeaten_Respect") }, new[] { i });
    }
    // (2026-12-06) a tag-along's party past the job's end (AGAdvTagState 8 the end, 9 parting, 10 the end's line said): the
    // members are out of the tag-along's faction, the leader keeps it for the end's and parting lines (TagAlong.cpp) and is
    // asked "Want to join me?" then as their party's leader (or, alone by then, as anyone: Recruit.cpp PartyOf). Mid-job the
    // faction keeps every answer away, as the DLL's "answered" does. So each answer's "not in a tag-along" reads "not in
    // one, or its job over": one OR group, last in the answer's conditions
    var tagOverAnswers = 0;
    foreach (var r in tAsk.Responses)
    {
        var at = -1;
        for (var k = 0; k < r.Conditions.Count; k++)
            if (r.Conditions[k] is ConditionFloat { CompareOperator: CompareOperator.EqualTo, ComparisonValue: 0 } c && c.Data is GetInFactionConditionData d && d.Faction.Link.FormKey == tagFaction.FormKey)
                at = k;
        if (at < 0) continue;
        if ((r.Conditions[at].Flags & Condition.Flag.OR) != 0 || (at > 0 && (r.Conditions[at - 1].Flags & Condition.Flag.OR) != 0))
            throw new Exception($"recruiting: {r.EditorID}'s \"not in a tag-along\" is in an OR group");
        r.Conditions.RemoveAt(at);
        if (r.Conditions.Count > 0 && (r.Conditions[^1].Flags & Condition.Flag.OR) != 0) throw new Exception($"recruiting: {r.EditorID} ends on an OR");
        r.Conditions.Add(Or(NotIn(tagFaction.FormKey)));
        r.Conditions.Add(Or(GlobalIs(gTag.FormKey, CompareOperator.EqualTo, 8)));
        r.Conditions.Add(Or(GlobalIs(gTag.FormKey, CompareOperator.EqualTo, 9)));
        r.Conditions.Add(GlobalIs(gTag.FormKey, CompareOperator.EqualTo, 10));
        tagOverAnswers++;
    }
    Console.WriteLine($"recruiting: {tagOverAnswers} answers open to a tag-along's party once its job is over");
    // (2026-12-03) two more yes answers to the job ask, said in the Guild Hall only (a job just taken from its
    // board): in each offering group's yes set, with the yes's conditions and its two choices, and the hall's cells
    if (mod.DialogTopics.FirstOrDefault(t => t.EditorID == "AGAdvTopicTagAskJob") is { } tAskHall)
        foreach (var g in askGroups)
        {
            var hallSlots = new[] { "jobYesHall1", "jobYesHall2" };
            if (!hallSlots.All(s => HasLine(g, s))) { Console.WriteLine($"WARNING job ask: no jobYesHall1/2 for {g}; the hall's yes is the usual one"); continue; }
            var have = new[] { Have(tAskHall, $"AGAdvInfo_{g}_jobYes1"), Have(tAskHall, $"AGAdvInfo_{g}_jobYes2") };
            var add = new List<DialogResponses>();
            foreach (var s in hallSlots)
            {
                var i = Info(tAskHall, g, s, VB(), have[0].Conditions.Select(c => c.DeepCopy()).Concat(InHallCells()), DialogResponses.Flag.Random, 0, Array.Empty<Condition>());
                foreach (var l in have[0].LinkTo) i.LinkTo.Add(new FormLink<IDialogTopicGetter>(l.FormKey));
                add.Add(i);
            }
            Pool(tAskHall, have, add);
        }
    else Console.WriteLine("WARNING job ask: no AGAdvTopicTagAskJob; the hall's yes lines are left out");

    // -- the flavour greetings, each in the greeting sets of the temperaments that may say it --
    var greetSets = new (string G, string[] Slots)[]
    {
        ("Friendly", new[] { "greet1", "greet2", "greet3" }), ("FriendlyKhajiit", new[] { "greet1", "greet2", "greet3" }), ("Coin", new[] { "greet1", "greet2" }),
        ("Arrogant", new[] { "greetAbove", "greetSame", "greetBelow" }), ("Brute", new[] { "greet1", "greet2" }),
    };
    var dragonDone = new GetQuestCompletedConditionData(); dragonDone.Quest.Link.SetTo(Ed<IQuestGetter>("MQ104").FormKey);
    var playerCond = new Dictionary<string, Condition>
    {
        ["greetRankHigh"] = GlobalIs(gRank, CompareOperator.GreaterThanOrEqualTo, 4),
        ["greetPartyBoard"] = GlobalIs(new FormKey(agEsp, 0xFDF), CompareOperator.GreaterThan, 0),   // AG_LB_PlayerPlaceGlobal: on the board
        ["greetDragonborn"] = new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = dragonDone },
    };
    var voiceSlots = new[] { ("greetNordM", "MaleNord"), ("greetDarkElfF", "FemaleDarkElf"), ("greetOrcF", "FemaleOrc"), ("greetArgonianM", "MaleArgonian"),
        ("greetCommonerF", "FemaleCommoner"), ("greetSoldierM", "MaleSoldier") };
    // (each flavour greeting, with the line it says: one line is an INFO per temperament set, so the guard below goes by the line)
    var flavour = new List<(DialogResponses Info, string Line)>();
    foreach (var (g, slots) in greetSets)
    {
        var add = new List<DialogResponses>();
        var who = Who(g);
        bool mild = g is "Friendly" or "FriendlyKhajiit" or "Coin";   // Arrogant and Brute keep their own greetings
        if (mild)
        {
            foreach (var s in new[] { "greetFighter1", "greetFighter2", "greetMage1", "greetMage2", "greetScout1", "greetScout2" })
            {
                if (!HasLine("Class", s)) continue;
                var b = BucketOf(s);
                if (!SlotVoices($"Class:{s}").Intersect(GroupVoices(g)).Any()) continue;
                add.Add(Info(hello, "Class", s, FB(), Passing().Append(Registered()).Concat(ClassIs(b)), 0, 0, who.Append(InList(bucketVoices[b])).ToArray(), g));
                flavour.Add((add[^1], $"Class:{s}"));
            }
            foreach (var (s, cond) in playerCond)
                if (HasLine("Player", s))
                {
                    add.Add(Info(hello, "Player", s, FB(), Passing().Append(Registered()).Append(cond), 0, 0, who.Append(InList(playerVoices)).ToArray(), g));
                    flavour.Add((add[^1], $"Player:{s}"));
                }
        }
        foreach (var (s, vt) in voiceSlots)
            if (HasLine("Voice", s) && GroupVoices(g).Contains(vt))
            {
                add.Add(Info(hello, "Voice", s, FB(), Passing().Append(Registered()), 0, 0, who.Append(VoiceIs(vt)).ToArray(), g));
                flavour.Add((add[^1], $"Voice:{s}"));
            }
        Pool(hello, slots.Select(sl => Have(hello, $"AGAdvInfo_{g}_{sl}")).ToList(), add);
    }

    // -- the class idles: said to themselves now and then, as vanilla's Idle topic --
    var tIdle = new DialogTopic(FB(), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGAdvTopicIdle", Priority = 50, Quest = quest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Misc, Subtype = DialogTopic.SubtypeEnum.Idle, SubtypeName = new RecordType("IDLE"),
    };
    var idles = new List<DialogResponses>();
    // (2026-12-02) how often: the hall residents' recipe (Idling, above), which the adventurers' idles never had, so one
    // adventurer spun through its whole pool: the engine asks for an idle every 10-20 seconds (fIdleChatterCommentTimer), so
    // each line rolls 1% (GetRandomPercent), only with the player in sight, and rests four game hours for its speaker. And a
    // guard across adventurers (AGAdvIdleTIF): the three lines said last, by anyone, are refused, so one line is not heard
    // from adventurer after adventurer. The guard's globals in a block of their own, 0x37C0 (0xAFC0 merged)
    FormKey IG() => KeyIn(0x37C0u);
    var idleLast = new[] { "AGAdvIdleLast1", "AGAdvIdleLast2", "AGAdvIdleLast3" }.Select(e => { var g = new GlobalFloat(IG(), SkyrimRelease.SkyrimSE) { EditorID = e, Data = 0 }; mod.Globals.Add(g); return g; }).ToArray();
    var seePlayer = new GetLineOfSightConditionData();
    seePlayer.Target.Link.SetTo(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x14));
    // every approved idle, in the approved order (the first six first: their IDs never move; new ones after them, in this block)
    foreach (var s in groups.GetProperty("Class").EnumerateObject().Select(x => x.Name).Where(x => x.StartsWith("idle")).ToList())
    {
        if (!HasLine("Class", s)) continue;
        var b = BucketOf(s);
        var extra = ClassIs(b).ToList();
        if (s == "idleScout1") extra.Insert(0, new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 0, Data = new IsInInteriorConditionData() });   // "Wind's shifted": outdoors
        // a line of a few of the bucket's voices (idleMage6, women only): its own voice list of exactly those, made as it is reached
        var only = SlotVoices($"Class:{s}");
        var speakers = only.ToHashSet().SetEquals(SlotVoices($"Class:greet{b}1")) ? bucketVoices[b] : VoiceList($"AGAdvVoicesClass_{s}", only);
        var key = FB();
        extra.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = seePlayer.DeepCopy() });
        foreach (var g in idleLast) extra.Add(GlobalIs(g.FormKey, CompareOperator.NotEqualTo, key.ID));
        extra.Add(new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = 1, Data = new GetRandomPercentConditionData() });
        var idle = Info(tIdle, "Class", s, key, extra, DialogResponses.Flag.Random, 4f,
            new Condition[] { InFaction(visitorFaction.FormKey), Temper(CompareOperator.GreaterThanOrEqualTo, 0), Temper(CompareOperator.LessThanOrEqualTo, 1), InList(speakers) });
        var said = new ScriptEntry { Name = "AGAdvIdleTIF" };
        for (var k = 0; k < 3; k++)
            said.Properties.Add(new ScriptObjectProperty { Name = $"Last{k + 1}", Object = new FormLink<ISkyrimMajorRecordGetter>(idleLast[k].FormKey), Flags = ScriptProperty.Flag.Edited });
        said.Properties.Add(new ScriptFloatProperty { Name = "LineId", Data = key.ID, Flags = ScriptProperty.Flag.Edited });
        idle.VirtualMachineAdapter = new DialogResponsesAdapter
        {
            Scripts = { said },
            ScriptFragments = new ScriptFragments { FileName = "AGAdvIdleTIF", OnBegin = new ScriptFragment { ScriptName = "AGAdvIdleTIF", FragmentName = "Fragment_Said" } },
        };
        idles.Add(idle);
    }
    if (idles.Count > 0) idles[^1].Flags!.Flags |= DialogResponses.Flag.RandomEnd;
    mod.DialogTopics.Add(tIdle);

    // The flavour greetings (the class, player and voice lines above) get the idles' guard, so one line isn't heard from
    // adventurer after adventurer in a full hall. The three greetings said last, by anyone, are refused. No rest: a rest
    // is the line's for every adventurer, and greetings in passing have none (the adventurers' gate fails a greeting
    // with one). A line is one INFO per temperament set, so the guard goes by the line: the ID of its first INFO. The
    // temperaments' own greetings (greet1-3 and the Arrogant's) stay unguarded, so an adventurer always has a greeting.
    // Their three globals after the idles' in 0x37C0, made here, after those, so no ID moves.
    var greetLast = new[] { "AGAdvGreetLast1", "AGAdvGreetLast2", "AGAdvGreetLast3" }.Select(e => { var g = new GlobalFloat(IG(), SkyrimRelease.SkyrimSE) { EditorID = e, Data = 0 }; mod.Globals.Add(g); return g; }).ToArray();
    var lineIds = new Dictionary<string, uint>();
    foreach (var (info, line) in flavour)
    {
        var id = lineIds.TryGetValue(line, out var first) ? first : lineIds[line] = info.FormKey.ID;
        foreach (var g in greetLast) info.Conditions.Add(GlobalIs(g.FormKey, CompareOperator.NotEqualTo, id));
        var said = new ScriptEntry { Name = "AGAdvIdleTIF" };   // (its fragment is generic: the line said becomes the last one)
        for (var k = 0; k < 3; k++)
            said.Properties.Add(new ScriptObjectProperty { Name = $"Last{k + 1}", Object = new FormLink<ISkyrimMajorRecordGetter>(greetLast[k].FormKey), Flags = ScriptProperty.Flag.Edited });
        said.Properties.Add(new ScriptFloatProperty { Name = "LineId", Data = id, Flags = ScriptProperty.Flag.Edited });
        if (info.VirtualMachineAdapter != null) throw new Exception($"{info.EditorID}: a flavour greeting already has a script; the greetings' guard would replace it");
        info.VirtualMachineAdapter = new DialogResponsesAdapter
        {
            Scripts = { said },
            ScriptFragments = new ScriptFragments { FileName = "AGAdvIdleTIF", OnBegin = new ScriptFragment { ScriptName = "AGAdvIdleTIF", FragmentName = "Fragment_Said" } },
        };
    }
    Console.WriteLine($"adventurers' flavour greetings guarded: {flavour.Count} INFOs, {lineIds.Count} lines; globals {string.Join(", ", greetLast.Select(g => $"{g.EditorID} {g.FormKey.ID:X}"))}");
    Console.WriteLine($"adventurers' variety and flavour: {bucketClasses.Sum(x => x.Value.Count)} classes in 3 buckets; answers {tAsk.Responses.Count}, greetings {hello.Responses.Count}, idles {idles.Count}");
    File.WriteAllText(Path.Combine(npcsDir, "build", "adventurers.lines.json"), JsonSerializer.Serialize(advLines.Select(l => new
    {
        key = l.Key, group = l.Group, info = $"{l.Id:X8}", response = 1, quest = l.Quest, topic = l.Topic, text = l.Text,
        voices = leaderVoice.TryGetValue(l.Group, out var lvt) ? new[] { lvt }
            : adv.TryGetProperty("slotVoices", out var svs) && svs.TryGetProperty(l.Key, out var sl) ? sl.EnumerateArray().Select(v => v.GetString()).ToArray()
            : adv.GetProperty("voices").GetProperty(l.Group).EnumerateArray().Select(v => v.GetString()).ToArray(),
    }), new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"adventurers: {advLines.Count} lines (hello {hello.Responses.Count}, trade {trade.Responses.Count}); temperament {temper.FormKey.ID:X}, vendor {vendor.FormKey.ID:X}, quest {quest.FormKey.ID:X}");
    return 0;
});

// The adventurers' interactions' switches (MCM > NPC Adventurers > Interactions): their own block, spike 0x2750-0x275F
// (merged 0x9F50-0x9F5F), with a cursor of its own (KeyRun), made after every adventurer topic so nothing moves. Each
// global is 1 while its interaction is on, set by the DLL from the menu, and comes back with a save, so the DLL takes each
// switch from it as a game loads, before a run the save holds is taken up (Recruit.cpp, TagAlong.cpp, Visitors.cpp,
// Rescue.cpp and Challenge.cpp read them by ID). The player's own ask for an interaction shows only while it is on, every
// answer of its topic leading with the switch (ANDed with all the rest); what the adventurers start, and the AI's asks,
// the DLL stops itself.
if (File.Exists(advPath))
{
    const uint sw = 0x2750u;
    GlobalShort Switch(string ed)
    {
        var g = new GlobalShort(KeyRun(sw, 0x10), SkyrimRelease.SkyrimSE) { EditorID = ed, Data = 1 };
        mod.Globals.Add(g);
        return g;
    }
    var (gRecruitOn, gTagOn, gTradeOn) = (Switch("AGAdvRecruitOn"), Switch("AGAdvTagOn"), Switch("AGAdvTradeOn"));
    var (gRescueOn, gChallengeOn) = (Switch("AGAdvRescueOn"), Switch("AGAdvChallengeOn"));
    if (gRecruitOn.FormKey.ID != idBase + sw || gTagOn.FormKey.ID != idBase + sw + 1 || gTradeOn.FormKey.ID != idBase + sw + 2
        || gRescueOn.FormKey.ID != idBase + sw + 3 || gChallengeOn.FormKey.ID != idBase + sw + 4)
        throw new Exception("the interactions' switches moved: the DLL reads them by ID (Recruit.cpp, TagAlong.cpp, Visitors.cpp, Rescue.cpp, Challenge.cpp)");
    int Gate(string topic, GlobalShort on, bool must)
    {
        var t = mod.DialogTopics.FirstOrDefault(x => x.EditorID == topic);
        if (t == null)
        {
            if (must) throw new Exception($"the interactions' switches: no {topic} for {on.EditorID}");
            Console.WriteLine($"WARNING interactions' switches: no {topic}; {on.EditorID} gates nothing there");
            return 0;
        }
        if (t.Responses.Count == 0) throw new Exception($"the interactions' switches: {topic} has no answers for {on.EditorID}");
        foreach (var info in t.Responses) info.Conditions.Insert(0, GlobalIs(on.FormKey, CompareOperator.EqualTo, 1));
        return t.Responses.Count;
    }
    // recruitment: "Want to join me?" and, after a rescue, "Why don't you join me?"; a tag-along: the leader's job ask (built
    // only with its lines); trade: "Have anything to trade?"
    var gated = new[]
    {
        ("AGAdvTopicRecruitAsk", Gate("AGAdvTopicRecruitAsk", gRecruitOn, true)),
        ("AGAdvTopicRescueAsk", Gate("AGAdvTopicRescueAsk", gRecruitOn, true)),
        ("AGAdvTopicTagAskJob", Gate("AGAdvTopicTagAskJob", gTagOn, false)),
        ("AGAdvTopicTrade", Gate("AGAdvTopicTrade", gTradeOn, true)),
    };
    Console.WriteLine($"interactions' switches: {string.Join(", ", new[] { gRecruitOn, gTagOn, gTradeOn, gRescueOn, gChallengeOn }.Select(g => $"{g.EditorID} {g.FormKey.ID:X}"))}; answers gated: {string.Join(", ", gated.Select(x => $"{x.Item1} {x.Item2}"))}");
}

// The header's next ID is past every record the plugin holds: sections in fixed blocks (InIds: the about questions at
// merged 0x9000, the trials at 0x9800) reset `next` behind them, so `next` alone left it at 0x8FE7, inside those blocks,
// where xEdit or the CK would hand out colliding IDs (AG Detail Work, 2026-11-05).
var lastId = mod.EnumerateMajorRecords().Where(r => r.FormKey.ModKey == mod.ModKey).Select(r => r.FormKey.ID).DefaultIfEmpty(0u).Max();
mod.ModHeader.Stats.NextFormID = Math.Max(merge ? Math.Max(mod.ModHeader.Stats.NextFormID, idBase + next) : next, lastId + 1);
// No NPC's own package list may hold a package with an owner quest: the engine rejects it at data load and hangs removing it
// (2026-11-04, every install stuck on the first loading screen). Quest packages belong on the quest's aliases.
{
    var questPkgs = mod.Packages.Where(p => !p.OwnerQuest.IsNull).Select(p => p.FormKey).ToHashSet();
    var questListed = mod.Npcs.SelectMany(n => n.Packages.Where(l => questPkgs.Contains(l.FormKey)).Select(l => $"{n.EditorID} lists {mod.Packages[l.FormKey].EditorID}")).ToList();
    if (questListed.Count > 0) throw new Exception($"{questListed.Count} NPC package(s) with an owner quest (the engine hangs at data load on them): {string.Join("; ", questListed)}");
}
// AG's own plugin loads before the hall's (the clerks' lines read its globals and run its fragment)
var loadOrder = vanilla.Select(x => x.ModKey).Append(agEsp).Append(hall.ModKey).ToList();
// whileOpen's quests, now that every quest is built; one left out of this build (AG_CARALION_BUILD=0) drops the condition
foreach (var (lqData, qed, info) in lateQuests)
{
    var q = mod.Quests.FirstOrDefault(x => x.EditorID == qed);
    if (q != null) lqData.Quest.Link.SetTo(q.FormKey);
    else { info.Conditions.RemoveAll(c => c.Data == lqData); Console.WriteLine($"whileOpen: {qed} is not in this build; {info.EditorID} shows without it"); }
}
// until's globals, now that every global is built; a missing one is an error (the choice would never go)
foreach (var (lgData, ged, info) in lateGlobals)
    lgData.Global.Link.SetTo((mod.Globals.FirstOrDefault(x => x.EditorID == ged) ?? throw new Exception($"until: no global {ged} for {info.EditorID}")).FormKey);
// Marius's idles while he watches practice (marius_training.json "watch"): said to himself at his post (within "near" of
// AGHallTrainWatchMarker), and only while a trainee of that pool is at it: melee while one of the "train" packages runs
// (the dummies), archery while one of the "archery" packages runs (the targets). Checking the trainee's package, not the
// clock, keeps him quiet beside an empty stand (a resident away on a contract or out with the player). A practice block
// whose stand or target the hall has not placed is leisure under its name, so it does not count. One RANDOM group per
// pool, ahead of his first record in the idle topic, each line at its own chance ("chance"). Own IDs (0x2240 here, 0x9A40 merged), after
// the trunks, so no other record's ID moves; held out until every voice file is in.
var mtJson = JsonDocument.Parse(File.ReadAllText(Path.Combine(npcsDir, "marius_training.json"))).RootElement;
if (mtJson.TryGetProperty("watch", out var mtWatch))
InIds(0x2240u, 0x2280u, "Marius's practice idles", () =>
{
    const string vet = "AGHallResidentVeteran";
    var idleT = mod.DialogTopics.FirstOrDefault(t => t.EditorID == "AGHallClerkTopicIdle");
    var post = hallNamed.TryGetValue("AGHallTrainWatchMarker", out var pm) ? pm : (FormKey?)null;
    var wLines = new List<(string Key, string Npc, uint Id, string Text, string Topic)>();
    var groups = new List<List<DialogResponses>>();
    var wIds = mtWatch.GetProperty("ids").EnumerateArray().Select(x => x.GetString()!).ToList();
    foreach (var (pool, kind) in new[] { ("melee", "train"), ("archery", "archery") })
    {
        // the practice packages of this kind whose stand and target are both placed (as the walk down's own test)
        var practice = new List<(string Npc, FormKey Pkg)>();
        foreach (var n in sched.GetProperty("npcs").EnumerateObject())
        {
            var bi = 0;
            foreach (var b in n.Value.GetProperty("blocks").EnumerateArray())
            {
                bi++;
                if (b.GetProperty("do").GetString() != kind) continue;
                if (!hallNamed.ContainsKey(b.GetProperty("where").GetString()!) || !b.TryGetProperty("target", out var tg) || !hallNamed.ContainsKey(tg.GetString()!)) continue;
                var ed = $"{n.Name}Pkg{bi:00}{char.ToUpper(kind[0])}{kind[1..]}{b.GetProperty("at").GetInt32():00}";
                practice.Add((n.Name, mod.Packages.First(p => p.EditorID == ed).FormKey));
            }
        }
        var lines = mtWatch.GetProperty(pool).EnumerateObject().ToList();
        var infos = new List<DialogResponses>();
        for (var k = 0; k < lines.Count; k++)
        {
            // (each line's ID from its place in "ids", append-only: a line added to either pool moves no recorded line's ID,
            // which names its voice file)
            var at_ = wIds.IndexOf(lines[k].Name);
            if (at_ < 0) throw new Exception($"marius_training.json: {lines[k].Name} is not in watch.ids");
            var info = new DialogResponses(Key(0x2240u + (uint)at_), SkyrimRelease.SkyrimSE)
            {
                EditorID = $"AGHallInfo_{vet}_{lines[k].Name}",
                Flags = new DialogResponseFlags { Flags = DialogResponses.Flag.Random | (k == lines.Count - 1 ? DialogResponses.Flag.RandomEnd : 0), ResetHours = (float)mtWatch.GetProperty("reset").GetDouble() },
            };
            info.Responses.Add(new DialogResponse { Text = lines[k].Value.GetString()!, Emotion = Emotion.Neutral, EmotionValue = 50, ResponseNumber = 1 });
            infos.Add(info);
            wLines.Add(($"{vet}:{lines[k].Name}", vet, info.FormKey.ID, lines[k].Value.GetString()!, "AGHallClerkTopicIdle"));
        }
        if (practice.Count == 0) { Console.WriteLine($"WARNING Marius's {pool} practice idles: no {kind} block has its stand and target placed; they never play"); continue; }
        foreach (var info in infos)
        {
            foreach (var c in At(Hall(vet)).Concat(Idling(vet)))
            {
                var cc = (Condition)c.DeepCopy();
                // the hall's idle rate is for pools that run all day; these run only while someone practises, so a rate of their own
                if (cc.Data is GetRandomPercentConditionData && cc is ConditionFloat cf) cf.ComparisonValue = (float)mtWatch.GetProperty("chance").GetDouble();
                info.Conditions.Add(cc);
            }
            if (post is { } p)
            {
                var wNear = new GetDistanceConditionData(); wNear.Target.Link.SetTo(p);
                info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.LessThan, ComparisonValue = (float)mtWatch.GetProperty("near").GetDouble(), Data = wNear });
            }
            // (one OR group, last: the engine joins a run of OR-flagged conditions with the one after it, then ANDs that with the rest)
            for (var j = 0; j < practice.Count; j++)
            {
                var d = new GetIsCurrentPackageConditionData { RunOnType = Condition.RunOnType.Reference };
                d.Reference.SetTo(cell.Persistent.OfType<PlacedNpc>().First(r => r.EditorID == practice[j].Npc + "Ref").FormKey);
                d.Package.Link.SetTo(practice[j].Pkg);
                info.Conditions.Add(new ConditionFloat { CompareOperator = CompareOperator.EqualTo, ComparisonValue = 1, Data = d, Flags = j < practice.Count - 1 ? Condition.Flag.OR : 0 });
            }
        }
        groups.Add(infos);
    }
    CheckTakes(wLines.Select(l => (l.Key, l.Id)));
    var missing = wLines.Count(l => !File.Exists(Path.Combine(npcsDir, "build", "Sound", "Voice", "AdventurersGuild - Guild Hall.esp", VoiceOf(l.Npc),
        $"{clerkQuest.EditorID![..Math.Min(clerkQuest.EditorID!.Length, 10)]}_{l.Topic[..Math.Min(l.Topic.Length, 15)]}_{(l.Id >= 0x8000 ? l.Id : idBase + l.Id):X8}_1.fuz".ToLowerInvariant())));
    if (post == null || idleT == null)
        Console.WriteLine($"WARNING Marius's practice idles held out: {(post == null ? "the hall has no AGHallTrainWatchMarker" : "the staff lines are not in this build")}");
    else if (missing > 0 && Environment.GetEnvironmentVariable("AG_STAFF_BUILD") != "1")
        Console.WriteLine($"WARNING Marius's practice idles held out of this build: {missing} of {wLines.Count} voice files not in build/Sound yet");
    else
    {
        // ahead of his first record in the topic (his board idles, then his own), keeping the PreviousDialog chain
        var made = groups.SelectMany(g => g).ToList();
        var at = idleT.Responses.ToList().FindIndex(r => (r.EditorID ?? "").StartsWith($"AGHallInfo_{vet}_"));
        if (at < 0) throw new Exception($"Marius's practice idles: he has no idle in {idleT.EditorID} to go ahead of");
        var prev = at > 0 ? idleT.Responses[at - 1].FormKey : (FormKey?)null;
        foreach (var i in made) { i.PreviousDialog = prev is { } pv ? new FormLinkNullable<IDialogResponsesGetter>(pv) : new FormLinkNullable<IDialogResponsesGetter>(); prev = i.FormKey; }
        idleT.Responses[at].PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(prev!.Value);
        for (var k = 0; k < made.Count; k++) idleT.Responses.Insert(at + k, made[k]);
        Console.WriteLine($"Marius's practice idles: {string.Join(", ", groups.Select(g => g.Count))} (melee, archery)");
    }
    if (merge) File.WriteAllText(Path.Combine(npcsDir, "build", "marius_watch_lines.json"), JsonSerializer.Serialize(wLines.Select(l => new { key = l.Key, npc = l.Npc,
        voice = VoiceOf(l.Npc), info = $"{l.Id:X8}", quest = clerkQuest.EditorID, topic = l.Topic, text = l.Text }), new JsonSerializerOptions { WriteIndented = true }));
    return 0;
});

// The Guild Hall's tavern chatter (TavernChatter.cpp reads these by ID): its own block, spike 0x2740-0x274F (merged
// 0x9F40-0x9F4F), with a cursor of its own (KeyRun), so nothing made before it moves. A crowd loop for a quiet room and
// one for a busy room, and six toasts, each a copy of vanilla's tavern crowd loop (Skyrim.esm 0x100F8D: the ambient
// category, so the game's Ambient volume applies) naming a file of ours, with no cut or pitch change of its own (the DLL
// sets the levels). Their output model is a copy of that loop's (0x0FD93D: a stereo pair placed in the world, quieter with
// distance) with less reverb, as the recordings carry their own room, and full volume out to the tavern's walls. Then the
// staff (the hall's people but its residents), whom the count leaves out at any hour.
{
    const uint tc = 0x2740u;
    var skyrim = ModKey.FromFileName("Skyrim.esm");
    var crowd = cache.Resolve<ISoundDescriptorGetter>(new FormKey(skyrim, 0x100F8D));
    var som = new SoundOutputModel(KeyRun(tc, 0x10), SkyrimRelease.SkyrimSE);
    som.DeepCopyIn(cache.Resolve<ISoundOutputModelGetter>(new FormKey(skyrim, 0x0FD93D)));
    som.EditorID = "AGHallTavernSOM";
    som.Data!.ReverbSendPercent = new Noggog.Percent(30.0 / 255.0);   // 30 (the byte; Mutagen reads it as a share of 255): vanilla's 85
    som.Attenuation!.MinDistance = 350;   // the tavern's middle to its walls (rooms.py: 762 x 690 units)
    mod.SoundOutputModels.Add(som);
    SoundDescriptor Sd(string ed, string file, bool loop)
    {
        var sd = new SoundDescriptor(KeyRun(tc, 0x10), SkyrimRelease.SkyrimSE);
        sd.DeepCopyIn(crowd);
        sd.EditorID = ed;
        sd.SoundFiles.Clear();
        sd.SoundFiles.Add(new Mutagen.Bethesda.Plugins.Assets.AssetLink<Mutagen.Bethesda.Skyrim.Assets.SkyrimSoundAssetType>($@"Data\Sound\FX\AdventurersGuild\Tavern\{file}.wav"));
        sd.OutputModel.SetTo(som.FormKey);
        sd.Conditions.Clear();
        sd.StaticAttenuation = 0;
        sd.PercentFrequencyShift = 0;
        sd.PercentFrequencyVariance = 0;
        sd.LoopAndRumble ??= new SoundLoopAndRumble();
        sd.LoopAndRumble.Loop = loop ? SoundDescriptor.LoopType.Loop : SoundDescriptor.LoopType.None;
        mod.SoundDescriptors.Add(sd);
        return sd;
    }
    Sd("AGHallTavernQuietSD", "ag_tavern_quiet", true);   // 0x9F41: tier 1 (1-3 in the tavern)
    Sd("AGHallTavernBusySD", "ag_tavern_busy", true);     // 0x9F42: tiers 2-3
    foreach (var t in new[] { "fallen", "fingers", "fortune", "guild", "round", "sovngarde" })   // 0x9F43-0x9F48
        Sd($"AGHallToast{char.ToUpper(t[0])}{t[1..]}SD", $"ag_toast_{t}", false);
    var staff = new FormList(KeyRun(tc, 0x10), SkyrimRelease.SkyrimSE) { EditorID = "AGHallStaff" };   // 0x9F49 (was the staff's working packages)
    foreach (var ed in new[] { "AGHallGuildMaster", "AGHallClerkDay", "AGHallClerkEvening", "AGHallAssistant", "AGHallBarkeeper", "AGHallCook", "AGHallServer" })
        staff.Items.Add(new FormLink<ISkyrimMajorRecordGetter>(Hall(ed).FormKey));
    mod.FormLists.Add(staff);
    Console.WriteLine($"tavern chatter: 1 output model, 8 sounds, {staff.Items.Count} staff left out of the count");
}

// The hall's stamps: a hold whose liaison, successor and stamp keeper are all dead has no one to stamp the card, so once
// its stamp is earned the clerk on duty stamps it. Its own block, spike 0x2760-0x277F (merged 0x9F60-0x9F7F), with a cursor
// of its own (KeyRun), so nothing made before it moves. 0x9F60 AGHallStampRestGlobal: 1 while such a stamp is earned and not
// on the card in hand (AdventurersGuild.dll keeps it, GuildCard::WatchNoStampers). The player's ask (clerk_dialogue.json
// "stampRest"); each clerk answers, on shift, with the game's own "Of course." (Skyrim.esm 0x0DBA22, recorded in her voice),
// and AG's DLL stamps the card as it begins (Guild.cpp RoleOfLine: the topic AGHallClerkTopicStampRest). Not a Goodbye.
{
    const uint sr = 0x2760u;
    var gRest = new GlobalShort(KeyRun(sr, 0x20), SkyrimRelease.SkyrimSE) { EditorID = "AGHallStampRestGlobal", Data = 0 };
    mod.Globals.Add(gRest);
    if (merge && gRest.FormKey.ID != 0x9F60) throw new Exception($"AGHallStampRestGlobal is 0x{gRest.FormKey.ID:X}; AG's DLL reads 0x9F60");
    var b = new DialogBranch(KeyRun(sr, 0x20), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallClerkBranchStampRest", Quest = clerkQuest.ToLink<IQuestGetter>(), Category = DialogBranch.CategoryType.Player,
        Flags = DialogBranch.Flag.TopLevel,
    };
    mod.DialogBranches.Add(b);
    var t = new DialogTopic(KeyRun(sr, 0x20), SkyrimRelease.SkyrimSE)
    {
        EditorID = "AGHallClerkTopicStampRest", Name = clerkDlg.GetProperty("stampRest").GetString(), Priority = 50,
        Branch = b.ToNullableLink(), Quest = clerkQuest.ToNullableLink(),
        Category = DialogTopic.CategoryEnum.Topic, Subtype = DialogTopic.SubtypeEnum.Custom, SubtypeName = new RecordType("CUST"),
    };
    mod.DialogTopics.Add(t);
    b.StartingTopic.SetTo(t.FormKey);
    foreach (var c in clerkNames)
    {
        var info = new DialogResponses(KeyRun(sr, 0x20), SkyrimRelease.SkyrimSE)
        {
            EditorID = $"AGHallInfo_{c}_stampRest",
            ResponseData = new FormLinkNullable<IDialogResponsesGetter>(new FormKey(ModKey.FromFileName("Skyrim.esm"), 0x0DBA22)),
        };
        info.Conditions.AddRange(At(Hall(c)));
        info.Conditions.Add(GlobalIs(gRegistered, CompareOperator.EqualTo, 1));
        info.Conditions.Add(GlobalIs(gRest.FormKey, CompareOperator.EqualTo, 1));
        info.Conditions.AddRange(OnShift(c));
        if (t.Responses.Count > 0) info.PreviousDialog = new FormLinkNullable<IDialogResponsesGetter>(t.Responses[^1].FormKey);
        t.Responses.Add(info);
    }
    Console.WriteLine($"hall's stamps: {gRest.EditorID} {gRest.FormKey.ID:X}, {t.EditorID} with {t.Responses.Count} answers");
}

// Every reference a package names (its targets and its places) is persistent, as all of Skyrim.esm's are: a seat or a bed
// the hall placed as temporary moves to its cell's persistent ones, under its own ID
if (merge)
{
    var named = new HashSet<FormKey>();
    foreach (var d in mod.Packages.SelectMany(p => p.Data.Values))
    {
        if (d is PackageDataTarget { Target: PackageTargetSpecificReference sr }) named.Add(sr.Reference.FormKey);
        if (d is PackageDataLocation { Location.Target: LocationTarget lt }) named.Add(lt.Link.FormKey);
    }
    var moved = new List<string>();
    foreach (var c in mod.Cells.Records.SelectMany(b => b.SubBlocks).SelectMany(b => b.Cells))
        foreach (var o in c.Temporary.OfType<PlacedObject>().Where(o => named.Contains(o.FormKey)).ToList())
        {
            c.Temporary.Remove(o); o.MajorRecordFlagsRaw |= 0x400; c.Persistent.Add(o); moved.Add(o.EditorID ?? $"{o.FormKey.ID:X}");
        }
    Console.WriteLine($"package targets made persistent: {moved.Count} ({string.Join(", ", moved)})");
}

mod.WriteToBinary(outPath, new BinaryWriteParameters { ModKey = ModKeyOption.CorrectToPath, MastersListContent = MastersListContentOption.Iterate, MastersListOrdering = new MastersListOrderingByLoadOrder(loadOrder) });
// Mutagen writes a message's INAM (its unused icon) with no data; vanilla's is 4 zero bytes on every MESG, and Wrye Bash fails to
// read a message without them. Set to vanilla's in the written plugin: each MESG record's empty INAM given its 4 zero bytes,
// the record's and the MESG group's sizes grown to match
Console.WriteLine($"message icons: {FixMessageIcons(outPath)} empty INAM given vanilla's 4 zero bytes");
static int FixMessageIcons(string path)
{
    var b = File.ReadAllBytes(path); var o = new List<byte>(b.Length + 256); int p = 0, n = 0;
    uint U32(int at) => BitConverter.ToUInt32(b, at);
    while (p < b.Length)
    {
        var type = System.Text.Encoding.ASCII.GetString(b, p, 4);
        if (type != "GRUP") { int len = 24 + (int)U32(p + 4); o.AddRange(new ArraySegment<byte>(b, p, len)); p += len; continue; }
        int gsz = (int)U32(p + 4);
        if (System.Text.Encoding.ASCII.GetString(b, p + 8, 4) != "MESG" || U32(p + 12) != 0) { o.AddRange(new ArraySegment<byte>(b, p, gsz)); p += gsz; continue; }
        var g = new List<byte>(gsz + 64); int r = p + 24, end = p + gsz;
        while (r < end)
        {
            int dsz = (int)U32(r + 4); uint flags = U32(r + 8);
            if (System.Text.Encoding.ASCII.GetString(b, r, 4) != "MESG" || (flags & 0x40000) != 0) { g.AddRange(new ArraySegment<byte>(b, r, 24 + dsz)); r += 24 + dsz; continue; }
            var d = new List<byte>(dsz + 4); int s = r + 24;
            while (s < r + 24 + dsz)
            {
                var st = System.Text.Encoding.ASCII.GetString(b, s, 4); int ssz = BitConverter.ToUInt16(b, s + 4);
                if (st == "XXXX") throw new Exception("FixMessageIcons: an oversized subrecord in a MESG");
                if (st == "INAM" && ssz == 0) { d.AddRange(new byte[] { (byte)'I', (byte)'N', (byte)'A', (byte)'M', 4, 0, 0, 0, 0, 0 }); n++; }
                else d.AddRange(new ArraySegment<byte>(b, s, 6 + ssz));
                s += 6 + ssz;
            }
            var hdr = new byte[24]; Array.Copy(b, r, hdr, 0, 24); BitConverter.GetBytes((uint)d.Count).CopyTo(hdr, 4);
            g.AddRange(hdr); g.AddRange(d); r += 24 + dsz;
        }
        var gh = new byte[24]; Array.Copy(b, p, gh, 0, 24); BitConverter.GetBytes((uint)(24 + g.Count)).CopyTo(gh, 4);
        o.AddRange(gh); o.AddRange(g); p += gsz;
    }
    if (n > 0) File.WriteAllBytes(path, o.ToArray());
    return n;
}
// Start-game-enabled quests that own dialogue must be listed in SEQ/<plugin>.seq or their topics can fail to appear
// (AG's EspGen, the same format: uint32 FormIDs as stored in the plugin, the top byte the plugin's own index = its
// master count). Written to npcs/build/SEQ; merge_npcs.sh puts it beside the hall's plugin.
using (var written = SkyrimMod.CreateFromBinaryOverlay(outPath, SkyrimRelease.SkyrimSE))
{
    var self = (uint)written.ModHeader.MasterReferences.Count;
    var seqQuests = written.Quests.Where(q => q.FormKey.ModKey == written.ModKey && q.Flags.HasFlag(Quest.Flag.StartGameEnabled)
        && written.DialogTopics.Any(t => t.Quest.FormKey == q.FormKey)).Select(q => q.FormKey.ID).OrderBy(id => id).ToList();
    var seqDir = Path.Combine(npcsDir, "build", "SEQ"); Directory.CreateDirectory(seqDir);
    var seqPath = Path.Combine(seqDir, Path.ChangeExtension(Path.GetFileName(outPath), ".seq"));
    using (var bw = new BinaryWriter(File.Create(seqPath))) foreach (var id in seqQuests) bw.Write((self << 24) | id);
    Console.WriteLine($"wrote SEQ/{Path.GetFileName(seqPath)}: {string.Join(", ", seqQuests.Select(id => $"0x{id:X}"))} (masters {self}: {string.Join(",", written.ModHeader.MasterReferences.Select(m => m.Master.FileName))})");
}
File.WriteAllText(Path.Combine(outDir, "recipes.json"), JsonSerializer.Serialize(new { seed, recipes }, new JsonSerializerOptions { WriteIndented = true }));
Console.WriteLine($"wrote {outPath}{(merge ? " (merged into the hall's plugin)" : "")}: {mod.Npcs.Count} NPCs, {placed} placed (next ID {mod.ModHeader.Stats.NextFormID:X}); pools: Imperial women {Pool("ImperialRace", true).Count}, bearded Nord men {Pool("NordRace", false, true).Count}");

// a clerk line's version for the Solitude site (RandomGroup)
record SiteTwin(int Of, string Text, string? UnlessDone);
// an attacker or an adventurer as the rescue's fight model reads it (the rescue block's strength table)
class RescueUnit { public string Ed = ""; public FormKey Key; public int Level; public float Hp, Mp, Dr, Hit, Interval, Chance; public string? Spell; public RescueUnit? Summon; }
