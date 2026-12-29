# Scarlet PT renderer

The integrated renderer includes terrain and foliage normal fixes, wetness and drainage changes, paving relief and highlight controls. Rebuild the game from this branch. The separate HD pack supplies the material overrides.

## Review settings

For the tested PT configuration use SCARLET_PAVEMENT_MM=7 for the smaller paving, LARECOMP_WORLD_TERRAIN_FACE=3 for terrain and grass, LARECOMP_WORLD_LED_SHOULDER=1 for signs and LARECOMP_WORLD_LAMP_SHOULDER=0.035 for lamp glass. The 70 mm Starter path is independent. Some distant lamps still clip.

## Optional research builds

Each patch targets the integrated renderer at a4440b1. Apply one at a time in a clean checkout with git apply tools/scarlet-experiments/NAME.patch and rebuild. Use a disposable save for capture testing. These are development snapshots, including diagnostic comparisons. They overlap and have not passed final visual review.

| Patch | Purpose |
| --- | --- |
| dayactor | Soft diffuse planes for character skin and clothing, SCARLET_DIFFUSE_PLANES=3 and SCARLET_PLANES_GAIN=0.72 |
| daycloth | Fabric and leather lighting, SCARLET_WEAVE=3 |
| meadow | Additional clumps for selected grass surfaces, SCARLET_MEADOW=1 |
| breakers | Stronger animated shallow-water crests, SCARLET_BREAKERS=2 |
| swash | Breakers plus shore wetness, SCARLET_SWASH=1 |
| coast | Shoreline comparison variant, SCARLET_COAST_AB=1 |

The water trials use LARECOMP_WORLD_SURF=1. The original effect was faint. Lighting drift prevented a fair final-frame comparison of the stronger version. Shoreline continuity and terrain contact remain under review.

The daycontact patch tests reduced ray bias near horizontal ground with SCARLET_GROUND_BIAS=1 and LARECOMP_WORLD_CONTACT_COMPARE=1.

The sandmix patch tests Asado sand layer normalization with SCARLET_STRATA=1.
