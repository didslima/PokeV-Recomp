# Painted PT handoff for the 4090

The branch `feature/painted-pt-4090-integration` includes the 4090 renderer at
`0257feb` and the thinner linework at `8883765`. Build the combined checkout
using the [Windows instructions](BUILD-windows.md). Keep the existing game
and HD pack in the local data root. The [pack instructions](SCARLET-4090-HANDOFF.md)
describe the separate texture files. No archived shader patches are needed.

## Reproduce the 5090 demo

Use the existing game environment and substitute the local executable path.
Run from the checkout root.

```sh
python tools/play_traced.py --scarlet-hd --painted-mist --path-mm 12 --diffuse-paths 1 --rr --surf --caustics --solar-arc --clouds .45 path/to/PokeV-Recomp.exe
```

The 12 mm cap keeps the Starter stones from covering Quaxly's feet in the
garden replay. Omitting it restores the 70 mm default. The separate 7 mm
paving stays unchanged. For the unpainted control, keep all flags and add
`--paint-strength 0`. Use a disposable save for replays.

## What was verified

- The initial merged build loaded the complete 12,611-file pack and rendered
  the Starter path at 4K. The pack passed the SHA-256 index check.
- On the thinner-line revision the 4K garden used the four HD path maps.
  The live test confirmed a 420-index patch with shoulder blending at 12 mm.
  The trainer and coast captures used base textures at 4K. The badlands and
  starter close-ups ran at 1080p with offscreen history disabled for memory.
  Both authored white eye highlights survived the paint pass.
- A full-pack replay of the thinner-line revision with history enabled remains
  open. Check the first shoreline frames, pale grass plumes that still get
  outlines, and small feet on raised stones. Recheck rain and lamps at night.

## 4090 follow-up

The follow-up branch builds from `32211b5`. It keeps the integrated lighting,
wetness, path caps, eye fixes and clouds. The illustrated rock filter now
checks the projected depth of a slanted face and compares two scales of
traced brightness with the geometric sun-facing signal. The character pass
uses two weighted rings for contour coverage and protects forward neutral
highlights. The skin ramp and game materials for actors are unchanged.

The 20-material environment trial is distributed separately. It covers
ten Badlands, four coastal, four plaza and two lighthouse albedos.
The [optional stone map](RAY-QUERY.md#painted-mist) gives these small
repeating tiles a second scale in world space. The regular pack and the
paired test can both run without that image. Set the native pairing option
for Badlands because the cliff and ground blend includes two stock layers.

The 4090 comparisons use one 3840 × 2160 replay per pair with the full
12,611-file HD directory, history, synchronous loading and Ray Reconstruction.
The review build also held cloud time and coverage and locked the meter.
Those extra measurement controls are local. Ordinary replays can differ in
weather, automatic exposure, particles, character motion and lighting.

In the Academy 10:06 route the material switch occurred after frame 1760.
All ten replacement albedos appeared in the draw log at 1792. The first
albedo-only attempt mostly added grain. A normal-weighted projection made
fine stripes on distant planes. The retained two oblique projections use
world position without axis weights from screen derivatives. In a static
830 × 515 cliff crop the absolute RGB difference averaged 9.66 levels per
channel out of 255 compared with 0.16 over a second 32-frame interval with
no switch. The hill, earth and asphalt still change very little. These are
visibility checks only. The illustrated reference has simpler shapes, warmer
light and a different sky. The plaza mosaic is smoother, but the wall change
was too small to recommend a larger bake.

The 1080p Starter replay passed stop-on-error Vulkan validation, the
12 mm path and shoulder check and the actor and scenery ink checks. It
recorded 420 patch indices. The driver reported unused fragment outputs
on draws without a color attachment. Protected, forward and deep samples
had no changes above the frame check threshold. On the separate moving
close-up, both authored eye glints were intact in nine open-eye samples.
One blink closed both eyes. No character textures are part of the pilot.
The local lighthouse route uses Academy fast travel. Its camera differs
from the Field save reference. Wind, mist and actor motion make its grass
change inconclusive.

## Original integration review goals

Start with the badlands view facing the crates, fence and distant cliffs.
The earlier treatment at `37f4035` had heavy fissures. The current treatment
loses too much middle-scale rock structure. The following work is proposed.

1. In [world_paint_glsl.h](../runtime/nvn/vulkan/world_paint_glsl.h), inspect
   `rockPlane`, `fold` and `broadValue`. At distance the broad sample contributes
   up to 95 percent. Suppress fine grain while retaining medium-scale changes
   in traced light. Reject samples across depth, face and cast-shadow breaks.
2. Keep the thinner actor lines. Use a few tapered, world-anchored creases on
   rock, warm lit planes and neutral dark shadows. Check motion for shimmer.
3. Compare Vanilla, the approved natural-light FLUX reference and Painted PT.
   Match the camera, resolution, clock, weather and texture set. Also use the
   [same-frame diagnostics](RAY-QUERY.md#painted-mist) to isolate the paint pass.
   The reference images and game captures stay outside the source branch.

## Checks

```sh
python tools/test_play_traced.py
python tools/test_ray_capture.py
python tools/test_ray_world.py
python tools/scarlet-experiments/check_visuals.py
```

For a garden capture with the sun dump enabled, use
`python tools/test_ray_world.py --log path/to/game.log --path-blend --path-mm 12`.
The eye check accepts one `--glint-box X Y W H` per visible eye. Pick the boxes
from that frame's preview.
