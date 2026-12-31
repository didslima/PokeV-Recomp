using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Encodings.Web;
using System.Text.Json;
using PKHeX.Core;

// zaimport --gift: what the player's own wonder cards (.wc9) hold, put into a Scarlet / Violet save through PKHeX.Core
// (issue 249). Not the game's Mystery Gift: the save is edited, so no delivery and no entry in the gift history.
//   --gift --save <main> --game <slot> --check <card.wc9>... [--lang en]   what would be added; the save isn't written
//   --gift --save <main> --game <slot> --apply <card.wc9>...              the same, written: all of the cards or none
// A Pokémon goes to the first free box slot and is registered in the Pokédex as one received in game is; items go to
// their Bag pockets. The answer is one JSON object, as --pokemon's ("ok": false and "error" on failure, exit code 1).
public static class GiftEngine
{
    private const int MaxCards = 30;

    private static readonly JsonSerializerOptions Json = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    public sealed record GiftItem(int Id, string Name, int Quantity, int Added);
    // Kind: "pokemon" or "item". Box / Slot: where the Pokémon goes. Seen / Caught: the Pokédex before this card
    public sealed record Gift(string File, int CardId, string Kind, int Species, string Name, int Level, bool Shiny,
        int Box, int Slot, bool DexCaughtBefore, bool DexCaughtAfter, bool Legal, List<GiftItem> Items);
    public sealed record Result(bool Ok, bool Written, List<Gift> Gifts);
    public sealed record Failure(bool Ok, string Error);

    private sealed class GiftException(string message) : Exception(message);

    public static int Run(string[] args)
    {
        try
        {
            Print(RunCore(args));
            return 0;
        }
        catch (GiftException e)
        {
            Print(new Failure(false, e.Message));
        }
        catch (Exception e)
        {
            Print(new Failure(false, $"unexpected error: {e.GetType().Name}: {e.Message}"));
        }
        return 1;
    }

    private static void Print(object result)
    {
        using var o = Console.OpenStandardOutput();
        JsonSerializer.Serialize(o, result, result.GetType(), Json);
        o.WriteByte((byte)'\n');
    }

    private static Result RunCore(string[] args)
    {
        string? save = null, game = null, mode = null;
        string lang = "en";
        var files = new List<string>();
        for (int i = 0; i < args.Length; i++)
        {
            string a = args[i];
            string Next() => ++i < args.Length ? args[i] : throw new GiftException($"{a} needs a value");
            switch (a)
            {
                case "--save": save = Next(); break;
                case "--game": game = Next().Trim().ToLowerInvariant(); break;
                case "--lang": lang = Next(); break;
                case "--check" or "--apply":
                    mode = mode is null ? a : throw new GiftException($"{mode} and {a} can't be combined");
                    break;
                default:
                    if (a.StartsWith("--")) throw new GiftException($"unknown argument '{a}'");
                    files.Add(a);
                    break;
            }
        }
        if (!GameLanguage.IsLanguageValid(lang)) throw new GiftException($"unsupported language '{lang}'");
        if (mode is null) throw new GiftException("one of --check, --apply is needed");
        if (string.IsNullOrWhiteSpace(save)) throw new GiftException("missing --save <path>");
        if (files.Count == 0) throw new GiftException("no wonder card given");
        if (files.Count > MaxCards) throw new GiftException($"up to {MaxCards} wonder cards at a time");

        var cards = files.Select(ReadCard).ToList();
        byte[] original = ReadFile(save, "save file", long.MaxValue);
        var gifts = Apply(original, game, cards, lang, out byte[] updated);
        if (mode == "--check") return new Result(true, false, gifts);
        if (SaveCheatEngine.WriteAtomic(save, updated) is { } err) throw new GiftException(err);
        return new Result(true, true, gifts);
    }

    private static byte[] ReadFile(string path, string what, long max)
    {
        try
        {
            var info = new FileInfo(path);
            if (!info.Exists) throw new GiftException($"{what} not found: {path}");
            if (info.Length == 0) throw new GiftException($"{what} is empty");
            if (info.Length > max) throw new GiftException($"{what} is too large");
            return File.ReadAllBytes(path);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            throw new GiftException($"failed to read {what}: {e.Message}");
        }
    }

    private static (string File, WC9 Card) ReadCard(string path)
    {
        string name = Path.GetFileName(path);
        byte[] data = ReadFile(path, "wonder card", 4096);
        if (data.Length != WC9.Size) throw new GiftException($"{name}: not a Scarlet / Violet wonder card (.wc9)");
        return (name, new WC9(data));
    }

