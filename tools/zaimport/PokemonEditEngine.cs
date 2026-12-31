using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Serialization;
using PKHeX.Core;

// zaimport --pokemon: the Pokémon in a Scarlet / Violet save (party and boxes), listed and edited through PKHeX.Core.
//   --pokemon --catalog [--lang en]                          names for the pickers: species, moves, items, abilities...
//   --pokemon --save <main> --game <slot> --list [--lang en] every Pokémon, with PKHeX's legality verdict
//   --pokemon --save <main> --game <slot> --check <edits.json>  what the edits would give; the save isn't written
//   --pokemon --save <main> --game <slot> --apply <edits.json>  the same, written: all of the edits or none
//   --pokemon --save <main> --game <slot> --remove <edits.json> the one Pokémon the file names (no "set") taken out
// The answer is one JSON object on stdout ("ok": false and "error" on failure, exit code 1). An edit names its slot and
// the fingerprint --list gave it, so a save changed meanwhile is never edited blindly; fields left out stay as they are:
//   {"edits": [{"box": 0, "slot": 3, "fingerprint": "...", "set": {"level": 50, "moves": [33, 45, 0, 0]}}]}
//   ("box": -1: the party.) Six-number lists go HP, Attack, Defense, Sp. Atk, Sp. Def, Speed.
// Values the game can't hold are refused; an illegal but storable Pokémon is only reported ("legal", "issues").
public static class PokemonEditEngine
{
    public const int PartyBox = -1;
    private const uint KBox = 0x0D66012C, KParty = 0x3AA1A9AD;  // (the only blocks an edit may change)
    private const long MaxEditsFile = 4 << 20;

    private static readonly JsonSerializerOptions Json = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
        UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow,  // (a misspelt field is an error, not a no-op)
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    public sealed class EditSet
    {
        public string? Nickname { get; set; }  // "": back to the species' name
        public int? Level { get; set; }
        public int? Nature { get; set; }
        public int? StatNature { get; set; }   // (what a mint changes)
        public int? AbilitySlot { get; set; }  // 0, 1, 2 = hidden
        public int[]? Ivs { get; set; }
        public int[]? Evs { get; set; }
        public int[]? Moves { get; set; }
        public int? HeldItem { get; set; }
        public int? TeraType { get; set; }     // 0-17, 99 = Stellar
        public bool? Shiny { get; set; }
        public int? Ball { get; set; }
        public int? Gender { get; set; }       // 0 = male, 1 = female (only for dual-gender species without gender-split forms)
    }

    public sealed class Edit
    {
        public int? Box { get; set; }
        public int? Slot { get; set; }
        public string? Fingerprint { get; set; }
        public EditSet? Set { get; set; }
    }

    public sealed class EditFile
    {
        public List<Edit>? Edits { get; set; }
    }

    public sealed record AbilityOption(int Slot, int Id);

    public sealed record Mon(int Box, int Slot, string Fingerprint, int Species, int Form, string Name, string Nickname,
        bool Nicknamed, bool Egg, int Level, int Gender, bool Shiny, int Nature, int StatNature, int Ability, int AbilitySlot,
        AbilityOption[] Abilities, int[] Ivs, int[] Evs, int[] Stats, int[] Moves, int HeldItem, int TeraType, int TeraOriginal,
        bool TeraEditable, int Ball, string Trainer, uint TrainerId, int MaxNickname, bool Locked, bool Legal, string[] Issues,
        int[] Types,  // (one or two, of its form)
        int[] LegalMoves,  // (what it can have learnt, as it is: species, level, origin)
        int[] BaseStats,  // (species+form base stats: HP, Atk, Def, SpA, SpD, Spe)
        bool UnknownOrigin,  // (its only issue: the original game has no such encounter - caught with a mod, usually)
        int MetLevel, string MetPlace,
        bool GenderEditable);

    public sealed record ListResult(bool Ok, string Game, int Boxes, int SlotsPerBox, string[] BoxNames, List<Mon> Pokemon);
    public sealed record EditResult(bool Ok, bool Written, int Changed, List<Mon> Pokemon);
    public sealed record Failure(bool Ok, string Error);

    public sealed class EditException(string message) : Exception(message);

