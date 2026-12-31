using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using PKHeX.Core;

// The clothing cheat: the wardrobe's items by category, all colours or one of each model (ClothingTable), in the
// colours the player picks, and taken back again. Only what it added is ever taken: the ids are written down in clothing_unlocked.txt beside `main` (it travels with
// save_0: exports, backups, restores), so what the player bought or was given stays. The piece being worn stays too.
// Only the eight wardrobe blocks are written, and never an event flag.
public static class ClothingEngine
{
    public const string Id = "clothing";
    public const string RecordName = "clothing_unlocked.txt";

    // The launcher sends the choice as the cheat's quantity: 512 | (one colour of each << 8) | category bits.
    public const int SpecBase = 512, SpecOneColour = 256, SpecMask = 255;

    // The colours go beside it, as 32768 | bits (ClothingTable's): the ones never to add, and the ones wanted. An item with
    // a refused colour stays out, whatever else it has; with any colour wanted, so does one that has none of them.
    public const string NoId = "clothing_no", WantId = "clothing_want";
    public const int ColourBase = 32768, ColourMask = ColourBase - 1;

    // The categories' blocks (PKHeX SaveBlockAccessor9SV), in the launcher's bit order.
    private static readonly uint[] Blocks =
    {
        0x860CD8FB, // hats
        0xCBA20ED5, // glasses
        0x581667B1, // gloves
        0x5D6F8110, // bags
        0x0221A618, // shoes
        0xD186222E, // legwear
        0x78FF2CB2, // uniforms
        0xED0AC675, // Rotom Phone cases
    };

    private const uint KWornClothing = 0x64235B3D, KWornPhoneCase = 0x1433CED7;  // u64 hashes, not ids
    private const uint Empty = ushort.MaxValue;                                   // an unused entry: id 0xFFFF, flags 0

    private sealed record Record(uint Trainer, int Mask, bool OneColour, int No, int Want, HashSet<ushort> Ids);

    public static SaveCheatEngine.ApplyResult Query(string savePath, string? game)
    {
        try
        {
            if (!File.Exists(savePath))
                return new(false, $"save file not found: {savePath}");
            var (sav, err) = SaveCheatEngine.LoadChecked(File.ReadAllBytes(savePath), game);
            if (sav is null)
                return new(false, err);
            var rec = ReadRecord(RecordPath(savePath), sav.ID32);
            return new(true, string.Format(CultureInfo.InvariantCulture,
                "state: cats={0} one={1} added={2} no={3} want={4} pool={5}",
                rec?.Mask ?? 0, rec is null || rec.OneColour ? 1 : 0, rec?.Ids.Count ?? 0, rec?.No ?? 0, rec?.Want ?? 0,
                Pool(File.ReadAllBytes(savePath), sav, rec)));
        }
        catch (Exception e)
        {
            return new(false, $"failed to read the wardrobe: {e.Message}");
        }
    }

    // What could be added to this save, for the launcher to count as the boxes change: "category:model:colours:has:n;",
    // has: the player has a colour of that model already (one colour of each adds none).
    private static string Pool(byte[] bytes, SAV9SV sav, Record? rec)
    {
        var table = ClothingTable.Items.GroupBy(i => i.Id).ToDictionary(g => g.Key, g => g.First());
        var worn = Worn(sav);
        var offered = Offered(bytes, sav.Gender);
        var groups = new SortedDictionary<(int Cat, int Model, int Colours, int Has), int>();
        for (int c = 0; c < Blocks.Length; c++)
        {
            var present = Entries(sav.Accessor.GetBlock(Blocks[c]).Data).Select(e => e.Id).ToHashSet();
            var mine = present.Where(id => rec?.Ids.Contains(id) == true).ToHashSet();
            var has = present.Where(id => (!mine.Contains(id) || IsWorn(id, worn)) && table.ContainsKey(id))
                             .Select(id => table[id].Model).ToHashSet();
            foreach (var id in offered[c])
            {
                if (present.Contains(id) && !mine.Contains(id) || !table.TryGetValue(id, out var item))
                    continue;
                var key = (c, (int)item.Model, (int)item.Colours, has.Contains(item.Model) ? 1 : 0);
                groups[key] = groups.GetValueOrDefault(key) + 1;
            }
        }
        return groups.Count == 0 ? "-" : string.Concat(groups.Select(g => string.Format(CultureInfo.InvariantCulture,
            "{0}:{1}:{2}:{3}:{4};", g.Key.Cat, g.Key.Model, g.Key.Colours, g.Key.Has, g.Value)));
    }

