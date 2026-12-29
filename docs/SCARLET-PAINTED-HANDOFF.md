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

## Next visual pass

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
