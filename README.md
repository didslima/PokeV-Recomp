<div align="center">

<img src="docs/icon/icon_1024.png" alt="PokeV-Recomp icon: a V, half scarlet and half violet" width="160">

# PokeV-Recomp

**Pokémon Scarlet and Pokémon Violet, running natively on your PC.**

[![Latest release](https://img.shields.io/github/v/release/didslima/PokeV-Recomp?style=flat-square&color=f5c84c)](../../releases/latest)
[![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20Linux-2563eb?style=flat-square)](#download)
[![License: MIT](https://img.shields.io/badge/license-MIT-10b981?style=flat-square)](#license)

<a href="https://recomplauncher.com/game/pokev-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**English** · [Português (Brasil)](README.pt-BR.md)

[Download](#download) · [Getting started](#getting-started) · [Play with friends](#play-with-friends) · [Report a problem](../../issues)

</div>

---

Play Pokémon Scarlet or Violet on your PC and choose how you want to explore Paldea: **Vanilla**, the original game, or
**Complete Edition**, with Pokémon exclusive to both versions in one adventure. Enjoy ultrawide support, up to 60 fps,
and online play with friends. PokeV-Recomp prepares a PC version from your own copy of the game; no emulator runs while
you play.

> [!IMPORTANT]
> **You need your own copy of the game.** There are no Nintendo files here or in the downloads: no game code, ROMs,
> art, music, fonts or keys. Everything is made on your PC, from the game you own.

## Highlights

### ✨ Complete Edition: both versions in one adventure
Find the other version's exclusive wild Pokémon in Paldea, Kitakami and the Blueberry Academy. Complete Edition also
brings both past and future Paradox Pokémon to Area Zero, lets you trade for either Charcadet armor in Zapapico, and
adds Sprigatito, Fuecoco and Quaxly to Tera Raids. One game can have both Armarouge and Ceruledge.

From v0.33.0, it also brings Hisuian Pokémon to Paldea's wild, puts the other version's Indigo Disk Paradoxes, Walking
Wake and Iron Leaves in Tera Raids, and lets you earn Snacksworth's legendaries alone (beta).

v0.33.0 also adds a **Daily Poll** to the start screen: vote for your favourite of two Pokémon and see what everyone
chose.

**Don't miss a shiny:** from v0.34.0, wild shiny Pokémon can sparkle, sound a chime and show a message. All three are off
until you turn them on, from the start screen's popup, **Tools > Cheats** or **F1**.

Prefer the original game? Choose **Vanilla**. You can change the choice or select individual features in **Enhancements**
on the start screen. Pokémon you catch stay in your save if you switch back to Vanilla.

### 🏆 Battle Tower
The Academy Ace Tournament becomes a true endgame challenge. Opponents bring six level 100 Pokémon with competitive
moves, items and EVs, drawn from **400 sets across four tiers**: UU, OU, Ubers and Anything Goes. Climb from the first
tier to the last, chase your best win streak, or add your own sets in Pokémon Showdown's format.

### 🌍 Union Circle with friends far away
Explore together, trade and battle over the internet. Copy an invite, send it to a friend, and they paste it. There
is no account to create and no server in between. *(Beta: [how it works](#play-with-friends).)*

### 🖥️ Ultrawide, 21:9 and 32:9
See more of Paldea, not a stretched picture. The world fills the screen, while menus and movies keep their shape.

### ⚡ 60 fps
Twice the original frame rate, with the camera, animations and menus adjusted to match.

### ⏩ Fast forward
Run the game at 2x or 3x. Hold **Tab**, or press both sticks together on a controller.

### And also

- **Better graphics:** higher resolution, DLAA, FSR, XeSS, water reflections, ambient occlusion, HDR and HD textures.
- **Pokémon editor:** change moves, IVs, EVs, nature, Tera Type and more, with a legality check and automatic backups.
  From v0.32.0, it also adds Pokémon from wonder card files (`.wc9`) and removes them.
- **Optional cheats:** items, shiny odds from 1/2048 to 1/64, trade evolutions by level-up, and exact IVs in the Boxes from
  the start of the game. From v0.32.0, clothing too, by category and colour.
- **Mods:** install them from the start screen, then turn each one on or off per game.
  [Pokémon Compass](#pokemon-compass) works too.
- **Both games in one place:** Scarlet and Violet side by side, with separate saves.
- **Your controller:** Xbox, PlayStation, Switch Pro, [Switch 2 Pro on Windows via USB](docs/BUILD-windows.md#switch-2-pro-controller) and Steam Deck, or keyboard and mouse with keys you choose.
- **Four languages** for the start screen and settings: English, Portuguese, Spanish and Simplified Chinese.

### 💀 Nuzlocke mode

Choose it when you start a new adventure, and the game itself keeps the rules:

- **Permanent death:** a Pokémon that faints can't be revived. If your whole party dies, the run is over.
- **One catch per area**, and no second catch from the same evolutionary family. Shiny Pokémon are free.
- **Level cap** that rises as you beat Gyms, Titans and Team Star bosses.
- **Tougher battles:** Set mode, and no items except Poké Balls.

From v0.32.0, every rule but permanent death (and no Link Play) can be turned off.

You can skip the opening (in a normal adventure too) and follow your run in **F1 > Nuzlocke**. Battle Tower faints don't count, and Link Play is off
during a run. [Read all the rules](docs/NUZLOCKE.md).

## Download

| System | File |
|---|---|
| **Windows** 10 / 11, 64-bit | [PokeV-Recomp-windows-x64.zip](../../releases/latest/download/PokeV-Recomp-windows-x64.zip) |
| **Linux**, x86-64 | [PokeV-Recomp-linux-x86_64.AppImage](../../releases/latest/download/PokeV-Recomp-linux-x86_64.AppImage) |
| **macOS**, Apple Silicon | [PokeV-Recomp-macos-arm64.dmg](../../releases/download/v0.25.2/PokeV-Recomp-macos-arm64.dmg) (experimental, v0.25.2: [read this first](#macos)) |

See [what's new](../../releases/latest), [all releases](../../releases) or the
[checksums](../../releases/latest/download/SHA256SUMS).

### macOS

The Mac app is **experimental**: it opens on GitHub's Macs, but nobody has confirmed the game running on one yet. It needs
Apple Silicon and macOS 15 or later, and uses Metal for graphics. If you try it, please
[tell us how it runs](../../issues).

The app isn't notarized by Apple, so macOS blocks it the first time. Try to open it once, then go to **System Settings >
Privacy & Security** and choose **Open Anyway**. You can also [build it yourself](tools/za/dist-macos.sh).

> [!WARNING]
> **This is a work in progress.** The game is playable, but expect some bugs, graphical glitches and crashes. Keep
> backups of your saves, and please [tell us](../../issues) what goes wrong.

## Getting started

**1. Have your game ready.** Scarlet or Violet, version **4.0.0**, in one of these forms:

| What you have | Keys needed? |
|---|---|
| A `.nup` file with the game, update and DLC (made with [NUP](https://github.com/a55uka/nup)) | No |
| The extracted game (`exefs` and `romfs` folders); it has no DLC, see below | No |
| Your dump: the base game (`.xci` or `.nsp`) and the 4.0.0 update (`.nsp`) | Yes, `prod.keys` from your own console |

**2. Open PokeV-Recomp.**
- **Windows:** extract the ZIP to a folder you can write to, such as `C:\Games\PokeV-Recomp`, and run `PokeV-Recomp.exe`.
- **Linux:** make the AppImage executable and run it. See the [Linux guide](docs/linux.md) if it doesn't start.

**3. Choose the folder with your game and click Set up the game.** The first setup takes 10 to 30 minutes, depending on
your processor. Some later updates need to rebuild part of it.

**DLC.** It is read from its own `.nsp`, with your `prod.keys`: put both in the folder you choose in step 3, or add it at any
time with **Add DLC**, on **Home** or in **Games**. Installing it in an emulator, or copying a save made with it, doesn't add it here. A `.nup`
that already has the DLC needs nothing else.

**Chinese or Korean text with missing characters?** From v0.32.0, **Add Firmware** (**Games > Installations**) imports the
console's fonts from your own firmware `.zip`. It may ask for your `prod.keys`.

**4. Click Play.** Press **F1** at any time for the settings.

**Optional path tracing for Scarlet** is at the bottom of **F1 → Video** on Vulkan.
Choose **Download pack** for the [PBR textures on Nexus Mods](https://www.nexusmods.com/pokemonscarletandviolet/mods/85).
Use **Open folder** and extract the files so `textures/hd/pack.txt` sits alongside the texture files.
Select **PBR textures** to check the installation. When it says **Ready**, choose **Realistic PT** or
**Painted PT**, close the settings, then quit and reopen the app.
[Setup and troubleshooting](docs/RAY-QUERY.md#enable-path-tracing-in-the-video-settings).

**Frame Generation (2x, experimental)** is under **F1 > Video**, off by default. Choose AMD FSR 3 or NVIDIA DLSS.
DLSS Frame Generation requires a supported GeForce RTX 40-series or newer GPU and a restart after selecting it.
Get the model library from the [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS/releases).
On Windows, place `nvngx_dlssg.dll` beside the executable. On Linux x86-64, place the versioned
`libnvidia-ngx-dlssg.so.*` in the PokeV-Recomp data folder, or set `LARECOMP_DLSS_PATH` to its containing folder.
With Vulkan 1.3, SDR and fixed resolution, it inserts one intermediate frame when two consecutive frames have valid scene data.
While frame generation is active, the overlay shows presented/rendered FPS, for example `120/60`. This adds latency and GPU work.
Simulation stays at the selected rate. Opening F1 pauses interpolation.

**Straight into a game (from v0.28.1).** To skip the start screen, for a shortcut or another launcher, open it with `--play scarlet` or
`--play violet` (Windows: `PokeV-Recomp.exe --play scarlet`). With `--play` alone it opens the game last chosen on the start screen.

### Will it run on my PC?

| | Expected minimum |
|---|---|
| **System** | Windows 10 / 11 64-bit, or Linux with glibc 2.35 or newer |
| **Processor** | 4 cores, with AVX2 (most since 2013) |
| **Graphics** | Vulkan 1.3, 4 GB of video memory |
| **Memory** | 8 GB |
| **Storage** | About 15 GB free, SSD recommended |

These are estimates. Integrated graphics can run the game at a lower resolution: a Radeon 610M reaches about 27 fps at 50%.

### Shortcuts

| Key | What it does |
|---|---|
| **F1** | Settings |
| **Tab** (hold), or both sticks on a controller | Fast forward |
| **F10** | Performance overlay |
| **F11** | Fullscreen |
| **F12** | Screenshot, saved in `screenshots/` |
| In-game camera | Pictures, saved in `photos/` |

You move with **W A S D** and look around with the mouse. Change any of the game's controls in **F1 > Controls**.

### Where to install each game

On **Home** or **Games**, use **Choose source** for the input files and **Choose destination** for a separate empty folder per game. Leave the destination unchanged to use the default.

On **Games**, **Game Files** also accepts an existing installation of the same game. To transfer an installation, choose **Move Cache** and select a parent for the new `violet` or `scarlet` subfolder. The launcher copies game data, DLC, compiled code and the local build cache, verifies the files and switches folders. The original stays on disk. Saves, settings and shared caches stay in the data folder.

An interrupted copy leaves the original active. The `.partial` directory may take up space. Choose another destination to retry. **Default Folder** restores the default path without moving files.

## Play with friends

Link Play makes Union Circle, Link Trade and Link Battle work between copies of PokeV-Recomp. Everyone first turns it
on in **F1 > Link Play** and starts the game again.

| To host | To join |
|---|---|
| 1. Click **Copy my invite** and send it to your friends. | 1. Copy your friend's invite. |
| 2. Open the Union Circle and invite others with a Link Code. | 2. Click **Paste a friend's invite**, then **Play**. |
| | 3. Search for the group with the same Link Code. |

<details>
<summary><strong>If your friends can't connect, and other details</strong></summary>

- **Router:** the host's router needs UPnP. If the **Router** row shows *no UPnP*, turn it on in the router's settings,
  or forward port **47600, TCP and UDP**, to the host's PC and fill in **Public address** (search the web for "what is
  my IP" and use the IPv4 one).
- **Mobile internet:** players behind carrier-grade NAT can join, but can't host.
- **Privacy:** the invite contains the host's address, so send it only to friends. Game traffic is not encrypted.
  **New invite** cancels the ones you sent before, once the game restarts.
- **Compatibility:** it doesn't connect to a Switch or to emulators. Scarlet and Violet can play
  together, if everyone has v0.26.0 or later.
- **Reports:** if something fails, [open an issue](../../issues) with `logs/play.log` from both players.
- **Advanced settings** are in `linkplay.ini`, explained in [linkplay.h](runtime/services/linkplay.h).

</details>

## Questions

<details>
<summary><strong>Is this an emulator?</strong></summary>

No. An emulator translates the game while you play. PokeV-Recomp translates its code once, during setup, into a
program for your processor.

</details>

<details>
<summary><strong>Can I use my Switch save?</strong></summary>

Yes, if you have exported it from your console. Import it in **Games > Saves & Backups** on the start screen, which also makes
backups. **New game** there starts from the beginning and keeps your save as a backup.

</details>

<details>
<summary><strong>Do I need a new save for the Battle Tower?</strong></summary>

No, but you need to have unlocked the Academy Ace Tournament and to bring a level 100 team. Turn it on in
**F1 > Battle Tower**, then start the game again. Other trainers don't change.

</details>

<details>
<summary><strong>Can I catch the other version's Pokémon?</strong></summary>

Yes, from v0.28.0. Choose **Complete Edition** in **Enhancements** on the start screen: the other version's wild Pokémon and
Paradox Pokémon appear too, and both of Charcadet's armors can be traded for. From v0.29.0, Sprigatito, Fuecoco and Quaxly are
in Tera Raids as well. From v0.33.0, so are the other version's Indigo Disk Paradoxes, Walking Wake and Iron Leaves;
Hisuian Pokémon appear in the wild, and Snacksworth's legendaries can be earned alone (beta). **Vanilla** is the original game.

</details>

<a name="pokemon-compass"></a>
<details>
<summary><strong>Can I play Pokémon Compass?</strong></summary>

Yes, from v0.26.0. Download the **Standalone 2.1.1.1** file from
[the mod's page](https://www.nexusmods.com/pokemonscarletandviolet/mods/21), add it in **Tools > Mods** on the start screen and
click Play. Compass needs a **new save**: press **New game** in **Games > Saves & Backups**, which keeps yours as a backup. With a save made without Compass, the game
says "Unable to load save", but the save is not damaged. It has been tested in Violet on Linux only.
[More about Compass](docs/COMPASS.md).

Other mods that change the game's code (`exefs`) don't run yet.

</details>

<details>
<summary><strong>Why is fast forward slower than 2x?</strong></summary>

It needs a PC that reaches 60 fps in the game. At 30 fps, 2x gets to about 1.5x. It also turns off while you play with
other people.

</details>

<details>
<summary><strong>Where are my files on Linux?</strong></summary>

In `~/.local/share/pokev-recomp`: game files, saves and settings.

</details>

---

# Technical details

## How it works

1. **Recompilation.** During setup, the generator in [tools/](tools/) translates the game's ARM64 code into C, and a
   bundled compiler builds it for x86-64 on your PC.
2. **Runtime.** [runtime/](runtime/) replaces the Switch's operating system: threads, memory, files, audio, input and
   network.
3. **Graphics.** The Switch's graphics API, NVN, is implemented on Vulkan (Metal on macOS). The game's Maxwell shaders are translated too.

The two games share about 99.9% of their compiled pieces, so setting up the second one is much faster.

## Supported versions

| Game | Version | Title ID | `main` build ID |
|---|---|---|---|
| **Pokémon Scarlet** | 4.0.0 (v786432) | `0100A3D008C5C000` | `421C5411B487EB4D` |
| **Pokémon Violet** | 4.0.0 (v786432) | `01008F6008C5E000` | `709BFD6611529864` |

Setup checks the build ID and refuses other versions and other games.

## Known issues

- The frame rate can drop in the open world, and the game can hitch the first time an effect appears.
- On an RX 9070 XT with Linux, some spots on rocks and the ground are far too bright
  ([#191](../../issues/191)).
- The profile photograph in the academy enrollment screen looks squashed.
- Most testing so far was done with Pokémon Violet. Reports from Scarlet players are especially useful.

The [release notes](docs/releases) say what was and wasn't tested in each version. The full development log is in
[HISTORICO_CORRECOES_E_DESENVOLVIMENTO.md](HISTORICO_CORRECOES_E_DESENVOLVIMENTO.md), in Portuguese.

## Building and documentation

| Guide | About |
|---|---|
| [Building on Windows](docs/BUILD-windows.md) | Toolchain, build and packaging |
| [Building on macOS](tools/za/dist-macos.sh) | The script that builds the app and its `.dmg`; what it needs is at the top |
| [Linux](docs/linux.md) | Running the AppImage and building from source |
| [Crash diagnostics](docs/CRASH-DIAGNOSTICS.md) | Reading a crash report |
| [Pokémon Compass](docs/COMPASS.md) | Installing the mod, and how its code runs here |
| [HD textures](docs/HD-TEXTURES.md) | How the texture pack is made on your PC |
| [Contributing](CONTRIBUTING.md) | Rules, project layout and testing |

## Contributing

Bug reports, tests on different hardware, translations and code are all welcome. In a report, include your system,
graphics card, what happened and your `logs/play.log`. Never attach game files. Read [CONTRIBUTING.md](CONTRIBUTING.md)
before opening a pull request.

## Contributors

Thank you to everyone who sent fixes, tested or reported a problem.

<details>
<summary><strong>Who worked on PokeV-Recomp</strong></summary>

- **[didslima](https://github.com/didslima)**: maintainer. Ultrawide, Linux, start screen, updaters and automated tests
  ([pull requests](../../pulls?q=is%3Apr+author%3Adidslima)).
- **[Atterax](https://github.com/Atterax)**: graphics fixes, 60 fps, DLAA, water reflections and performance
  ([pull requests](../../pulls?q=is%3Apr+author%3AAtterax)).
- **[fabioschmidt01](https://github.com/fabioschmidt01)**: started this port, with Intel Arc tuning and XeSS.
- **Zacharias Xenakis**: `.nup` setup and RecompLauncher.
- **Primož Ocepek**: water reflections.
- **AzleKayn** and [everyone else who contributed](../../graphs/contributors).

</details>

## Credits & acknowledgements

<details>
<summary><strong>Projects this one is built on</strong></summary>

- **[LAS Recomp](https://github.com/peiikai/LASRecomp)**, by Peiikai: the recompiler, the runtime and the shader translator.
- **[PokeZ-ARecomp](https://github.com/Hexveil404/PokeZ-ARecomp)**, by Hexveil404: system services and Pokémon engine support.
- **[pokopia-native](https://github.com/xFractals/pokopia-native)**: the co-op module behind Link Play, as vendored by
  [Recompia](https://github.com/Dittobyte/Recompia).
- **Ryujinx**: a reference for how the Switch's kernel and GPU behave.
- **[PKG Traduções](https://pkgtraducoes.com.br/)**: the Brazilian Portuguese translation mod, distributed by them.
- **Open-source libraries**: listed under [License](#license).

</details>

## License

PokeV-Recomp's own code is under the [MIT license](LICENSE): you may use, change and share it, as long as you keep the
copyright notice. That license does not cover the games or the components below, which keep their own.

| Component | License |
|---|---|
| `zaimport`, the save and game-file helper, with [PKHeX.Core](https://github.com/kwsch/PKHeX) ([source](tools/zaimport)) | GPL v3 or later |
| `zaprompts` and `zahd`, the button-icon and HD-texture helpers, with [ooz](https://github.com/powzix/ooz) ([source](tools/za), [ooz](third_party/ooz)) | GPL v3 or later |
| [FFmpeg](https://ffmpeg.org) | LGPL |
| [SDL3](https://github.com/libsdl-org/SDL) | zlib |
| [libusb](https://github.com/libusb/libusb) (Windows) | LGPL 2.1 or later |
| [Intel XeSS](third_party/xess) | [Intel Simplified Software License](third_party/xess/LICENSE.txt) (binary only) |
| [AMD FSR 2](third_party/fsr2), [FidelityFX FSR 3](third_party/FidelityFX), [Dear ImGui](third_party/imgui), [SMAA](third_party/smaa), [pokopia-coop](third_party/pokopia-coop), [Ryujinx parts](third_party/ryujinx) | MIT or similar, in each folder |
| [Fonts](third_party/fonts): Baloo 2, BIZ UDPGothic, Noto Sans SC, DejaVu | SIL OFL 1.1; DejaVu has its own |

The GPL helpers are separate programs that the start screen runs. Their complete source is in this repository. The
releases also use Vulkan Memory Allocator, Shaderc, XeGTAO and LibHac. The HD texture tools are listed in
[HD-TEXTURES.md](docs/HD-TEXTURES.md).

## Legal notice

PokeV-Recomp is an unofficial, fan-made project. It is **not** affiliated with, endorsed by or sponsored by Nintendo,
Game Freak, Creatures Inc. or The Pokémon Company. *Pokémon*, *Pokémon Scarlet* and *Pokémon Violet* are trademarks of
their respective owners.

This repository and its releases contain **no copyrighted files from the games or the console**: no code, ROMs,
textures, models, music, fonts or encryption keys. Please don't ask for them or share them here. The files made during
setup come from your copy of the game and are for your use only: don't distribute them.

The software is provided as is, without warranty of any kind.
