// Makes a built plugin localized, as Skyrim.esm and the Creation Club plugins are: its text moves out of the plugin into
// Strings/<plugin>_<Language>.STRINGS, .DLSTRINGS and .ILSTRINGS, so a translation ships those files and never a copy of the
// plugin (a translated copy of an older version replaces every record of the newer one: the hall's doors went missing that way).
//   dotnet run -- <plain plugin> <out dir>       writes <out dir>/<plugin> and <out dir>/Strings/<plugin>_<Language>.*
//
// 1. Mutagen writes the plugin localized. Its string IDs are numbered in write order, so one record added anywhere would move
//    every ID after it, and a translation made for the version before would put its lines on the wrong text.
// 2. So each string is given an ID of its own: a hash of the record's type and FormID, the field's signature and its count in the
//    record. The same field keeps the same ID in every build; a translation made for an older version still fits every line that
//    is still there, and a new line shows blank in it until the translation is updated. Two keys on one ID stop the build.
//    The pass checks every other byte of the plugin against the plain one as it goes: only string fields may differ.
// 3. English files, and a copy of them for each other language the game ships in (a localized plugin with no file for the
//    game's language shows its names blank). A translation replaces the copy for its language.
// 4. Mutagen reads the result back in every language and each record must equal the plain plugin's.
using System.Buffers.Binary;
using System.IO.Compression;
using System.Text;
using Mutagen.Bethesda;
using Mutagen.Bethesda.Plugins;
using Mutagen.Bethesda.Plugins.Binary.Parameters;
using Mutagen.Bethesda.Plugins.Records;
using Mutagen.Bethesda.Skyrim;
using Mutagen.Bethesda.Strings;
using Mutagen.Bethesda.Strings.DI;

if (args.Length != 2) { Console.Error.WriteLine("usage: Localize <plain plugin> <out dir>"); return 2; }
var plainPath = Path.GetFullPath(args[0]);
var outDir = Path.GetFullPath(args[1]);
var name = Path.GetFileName(plainPath);
var modKey = ModKey.FromFileName(name);
Language[] languages = [Language.English, Language.French, Language.German, Language.Italian, Language.Spanish, Language.Polish,
    Language.Russian, Language.Japanese, Language.Chinese];
StringsSource[] sources = [StringsSource.Normal, StringsSource.DL, StringsSource.IL];
var fs = new System.IO.Abstractions.FileSystem();

