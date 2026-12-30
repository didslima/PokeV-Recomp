// zaimport [--title-keys <file>] <prod.keys> <out dir> <package>...: the game files PokeV-Recomp runs from, made from the player's own Switch
// packages (.xci / .nsp: base game, update, DLC) and keys, as the console mounts them: <out>/exefs/ (the update's when
// there is one), <out>/romfs.bin (the base RomFS with the update applied: BKTR) and <out>/aoc/<title id>.bin (each
// DLC's RomFS). Title keys come from the packages' tickets, else --title-keys or title.keys next to prod.keys (also
// title.keys.txt: a name Windows' hidden extensions make easy to end up with).
// zaimport --nup [--aoc-only] <out dir> <package.nup>...: the same files from .nup packages (no keys: see RunNup).
// zaimport --firmware <prod.keys> <fonts dir> <firmware.zip>: the console's fonts (FirmwareFonts.cs).
// --game <title id, hex>: only that game's packages (the launcher's --aoc-only: DLC for the game that is set up).
// Progress on stdout: "progress <bytes done> <bytes total>"; a failure: exit 1 and "error: <reason>" as the last line.
// Published self-contained (runtime/ui/launcher.mm runs it from zaimport/ next to the exe).
using LibHac;
using LibHac.Common;
using LibHac.Common.Keys;
using LibHac.Fs;
using LibHac.Fs.Fsa;
using LibHac.FsSystem;
using LibHac.Spl;
using LibHac.Tools.Es;
using LibHac.Tools.Fs;
using LibHac.Tools.FsSystem;
using LibHac.Tools.FsSystem.NcaUtils;
using LibHac.Tools.FsSystem.RomFs;
using Path = System.IO.Path;


try
{
    return Run(args);
}
catch (MissingKeyException e)  // (which key, and what to do about it: the players' most common problem)
{
    if (e.Type == LibHac.Common.Keys.KeyType.Title)
        return Fail("a title key is missing: put title.keys from your Switch in the folder with the game files " +
                    "(packages without their ticket need it)");
    return Fail($"your prod.keys has no {e.Name}: it comes from a Switch firmware older than the game or its " +
                "update needs. Dump the keys again (Lockpick_RCM) on a Switch updated to the latest firmware");
}
catch (HorizonResultException e) when (ResultFs.DataCorrupted.Includes(e.ResultValue))
{
    // (a hash that doesn't match: IntegrityCheckLevel.ErrorOnInvalid. An update over a base game it wasn't made for
    // reads here as damaged too: its data is then put together from the wrong places. Issue #176. Not the words "base
    // game": the start screen takes them for a missing one, runtime/ui/launcher.mm extract_thread)
    return Fail("the game files are damaged, or the game and the update don't belong together. Dump the game and " +
                "its update from your Switch again, unmodified, and import those");
}
catch (Exception e)
{
    Console.WriteLine($"error: {e.Message}");
    return 1;
}

static int Fail(string why)
{
    Console.WriteLine($"error: {why}");
    return 1;
}

