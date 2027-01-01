using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Encodings.Web;
using System.Text.Json;
using PKHeX.Core;

// zaimport --gift: what the player's own wonder cards (.wc9) and Pokémon files (.pk9, older .pk* and the like) hold,
// put into a Scarlet / Violet save through PKHeX.Core (issues 249 and 314). Not the game's Mystery Gift: the save is
// edited, so no delivery and no entry in the gift history.
//   --gift --save <main> --game <slot> --check <file>... [--party] [--lang en]   what would be added; nothing written
//   --gift --save <main> --game <slot> --apply <file>... [--party]              the same, written: all of them or none
// A Pokémon goes to the first free box slot (--party: to the party while it has room) and is registered in the Pokédex
// as one received in game is; items go to their Bag pockets. An older game's file is converted by PKHeX; one it can't
// convert, or whose species / form isn't in Scarlet / Violet, is refused. An illegal one is only reported ("legal",
// "issues"), as the editor does. The answer is one JSON object, as --pokemon's ("ok": false and "error" on failure,
// exit code 1).
public static class GiftEngine
{
    private const int MaxCards = 30;

    private static readonly JsonSerializerOptions Json = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    public sealed record GiftItem(int Id, string Name, int Quantity, int Added);
    // Kind: "pokemon" or "item". Box / Slot: where the Pokémon goes (box -1: the party). DexCaught: the Pokédex before
    // and after. From: the format a Pokémon file was converted from ("pk8"), "" for a .pk9 or a card. ItemRemoved: it
    // held an item Scarlet / Violet can't hold
    public sealed record Gift(string File, int CardId, string Kind, int Species, string Name, int Level, bool Shiny,
        int Box, int Slot, bool DexCaughtBefore, bool DexCaughtAfter, bool Legal, List<GiftItem> Items,
        string[] Issues, string From, bool ItemRemoved);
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
        bool party = false;
        for (int i = 0; i < args.Length; i++)
        {
            string a = args[i];
            string Next() => ++i < args.Length ? args[i] : throw new GiftException($"{a} needs a value");
            switch (a)
            {
                case "--save": save = Next(); break;
                case "--game": game = Next().Trim().ToLowerInvariant(); break;
                case "--lang": lang = Next(); break;
                case "--party": party = true; break;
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
        if (files.Count == 0) throw new GiftException("no wonder card or Pokémon file given");
        if (files.Count > MaxCards) throw new GiftException($"up to {MaxCards} files at a time");

        var cards = files.Select(ReadInput).ToList();
        byte[] original = ReadFile(save, "save file", long.MaxValue);
        var gifts = Apply(original, game, cards, party, lang, out byte[] updated);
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

    // a wonder card (Card) or a Pokémon file (Mon), told apart by the file's extension
    private sealed record Input(string File, WC9? Card, PKM? Mon);

    private static readonly string[] MonExtensions =
        ["pk1", "pk2", "sk2", "pk3", "ck3", "xk3", "pk4", "bk4", "rk4", "pk5", "pk6", "pk7", "pb7", "pk8", "pa8", "pb8",
         "pk9", "pa9"];

    private static Input ReadInput(string path)
    {
        string name = Path.GetFileName(path);
        string ext = Path.GetExtension(path).TrimStart('.').ToLowerInvariant();
        bool mon = MonExtensions.Contains(ext);
        byte[] data = ReadFile(path, mon ? "Pokémon file" : "wonder card", 4096);
        if (!mon)
        {
            if (data.Length != WC9.Size) throw new GiftException($"{name}: not a Scarlet / Violet wonder card (.wc9)");
            return new Input(name, new WC9(data), null);
        }
        var pk = EntityFormat.GetFromBytes(data, EntityFileExtension.GetContextFromExtension(ext));
        if (pk is null || pk.Species == 0 || !pk.ChecksumValid)
            throw new GiftException($"{name}: not a Pokémon file, or a damaged one");
        return new Input(name, null, pk);
    }

    // The file's Pokémon as Scarlet / Violet's own (PK9), or why it can't be one
    private static PK9 Convert(SAV9SV sav, string file, PKM source, GameStrings strings)
    {
        string Missing(PKM p) => $"{file}: {(p.Species < strings.Species.Count ? strings.Species[p.Species] : $"#{p.Species}")}" +
            $"{(p.Form == 0 ? "" : " (this form)")} isn't in Scarlet / Violet";
        EntityConverter.AllowIncompatibleConversion = EntityCompatibilitySetting.DisallowIncompatible;
        var made = EntityConverter.ConvertToType(source, typeof(PK9), out var result);
        if (made is not PK9 pk)
        {
            if (result == EntityConverterResult.IncompatibleSpecies || !sav.Personal.IsPresentInGame(source.Species, source.Form))
                throw new GiftException(Missing(source));
            throw new GiftException($"{file}: a .{source.Extension} Pokémon can't be converted to Scarlet / Violet");
        }
        if (!sav.Personal.IsPresentInGame(pk.Species, pk.Form)) throw new GiftException(Missing(pk));
        if (FormInfo.IsBattleOnlyForm(pk.Species, pk.Form, 9))
            throw new GiftException($"{file}: this form only exists during a battle");
        if (new[] { pk.Move1, pk.Move2, pk.Move3, pk.Move4 }.Any(m => m > sav.MaxMoveID))
            throw new GiftException($"{file}: it knows a move that isn't in Scarlet / Violet");
        return pk;
    }

    private static List<Gift> Apply(byte[] original, string? game, List<Input> cards, bool party, string lang,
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

        // one Pokémon into the first free slot, and what the player is told about it
        Gift Place(string file, int cardId, PK9 pk, string from, bool itemRemoved)
        {
            var (box, slot) = party && sav.PartyCount < 6 ? (PokemonEditEngine.PartyBox, sav.PartyCount) : FreeSlot(sav);
            bool inParty = box == PokemonEditEngine.PartyBox;
            if (inParty || !pk.PartyStatsPresent) pk.ResetPartyStats();
            pk.RefreshChecksum();
            bool egg = pk.IsEgg;
            bool caught = sav.Zukan.GetCaught(pk.Species);
            // (the default import settings: the Pokédex registers it, and one of another trainer's is handled by this one)
            if (inParty) sav.SetPartySlotAtIndex(pk, slot);
            else sav.SetBoxSlotAtIndex(pk, box, slot);
            var stored = (PK9)(inParty ? sav.GetPartySlotAtIndex(slot) : sav.GetBoxSlotAtIndex(box, slot));
            placed[(box, slot)] = stored.Data.ToArray();
            var la = new LegalityAnalysis(stored, sav.Personal, inParty ? StorageSlotType.Party : StorageSlotType.Box);
            string[] issues = la.Valid ? [] : la.Report(lang).Split('\n',
                StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
            return new Gift(file, cardId, "pokemon", pk.Species, strings.Species[pk.Species], pk.CurrentLevel, pk.IsShiny,
                box, slot, caught, !egg && sav.Zukan.GetCaught(pk.Species), la.Valid, [], issues, from, itemRemoved);
        }

        foreach (var (file, wc, source) in cards)
        {
            if (source is not null)
            {
                var pk = Convert(sav, file, source, strings);
                bool itemRemoved = source.HeldItem != 0 &&
                    (pk.HeldItem == 0 || !sav.HeldItems.Contains((ushort)pk.HeldItem));
                if (itemRemoved) pk.HeldItem = 0;
                gifts.Add(Place(file, 0, pk, source is PK9 ? "" : source.Extension, itemRemoved));
            }
            else if (wc!.IsEntity)
            {
                if (!sav.Personal.IsPresentInGame(wc.Species, wc.Form))
                    throw new GiftException($"{file}: this Pokémon isn't in the game");
                var pk = wc.ConvertToPKM(sav) as PK9 ?? throw new GiftException($"{file}: the card holds no Pokémon");
                if (pk.Species == 0) throw new GiftException($"{file}: the card holds no Pokémon");
                if (!wc.CanBeReceivedByVersion(pk))
                    throw new GiftException($"{file}: this card isn't for {(sav.Version == GameVersion.SL ? "Scarlet" : "Violet")}");
                gifts.Add(Place(file, wc.CardID, pk, "", false));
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
                gifts.Add(new Gift(file, wc.CardID, "item", 0, "", 0, false, -1, -1, false, false, true, items, [], "", false));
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
        int joined = placed.Keys.Count(k => k.Box == PokemonEditEngine.PartyBox);
        if (before.PartyCount + joined != after.PartyCount)
            throw new GiftException("verification failed: the party's size");
        for (int i = 0; i < after.PartyCount; i++)
        {
            var want = placed.TryGetValue((PokemonEditEngine.PartyBox, i), out var w)
                ? w : before.GetPartySlotAtIndex(i).Data.ToArray();
            if (!after.GetPartySlotAtIndex(i).Data.SequenceEqual(want))
                throw new GiftException("verification failed: the party changed");
        }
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