try
{
    // ---- 1. Mutagen's localized write, in a work folder
    var work = Path.Combine(outDir, ".localize-work");
    if (Directory.Exists(work)) Directory.Delete(work, true);
    Directory.CreateDirectory(work);
    var mutPath = Path.Combine(work, name);
    {
        var mod = SkyrimMod.CreateFromBinary(plainPath, SkyrimRelease.SkyrimSE);
        mod.UsingLocalization = true;
        using var sw = new StringsWriter(GameRelease.SkyrimSE, modKey, Path.Combine(work, "Strings"), MutagenEncoding.Default, fs);
        mod.WriteToBinary(mutPath, new BinaryWriteParameters
        {
            ModKey = ModKeyOption.CorrectToPath,
            MastersListContent = MastersListContentOption.NoCheck,
            // the plain plugin's master order (left to itself Mutagen sorts them, and every FormID would name another master)
            MastersListOrdering = new MastersListOrderingByLoadOrder(mod.ModHeader.MasterReferences.Select(m => m.Master).ToList()),
            StringsWriter = sw,
        });
    }
    var mutTables = sources.ToDictionary(s => s, s => ReadTable(Path.Combine(work, "Strings", StringsUtility.GetFileName(StringsLanguageFormat.FullName, modKey, Language.English, s)), s));

    // ---- 2. each string its own ID; nothing else may differ from the plain plugin
    var plain = Parse(File.ReadAllBytes(plainPath));
    var loc = Parse(File.ReadAllBytes(mutPath));
    var byKey = Flatten(plain).Where(n => !n.Grup).ToDictionary(n => (n.Type, n.FormId));
    var ids = new Dictionary<uint, string>();
    var tables = sources.ToDictionary(s => s, _ => new SortedDictionary<uint, byte[]>());
    var used = sources.ToDictionary(s => s, _ => new HashSet<uint>());
    int records = 0, strings = 0;
    foreach (var r in Flatten(loc).Where(n => !n.Grup))
    {
        records++;
        if (!byKey.TryGetValue((r.Type, r.FormId), out var p)) throw new Fail($"{r.Type} {r.FormId:X8}: in Mutagen's write, not in the plain plugin");
        if (r.Type == "TES4") { CheckHeader(p, r); continue; }
        var sl = Subs(r.Data); var sp = Subs(p.Data);
        if (sl.Count != sp.Count || sl.Zip(sp).Any(z => z.First.Sig != z.Second.Sig))
            throw new Fail($"{r.Type} {r.FormId:X8}: its fields are not the plain plugin's ({string.Join(",", sp.Select(x => x.Sig))} -> {string.Join(",", sl.Select(x => x.Sig))})");
        var occ = new Dictionary<string, int>();
        for (int i = 0; i < sl.Count; i++)
        {
            var a = r.Data.AsSpan(sl[i].Off, sl[i].Len); var b = p.Data.AsSpan(sp[i].Off, sp[i].Len);
            if (a.SequenceEqual(b)) continue;
            var text = b.ToArray(); int z = Array.IndexOf(text, (byte)0); if (z >= 0) text = text[..z];
            if (sl[i].Len != 4) throw new Fail($"{r.Type} {r.FormId:X8} {sl[i].Sig}: differs from the plain plugin and is not a string ID");
            var mid = BinaryPrimitives.ReadUInt32LittleEndian(a);
            var occN = occ.TryGetValue(sl[i].Sig, out var o_) ? o_ : 0; occ[sl[i].Sig] = occN + 1;
            if (mid == 0) { if (text.Length != 0) throw new Fail($"{r.Type} {r.FormId:X8} {sl[i].Sig}: ID 0 for a text"); continue; }
            var src = sources.Where(s => mutTables[s].TryGetValue(mid, out var t) && t.AsSpan().SequenceEqual(text)).Cast<StringsSource?>().FirstOrDefault()
                ?? throw new Fail($"{r.Type} {r.FormId:X8} {sl[i].Sig}: Mutagen's string {mid} is not the plain plugin's text");
            used[src].Add(mid);
            var key = $"{r.Type}|{r.FormId:X8}|{sl[i].Sig}|{occN}";
            var id = Fnv(key);
            if (ids.TryGetValue(id, out var other)) throw new Fail($"string ID {id:X8} for both {other} and {key}: change the hash's salt");
            ids[id] = key;
            BinaryPrimitives.WriteUInt32LittleEndian(r.Data.AsSpan(sl[i].Off, 4), id);
            r.Dirty = true;
            tables[src][id] = text;
            strings++;
        }
    }
    foreach (var s in sources)
        if (mutTables[s].Keys.Except(used[s]).FirstOrDefault() is var left && left != 0) throw new Fail($"Mutagen's {s} string {left} was given to no field");

    // ---- 3. the plugin and its Strings files, a copy for every language
    var strDir = Path.Combine(outDir, "Strings");
    Directory.CreateDirectory(strDir);
    foreach (var f in Directory.GetFiles(strDir, Path.GetFileNameWithoutExtension(name) + "_*")) File.Delete(f);
    var outPath = Path.Combine(outDir, name);
    using (var o = File.Create(outPath)) foreach (var n in loc) Emit(n, o);
    var english = MutagenEncoding.Default.GetEncoding(GameRelease.SkyrimSE, Language.English);
    int nonAscii = tables.Values.Sum(t => t.Values.Count(v => v.Any(c => c >= 0x80)));
    foreach (var lang in languages)
    {
        var enc = MutagenEncoding.Default.GetEncoding(GameRelease.SkyrimSE, lang);
        foreach (var s in sources)
            WriteTable(Path.Combine(strDir, StringsUtility.GetFileName(StringsLanguageFormat.FullName, modKey, lang, s)), s,
                tables[s].ToDictionary(kv => kv.Key, kv => lang == Language.English || kv.Value.All(c => c < 0x80) ? kv.Value : Encode(enc, english.GetString(kv.Value))));
    }
    Directory.Delete(work, true);

    // ---- 4. read back by Mutagen, every language: each record equals the plain plugin's
    // (Mutagen reads it with its Strings files, in each language, and writes it plain again: every record, decompressed, must be
    //  the plain plugin's to the byte. Another language's copy only where every text is ASCII, the same bytes in every code page.)
    var plainRecs = Flatten(plain).Where(n => !n.Grup && n.Type != "TES4").ToDictionary(n => (n.Type, n.FormId));
    foreach (var lang in languages.Where(l => l == Language.English || nonAscii == 0))
    {
        var lm = SkyrimMod.CreateFromBinary(outPath, SkyrimRelease.SkyrimSE, new BinaryReadParameters
        { StringsParam = new StringsReadParameters { StringsFolderOverride = strDir, TargetLanguage = lang } });
        if (!lm.UsingLocalization) throw new Fail("the written plugin is not flagged localized");
        lm.UsingLocalization = false;
        var back = Path.Combine(outDir, ".localize-back");
        Directory.CreateDirectory(back);
        var backPath = Path.Combine(back, name);
        lm.WriteToBinary(backPath, new BinaryWriteParameters
        {
            ModKey = ModKeyOption.CorrectToPath,
            MastersListContent = MastersListContentOption.NoCheck,
            MastersListOrdering = new MastersListOrderingByLoadOrder(lm.ModHeader.MasterReferences.Select(m => m.Master).ToList()),
            TargetLanguageOverride = lang,
        });
        var again = Flatten(Parse(File.ReadAllBytes(backPath))).Where(n => !n.Grup && n.Type != "TES4").ToList();
        Directory.Delete(back, true);
        if (again.Count != plainRecs.Count) throw new Fail($"{lang}: {again.Count} records read back, the plain plugin has {plainRecs.Count}");
        foreach (var r in again)
        {
            if (!plainRecs.TryGetValue((r.Type, r.FormId), out var p)) throw new Fail($"{r.Type} {r.FormId:X8} ({lang}): read back, not in the plain plugin");
            if (!r.Data.AsSpan().SequenceEqual(p.Data) || r.Head[8..12].AsSpan().SequenceEqual(p.Head.AsSpan(8, 4)) == false)
            {
                var sr = Subs(r.Data); var sp = Subs(p.Data);
                var at = sr.Zip(sp).FirstOrDefault(z => z.First.Sig != z.Second.Sig || !r.Data.AsSpan(z.First.Off, z.First.Len).SequenceEqual(p.Data.AsSpan(z.Second.Off, z.Second.Len)));
                throw new Fail($"{r.Type} {r.FormId:X8} ({lang}): read back and written plain, it is not the plain plugin's (at {at.First?.Sig ?? "the record flags or field count"})");
            }
        }
    }
    Console.WriteLine($"localized {name}: {records} records, {strings} strings ({string.Join(", ", sources.Select(s => $"{s} {tables[s].Count}"))}), " +
        $"{nonAscii} with letters outside ASCII; Strings in {languages.Length} languages; read back equal to the plain plugin");
    return 0;
}
catch (Fail f)
{
    Console.Error.WriteLine($"LOCALIZE FAILED: {name}: {f.Message}");
    return 1;
}