static int Run(string[] args)
{
    if (args.Length > 0 && args[0] == "--cheat")
        return SaveCheatEngine.Run(args[1..]);
    if (args.Length > 0 && args[0] == "--pokemon")
        return PokemonEditEngine.Run(args[1..]);
    if (args.Length > 0 && args[0] == "--firmware")
        return args.Length == 4 ? FirmwareFonts.Run(args[1], args[2], args[3])
                                : Fail("usage: zaimport --firmware <prod.keys> <fonts dir> <firmware.zip>");
    if (args.Length > 0 && args[0] == "--gift")
        return GiftEngine.Run(args[1..]);
    string? titleKeys = null;  // (--title-keys: the launcher found it by its contents, whatever its name)
    bool aocOnly = false;      // (--aoc-only: incremental DLC import into <out dir>/aoc/ without base game)
    ulong game = 0;            // (--game: the base title id the packages must be of; 0: any)
    bool nup = false;          // (--nup: the packages are .nup files - unencrypted, so no keys argument)
    while (args.Length > 0 && args[0].StartsWith("--"))
    {
        if (args[0] == "--nup")
        {
            nup = true;
            args = args[1..];
            continue;
        }
        if (args[0] == "--title-keys")
        {
            if (args.Length < 2) return Fail("usage: zaimport [--aoc-only] [--title-keys <title.keys>] <prod.keys> <out dir> <package.xci|nsp>...");
            (titleKeys, args) = (args[1], args[2..]);
        }
        else if (args[0] == "--game")
        {
            if (args.Length < 2 || !ulong.TryParse(args[1], System.Globalization.NumberStyles.HexNumber, null, out game))
                return Fail("--game needs a title id (16 hex digits)");
            args = args[2..];
        }
        else if (args[0] == "--aoc-only")
        {
            aocOnly = true;
            args = args[1..];
        }
        else
        {
            return Fail($"unknown option: {args[0]}");
        }
    }
    if (nup)
    {
        if (args.Length < 2) return Fail("usage: zaimport --nup [--aoc-only] <out dir> <package.nup>...");
        return RunNup(args[0], args[1..], aocOnly, game);
    }
    if (args.Length < 3) return Fail("usage: zaimport [--aoc-only] [--title-keys <title.keys>] <prod.keys> <out dir> <package.xci|nsp>...");
    string keyDir = Path.GetDirectoryName(Path.GetFullPath(args[0]))!;
    titleKeys ??= new[] { "title.keys", "title.keys.txt" }.Select(n => Path.Combine(keyDir, n)).FirstOrDefault(File.Exists);
    var ks = ExternalKeyReader.ReadKeyFile(args[0], titleKeys);
    if (ks.HeaderKey.IsZeros())
        return Fail($"{Path.GetFileName(args[0])} has no header_key: it isn't a complete prod.keys. Dump the keys from " +
                    "your Switch with Lockpick_RCM and use its prod.keys");

    // every NCA of every package (the files stay open: their storages read from them)
    var ncas = new List<(Nca nca, string name)>();
    foreach (var pkg in args.Skip(2))
    {
        var st = new LocalStorage(pkg, FileAccess.Read);
        IFileSystem fs;
        if (IsXci(st))
        {
            var xci = new Xci(ks, st);
            if (!xci.HasPartition(XciPartitionType.Secure)) return Fail($"{Path.GetFileName(pkg)}: no secure partition");
            fs = xci.OpenPartition(XciPartitionType.Secure);
        }
        else
        {
            var pfs = new PartitionFileSystem();
            if (pfs.Initialize(st).IsFailure()) return Fail($"{Path.GetFileName(pkg)}: not an NSP or XCI");
            fs = pfs;
        }
        foreach (var e in fs.EnumerateEntries("/", "*.tik"))
        {
            using var f = new UniqueRef<IFile>();
            fs.OpenFile(ref f.Ref, e.FullPath.ToU8Span(), OpenMode.Read).ThrowIfFailure();
            var t = new Ticket(f.Get.AsStream());
            var key = t.GetTitleKey(ks);
            if (key != null) ks.ExternalKeySet.Add(new RightsId(t.RightsId), new AccessKey(key));
        }
        foreach (var e in fs.EnumerateEntries("/", "*.nca"))
        {
            var f = new UniqueRef<IFile>();
            fs.OpenFile(ref f.Ref, e.FullPath.ToU8Span(), OpenMode.Read).ThrowIfFailure();
            ncas.Add((new Nca(ks, f.Release().AsStorage()), $"{Path.GetFileName(pkg)}/{e.Name}"));
        }
    }

    var ncaEntries = ncas.Select(x => new NcaEntry(
        x.nca.Header.TitleId,
        x.nca.Header.ContentType == NcaContentType.Program,
        x.nca.Header.ContentType == NcaContentType.Program && IsPatch(x.nca),
        x.nca.Header.ContentType == NcaContentType.PublicData)).ToList();

    if (aocOnly)  // (what the picked files hold, for the log: an update picked for the DLC shows here)
        foreach (var (nca, name) in ncas)
            Console.WriteLine($"found: title {nca.Header.TitleId:x16} {nca.Header.ContentType} in {Path.GetExtension(name.Split('/')[0])}");
    var cls = ZaImportLogic.Classify(ncaEntries, aocOnly, game);
    if (cls.Error != null) return Fail(cls.Error);

    foreach (var (nca, name) in ncas)
    {
        ulong tid = nca.Header.TitleId;
        if ((tid & ~0x1FFFUL) == cls.BaseTitleId)
            Console.WriteLine($"{cls.GameName}: title {tid:x16} {nca.Header.ContentType}");
    }

    Nca? base_ = cls.BaseIndex >= 0 ? ncas[cls.BaseIndex].nca : null;
    Nca? upd = cls.UpdateIndex >= 0 ? ncas[cls.UpdateIndex].nca : null;
    var dlcs = cls.DlcIndices.Select(i => ncas[i].nca).ToList();

    var toCheck = aocOnly ? dlcs.AsEnumerable<Nca?>() : new[] { base_, upd }.Concat(dlcs);
    foreach (var n in toCheck)
        if (n != null && n.Header.HasRightsId && !ks.ExternalKeySet.Contains(new RightsId(n.Header.RightsId)))
            return Fail($"no title key for {n.Header.TitleId:x16}: put title.keys from your Switch in the folder with " +
                        "the game files (packages without their ticket need it)");

    string outDir = args[1];
    // (everything is read with its hashes checked, and the exefs files are written last: a refused import leaves the
    // game code already there as it was, not a new one over the old RomFS)
    var images = new List<(IStorage st, string path)>();
    var exefsFiles = new List<(string name, byte[] data)>();
    if (!aocOnly)
    {
        var code = upd ?? base_!;
        using (var exefs = code.OpenFileSystem(NcaSectionType.Code, IntegrityCheckLevel.ErrorOnInvalid))
        {
            foreach (var e in exefs.EnumerateEntries("/", "*"))
            {
                using var f = new UniqueRef<IFile>();
                exefs.OpenFile(ref f.Ref, e.FullPath.ToU8Span(), OpenMode.Read).ThrowIfFailure();
                f.Get.GetSize(out long sz).ThrowIfFailure();
                var data = new byte[sz];
                f.Get.Read(out _, 0, data).ThrowIfFailure();
                exefsFiles.Add((e.Name, data));
            }
        }
        Console.WriteLine($"exefs from {(upd != null ? "the update" : "the base game")}");

        images.Add((upd != null ? base_!.OpenStorageWithPatch(upd, NcaSectionType.Data, IntegrityCheckLevel.ErrorOnInvalid)
                                : base_!.OpenStorage(NcaSectionType.Data, IntegrityCheckLevel.ErrorOnInvalid),
                    Path.Combine(outDir, "romfs.bin")));
    }

    if (dlcs.Count > 0) Directory.CreateDirectory(Path.Combine(outDir, "aoc"));
    foreach (var d in dlcs)
        images.Add((d.OpenStorage(NcaSectionType.Data, IntegrityCheckLevel.ErrorOnInvalid),
                    ZaImportLogic.ResolveAocOutputPath(outDir, d.Header.TitleId)));
    WriteImages(images);
    if (exefsFiles.Count > 0) Directory.CreateDirectory(Path.Combine(outDir, "exefs"));
    foreach (var (name, data) in exefsFiles) File.WriteAllBytes(Path.Combine(outDir, "exefs", name), data);
    Console.WriteLine(aocOnly
        ? $"done: aoc-only, {dlcs.Count} DLC"
        : $"done: update {(upd != null ? "applied" : "none")}, {dlcs.Count} DLC");
    return 0;
}