    public static int Run(string[] args)
    {
        try
        {
            Print(RunCore(args));
            return 0;
        }
        catch (EditException e)
        {
            Print(new Failure(false, e.Message));
        }
        catch (Exception e)
        {
            Print(new Failure(false, $"unexpected error: {e.GetType().Name}: {e.Message}"));
        }
        return 1;
    }

    // UTF-8 whatever the console's code page (names in Japanese, on Windows too)
    private static void Print(object result)
    {
        using var o = Console.OpenStandardOutput();
        JsonSerializer.Serialize(o, result, result.GetType(), Json);
        o.WriteByte((byte)'\n');
    }

    private static object RunCore(string[] args)
    {
        string? save = null, game = null, edits = null, mode = null;
        string lang = "en";
        for (int i = 0; i < args.Length; i++)
        {
            string a = args[i];
            string Next() => ++i < args.Length ? args[i] : throw new EditException($"{a} needs a value");
            void Mode() => mode = mode is null ? a : throw new EditException($"{mode} and {a} can't be combined");
            switch (a)
            {
                case "--save": save = Next(); break;
                case "--game": game = Next().Trim().ToLowerInvariant(); break;
                case "--lang": lang = Next(); break;
                case "--list" or "--catalog": Mode(); break;
                case "--check" or "--apply" or "--remove": Mode(); edits = Next(); break;
                default: throw new EditException($"unknown argument '{a}'");
            }
        }
        if (!GameLanguage.IsLanguageValid(lang))
            throw new EditException($"unsupported language '{lang}'");
        if (mode is null)
            throw new EditException("one of --list, --catalog, --check, --apply, --remove is needed");
        if (mode == "--catalog")
            return Catalog(lang);
        if (string.IsNullOrWhiteSpace(save))
            throw new EditException("missing --save <path>");
        byte[] bytes = ReadFile(save, "save file", long.MaxValue);
        if (mode == "--list")
            return List(bytes, game, lang);

        var parsed = ParseEdits(ReadFile(edits!, "edits file", MaxEditsFile));
        byte[] updated;
        var result = mode == "--remove" ? Remove(bytes, game, parsed, out updated)
                                        : Apply(bytes, game, parsed, lang, out updated);
        if (mode == "--check" || result.Changed == 0)
            return result;
        if (SaveCheatEngine.WriteAtomic(save, updated) is { } err)
            throw new EditException(err);
        return result with { Written = true };
    }

    private static byte[] ReadFile(string path, string what, long max)
    {
        try
        {
            var info = new FileInfo(path);
            if (!info.Exists) throw new EditException($"{what} not found: {path}");
            if (info.Length == 0) throw new EditException($"{what} is empty");
            if (info.Length > max) throw new EditException($"{what} is too large");
            return File.ReadAllBytes(path);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            throw new EditException($"failed to read {what}: {e.Message}");
        }
    }

    public static List<Edit> ParseEdits(byte[] json)
    {
        try
        {
            return JsonSerializer.Deserialize<EditFile>(json, Json)?.Edits ?? throw new EditException("no edits given");
        }
        catch (JsonException e)
        {
            throw new EditException($"the edits aren't valid: {e.Message}");
        }
    }

    private static SAV9SV Load(byte[] bytes, string? game)
    {
        var (sav, err) = SaveCheatEngine.LoadChecked(bytes, game);
        if (sav is null) throw new EditException(err);
        ParseSettings.InitFromSaveFileData(sav);  // (the legality checks that ask who the player is)
        return sav;
    }

    // ---- listing
    public static ListResult List(byte[] bytes, string? game, string lang)
    {
        var sav = Load(bytes, game);
        var mons = new List<Mon>();
        for (int i = 0; i < sav.PartyCount; i++)
            Add(PartyBox, i);
        for (int b = 0; b < sav.BoxCount; b++)
            for (int s = 0; s < sav.BoxSlotCount; s++)
                Add(b, s);
        return new ListResult(true, sav.Version == GameVersion.SL ? "scarlet" : "violet", sav.BoxCount, sav.BoxSlotCount,
            Enumerable.Range(0, sav.BoxCount).Select(sav.GetBoxName).ToArray(), mons);

        void Add(int box, int slot)
        {
            var pk = Get(sav, box, slot);
            if (pk.Species != 0) mons.Add(Describe(sav, pk, box, slot, lang));
        }
    }