static void CheckHeader(Node plain, Node loc)
{
    var pf = BinaryPrimitives.ReadUInt32LittleEndian(plain.Head.AsSpan(8)); var lf = BinaryPrimitives.ReadUInt32LittleEndian(loc.Head.AsSpan(8));
    if (lf != (pf | 0x80)) throw new Fail($"header flags {pf:X} became {lf:X}: only the localized flag (0x80) may be added");
    if (!plain.Data.AsSpan().SequenceEqual(loc.Data))
    {
        var sp = Subs(plain.Data); var sl = Subs(loc.Data);
        var diff = sp.Zip(sl).Where(z => z.First.Sig != z.Second.Sig || !plain.Data.AsSpan(z.First.Off, z.First.Len).SequenceEqual(loc.Data.AsSpan(z.Second.Off, z.Second.Len)))
            .Select(z => $"{z.First.Sig} {Convert.ToHexString(plain.Data, z.First.Off, Math.Min(z.First.Len, 16))} -> {z.Second.Sig} {Convert.ToHexString(loc.Data, z.Second.Off, Math.Min(z.Second.Len, 16))}");
        throw new Fail($"the header's fields changed ({sp.Count} -> {sl.Count} fields): {string.Join("; ", diff)}");
    }
}

static uint Fnv(string s)
{
    uint h = 2166136261;
    foreach (var c in Encoding.UTF8.GetBytes("ag-strings-1|" + s)) { h ^= c; h *= 16777619; }
    return h == 0 ? 1 : h;
}

static byte[] Encode(IMutagenEncoding e, string s)
{
    var b = new byte[e.GetByteCount(s)];
    e.GetBytes(s, b);
    return b;
}

static Dictionary<uint, byte[]> ReadTable(string path, StringsSource s)
{
    var d = new Dictionary<uint, byte[]>();
    if (!File.Exists(path)) return d;
    var b = File.ReadAllBytes(path);
    var count = BinaryPrimitives.ReadUInt32LittleEndian(b); var data = 8 + (int)count * 8;
    for (int i = 0; i < count; i++)
    {
        var id = BinaryPrimitives.ReadUInt32LittleEndian(b.AsSpan(8 + i * 8)); var off = data + (int)BinaryPrimitives.ReadUInt32LittleEndian(b.AsSpan(12 + i * 8));
        if (s != StringsSource.Normal) off += 4;
        var end = Array.IndexOf(b, (byte)0, off);
        d[id] = b[off..end];
    }
    return d;
}