    private static List<Gift> Apply(byte[] original, string? game, List<(string File, WC9 Card)> cards, string lang,
        out byte[] updated)
    {
        var (sav, err) = SaveCheatEngine.LoadChecked(original, game);
        if (sav is null) throw new GiftException(err);
        var before = SaveCheatEngine.LoadChecked(original, game).Sav!;
        ParseSettings.InitFromSaveFileData(sav);
        var strings = GameInfo.GetStrings(lang);

        var gifts = new List<Gift>();
        var placed = new Dictionary<(int Box, int Slot), byte[]>();
        var given = new Dictionary<int, int>();  // (item -> the count it must have afterwards)
        var bag = sav.Inventory;
        foreach (var (file, wc) in cards)
        {
            if (wc.IsEntity)
            {
                if (!sav.Personal.IsPresentInGame(wc.Species, wc.Form))
                    throw new GiftException($"{file}: this Pokémon isn't in the game");
                var (box, slot) = FreeSlot(sav);
                var pk = wc.ConvertToPKM(sav) as PK9 ?? throw new GiftException($"{file}: the card holds no Pokémon");
                if (pk.Species == 0) throw new GiftException($"{file}: the card holds no Pokémon");
                if (!wc.CanBeReceivedByVersion(pk))
                    throw new GiftException($"{file}: this card isn't for {(sav.Version == GameVersion.SL ? "Scarlet" : "Violet")}");
                pk.RefreshChecksum();
                bool egg = pk.IsEgg;
                bool caught = sav.Zukan.GetCaught(pk.Species);
                // (the default import settings: the Pokédex registers it)
                sav.SetBoxSlotAtIndex(pk, box, slot);
                var stored = (PK9)sav.GetBoxSlotAtIndex(box, slot);
                placed[(box, slot)] = stored.Data.ToArray();
                gifts.Add(new Gift(file, wc.CardID, "pokemon", pk.Species, strings.Species[pk.Species], pk.CurrentLevel,
                    pk.IsShiny, box, slot, caught, !egg && sav.Zukan.GetCaught(pk.Species),
                    new LegalityAnalysis(stored, sav.Personal, StorageSlotType.Box).Valid, []));
            }
            else if (wc.IsItem)
            {
                var items = new List<GiftItem>();
                for (int i = 0; i < 6; i++)
                {
                    int id = wc.GetItem(i), qty = wc.GetQuantity(i);
                    if (id == 0 || qty == 0) continue;
                    var pouch = bag.Pouches.FirstOrDefault(p => p.GetAllItems().Contains((ushort)id))
                        ?? throw new GiftException($"{file}: the Bag has no pocket for item {id}");
                    var slots = pouch.Items;
                    // (the item's own entry first, even at 0: one written to another slot would be overwritten by it)
                    var entry = slots.FirstOrDefault(s => s.Index == id)
                        ?? slots.FirstOrDefault(s => s.Index == 0 || s.Count == 0)
                        ?? throw new GiftException($"{file}: the Bag pocket is full");
                    int had = entry.Index == id ? entry.Count : 0;
                    int max = pouch.Type == InventoryType.KeyItems ? 1 : SaveCheatEngine.MaxStackCount;
                    int count = Math.Max(had, Math.Min(max, had + qty));
                    entry.Index = id;
                    entry.Count = count;
                    given[id] = count;
                    items.Add(new GiftItem(id, id < strings.itemlist.Length ? strings.itemlist[id] : $"#{id}", qty, count - had));
                }
                if (items.Count == 0) throw new GiftException($"{file}: the card holds no items");
                gifts.Add(new Gift(file, wc.CardID, "item", 0, "", 0, false, -1, -1, false, false, true, items));
            }
            else
                throw new GiftException($"{file}: only Pokémon and item cards can be added (not clothing or money)");
        }
        if (given.Count != 0) bag.CopyTo(sav);
        updated = sav.Write().ToArray();

        // read back from the bytes themselves, before anything goes to disk
        var after = SaveCheatEngine.TryLoadSAV9SV(updated);
        if (after is null || !after.ChecksumsValid) throw new GiftException("verification failed: checksums");
        Verify(before, after, placed, given);
        return gifts;
    }

    // the first empty box slot that isn't part of a registered battle team
    private static (int Box, int Slot) FreeSlot(SAV9SV sav)
    {
        for (int box = 0; box < sav.BoxCount; box++)
            for (int slot = 0; slot < sav.BoxSlotCount; slot++)
                if (!sav.IsBoxSlotLocked(box, slot) && sav.GetBoxSlotAtIndex(box, slot).Species == 0)
                    return (box, slot);
        throw new GiftException("the boxes are full");
    }

    private static void Verify(SAV9SV before, SAV9SV after, Dictionary<(int Box, int Slot), byte[]> placed,
        Dictionary<int, int> given)
    {
        var a = before.AllBlocks;
        var b = after.AllBlocks;
        if (a.Count != b.Count) throw new GiftException("verification failed: the save's blocks changed");
        for (int i = 0; i < a.Count; i++)  // (no event flag is touched: the game's own events stay the game's)
            if (a[i].Key != b[i].Key || a[i].Type != b[i].Type)
                throw new GiftException($"verification failed: block {a[i].Key:X8} changed");
        if (before.PartyCount != after.PartyCount) throw new GiftException("verification failed: the party's size changed");
        for (int i = 0; i < before.PartyCount; i++)
            if (!after.GetPartySlotAtIndex(i).Data.SequenceEqual(before.GetPartySlotAtIndex(i).Data))
                throw new GiftException("verification failed: the party changed");
        for (int box = 0; box < before.BoxCount; box++)
            for (int slot = 0; slot < before.BoxSlotCount; slot++)
            {
                var want = placed.TryGetValue((box, slot), out var w) ? w : before.GetBoxSlotAtIndex(box, slot).Data.ToArray();
                if (!after.GetBoxSlotAtIndex(box, slot).Data.SequenceEqual(want))
                    throw new GiftException($"verification failed: box {box}, slot {slot}");
            }
        foreach (var (id, count) in given)
            if (!after.Inventory.Pouches.Any(p => p.Items.Any(x => x.Index == id && x.Count == count)))
                throw new GiftException($"verification failed: item {id}");
    }
}