    private static PK9 Get(SAV9SV sav, int box, int slot) =>
        (PK9)(box == PartyBox ? sav.GetPartySlotAtIndex(slot) : sav.GetBoxSlotAtIndex(box, slot));

    public static string Fingerprint(PK9 pk) => Convert.ToHexString(SHA256.HashData(pk.Data), 0, 8).ToLowerInvariant();

    // Dual-gender forms only: excludes genderless, single-gender (Chansey, Braviary, ...), and gender-split forms
    // whose male/female forms have separate stats/abilities (Meowstic, Indeedee, Basculegion, Oinkologne).
    private static bool CanChangeGender(SAV9SV sav, PK9 pk) =>
        !pk.IsEgg && sav.Personal.GetFormEntry(pk.Species, pk.Form).IsDualGender;

    private static Mon Describe(SAV9SV sav, PK9 pk, int box, int slot, string lang)
    {
        var la = new LegalityAnalysis(pk, sav.Personal, box == PartyBox ? StorageSlotType.Party : StorageSlotType.Box);
        string[] issues = la.Valid ? [] : la.Report(lang).Split('\n',
            StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        var learn = new LegalMoveInfo();
        learn.ReloadMoves(la);
        var pi = sav.Personal.GetFormEntry(pk.Species, pk.Form);
        var abilities = Enumerable.Range(0, 3).Select(i => new AbilityOption(i, pi.GetAbilityAtIndex(i))).ToArray();
        Span<ushort> st = stackalloc ushort[6];
        pk.LoadStats(pi, st);  // (HP, Atk, Def, Spe, SpA, SpD)
        return new Mon(box, slot, Fingerprint(pk), pk.Species, pk.Form, GameInfo.GetStrings(lang).Species[pk.Species],
            pk.Nickname, pk.IsNicknamed, pk.IsEgg, pk.CurrentLevel, pk.Gender, pk.IsShiny, (int)pk.Nature,
            (int)pk.StatAlignment, pk.Ability, pk.AbilityNumber >> 1, abilities,
            Ivs(pk), Evs(pk),
            [st[0], st[1], st[2], st[4], st[5], st[3]],
            [pk.Move1, pk.Move2, pk.Move3, pk.Move4], pk.HeldItem, (int)pk.TeraType, (int)pk.TeraTypeOriginal,
            TeraTypeUtil.CanChangeTeraType(pk.Species), pk.Ball, pk.OriginalTrainerName, pk.DisplayTID,
            Legal.GetMaxLengthNickname(9, (LanguageID)pk.Language),
            box != PartyBox && sav.IsBoxSlotLocked(box, slot), la.Valid, issues,
            pi.Type1 == pi.Type2 ? [pi.Type1] : [pi.Type1, pi.Type2],
            Enumerable.Range(1, sav.MaxMoveID).Where(m => learn.CanLearn((ushort)m) && !MoveInfo.IsDummiedMove(pk, (ushort)m)).ToArray(),
            [pi.HP, pi.ATK, pi.DEF, pi.SPA, pi.SPD, pi.SPE],
            issues.Length == 1 && la.EncounterMatch is EncounterInvalid && !pk.FatefulEncounter,
            pk.MetLevel, GameInfo.GetStrings(lang).GetLocationName(false, pk.MetLocation, 9, 9, pk.Version),
            CanChangeGender(sav, pk));
    }

    // ---- editing
    public static EditResult Apply(byte[] original, string? game, IReadOnlyList<Edit> edits, string lang, out byte[] updated)
    {
        if (edits.Count == 0) throw new EditException("no edits given");
        var sav = Load(original, game);
        var before = SaveCheatEngine.LoadChecked(original, game).Sav!;
        var wanted = new Dictionary<(int Box, int Slot), byte[]>();
        int changed = 0;
        for (int i = 0; i < edits.Count; i++)
        {
            var e = edits[i];
            string where = $"edit {i + 1}";
            if (e is null || e.Box is not { } box || e.Slot is not { } slot || e.Set is not { } set)
                throw new EditException($"{where}: box, slot and set are needed");
            bool party = box == PartyBox;
            if (party ? slot < 0 || slot >= sav.PartyCount
                      : box < 0 || box >= sav.BoxCount || slot < 0 || slot >= sav.BoxSlotCount)
                throw new EditException($"{where}: no such slot (box {box}, slot {slot})");
            var pk = Get(sav, box, slot);
            if (pk.Species == 0) throw new EditException($"{where}: the slot is empty");
            if (string.IsNullOrEmpty(e.Fingerprint) || e.Fingerprint != Fingerprint(pk) && !wanted.ContainsKey((box, slot)))
                throw new EditException($"{where}: that slot has changed since it was listed; list the save again");
            if (wanted.ContainsKey((box, slot))) throw new EditException($"{where}: the same slot is edited twice");
            if (!party && sav.IsBoxSlotLocked(box, slot))
                throw new EditException($"{where}: the slot is locked (a battle team registered for a competition)");
            if (pk.IsEgg) throw new EditException($"{where}: eggs can't be edited");
            byte[] was = pk.Data.ToArray();
            try
            {
                Change(sav, pk, set);
            }
            catch (EditException x)
            {
                throw new EditException($"{where}: {x.Message}");
            }
            if (!pk.Data.SequenceEqual(was))
            {
                changed++;
                pk.RefreshChecksum();
                // (Verbatim: no Pokédex entry, no "handled by" update - this isn't a trade)
                if (party) sav.SetPartySlotAtIndex(pk, slot, EntityImportSettings.Verbatim);
                else sav.SetBoxSlotAtIndex(pk, box, slot, EntityImportSettings.Verbatim);
            }
            wanted[(box, slot)] = pk.Data.ToArray();
        }

        updated = changed == 0 ? original : SaveCheatEngine.Serialize(sav);
        // read back from the bytes themselves, before anything goes to disk
        var after = SaveCheatEngine.TryLoadSAV9SV(updated);
        if (after is null || !after.ChecksumsValid) throw new EditException("verification failed: checksums");
        Verify(before, after, wanted);
        return new EditResult(true, false, changed,
            wanted.Keys.Select(k => Describe(after, Get(after, k.Box, k.Slot), k.Box, k.Slot, lang)).ToList());
    }

    // ---- removing: a box slot is emptied, the party closes up (and keeps a Pokémon that can battle)
    public static EditResult Remove(byte[] original, string? game, IReadOnlyList<Edit> edits, out byte[] updated)
    {
        if (edits.Count == 0 || edits.Any(e => e is not { Box: { }, Slot: { }, Set: null }))
            throw new EditException("removing takes Pokémon: each one's box, slot and fingerprint");
        var sav = Load(original, game);
        var before = SaveCheatEngine.LoadChecked(original, game).Sav!;
        var gone = new HashSet<(int Box, int Slot)>();
        bool party = edits.Any(e => e.Box == PartyBox);
        // (The party closes up under the others' slots: one at a time there.)
        if (party && edits.Count > 1) throw new EditException("the party's Pokémon are removed one at a time");
        foreach (var e in edits)  // (all of them checked before any is taken out)
        {
            int box = e.Box!.Value, slot = e.Slot!.Value;
            if (party ? slot < 0 || slot >= sav.PartyCount
                      : box < 0 || box >= sav.BoxCount || slot < 0 || slot >= sav.BoxSlotCount)
                throw new EditException($"no such slot (box {box}, slot {slot})");
            var pk = Get(sav, box, slot);
            if (pk.Species == 0) throw new EditException("the slot is empty");
            if (e.Fingerprint != Fingerprint(pk)) throw new EditException("that slot has changed since it was listed; list the save again");
            if (!party && sav.IsBoxSlotLocked(box, slot))
                throw new EditException("the slot is locked (a battle team registered for a competition)");
            if (!gone.Add((box, slot))) throw new EditException("the same slot is there twice");
        }
        // The bytes of an empty slot are the game's, never PKHeX's blank (sav.BlankPKM, or what DeletePartySlot
        // leaves): Scarlet and Violet show that one as an Egg in the slot.
        var key = party ? KParty : KBox;
        var empty = EmptySlot(sav, party);
        var emptied = new List<int>();
        if (party)
        {
            int slot = edits[0].Slot!.Value;
            if (!Enumerable.Range(0, sav.PartyCount).Any(i => i != slot && Get(sav, PartyBox, i) is { IsEgg: false, Stat_HPCurrent: > 0 }))
                throw new EditException("the party needs another Pokémon that can battle");
            sav.DeletePartySlot(slot);
            emptied.Add(sav.PartyCount);  // (a party closes up: the slot left empty is its last one)
        }
        else
            emptied.AddRange(gone.Select(g => g.Box * sav.BoxSlotCount + g.Slot));
        foreach (int at in emptied)
            empty.CopyTo(sav.Accessor.GetBlock(key).Data.Slice(at * SlotBytes, SlotBytes));

        updated = sav.Write().ToArray();
        var after = SaveCheatEngine.TryLoadSAV9SV(updated);
        if (after is null || !after.ChecksumsValid) throw new EditException("verification failed: checksums");
        VerifyRemoved(before, after, gone);
        foreach (int at in emptied)
            if (!after.Accessor.GetBlock(key).Data.Slice(at * SlotBytes, SlotBytes).SequenceEqual(empty))
                throw new EditException("verification failed: an emptied slot");
        return new EditResult(true, false, edits.Count, []);
    }

    private const int SlotBytes = 0x158;

    // What this save holds where nobody is: the most common bytes of its own empty box (or party) slots, which
    // differ from save to save. PKHeX's blank is left out (a slot something else emptied with it is the Egg). A save
    // with no empty slot to copy gets the plainest one seen in real saves.
    private static byte[] EmptySlot(SAV9SV sav, bool party)
    {
        var blank = new byte[SlotBytes];
        sav.BlankPKM.WriteEncryptedDataParty(blank);
        var data = sav.Accessor.GetBlock(party ? KParty : KBox).Data;
        int first = party ? sav.PartyCount : 0, count = party ? 6 : sav.BoxCount * sav.BoxSlotCount;
        var seen = new Dictionary<string, int>();
        for (int i = first; i < count; i++)
        {
            if (!party && Get(sav, i / sav.BoxSlotCount, i % sav.BoxSlotCount).Species != 0) continue;
            var raw = data.Slice(i * SlotBytes, SlotBytes);
            if (raw.SequenceEqual(blank) || raw.IndexOfAnyExcept((byte)0) < 0) continue;
            var k = Convert.ToHexString(raw);
            seen[k] = seen.GetValueOrDefault(k) + 1;
        }
        if (seen.Count > 0) return Convert.FromHexString(seen.MaxBy(p => p.Value).Key);

        // (Decrypted: level 1 and its stats; in a box also two bytes of the data and their checksum.)
        var d = new byte[SlotBytes];
        d[0x148] = 1;
        d[0x14A] = 11;
        for (int o = 0x14C; o <= 0x154; o += 2) d[o] = 5;
        if (!party) { d[0x06] = 5; d[0x16] = 1; d[0x124] = 4; }
        var made = new byte[SlotBytes];
        new PK9(d).WriteEncryptedDataParty(made);
        return made;
    }

    private static void VerifyRemoved(SAV9SV before, SAV9SV after, HashSet<(int Box, int Slot)> gone)
    {
        SameBlocks(before, after);
        var (box, slot) = gone.First();
        bool party = box == PartyBox;
        if (after.PartyCount != before.PartyCount - (party ? 1 : 0))
            throw new EditException("verification failed: the party's size changed");
        for (int i = 0; i < after.PartyCount; i++)
            if (!Get(after, PartyBox, i).Data.SequenceEqual(Get(before, PartyBox, party && i >= slot ? i + 1 : i).Data))
                throw new EditException($"verification failed: party slot {i}");
        for (int b = 0; b < before.BoxCount; b++)
            for (int s = 0; s < before.BoxSlotCount; s++)
                if (gone.Contains((b, s)) ? Get(after, b, s).Species != 0
                                          : !Get(after, b, s).Data.SequenceEqual(Get(before, b, s).Data))
                    throw new EditException($"verification failed: box {b}, slot {s}");
    }

    private static void SameBlocks(SAV9SV before, SAV9SV after)
    {
        var a = before.AllBlocks;
        var b = after.AllBlocks;
        if (a.Count != b.Count) throw new EditException("verification failed: the save's blocks changed");
        for (int i = 0; i < a.Count; i++)
            if (a[i].Key != b[i].Key || a[i].Type != b[i].Type ||
                a[i].Key is not (KBox or KParty) && !a[i].Data.SequenceEqual(b[i].Data))
                throw new EditException($"verification failed: block {a[i].Key:X8} changed");
    }

    private static void Verify(SAV9SV before, SAV9SV after, Dictionary<(int Box, int Slot), byte[]> wanted)
    {
        var a = before.AllBlocks;
        var b = after.AllBlocks;
        if (a.Count != b.Count) throw new EditException("verification failed: the save's blocks changed");
        for (int i = 0; i < a.Count; i++)
            if (a[i].Key != b[i].Key || a[i].Type != b[i].Type ||
                a[i].Key is not (KBox or KParty) && !a[i].Data.SequenceEqual(b[i].Data))
                throw new EditException($"verification failed: block {a[i].Key:X8} changed");
        if (before.PartyCount != after.PartyCount) throw new EditException("verification failed: the party's size changed");
        for (int box = PartyBox; box < before.BoxCount; box++)
            for (int slot = 0; slot < (box == PartyBox ? before.PartyCount : before.BoxSlotCount); slot++)
            {
                bool edited = wanted.TryGetValue((box, slot), out var want);
                if (!Get(after, box, slot).Data.SequenceEqual(edited ? want : Get(before, box, slot).Data))
                    throw new EditException($"verification failed: box {box}, slot {slot}");
            }
    }

    private static void Range(int v, int lo, int hi, string what)
    {
        if (v < lo || v > hi) throw new EditException($"{what} must be between {lo} and {hi}");
    }

    private static void Change(SAV9SV sav, PK9 pk, EditSet s)
    {
        bool hadStats = pk.PartyStatsPresent;
        bool stats = false;

        if (s.HeldItem is { } item)
        {
            if (item != pk.HeldItem)
            {
                if (item != 0 && (item < 0 || item > sav.MaxItemID || !sav.HeldItems.Contains((ushort)item)))
                    throw new EditException($"item {item} can't be held");
                pk.HeldItem = item;
                // some forms are their held item (Ogerpon's masks, Arceus' plates, Origin Dialga...)
                if (FormItem.TryGetForm(pk.Species, item, 9, out byte form) && form != pk.Form &&
                    sav.Personal.IsPresentInGame(pk.Species, form))
                {
                    int abilitySlot = pk.AbilityNumber >> 1;
                    pk.Form = form;
                    pk.RefreshAbility(abilitySlot);
                    stats = true;
                }
            }
        }
        if (s.Level is { } level)
        {
            Range(level, 1, 100, "level");
            if (level != pk.CurrentLevel) { pk.CurrentLevel = (byte)level; stats = true; }  // (else its Exp. Points stay)
        }
        if (s.Nature is { } nature)
        {
            Range(nature, 0, 24, "nature");
            stats |= nature != (int)pk.Nature;
            if (pk.StatAlignment == pk.Nature) pk.StatAlignment = (Nature)nature;  // (no mint used: they go together)
            pk.Nature = (Nature)nature;
        }
        if (s.StatNature is { } statNature)
        {
            Range(statNature, 0, 24, "statNature");
            stats |= statNature != (int)pk.StatAlignment;
            pk.StatAlignment = (Nature)statNature;
        }
        if (s.AbilitySlot is { } ability)
        {
            Range(ability, 0, 2, "abilitySlot");
            if (ability != pk.AbilityNumber >> 1) pk.RefreshAbility(ability);
        }
        if (s.Ivs is { } iv)
        {
            Six(iv, 31, "IV");
            stats |= !iv.SequenceEqual(Ivs(pk));
            (pk.IV_HP, pk.IV_ATK, pk.IV_DEF, pk.IV_SPA, pk.IV_SPD, pk.IV_SPE) = (iv[0], iv[1], iv[2], iv[3], iv[4], iv[5]);
        }
        if (s.Evs is { } ev)
        {
            Six(ev, EffortValues.Max252, "EV");
            if (ev.Sum() > EffortValues.Max510) throw new EditException($"EVs can't add up to more than {EffortValues.Max510}");
            stats |= !ev.SequenceEqual(Evs(pk));
            (pk.EV_HP, pk.EV_ATK, pk.EV_DEF, pk.EV_SPA, pk.EV_SPD, pk.EV_SPE) = (ev[0], ev[1], ev[2], ev[3], ev[4], ev[5]);
        }
        if (s.Moves is { } moves) SetMoves(sav, pk, moves);
        if (s.TeraType is { } tera)
        {
            if (tera is not (>= 0 and <= 17) && tera != TeraTypeUtil.Stellar) throw new EditException($"no Tera Type {tera}");
            if (tera != (int)pk.TeraType)
            {
                if (!TeraTypeUtil.CanChangeTeraType(pk.Species)) throw new EditException("this species' Tera Type can't change");
                pk.TeraTypeOverride = tera == (int)pk.TeraTypeOriginal ? (MoveType)TeraTypeUtil.OverrideNone : (MoveType)tera;
            }
        }
        if (s.Ball is { } ball)
        {
            Range(ball, 1, sav.MaxBallID, "ball");
            pk.Ball = (byte)ball;
        }
        if (s.Gender is { } gender)
        {
            Range(gender, 0, 1, "gender");
            if (gender != pk.Gender)
            {
                if (!CanChangeGender(sav, pk))
                    throw new EditException("this Pokémon's gender can't be changed");
                pk.Gender = (byte)gender;
            }
        }
        if (s.Shiny is { } shiny && shiny != pk.IsShiny) pk.SetIsShiny(shiny);
        if (s.Nickname is { } nick)
        {
            int max = Legal.GetMaxLengthNickname(9, (LanguageID)pk.Language);
            if (nick.Length > max) throw new EditException($"the nickname can have up to {max} characters");
            if (nick.Any(c => char.IsControl(c) || char.IsSurrogate(c)) || nick.Length != 0 && string.IsNullOrWhiteSpace(nick))
                throw new EditException("the nickname has characters the game can't show");
            if (nick.Length == 0) pk.ClearNickname();
            else if (nick != pk.Nickname) pk.SetNickname(nick);
        }
        if (stats && hadStats) pk.ResetPartyStats();  // (level and stats as the game caches them; HP full)
    }

    private static int[] Ivs(PK9 pk) => [pk.IV_HP, pk.IV_ATK, pk.IV_DEF, pk.IV_SPA, pk.IV_SPD, pk.IV_SPE];
    private static int[] Evs(PK9 pk) => [pk.EV_HP, pk.EV_ATK, pk.EV_DEF, pk.EV_SPA, pk.EV_SPD, pk.EV_SPE];

    private static void Six(int[] v, int max, string what)
    {
        if (v.Length != 6) throw new EditException($"{what}s: six values are needed");
        foreach (int x in v) Range(x, 0, max, $"each {what}");
    }

    private static void SetMoves(SAV9SV sav, PK9 pk, int[] want)
    {
        if (want.Length > 4) throw new EditException("a Pokémon knows up to four moves");
        int[] moves = want.Where(m => m != 0).ToArray();
        if (moves.Length == 0) throw new EditException("a Pokémon needs at least one move");
        if (moves.Distinct().Count() != moves.Length) throw new EditException("the same move is there twice");
        foreach (int m in moves)
            if (m < 0 || m > sav.MaxMoveID || !MoveInfo.IsMoveKnowable((ushort)m) || MoveInfo.IsDummiedMove(pk, (ushort)m))
                throw new EditException($"move {m} doesn't exist in Scarlet / Violet");
        var old = Enumerable.Range(0, 4).Select(i => (Move: pk.GetMove(i), Pp: GetPp(pk, i), Ups: GetPpUps(pk, i))).ToArray();
        if (old.Select(o => (int)o.Move).Where(m => m != 0).SequenceEqual(moves)) return;
        for (int i = 0; i < 4; i++)
        {
            ushort m = i < moves.Length ? (ushort)moves[i] : (ushort)0;
            var had = old.FirstOrDefault(o => m != 0 && o.Move == m);  // (a move it already knew keeps its PP and PP Ups)
            pk.SetMove(i, m);
            SetPp(pk, i, had.Move != 0 ? had.Pp : m == 0 ? 0 : pk.GetMovePP(m, 0), had.Ups);
            // a TM move is remembered as learnt from the TM, as the game does
            if (m != 0 && had.Move == 0)
            {
                int rec = pk.Permit.RecordPermitIndexes.IndexOf(m);
                if (rec >= 0 && pk.Permit.IsRecordPermitted(rec)) pk.SetMoveRecordFlag(rec, true);
            }
        }
    }

    private static int GetPp(PK9 pk, int i) => i switch { 0 => pk.Move1_PP, 1 => pk.Move2_PP, 2 => pk.Move3_PP, _ => pk.Move4_PP };
    private static int GetPpUps(PK9 pk, int i) => i switch { 0 => pk.Move1_PPUps, 1 => pk.Move2_PPUps, 2 => pk.Move3_PPUps, _ => pk.Move4_PPUps };
    private static void SetPp(PK9 pk, int i, int pp, int ups)
    {
        switch (i)
        {
            case 0: pk.Move1_PP = pp; pk.Move1_PPUps = ups; break;
            case 1: pk.Move2_PP = pp; pk.Move2_PPUps = ups; break;
            case 2: pk.Move3_PP = pp; pk.Move3_PPUps = ups; break;
            default: pk.Move4_PP = pp; pk.Move4_PPUps = ups; break;
        }
    }

    // ---- names
    public sealed record Named(int Id, string Name);
    public sealed record MoveEntry(int Id, string Name, int Type, int Pp, int Category);
    public sealed record CatalogResult(bool Ok, string Language, List<Named> Species, List<MoveEntry> Moves, List<Named> Items,
        List<Named> Abilities, List<Named> Natures, List<Named> Types, List<Named> Balls);

    // The items' names, a TM's with its move's: "TM171 Tera Blast". (The records go by the TM's number; 0 is none.)
    private static string[] ItemNames(GameStrings s, PK9 probe)
    {
        var names = s.GetItemStrings(EntityContext.Gen9, GameVersion.VL).ToArray();
        var english = GameInfo.GetStrings("en").itemlist;
        var moves = probe.Permit.RecordPermitIndexes;
        for (int i = 0; i < names.Length && i < english.Length; i++)
            if (english[i].StartsWith("TM", StringComparison.Ordinal) && int.TryParse(english[i].AsSpan(2), out int n) &&
                n > 0 && n < moves.Length)
                names[i] += " " + s.Move[moves[n]];
        return names;
    }

    public static CatalogResult Catalog(string lang)
    {
        var s = GameInfo.GetStrings(lang);
        var sav = new SAV9SV();
        var probe = new PK9();
        List<Named> Names(IEnumerable<int> ids, IReadOnlyList<string> names) =>
            ids.Where(i => i < names.Count && names[i].Length != 0).Select(i => new Named(i, names[i])).ToList();
        var types = Names(Enumerable.Range(0, 18), s.types);
        types.Add(new Named(TeraTypeUtil.Stellar, s.types[TeraTypeUtil.StellarTypeDisplayStringIndex]));
        return new CatalogResult(true, lang,
            Names(Enumerable.Range(1, sav.MaxSpeciesID).Where(i => sav.Personal.IsSpeciesInGame((ushort)i)), s.Species),
            Enumerable.Range(1, sav.MaxMoveID).Where(i => MoveInfo.IsMoveKnowable((ushort)i) && !MoveInfo.IsDummiedMove(probe, (ushort)i))
                .Select(i => new MoveEntry(i, s.Move[i], MoveInfo.GetType((ushort)i, EntityContext.Gen9), probe.GetMovePP((ushort)i, 0),
                    MoveCategories.Get(i))).ToList(),
            Names(sav.HeldItems.ToArray().Where(i => i != 0).Select(i => (int)i).Distinct().Order(), ItemNames(s, probe)),
            Names(Enumerable.Range(1, sav.MaxAbilityID), s.Ability), Names(Enumerable.Range(0, 25), s.natures), types,
            Names(Enumerable.Range(1, sav.MaxBallID), s.balllist));
    }
}