static void WriteTable(string path, StringsSource s, Dictionary<uint, byte[]> t)
{
    using var data = new MemoryStream();
    var dir = new List<(uint, uint)>();
    foreach (var (id, text) in t.OrderBy(kv => kv.Key))
    {
        dir.Add((id, (uint)data.Length));
        if (s != StringsSource.Normal) data.Write(BitConverter.GetBytes((uint)text.Length + 1));
        data.Write(text); data.WriteByte(0);
    }
    using var o = File.Create(path);
    o.Write(BitConverter.GetBytes((uint)dir.Count)); o.Write(BitConverter.GetBytes((uint)data.Length));
    foreach (var (id, off) in dir) { o.Write(BitConverter.GetBytes(id)); o.Write(BitConverter.GetBytes(off)); }
    data.Position = 0; data.CopyTo(o);
}

static List<Node> Parse(byte[] b)
{
    var top = new List<Node>();
    void Walk(int o, int end, List<Node> into)
    {
        while (o < end)
        {
            var head = b[o..(o + 24)];
            var type = Encoding.ASCII.GetString(head, 0, 4);
            var size = (int)BinaryPrimitives.ReadUInt32LittleEndian(head.AsSpan(4));
            if (type == "GRUP") { var g = new Node { Grup = true, Head = head, Type = type }; into.Add(g); Walk(o + 24, o + size, g.Kids); o += size; continue; }
            var raw = b[(o + 24)..(o + 24 + size)];
            var flags = BinaryPrimitives.ReadUInt32LittleEndian(head.AsSpan(8));
            var n = new Node { Head = head, Type = type, FormId = BinaryPrimitives.ReadUInt32LittleEndian(head.AsSpan(12)), Raw = raw, Compressed = (flags & 0x40000) != 0 };
            if (n.Compressed)
            {
                using var z = new ZLibStream(new MemoryStream(raw, 4, raw.Length - 4), CompressionMode.Decompress);
                using var m = new MemoryStream(); z.CopyTo(m); n.Data = m.ToArray();
                if (n.Data.Length != (int)BinaryPrimitives.ReadUInt32LittleEndian(raw)) throw new Fail($"{type} {n.FormId:X8}: its compressed size does not match");
            }
            else n.Data = raw;
            into.Add(n);
            o += 24 + size;
        }
    }
    Walk(0, b.Length, top);
    return top;
}

static IEnumerable<Node> Flatten(IEnumerable<Node> ns)
{
    foreach (var n in ns) { yield return n; foreach (var k in Flatten(n.Kids)) yield return k; }
}

static List<Sub> Subs(byte[] d)
{
    var l = new List<Sub>(); int o = 0; int big = -1;
    while (o < d.Length)
    {
        var sig = Encoding.ASCII.GetString(d, o, 4); int len = BinaryPrimitives.ReadUInt16LittleEndian(d.AsSpan(o + 4)); o += 6;
        if (sig == "XXXX") { big = (int)BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(o)); l.Add(new Sub(sig, o, len)); o += len; continue; }
        if (big >= 0) { len = big; big = -1; }
        l.Add(new Sub(sig, o, len)); o += len;
    }
    return l;
}

static void Emit(Node n, Stream o)
{
    if (n.Grup)
    {
        using var m = new MemoryStream();
        foreach (var k in n.Kids) Emit(k, m);
        var h = (byte[])n.Head.Clone(); BinaryPrimitives.WriteUInt32LittleEndian(h.AsSpan(4), (uint)(24 + m.Length));
        o.Write(h); m.Position = 0; m.CopyTo(o);
        return;
    }
    var data = n.Raw;
    if (n.Dirty)
    {
        if (n.Compressed)
        {
            using var m = new MemoryStream();
            m.Write(BitConverter.GetBytes((uint)n.Data.Length));
            using (var z = new ZLibStream(m, CompressionLevel.Optimal, true)) z.Write(n.Data);
            data = m.ToArray();
        }
        else data = n.Data;
    }
    var head = (byte[])n.Head.Clone(); BinaryPrimitives.WriteUInt32LittleEndian(head.AsSpan(4), (uint)data.Length);
    o.Write(head); o.Write(data);
}

class Node
{
    public bool Grup; public byte[] Head = []; public string Type = ""; public uint FormId; public byte[] Raw = []; public byte[] Data = [];
    public bool Compressed; public bool Dirty; public List<Node> Kids = [];
}
record Sub(string Sig, int Off, int Len);
class Fail(string m) : Exception(m);
