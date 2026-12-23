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

Return to Paldea at 60 fps, on an ultrawide monitor, with friends in other cities. PokeV-Recomp turns your own copy of
the game into a PC program. No emulator runs while you play.

> [!IMPORTANT]
> **You need your own copy of the game.** There are no Nintendo files here or in the downloads: no game code, ROMs,
> art, music, fonts or keys. Everything is made on your PC, from the game you own.

## Highlights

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
- **Optional cheats:** items, a higher shiny rate, and trade evolutions by level-up.
- **Mods:** drop them in a folder, then turn each one on or off per game.
- **Both games in one place:** Scarlet and Violet side by side, with separate saves.
- **Your controller:** Xbox, PlayStation, Switch Pro and Steam Deck, or keyboard and mouse with keys you choose.
- **Four languages** for the start screen and settings: English, Portuguese, Spanish and Simplified Chinese.

### Coming next

- **Nuzlocke mode:** in development, planned for a future release. It isn't in the current download.

## Download

| System | File |
|---|---|
| **Windows** 10 / 11, 64-bit | [PokeV-Recomp-windows-x64.zip](../../releases/latest/download/PokeV-Recomp-windows-x64.zip) |
| **Linux**, x86-64 | [PokeV-Recomp-linux-x86_64.AppImage](../../releases/latest/download/PokeV-Recomp-linux-x86_64.AppImage) |
| **macOS**, Apple Silicon | No download yet: [see below](#macos) |

See [what's new](../../releases/latest), [all releases](../../releases) or the
[checksums](../../releases/latest/download/SHA256SUMS).

### macOS

The code also builds for Macs with Apple Silicon, using Metal for graphics. We build it and run automated tests on
GitHub's Macs, though some recent checks were cancelled because no Mac was available. It hasn't been confirmed in the
game itself, so there is no app to download yet. If you have a Mac and are comfortable with a terminal, you can
[build it yourself](tools/za/dist-macos.sh) and [tell us how it runs](../../issues).

> [!WARNING]
> **This is a work in progress.** The game is playable, but expect some bugs, graphical glitches and crashes. Keep
> backups of your saves, and please [tell us](../../issues) what goes wrong.

## Getting started

**1. Have your game ready.** Scarlet or Violet, version **4.0.0**, in one of these forms:

| What you have | Keys needed? |
|---|---|
| A `.nup` file with the game, update and DLC (made with [NUP](https://github.com/a55uka/nup)) | No |
| The extracted game (`exefs` and `romfs` folders) | No |
| Your dump: the base game (`.xci` or `.nsp`) and the 4.0.0 update (`.nsp`) | Yes, `prod.keys` from your own console |

**2. Open PokeV-Recomp.**
- **Windows:** extract the ZIP to a folder you can write to, such as `C:\Games\PokeV-Recomp`, and run `PokeV-Recomp.exe`.
- **Linux:** make the AppImage executable and run it. See the [Linux guide](docs/linux.md) if it doesn't start.

**3. Choose the folder with your game and click Set up the game.** The first setup takes 10 to 30 minutes, depending on
your processor. Some later updates need to rebuild part of it.

**4. Click Play.** Press **F1** at any time for the settings.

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

You move with **W A S D** and look around with the mouse. Change any of the game's controls in **F1 > Controls**.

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
  or forward port **47600, TCP and UDP**, to the host's PC.
- **Mobile internet:** players behind carrier-grade NAT can join, but can't host.
- **Privacy:** the invite contains the host's address, so send it only to friends. Game traffic is not encrypted.
  **New invite** cancels the ones you sent before.
- **Compatibility:** it doesn't connect to a Switch or to emulators. Scarlet with Violet hasn't been tested yet.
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

Yes, if you have exported it from your console. Import it in the **Saves** tab of the start screen, which also makes
backups.

</details>

<details>
<summary><strong>Do I need a new save for the Battle Tower?</strong></summary>

No, but you need to have unlocked the Academy Ace Tournament and to bring a level 100 team. Turn it on in
**F1 > Battle Tower**, then start the game again. Other trainers don't change.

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
| [HD textures](docs/HD-TEXTURES.md) | How the texture pack is made on your PC |
| [Contributing](CONTRIBUTING.md) | Rules, project layout and testing |

## Contributing

Bug reports, tests on different hardware, translations and code are all welcome. In a report, include your system,
graphics card, what happened and your `logs/play.log`. Never attach game files. Read [CONTRIBUTING.md](CONTRIBUTING.md)
before opening a pull request.

## Contributors

Thank you to everyone who reported problems and sent fixes: without them these bugs would not have been found.

- **[Atterax](https://github.com/Atterax)**: found and fixed the purple / cyan hair - the shader translator ignored
  the condition code of branches, so the lighting took the wrong path for hair ([#4](../../pull/4)); reported that the
  supported update is the game's 4.0.0, not 3.0.1 ([#3](../../issues/3)); added `LARECOMP_CLOCK` for repeatable tests.
  In v0.0.28: NPC eyebrows / eyelashes ([#5](../../pull/5)), stick dead zone ([#6](../../pull/6)), banded sky
  ([#7](../../pull/7)), crash entering a city ([#8](../../pull/8)), stretched triangles in sandstorm / fog
  ([#9](../../pull/9)), black triangles following NPCs ([#10](../../pull/10)), UI animations at 60 fps
  ([#11](../../pull/11)), NVIDIA DLAA ([#12](../../pull/12)), ambient occlusion and indirect light
  ([#13](../../pull/13)), F1 > People shown ([#15](../../pull/15)) and People / Pokémon detail ([#16](../../pull/16)).
  In v0.0.29: F1 > World detail and high-detail frame-rate work ([#17](../../pull/17), [#25](../../pull/25)), battle
  black / see-through frames fixed ([#26](../../pull/26)), `hwopus` audio ([#28](../../pull/28)) and DLAA motion / UI
  fixes ([#29](../../pull/29)). In v0.1.0: water reflections & F1 water options ([#44](../../pull/44)), long-session
  frame-rate & DLAA mirror fixes ([#45](../../pull/45)), map text storage-overlap copies ([#46](../../pull/46)), and
  Miraidon's 60 fps jump fix ([#48](../../pull/48)). In v0.2.0: Poké Ball ground depth clamp ([#57](../../pull/57)),
  kernel wait-spin optimization ([#58](../../pull/58)), 60 fps catch & Tera Raid camera fixes ([#59](../../pull/59),
  [#65](../../pull/65)), neutral-pose face fix ([#60](../../pull/60)), 60 fps indoor camera ([#61](../../pull/61)), and
  Tera Raid boss DLAA motion-vector lines fix ([#66](../../pull/66)).
- **[didslima](https://github.com/didslima)**: tested the Linux AppImage on Bazzite, reported that it shared Legends:
  Arceus's data folder ([#1](../../issues/1)) and fixed it: PokeV-Recomp's own data folder, only Pokémon Violet's
  files accepted, PokeV-Recomp names in the AppImage, with tests ([#2](../../pull/2)). In v0.0.28: 32:9 ultrawide
  support - Hor+ camera and the HUD, menus and title art kept at 16:9 ([#14](../../pull/14)). In v0.0.29: standalone
  `PokeV-Recomp` identity ([#30](../../pull/30), [#32](../../pull/32), [#34](../../pull/34)), resilient `lasgame.dll`
  cache replacement ([#31](../../pull/31)), AMD GPU write & automatic slow-frame diagnostics ([#35](../../pull/35),
  [#36](../../pull/36)), Metal/runtime fixes ([#39](../../pull/39)), and cross-platform CI + 57-run test suite
  ([#33](../../pull/33), [#37](../../pull/37), [#38](../../pull/38), [#40](../../pull/40)). In v0.0.30: the Terastallized
  Water move GPU-hang workaround ([#22](../../issues/22)) and distant-guard jump tables in the generator
  ([#42](../../pull/42)). In v0.1.0: compute UBO staging from secondary guest memory pools ([#43](../../pull/43),
  [#27](../../issues/27)) and RecompLauncher integration ([#50](../../pull/50)). In v0.1.1: async update checker &
  release notes UX ([#54](../../pull/54), [#62](../../pull/62)), pre-release channel ([#56](../../pull/56)), and Linux
  AppImage auto-updater ([#55](../../pull/55)). In v0.2.0: Windows ZIP auto-updater ([#63](../../pull/63)) and
  ultrawide cinematic aspect preservation & pillarboxing ([#67](../../pull/67), [#69](../../pull/69)).
- **Zacharias Xenakis** (`.nup` setup and RecompLauncher), **Primož Ocepek** (water reflections), **AzleKayn**, and
  [everyone else who contributed](../../graphs/contributors) or reported a problem.

Reports and pull requests are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits & acknowledgements

- **Peiikai**: creator of [LAS Recomp](https://github.com/peiikai/LASRecomp) - the static recompiler, the runtime
  architecture and the Maxwell shader translator this project is built on.
- **Hexveil404**: creator of [PokeZ-ARecomp](https://github.com/Hexveil404/PokeZ-ARecomp), which brought the Switch OS
  services and the Pokémon engine support.
- **fabioschmidt01 & Antigravity**: architecture, Intel Xeon multi-threading, Intel Arc B580 tuning, Intel XeSS
  integration, and the Pokémon Violet & Arceus ports.
- **[pokopia-native](https://github.com/xFractals/pokopia-native)**: the co-op module (MIT) Link Play runs on (`third_party/pokopia-coop`, as vendored by [Recompia](https://github.com/Dittobyte/Recompia)).
- **Ryujinx project**: behavioural reference for the Switch kernel and the NVN GPU.
- **[PKG Traduções](https://pkgtraducoes.com.br/)**: the Brazilian Portuguese translation mod (distributed by them).
- **Open-source libraries**: SDL3, FFmpeg, Dear ImGui, Vulkan Memory Allocator, Shaderc, XeGTAO, LibHac, PKHeX.Core, Intel XeSS SDK, Noto Sans CJK SC (font, SIL OFL 1.1).

PokeV-Recomp's own code is under the [MIT license](LICENSE); the components in `third_party/` keep their own licenses.
The bundled `zaimport` helper uses [PKHeX.Core](https://github.com/kwsch/PKHeX) and is therefore distributed under the
[GPL v3 or later](https://www.gnu.org/licenses/gpl-3.0.html); it is a separate program the launcher runs, and its complete source is `tools/zaimport/`.

## License

PokeV-Recomp's own code is under the [MIT license](LICENSE): you may use, change and share it, as long as you keep the
copyright notice. That license does not cover the games or the components below, which keep their own.

| Component | License |
|---|---|
| `zaimport`, the save and game-file helper, with [PKHeX.Core](https://github.com/kwsch/PKHeX) ([source](tools/zaimport)) | GPL v3 or later |
| `zaprompts` and `zahd`, the button-icon and HD-texture helpers, with [ooz](https://github.com/powzix/ooz) ([source](tools/za), [ooz](third_party/ooz)) | GPL v3 or later |
| [FFmpeg](https://ffmpeg.org) | LGPL |
| [Intel XeSS](third_party/xess) | [Intel Simplified Software License](third_party/xess/LICENSE.txt) (binary only) |
| [AMD FSR 2](third_party/fsr2), [Dear ImGui](third_party/imgui), [SMAA](third_party/smaa), [pokopia-coop](third_party/pokopia-coop), [Ryujinx parts](third_party/ryujinx) | MIT or similar, in each folder |
| [Fonts](third_party/fonts): Baloo 2, BIZ UDPGothic, Noto Sans SC, DejaVu | SIL OFL 1.1; DejaVu has its own |

The GPL helpers are separate programs that the start screen runs. Their complete source is in this repository. The
releases also use SDL3, Vulkan Memory Allocator, Shaderc, XeGTAO and LibHac. The HD texture tools are listed in
[HD-TEXTURES.md](docs/HD-TEXTURES.md).

## Legal notice

PokeV-Recomp is an unofficial, fan-made project. It is **not** affiliated with, endorsed by or sponsored by Nintendo,
Game Freak, Creatures Inc. or The Pokémon Company. *Pokémon*, *Pokémon Scarlet* and *Pokémon Violet* are trademarks of
their respective owners.

This repository and its releases contain **no copyrighted files from the games or the console**: no code, ROMs,
textures, models, music, fonts or encryption keys. Please don't ask for them or share them here. The files made during
setup come from your copy of the game and are for your use only: don't distribute them.

The software is provided as is, without warranty of any kind.
