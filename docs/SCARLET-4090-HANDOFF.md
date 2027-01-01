# Scarlet visual renderer | RTX 4090 to RTX 5090

29 December 2026 · [feature/scarlet-visuals-4090](https://github.com/jlrouzies-fr/PokeV-Recomp/tree/feature/scarlet-visuals-4090) · based on `feature/scarlet-materials` at `bd8796d92b52b5969e9e29c326a70e1ae388dbd3`

**Start with the existing PT launcher, the restored HD pack and the original clouds.** The renderer and tools are on this branch. The texture pack is separate. The strongest changes to review are the path normals, single-path diffuse sampling, near-shore foam and wet ground. Lens stabilization is useful in a stationary close-up. The final combination compiled and linked on the 4090 PC. Gameplay results below came from individual or partial integration builds. A full-pack replay of the exact final combination is still outstanding.

## Get the right build

Use a separate checkout on the 5090 so any local renderer experiments stay intact. From an existing clone of the fork, use a fresh sibling directory.

```powershell
git fetch origin refs/heads/feature/scarlet-visuals-4090
git worktree add --detach ../Scarlet-4090-review FETCH_HEAD
Set-Location ../Scarlet-4090-review
git rev-parse HEAD
```

See [Windows build instructions](BUILD-windows.md). Rebuild the runtime with the matching headers. Use the existing compatible game code, assets, libraries and a disposable save. The older executable and source bundle inside the USB restore kit predate this branch. Leave them out of the new build.

| Revision | Scope |
|---|---|
| `32247c3` | Path and terrain normals, diffuse sampling, grass, leaf transmission, harbor paving and shoreline controls |
| `d59758a` | Trainer lens selection, wet paving option and larger Vulkan shader and pipeline caches |
| `315e792` | [Inactive alternative patches](../tools/scarlet-experiments/visual-review/README.md) for reference |
| `4b28dcd` | Portable renderer checks and texture pack verifier |

The renderer files are already integrated. Applying the archived patches on top would duplicate or conflict with changes. Keep the original cloud rendering and character shading. The painted sky, character shading experiments and additional cliff or tessellation trials were discontinued by request.

## Restore the USB texture pack

On this PC the USB was D:. Substitute its actual letter on the 5090. Keep both of these directories together at the drive root.

- `Scarlet-PBR-Backups` contains seven data ZIPs and `snapshot-20261228-200831.json`. All seven archives are needed.
- `Scarlet-Visual-20261229-clean22` contains `Restore-HD.py`, `SHA256.json` and `clean22-eight-review.zip`. The latter overlays eight replacements.

Choose a new, empty destination path that does not yet exist. Use Python 3.10 or later with about 25 GB available on the target disk. The following PowerShell commands assume the new checkout is the current directory.

```powershell
$usb = 'D:\Scarlet-Visual-20261229-clean22'
$hd = 'E:\ScarletReview\textures\hd'
python -B "$usb\Restore-HD.py" $hd
python -B tools/scarlet-pbr/verify_pack.py $hd
```

Running the restore utility with no destination checks its manifest only. The full command reads, hashes and writes each selected file. The second command independently verifies the restored set. For a quick path-only check, append `--path-only` to the verifier. The game expects `textures/hd` directly under the working game directory with `pack.txt` at its root. Keep the PNGs alongside the DDS files. Avoid a nested `hd/hd` directory. The pack includes albedo and material maps, so several files can belong to one material.

**USB readback passed on the 4090 PC.** All 12,611 local baseline hashes agreed with the snapshot. The final pack was verified by reading 12,603 archive entries and all eight replacements, checking each SHA-256 and length. The restore script, overlay ZIP and overlay metadata matched the local originals. No USB contents needed replacement.

| Check | Expected |
|---|---|
| Restored contents | 7,363 DDS, 5,247 PNG, 1 pack.txt |
| Total size | 20,382,868,253 bytes (20.38 GB, 18.98 GiB), within the 25 GB limit |
| SHA-256 of sorted file index | `12b300896c62191d42f840bc226a9f2958dfa47f2ced4a69118c86ead35df2eb` |
| Snapshot SHA-256 | `e902c10841d63ce613e1934fdb39b779c70fdf53d8a32fa6e73d708c7bffbc60` |
| Eight-file overlay ZIP SHA-256 | `cd7208264db0acf89f0e43f601186b64ea1cc49305e51e4fb388ff66ee3afda8` |

## Settings for the first 5090 review

These are process-local additions to an already working PT setup. Keep the existing environment, game library and normal launcher arguments. Check that the launcher does not overwrite these variables. For a batch launcher place settings after its defaults and before the executable invocation.

```bat
set "LARECOMP_TEX_HD=1"
set "LARECOMP_TEX_HD_ASYNC=0"
set "LARECOMP_WORLD_PATH_HEIGHT=1"
set "LARECOMP_WORLD_PATH_BLEND=1"
set "LARECOMP_WORLD_PATH_FACE=1"
set "LARECOMP_WORLD_TERRAIN_FACE=3"
set "SCARLET_ROCK_FACE=1"
set "SCARLET_PAVEMENT_MM=7"
set "LARECOMP_WORLD_LED_SHOULDER=1"
set "LARECOMP_WORLD_LAMP_SHOULDER=0.035"
set "LARECOMP_WORLD_DIFFUSE_PHASE=1"
set "LARECOMP_WORLD_RAIN=1"
set "LARECOMP_WORLD_RAIN_WET=0.65"
set "LARECOMP_WORLD_WET=0"
```

Synchronous HD loading helps reproducible captures. Path relief is 70 mm for the recognized Starter draw. The 7 mm paving switch controls another surface. Verify the four path assets and the actual triangle-patch draw in the log. A vertex shader match on its own does not establish displacement. The normal correction expects the standard material bindings and no competing custom surface profile table.

| Optional setting | Intended use and limitations |
|---|---|
| `LARECOMP_WORLD_STEADY_LENS=1` | Suppress double jitter on the exact trainer lens after successful ray reconstruction on the same target. Keep RR enabled. Validate blinking, head turns and motion. |
| `LARECOMP_WORLD_SURF=1` and `LARECOMP_WORLD_SWASH=1` | Breaking crests and receding shoreline wetness. Check the first water frames after a camera cut. Shore wetness depends on the preceding water pass. |
| `LARECOMP_WORLD_RAIN_COAT=1` | Extra film and pooling response on mid-roughness materials. The native rainfall detector and drying already work independently. Keep the manual wetness floor at zero to permit drying. |
| `SCARLET_WARM_LEAF=1` | Works with leaf transmission enabled. Visual gain was subtle. |
| `SCARLET_UNDERSTORY=1` | Additional grass variation with `LARECOMP_WORLD_GRASS_CLUSTERS` unset or zero. Check dark stems and wind. |
| `SCARLET_HARBOR_MM=8` | Limited to a matching harbor surface with its HD maps. Small visual difference. |

## Evidence from the 4090

| Area | Finding | Remaining limitation |
|---|---|---|
| Starter path | At 4K, a held HD crop went from 174 dark pixels to zero on the far edge. The 70 mm draw, shoulder blend and four 2K path files were present. | A separate thin stripe survived another replay. Do not globally increase ray bias. |
| Diffuse sampling | The targeted moving stripe harmonic on shaded stone fell from 3.99 to 0.26. The option changes the azimuth sequence for outdoor temporal lighting with one diffuse path. | A broader 1080p check across 891 tiles was nearly neutral. This is a targeted fix. |
| Shoreline | Matched frames 2890 and 2922 showed stronger foam and darker wet sand. At half resolution, 32.7% of the near crest crop exceeded a color difference of 5 in CIE76. Open water was stable. | Fine bubbles can repeat. A dark underwater triangle remains. The final water-pass guard needs confirmation. |
| Live rain | Academy frames 990 and 1022 showed a clear wet-ground response under genuine rain. Paving median CIE76 was 9.56 versus 0.83 on the wall. | The control disabled wet ground. The separate coat-only comparison was modest, averaging 2.18 luma levels on film and 6.31 in pools. |
| Drying | A simulated 30× pulse gave film 0 → 0.65 → 0.319 → 0 and pool 0 → 0.65 → 0.081 → 0 at 0, 16, 32 and 52 simulated seconds. | Live rain was inactive in this diagnostic. The last pavement frame retained a small brightness difference. The extended recovery test was canceled at wrap-up. |
| Lens | Eight jitter phases per side with the pose held. Mean successive eye luma change fell from 6.15 to 0.59 out of 255. Highlight excursions up to 0.82 pixels fell to zero. Garment control stayed stable. | Subtle at gameplay size. Peak glints were preserved but measured bright-core energy changed by up to 4.77%. |
| Other materials | Clothing, glass, metal and contact-shadow variants did not yield convincing matched improvements. Original clouds retained. | No claim of a universal material fix, distance LOD improvement or completed underwater overhaul. |

## Verification and release boundary

Run `python -B tools/scarlet-experiments/check_visuals.py` from the repository root with clang, glslangValidator and spirv-val on PATH. The test extracts code from this checkout and uses temporary files. It needs no game data.

- Recompiled the four affected Vulkan translation units and linked the local Windows renderer using the existing compatible build objects. Local executable SHA-256 was `3821bd2d0fbe2194aa9cef5a3a74dc6710e88cd72d3469a09d43cfa2371f4977`. Different toolchains and build paths can change the binary hash.
- All five changed fragment shaders passed Vulkan 1.2 validation. All 2,048 positive and negative combinations of the lens selector passed.
- The mocked cache workload created 90 modules and 168 pipeline variants on the first pass, then zero on the second. Capacities rose from 64 to 128 modules and 68 to 256 pipelines. These remain fixed limits. This test establishes no performance gain in ordinary gameplay.

For release review, compare the same save, camera and lighting at native and gameplay sizes. Check motion as well as still frames. The diagnostic pose, phase and exposure locks used for these tests are absent from this production build. Keep the HD pack separate from Git and use the newer renderer from this branch.