// The same files from .nup packages (NupPackage.cs): <out>/exefs/ (the newest update's when there is one, else the
// base game's), <out>/romfs.bin (the base RomFS with the update's files over it: a .nup's update holds the patched
// files as plain files, not BKTR) and <out>/aoc/<title id>.bin (each DLC's RomFS). A .nup can hold the base game,
// its update and DLC together, and the packages of several .nup files count as one (a base-game .nup and an
// update .nup picked apart). No keys: nothing in a .nup is encrypted.
static int RunNup(string outDir, string[] files, bool aocOnly, ulong game)
{
    var nups = new List<NupPackage>();
    foreach (var f in files)
    {
        if (!NupPackage.IsNup(f)) return Fail($"{Path.GetFileName(f)} isn't a .nup package");
        nups.Add(new NupPackage(f));
    }
    // (updates oldest first: ZaImportLogic.Classify keeps the last one it sees)
    var pkgs = nups.SelectMany(n => n.Packages).Where(p => p.Kind <= NupPackage.KindAddon)
                   .OrderBy(p => p.Kind == NupPackage.KindUpdate ? p.Version : 0).ToList();
    if (aocOnly)
        foreach (var p in pkgs) Console.WriteLine($"found: title {p.TitleId:x16} kind {p.Kind} in .nup");
    var cls = ZaImportLogic.Classify(pkgs.Select(p => new NcaEntry(
        p.TitleId, p.Kind != NupPackage.KindAddon, p.Kind == NupPackage.KindUpdate, p.Kind == NupPackage.KindAddon)).ToList(), aocOnly, game);
    if (cls.Error != null) return Fail(cls.Error);
    foreach (var p in pkgs.Where(p => (p.TitleId & ~0x1FFFUL) == cls.BaseTitleId))
        Console.WriteLine($"{cls.GameName}: title {p.TitleId:x16} {(p.Kind == 0 ? "base" : p.Kind == 1 ? "update" : "DLC")} " +
                          $"v{p.Version} ({Path.GetFileName(p.File.Path)})");
    var base_ = cls.BaseIndex >= 0 ? pkgs[cls.BaseIndex] : null;
    var upd = cls.UpdateIndex >= 0 ? pkgs[cls.UpdateIndex] : null;

    var images = new List<(IStorage st, string path)>();
    // (names come from the package: every exefs and romfs name is checked before the first file is written. Only the
    // files directly in exefs/ count, as before)
    var dlcs = cls.DlcIndices.Select(i => pkgs[i]).Where(p => p.RomfsDir != NupPackage.NoDir).ToList();
    var dlcRomfs = dlcs.Select(d => { var r = NewRomFs(); AddRomFsFiles(r, d); return r; }).ToList();
    if (!aocOnly)
    {
        var code = upd != null && upd.ExefsDir != NupPackage.NoDir ? upd : base_!;
        if (code.ExefsDir == NupPackage.NoDir) return Fail("the .nup has no game code (exefs)");
        if (base_!.RomfsDir == NupPackage.NoDir) return Fail("the .nup has no game data (romfs)");
        var exefsFiles = code.File.Walk(code.ExefsDir).Where(e => !e.path.Contains('/')).ToList();
        ZaImportLogic.ValidateExefsNames(exefsFiles.Select(e => e.path));
        var romfs = NewRomFs();
        foreach (var p in upd != null && upd.RomfsDir != NupPackage.NoDir ? new[] { base_, upd } : new[] { base_ })
            AddRomFsFiles(romfs, p);
        Directory.CreateDirectory(Path.Combine(outDir, "exefs"));
        foreach (var (name, fi) in exefsFiles)
            ExtractExefsFile(code.File, fi, "exefs/" + name, ZaImportLogic.ResolveExefsOutputPath(outDir, name));
        Console.WriteLine($"exefs from {(code == upd ? "the update" : "the base game")}");
        images.Add((BuildRomFs(romfs), Path.Combine(outDir, "romfs.bin")));
    }
    if (dlcs.Count > 0) Directory.CreateDirectory(Path.Combine(outDir, "aoc"));
    for (int k = 0; k < dlcs.Count; k++)
        images.Add((BuildRomFs(dlcRomfs[k]), ZaImportLogic.ResolveAocOutputPath(outDir, dlcs[k].TitleId)));
    WriteImages(images);
    Console.WriteLine(aocOnly
        ? $"done: aoc-only, {dlcs.Count} DLC (.nup)"
        : $"done: update {(upd != null ? "applied" : "none")}, {dlcs.Count} DLC (.nup)");
    return 0;
}