    private static bool IsWorn(ushort id, HashSet<ulong> worn) => ClothingTable.Items.Any(i => i.Id == id && worn.Contains(i.Worn));

    public static SaveCheatEngine.ApplyResult Apply(string savePath, string? game, int spec, int no = 0, int want = 0)
    {
        try
        {
            return ApplyChecked(savePath, game, spec & SpecMask, (spec & SpecOneColour) != 0, no & ColourMask, want & ColourMask);
        }
        catch (Exception e)
        {
            return new(false, $"failed to edit the wardrobe: {e.Message}");
        }
    }

    private static SaveCheatEngine.ApplyResult ApplyChecked(string savePath, string? game, int mask, bool oneColour, int no, int want)
    {
        if (!File.Exists(savePath))
            return new(false, $"save file not found: {savePath}");
        var original = File.ReadAllBytes(savePath);
        var (sav, err) = SaveCheatEngine.LoadChecked(original, game);
        if (sav is null)
            return new(false, err);

        var recordPath = RecordPath(savePath);
        var old = ReadRecord(recordPath, sav.ID32);
        var worn = Worn(sav);
        var table = ClothingTable.Items.ToLookup(i => i.Id);  // (an id can have two rows: 5422)
        var rows = ClothingTable.Items.GroupBy(i => i.Id).ToDictionary(g => g.Key, g => g.First());
        var offered = Offered(original, sav.Gender);

        var ours = new HashSet<ushort>();
        var wanted = new byte[Blocks.Length][];
        int added = 0, removed = 0;
        for (int c = 0; c < Blocks.Length; c++)
        {
            var data = sav.Accessor.GetBlock(Blocks[c]).Data;
            var entries = Entries(data);
            var present = entries.Select(e => e.Id).ToHashSet();
            var mine = present.Where(id => old?.Ids.Contains(id) == true).ToHashSet();
            var kept = mine.Where(id => table[id].Any(i => worn.Contains(i.Worn))).ToHashSet();

            var target = new List<ushort>();
            if ((mask & (1 << c)) != 0)
            {
                // A model the player has a colour of already (their own, or the one they wear) needs no other.
                var had = present.Where(id => !mine.Contains(id) || kept.Contains(id))
                                 .Where(rows.ContainsKey).Select(id => rows[id].Model).ToHashSet();
                // By id: one colour of each takes the first that is allowed.
                foreach (var id in offered[c])
                {
                    if (present.Contains(id) && !mine.Contains(id))
                        continue;
                    bool known = rows.TryGetValue(id, out var item);
                    if (known && ((item.Colours & no) != 0 || want != 0 && (item.Colours & want) == 0))
                        continue;
                    if (!oneColour || !known || had.Add(item.Model))
                        target.Add(id);
                }
                target.Sort();
            }

            var after = target.Concat(kept).ToHashSet();
            var list = entries.Where(e => !mine.Contains(e.Id) || after.Contains(e.Id)).ToList();
            foreach (var id in target.Where(id => !present.Contains(id)))
                list.Add((id, 0)); // (not marked new: a thousand "new" badges)
            if (list.Count > data.Length / 8)
                return new(false, "the wardrobe has no room for all of these; nothing was changed");

            removed += mine.Count(id => !after.Contains(id));
            added += target.Count(id => !present.Contains(id));
            ours.UnionWith(after);
            wanted[c] = list.Count == entries.Count && list.SequenceEqual(entries) ? data.ToArray() : Pack(list, data.Length);
        }

        var next = new Record(sav.ID32, mask, oneColour, no, want, ours);
        string done = $"wardrobe: {added} item(s) added, {removed} removed";
        if (added == 0 && removed == 0)
        {
            WriteRecord(recordPath, next);
            return new(true, done);
        }

        var before = Snapshot(sav);
        for (int c = 0; c < Blocks.Length; c++)
        {
            wanted[c].CopyTo(sav.Accessor.GetBlock(Blocks[c]).Data);
            before[Blocks[c]] = before[Blocks[c]] with { Data = Convert.ToHexString(wanted[c]) };
        }
        var updated = SaveCheatEngine.Serialize(sav);
        var verified = SaveCheatEngine.TryLoadSAV9SV(updated);
        if (verified is null || !verified.ChecksumsValid)
            return new(false, "post-write save checksum verification failed");
        var reread = Snapshot(verified);
        if (reread.Count != before.Count || before.Any(kv => !reread.TryGetValue(kv.Key, out var v) || v != kv.Value))
            return new(false, "post-write verification failed: something but the wardrobe changed");

        // The ids are written down before the save is: a save with items the record lacks could never be cleaned.
        var union = new HashSet<ushort>(ours);
        if (old is not null)
            union.UnionWith(old.Ids);
        WriteRecord(recordPath, next with { Ids = union });
        if (SaveCheatEngine.WriteAtomic(savePath, updated) is { } writeErr)
        {
            WriteRecord(recordPath, old ?? next with { Mask = 0, Ids = new HashSet<ushort>() });
            return new(false, writeErr);
        }
        WriteRecord(recordPath, next);
        return new(true, done);
    }

