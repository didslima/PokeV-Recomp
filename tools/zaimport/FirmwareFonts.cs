// zaimport --firmware <prod.keys> <fonts dir> <firmware.zip>: the console's fonts (nintendo_*.bfttf) from a firmware
// dump the player made - a .zip of NCAs, as emulators install them - into <fonts dir>, where runtime/hle/pl.c looks
// for them. The text of some languages needs them (Chinese: issue #285). Only the fonts are read; they stay .bfttf,
// which pl.c decodes itself. A failure: exit 1 and "error: <reason>" as the last line.
using System.IO.Compression;
using LibHac.Common;
using LibHac.Common.Keys;
using LibHac.Fs;
using LibHac.Fs.Fsa;
using LibHac.FsSystem;
using LibHac.Tools.Fs;
using LibHac.Tools.FsSystem;
using LibHac.Tools.FsSystem.NcaUtils;
using Path = System.IO.Path;

static class FirmwareFonts
{
    // (the system data titles of the six shared fonts: 0100000000000810 to ...0814)
    const ulong FirstFontTitle = 0x0100000000000810, LastFontTitle = 0x0100000000000814;
    const int HeaderSize = 0xC00;
    const long MaxNcaSize = 64 << 20;  // (the biggest font title is a few MB: this is a bound, not an expectation)

    public static int Run(string keysFile, string outDir, string zipPath)
    {
        var keys = ExternalKeyReader.ReadKeyFile(keysFile);
        if (keys.HeaderKey.IsZeros())
            return Fail($"{Path.GetFileName(keysFile)} has no header_key: it isn't a complete prod.keys");
        ZipArchive zip;
        try { zip = ZipFile.OpenRead(zipPath); }
        catch (InvalidDataException) { return Fail("that isn't a .zip file, or it is damaged: choose the firmware's .zip"); }

        var fonts = new SortedDictionary<string, byte[]>(StringComparer.Ordinal);
        int ncas = 0, readable = 0;
        using (zip)
            foreach (var entry in zip.Entries)
            {
                // (both layouts: <id>.nca, and Ryujinx's <id>.nca/00)
                string name = entry.FullName.Replace('\\', '/');
                if (!name.EndsWith(".nca") && !name.EndsWith(".nca/00")) continue;
                if (name.EndsWith(".cnmt.nca") || entry.Length < HeaderSize || entry.Length > MaxNcaSize) continue;
                ncas++;
                // The header alone says which title it is: the rest is only unpacked for the fonts
                var header = new byte[HeaderSize];
                using (var s = entry.Open()) s.ReadExactly(header);
                Nca nca;
                try { nca = new Nca(keys, new MemoryStorage(header)); }
                catch (Exception) { continue; }  // (a header these keys don't open, or not an NCA at all)
                readable++;
                if (nca.Header.TitleId < FirstFontTitle || nca.Header.TitleId > LastFontTitle ||
                    nca.Header.ContentType != NcaContentType.Data) continue;
                var whole = new byte[entry.Length];
                using (var s = entry.Open()) s.ReadExactly(whole);
                ReadFonts(new Nca(keys, new MemoryStorage(whole)), fonts);
            }

        if (ncas == 0) return Fail("there is no firmware in this .zip (no .nca files)");
        if (readable == 0) return Fail("your prod.keys couldn't read this firmware: use keys as new as the firmware or newer");
        if (fonts.Count == 0) return Fail("there are no fonts in this .zip: choose a complete firmware");

        Directory.CreateDirectory(outDir);
        foreach (var (file, data) in fonts)
        {
            string target = Path.Combine(outDir, file);
            File.WriteAllBytes(target + ".tmp", data);
            File.Move(target + ".tmp", target, true);
            Console.WriteLine($"font {file} {data.Length}");
        }
        Console.WriteLine($"{fonts.Count} fonts imported");
        return 0;
    }

    static void ReadFonts(Nca nca, SortedDictionary<string, byte[]> fonts)
    {
        using var fs = nca.OpenFileSystem(NcaSectionType.Data, IntegrityCheckLevel.ErrorOnInvalid);
        foreach (var e in fs.EnumerateEntries("/", "*.bfttf"))
        {
            if (e.Name.StartsWith("nintendo_ext2_")) continue;  // (not one of the six pl.c reads)
            using var file = new UniqueRef<IFile>();
            fs.OpenFile(ref file.Ref, e.FullPath.ToU8Span(), OpenMode.Read).ThrowIfFailure();
            file.Get.GetSize(out long size).ThrowIfFailure();
            var data = new byte[size];
            file.Get.Read(out _, 0, data).ThrowIfFailure();
            fonts[Path.GetFileName(e.FullPath)] = data;
        }
    }

    static int Fail(string why)
    {
        Console.WriteLine($"error: {why}");
        return 1;
    }
}