// One exefs file, streamed (1 MiB at a time, verified as it goes) into <target>.part, then moved into place: a bad
// file never leaves a whole-looking one, and the move replaces whatever is at target (a link included) instead of
// writing through it.
static void ExtractExefsFile(NupPackage nup, uint file, string pathInPackage, string target)
{
    string part = target + ".part";
    File.Delete(part);
    try
    {
        using (var o = new FileStream(part, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 16))
            nup.CopyTo(file, o, pathInPackage);
        File.Move(part, target, true);
    }
    catch
    {
        try { File.Delete(part); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        throw;
    }
}

// The files of a package's romfs into the merged tree (a later package's file replaces an earlier one's)
static void AddRomFsFiles(SortedDictionary<string, (NupPackage nup, uint file)> romfs, NupPackageRecord p)
{
    foreach (var (path, fi) in p.File.Walk(p.RomfsDir))
    {
        var why = ZaImportLogic.WhyUnsafeRomfsPath(path);
        if (why != null)
            throw new InvalidDataException($"{Path.GetFileName(p.File.Path)} has a bad romfs file path {ZaImportLogic.Printable(path)}: {why}");
        romfs[path] = (p.File, fi);
    }
}

static SortedDictionary<string, (NupPackage nup, uint file)> NewRomFs() => new(StringComparer.Ordinal);

static IStorage BuildRomFs(SortedDictionary<string, (NupPackage nup, uint file)> files)
{
    var b = new RomFsBuilder();
    foreach (var (path, (nup, fi)) in files) b.AddFile("/" + path, nup.OpenFile(fi, "romfs/" + path));
    return b.Build();
}

// Each image to its file (through <file>.part: a cut-short import never leaves a whole-looking one), with
// "progress <bytes done> <bytes total>" lines
static void WriteImages(List<(IStorage st, string path)> images)
{
    long total = 0, done = 0;
    foreach (var (st, _) in images)
    {
        st.GetSize(out long s).ThrowIfFailure();
        total += s;
    }
    var buf = new byte[8 << 20];
    foreach (var (st, path) in images)
    {
        st.GetSize(out long size).ThrowIfFailure();
        try
        {
            using (var f = File.Create(path + ".part"))
                for (long off = 0; off < size; off += buf.Length)
                {
                    int n = (int)Math.Min(buf.Length, size - off);
                    st.Read(off, buf.AsSpan(0, n)).ThrowIfFailure();
                    f.Write(buf, 0, n);
                    done += n;
                    Console.WriteLine($"progress {done} {total}");
                }
            File.Move(path + ".part", path, true);
        }
        catch  // (a failed image - a damaged .nup file is found only when its last byte is read - leaves no huge .part behind)
        {
            try { File.Delete(path + ".part"); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            throw;
        }
    }
}

static bool IsPatch(Nca nca)
{
    int i = Nca.GetSectionIndexFromType(NcaSectionType.Data, nca.Header.ContentType);
    return nca.Header.IsSectionEnabled(i) && nca.Header.GetFsHeader(i).IsPatchSection();
}

static bool IsXci(IStorage st)
{
    var magic = new byte[4];
    return st.Read(0x100, magic).IsSuccess() && magic.AsSpan().SequenceEqual("HEAD"u8);
}