    // What PKHeX unlocks for this gender, by category: its routine run on a second copy of the save, wardrobe emptied.
    private static List<ushort>[] Offered(byte[] original, byte gender)
    {
        var blank = SaveCheatEngine.TryLoadSAV9SV(original) ?? throw new InvalidDataException("save could not be re-read");
        foreach (var key in Blocks)
        {
            var data = blank.Accessor.GetBlock(key).Data;
            Pack(new List<(ushort, uint)>(), data.Length).CopyTo(data);
        }
        PlayerFashionUnlock9.UnlockBase(blank.Blocks, gender);
        return Blocks.Select(key => Entries(blank.Accessor.GetBlock(key).Data).Select(e => e.Id).Order().ToList()).ToArray();
    }

    private static List<(ushort Id, uint Flags)> Entries(ReadOnlySpan<byte> data)
    {
        var list = new List<(ushort, uint)>();
        for (int o = 0; o + 8 <= data.Length; o += 8)
        {
            uint id = BinaryPrimitives.ReadUInt32LittleEndian(data[o..]);
            if (id < Empty)
                list.Add(((ushort)id, BinaryPrimitives.ReadUInt32LittleEndian(data[(o + 4)..])));
        }
        return list;
    }

    private static byte[] Pack(List<(ushort Id, uint Flags)> list, int size)
    {
        var data = new byte[size];
        for (int i = 0; i < size / 8; i++)
        {
            var (id, flags) = i < list.Count ? (list[i].Id, list[i].Flags) : (Empty, 0u);
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(i * 8), id);
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(i * 8 + 4), flags);
        }
        return data;
    }

    private static HashSet<ulong> Worn(SAV9SV sav)
    {
        var worn = new HashSet<ulong>();
        foreach (var key in new[] { KWornClothing, KWornPhoneCase })
        {
            var data = sav.Accessor.GetBlock(key).Data;
            for (int o = 0; o + 8 <= data.Length; o += 8)
                worn.Add(BinaryPrimitives.ReadUInt64LittleEndian(data[o..]));
        }
        return worn;
    }

    private static Dictionary<uint, (SCTypeCode Type, string Data)> Snapshot(SAV9SV sav) =>
        sav.AllBlocks.ToDictionary(b => b.Key, b => (Type: b.Type, Data: Convert.ToHexString(b.Data)));

    private static string RecordPath(string savePath) =>
        Path.Combine(Path.GetDirectoryName(Path.GetFullPath(savePath)) ?? ".", RecordName);

    // Null: none, damaged, or another trainer's (then nothing counts as ours, and nothing is taken away).
    private static Record? ReadRecord(string path, uint trainer)
    {
        if (!File.Exists(path))
            return null;
        var parts = File.ReadAllText(path).Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        // "v1 trainer categories one|all ids..."; v2 has the colours not wanted and wanted before the ids
        int head = parts.Length > 0 && parts[0] == "v2" ? 6 : 4;
        if (parts.Length < head || (parts[0] != "v1" && parts[0] != "v2") || !uint.TryParse(parts[1], out var tid)
            || tid != trainer || !int.TryParse(parts[2], out var mask) || (parts[3] != "one" && parts[3] != "all"))
            return null;
        int no = 0, want = 0;
        if (head == 6 && (!int.TryParse(parts[4], out no) || !int.TryParse(parts[5], out want)))
            return null;
        var ids = new HashSet<ushort>();
        foreach (var p in parts.Skip(head))
        {
            if (!ushort.TryParse(p, out var id))
                return null;
            ids.Add(id);
        }
        return new Record(tid, mask & SpecMask, parts[3] == "one", no & ColourMask, want & ColourMask, ids);
    }

    private static void WriteRecord(string path, Record r)
    {
        var text = string.Format(CultureInfo.InvariantCulture, "v2 {0} {1} {2} {3} {4}\n{5}\n", r.Trainer, r.Mask,
            r.OneColour ? "one" : "all", r.No, r.Want, string.Join(' ', r.Ids.Order()));
        File.WriteAllText(path + ".tmp", text);
        File.Move(path + ".tmp", path, overwrite: true);
    }
}
