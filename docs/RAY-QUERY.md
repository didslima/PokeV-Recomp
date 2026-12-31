# Vulkan path tracing

## Enable path tracing in the Video settings

Path tracing (PT) is experimental and off by default. You need a Vulkan GPU
and driver with ray queries, acceleration structures, buffer device addresses
and geometry shaders. This pack was tested with Scarlet.

1. Open **Video** in the launcher settings or press **F1** in game and open **Video**.
   Scroll to **Path tracing** at the bottom of the page, below **Compatibility**.
2. Select **Download pack** to open [Scarlet PBR on Nexus Mods](https://www.nexusmods.com/pokemonscarletandviolet/mods/85).
   Download the complete pack in your browser. The app does not download any files.
3. Select **Open folder**. Extract the files into that folder. You should see
   `pack.txt`, the `.dds` files and the `.png` files together in `textures/hd`
   under the active data directory. If the archive already includes folders,
   copy the contents of its HD folder. Keep a backup of any previous pack.
4. Select **PBR textures** to check again. When it says **Ready**, select **Look**.
   **Realistic PT** uses traced lighting, shadows and reflections. **Painted PT**
   uses the same pack and adds illustrated edges, shading and brushwork.
5. Close the settings to save, quit the application completely and reopen it.
   Returning to the title screen alone cannot reconfigure the Vulkan device.
   To switch back, choose **Off** and repeat this step.

Start with **1** light sample, the **Built-in** denoiser and **35 mm** path relief.
More samples cost GPU time. **12 mm** reduces foot clipping on stepping stones.
**70 mm** can hide small feet. On Windows, **NVIDIA RR** requests Ray Reconstruction
with a built-in fallback. In Painted PT, lower **Paint strength** for more surface detail.
Optional painted maps are detected under `textures/painted/Combined120` and
`textures/painted/Maps` on restart. Both looks work with just the PBR pack.

| What the menu says | What to do |
|---|---|
| Missing or Nested folder | Check that the manifest is at `textures/hd/pack.txt`. Move the files up if you see `hd/hd` or `hd/textures/hd`. |
| Incomplete or Incompatible | Extract the complete compatible pack again. The standard HD upscaler alone cannot generate the required maps. |
| Unavailable | Check your GPU and Vulkan driver. |
| External | Start the app directly to use the menu. A scripted renderer launch has priority. |

The quick check reads the manifest, counts at least 12,610 distinct map names
and checks representative colour, normal, material and height files.
It runs again at startup when PT is selected. If it fails, the app keeps
standard lighting. For a full integrity check, use the verifier below.

## Play Scarlet with the integrated preset

From the repository root, pass the path to your built executable. Use
your normal data directory and an existing Scarlet installation. The
preset applies to the child process only and overrides the saved look.
Launching normally uses the saved Video settings.

Add `--stylized` before the executable to combine the soft outdoor
actor ramp (0.72), skin, coat, eye and fabric responses, extra native
grass clusters and aerial perspective. Actors share scene exposure
unless you explicitly opt into separate shadow recovery. This preset disables field distance blur, sets
the day and night keys to 0.085 and 0.018, and follows observed rain
for surface wetness and cloud cover. Numeric overrides such as
`--actor-ramp 0` and `--beams 0` still work. Ray Reconstruction
(`--rr`), focused water lighting (`--caustics`) and HD path relief
remain separate options.

```sh
python tools/play_traced.py path/to/PokeV-Recomp.exe
```

This enables the scene cache, traced sun, diffuse and glossy bounces,
emissive lights, night and indoor lighting fixes, shadow denoising and
temporal filtering together. Add `--rr` **before** the executable to
request NVIDIA Ray Reconstruction on compatible hardware. Both use the
same lighting settings. See [reconstruction requirements and diagnostics](#shadow-filtering-and-ray-reconstruction).
Arguments after the executable replace the default `--play --game-slot scarlet`.

This experimental preset traces sunlight at render resolution and
indirect lighting at half width and height. It is GPU intensive.
The opaque pass cannot replace lighting in every forward effect or
recover scenery never submitted by the game. Lamp material settings
were calibrated in the Academy plaza and the starting house. Check
other locations for false emitters.

When updating, rebuild the local game library with the matching runtime
if the loader reports a version mismatch. On Windows see the
[build instructions](BUILD-windows.md). Keep the previous runtime and
library together until the new pair has been tested.

### Scarlet HD materials

The [4090 handoff](SCARLET-4090-HANDOFF.md) describes the separate texture
pack. Restore it to the active data root and verify its contents there.
The renderer does not include or download the pack.

```sh
python tools/scarlet-pbr/verify_pack.py /path/to/textures/hd
python tools/play_traced.py --scarlet-hd --painted-mist --rr --surf --caustics --solar-arc --clouds .45 --diffuse-paths 1 path/to/PokeV-Recomp.exe
```

`--scarlet-hd` selects synchronous maps, path height and blending, matching
terrain normals, the 7 mm paving and lamp and LED highlight controls.
It uses built-in selectors and cannot be combined with `--surface-profiles`.
It enables the lens correction with `--rr` and receding water with `--surf`.
The diffuse phase correction runs only with a single temporal diffuse path.
Use `--rain-wetness 0` to disable wet ground. Omit `--painted-mist` to
keep the ordinary PT shading.

### Painted Mist

Use the optional exterior daylight treatment with the same lighting and
material settings as `--stylized`. Stock textures work. No model or image
generator runs during play.

```sh
python tools/play_traced.py --painted-mist --rr --surf --caustics path/to/PokeV-Recomp.exe
```

Omit `--rr` to use the normal temporal filter. Passing only `--stylized`
keeps the previous appearance. The following controls all accept 0 through
1, default to 1 and require `--painted-mist`.

| Control | Effect |
| --- | --- |
| `--paint-strength` | Overall mix. Zero skips the paint passes. |
| `--paint-rock` | Broad rock planes and tapered creases. |
| `--paint-field` | Vegetation, soil and ground brush marks. |
| `--paint-cast` | Trainer and creature shading and contours. |
| `--paint-ink` | Character contours only. |
| `--paint-lines` | Hard scenery edges, path seams and cliff strokes. |
| `--paint-air` | Sky colors and depth fade. |
| `--paint-water` | Color of traced water, vertical foam and spray. |

Individual controls adjust a layer. Stone and grass at zero still share
the general daylight grade. Actors bypass ground marks and aerial paint.
The renderer uses the original traced lighting for each surface. The
illustration pass works on the metered HDR image after reconstruction
and before the interface. It leaves values
at or below 1/64 scene-linear luminance unchanged. The daylight grade
fades out at night. A weaker contour can remain on lit actors and solid
edges without brightening dark areas. See the room emission section for
the enclosed hall lighting path.

On the cast, the traced diffuse term and smoothed facing guide the
transition between warm light and cool shadow. The coat treatment
excludes skin, near-black markings and bright glints. A bounded local
residual retains small changes in fabric and fur. Compare a white collar,
the underside of a muzzle and the edge of a shaded arm. For moving
subjects inspect the same input frame before judging line changes.
Check the presented image separately for eye highlights and thin crests.

The daylight pass measures the difference between the reconstructed PT
surface and its depth-aware wash before applying the palette. It puts a
bounded fraction back before drawing ink. The correction fades with
distance and across large changes in luminance. Mint and turquoise
surfaces that pass the grass color test get less vegetation paint, and
distant field pigment fades with the view. Set
`LARECOMP_WORLD_PAINT_DETAIL=0` to compare with the previous wash,
vegetation response and night contour behavior. This switch leaves the
texture set, PT history and metering alone.

For an optional second scale of rock pigment, set
`LARECOMP_WORLD_PAINT_STONE_MAP` to a seamless square PNG, 64 to 2048 pixels
wide. Use unsigned linear data. Red contains the signed shape field centered
at 128. Green and blue contain progressively softer versions of the same
field. Keep opposite borders equal and avoid directional light, sky, or
shadows in the map. A 512 pixel tile with blur radii of roughly 0.5, 2.4 and
8.5 pixels works as a starting point. The shader blends these channels
according to the projected pixel size. It uses two oblique world projections
over rock pixels, so the base material can retain its original UVs. Close
walls blend toward a shorter repeat. The two projections stay fixed in
world space as the camera travels. The renderer groups the resulting
values into broad tones and preserves the local traced shadow floor.
This layer affects illustrated color only. It adds no geometric relief and
does not feed back into traced illumination. Leave the variable unset to
disable it. The renderer reads the image once per launch.

The ridge treatment varies mineral colors across large rock planes and
reinforces the nearer side of occluding rock edges. It uses world-space
position and traced illumination and preserves the local light value
when blending pigments. Set `LARECOMP_WORLD_PAINT_RIDGE=0` to compare
the previous color and line response. `--paint-lines 0` disables scenery
lines while leaving the actor line setting alone.

The Badlands spires use a separate, very glossy rock layer. Painted PT
uses the native albedo, normal and roughness identities together to
select it and blends a matte mineral response using the original layer
weight. Replacing any one of these maps bypasses the correction. Set
`LARECOMP_WORLD_PAINT_SHALE=0` to restore the stock material response.

The optional alpha channel is a soil mask. White leaves the surface
unchanged. Lower values add small pigment marks to sunlit earth. With
`LARECOMP_WORLD_PAINT_SCRUB` greater than zero, supply two independently
tileable masks stacked vertically in alpha. The upper half contains soil
marks and the lower half contains grass strokes. The value controls the
strength of the grass from zero (the default, single mask) to one. The
strokes follow world coordinates and fade at grazing angles and distance.
They add color only. This is a material and pigment test, so other dry
terrain with similar colors can pick up the same strokes.

To try a separate set of painted albedos, keep the regular HD pack active
and set `LARECOMP_PAINTED_MATERIALS` to an absolute directory of
`<16-digit-hash>.dds` or `<16-digit-hash>.png` files. Matching single-layer
HD textures load the override synchronously. The loader tries DDS first,
then PNG, then the regular pack. The material pair overlay also accepts
both formats. Unset the variable and restart to remove the override.
`LARECOMP_PAINTED_NATIVE=1` also allows supplemental layers the regular
pack omits, provided that a recognized HD pack is active. The normal
texture eligibility rules still apply. Leave this off for HD-only sets.
Button prompts retain priority. The override does not require the stone
map, change normal or roughness maps, or modify any pack files.
Use `LARECOMP_TEX_HD_TRACE=1` to log successful loads. For an A/B
capture leave the override unset and use the material pair settings below.

The profile uses opaque material data, stencils, traced direct visibility
and recognized terrain and vegetation programs. Temporary markers
in the dielectric channel distinguish cliff faces from cutout plants.
The normal view restores the original values before lighting. The
terrain normal correction has its own flags. The launcher disables shader
preparation while paint is active to allow the variant. A low-resolution
guide averages traced brightness and geometric sun facing with rock
coverage and visibility weights. Two filter widths retain planes with
similar brightness, facing and projected depth. World-space cells then supply broken creases, so
the cliff can read at a distance without adding geometry. This cannot
change a silhouette, fill missing LODs, or cast new shadows. Unknown
geometry can miss the rock treatment, and terrain and vegetation
classification can vary on mixed materials.

The actor pass estimates diffuse illumination from traced luminance
and surface reflectance. It averages nearby samples of similar depth,
color and illumination. A soft ramp shapes the reflected light in
shade as well as direct sunlight. The skin ramp is gentler. Narrow
contours stay on the character side of depth edges. With eye finish
enabled, the renderer restores authored highlights after reconstruction.
Saturated luminous markings can receive an outer contour. Neutral
eye highlights stay outside the paint pass. Setting the cast control to
zero keeps the original character lighting while painting the world.

Water color requires a matching water triangle. A short downward ray on
steep faces estimates how close the falling water is to the ground.
The existing reflection remains the source of the water color.

For validation, set `LARECOMP_WORLD_PAINT_DUMP` to a rendered outdoor
frame number. The six images in the game's `build` directory include
the material profile, diffuse color, depth, ink pressure and two
same-frame HDR previews using the bounce preview curve. They exclude
the HUD and final game
display transform. Use `LARECOMP_WORLD_PAINT_FROM` to delay the color
pass until a specific frame for normal screenshot comparisons.

```sh
python tools/test_play_traced.py
python tools/test_ray_world.py
python tools/check_painted_frame.py path/to/build --require rock field cast falls
python tools/check_painted_frame.py path/to/trainer/build --require body skin --require-ink cast scenery
python tools/check_painted_frame.py path/to/closeup/build --glint-box 1653 619 58 60 --glint-box 1723 538 56 56
python tools/check_painted_frame.py path/to/cast-off/build --require field --unchanged cast
python tools/check_painted_frame.py path/to/night/build --neutral
```

The capture checker uses Pillow. Set each glint box to the corresponding
eye using X, Y, width and height in pixels. Only require groups visible in the
chosen view. A fully dark night control should match exactly.

### Reproduce the outdoor preview

Use this starting point for the lighting and material options used
in the outdoor preview. It leaves the portable filter active. Add
`--rr` before the executable to change reconstruction.

```sh
python tools/play_traced.py --sun-rays 2 --diffuse-paths 1 --leaf-transmission 0.25 --skin --coat --fabric --haze 0.75 --beams 1 --day-key 0.085 --rain-clouds 0.85 --rain-wetness 0.65 path/to/PokeV-Recomp.exe
```

Add [`--path-blend`](#cabo-poco-path-edges) only with compatible
replacement textures. The preview used a calibrated path, sand and
normal set. The launcher does not install replacements or change the
save directory, controller layout or resolution.

| Option | Launcher default | Effect |
| --- | --- | --- |
| `--sun-rays` | 6 | 1–32 samples per sun visibility pixel |
| `--diffuse-paths` | 3 | 1–24 paths per indirect pixel, independent of bounce depth |
| `--grass-transmission` | 0.25 | Light transmitted through recognized grass blades |
| `--leaf-transmission` | Inherit environment, otherwise off | Light transmitted through cutout foliage |

Each transmission value can be zero or between 0.02 and 0.5. For a
leaf-only test, use `--grass-transmission 0 --leaf-transmission 0.25`.
The sample counts above are launcher defaults. The runtime has separate
fallbacks for direct launches. Fewer samples can increase noise and make
temporal history more visible. Run `python tools/test_play_traced.py`
to check argument handling and the child environment without a game.

## Vulkan ray query diagnostic

Set `LARECOMP_RAY_QUERY=1` before launch to run a small compute test on
the selected Vulkan device. It is off by default. This diagnostic does
not change the game lighting.

The renderer checks support for acceleration structures, deferred host
operations, ray queries and buffer device addresses. It builds a triangle
and a translated instance, then dispatches two rays. The first must hit
at a distance of two units and the second must miss. The test releases
its allocations before gameplay. Look for this line in stderr.

```text
[ray] probe hit=2.0000 miss=-1.0000 PASS
```

If the driver lacks the required features, the renderer logs that ray
queries are unavailable and continues using its normal rendering path.
The diagnostic waits for the queue once during startup. The measured
result says nothing about the cost of tracing a full scene.

Run `python tools/test_ray_probe.py` with glslc and spirv-val on PATH
to compile and validate the compute shader for Vulkan 1.2 and 1.3.
Pass `--log path/to/stderr.log` to check a captured run. To also check
Vulkan API usage, install the Khronos validation layer and set
`LARECOMP_VK_VALIDATION_STOP=1` before launch.

## One-frame triangle capture

With the probe enabled, set `LARECOMP_RAY_CAPTURE_FRAME=N` to collect
world-space triangles from recognized opaque environment passes at
frame N. This requires geometry shaders and vertex pipeline atomics.
A diagnostic geometry stage passes the original vertices through and
appends triangles to a bounded storage buffer. The buffer holds at most
524288 triangles and stays allocated for the session.

The log reports the number retained, the total attempted and world
bounds after GPU completion. No mesh is written to disk. Coverage is
partial and can include repeated draws. The terrain passes supply world
positions directly. Other passes reconstruct positions from clip
coordinates, so check precision before using them for contact shadows.

Run `python tools/test_ray_capture.py` to exercise the selection rules
and compile and validate the generated stages with synthetic inputs.

## Experimental ray-traced ambient occlusion

Enable ambient occlusion in the game settings and set these three
variables before launch for automatic updates as the camera moves.

```powershell
$env:LARECOMP_RAY_QUERY = '1'
$env:LARECOMP_RAY_REFRESH = '1'
$env:LARECOMP_RAY_AO = '1'
```

The renderer submits a new acceleration structure build with the game
commands. The previous structure remains available until the new build
completes. The log shows `[ray] scene ready from frame` and then
`[ray] world AO active` when the lighting pass uses a structure.
Surfaces in the current depth
buffer receive occlusion from four cosine-weighted rays per pixel.
The shader uses the darker of the existing GTAO result and the attenuated
ray visibility. It fades the ray contribution out between 23 and 36
game units. The existing depth-aware filter smooths both contributions.

Automatic updates sample a new set of visible draws after a camera
translation of four game units or a horizontal turn of roughly 35 degrees.
The minimum interval is 24 frames. A stationary camera refreshes after
240 frames to pick up streamed objects. The pass falls back to GTAO when
the camera is more than 24 units from the last successful capture.

Selected buildings, doors, curbs, paving, pots, tree trunks, roots and
nearby terrain cast ray occlusion. Experimental grass shells take over
the terrain geometry stage and disable terrain capture while enabled. With sun tracing off, leaf cards are excluded from mixed foliage passes. Characters can
receive it. Each snapshot contains a subset of the world, so lighting
can change abruptly on a refresh. For a fixed snapshot, omit
`LARECOMP_RAY_REFRESH` and set `LARECOMP_RAY_CAPTURE_FRAME` instead.
Leave the variables unset for regular
play. Set `LARECOMP_GTAO_DEBUG=4` to inspect filtered ray visibility once
the structure is ready. Run `python tools/test_ray_ao.py` to validate the
raster and ray shader variants without running the game.

To check a camera-turn test, run `python tools/test_ray_ao.py --log
path/to/stderr.log` on the log from a complete strict validation run
with automatic refresh. The check requires multiple published scenes,
active AO and no truncated captures. Add `--ground` to check for terrain
and both relief materials in a run near the starting house with stone
relief enabled.

### Experimental hybrid sun shadows

On a Vulkan ray-query device set `LARECOMP_RAY_QUERY=1` and
`LARECOMP_RAY_SUN=1`. The latter requests automatic scene refresh
even when ray AO is off. Leave `LARECOMP_GTAO_GNORMAL` at its default.
The matched Scarlet outdoor lighting variant supplies its own sun direction,
inverse camera transform, normals and native visibility. Other variants
and unsupported devices keep the native pass.

The renderer traces twelve visibility rays per half-resolution sample
over a disk. `LARECOMP_SUN_RADIUS` controls its angular slope (0.016 by
default, range 0.001 to 0.06). `LARECOMP_SUN_STRENGTH` ranges from 0 to 1.
The lower of native and traced visibility feeds the game's own depth-aware
sun shadow upsampling. This can add missed shadows but cannot remove a
native shadow or fix a shadow that is already too dark. The effect fades
between 43 and 70 game units. This pass does not trace indirect bounces.

The scene still comes from submitted draws. Nearby leaf cards on selected
materials are approximated by a triangular grid filtered by the albedo
alpha at each cell centroid. Only ray geometry changes. Wind animation
can lag until the next snapshot. Characters, unrecognized materials and
off-camera objects that the game culled rely on the native fallback.
Rapid turns can temporarily expose missing casters.

For testing, `LARECOMP_SUN_FROM=630` starts the effect at frame 630.
`LARECOMP_SUN_DUMP=633` writes `build/sun.png` on frame 633. Red is
combined visibility, green is native visibility and blue is ray visibility.
The diagnostic readback stalls rendering. Test with
`python tools/test_ray_sun.py --log path/to/test.log` after a strict
validation run with a dump, or omit the log for an offline shader check.

## Experimental stone relief

Set `LARECOMP_STONE_RELIEF=1` alongside the ray capture options above.
On supported paving and exterior stone materials the geometry stage emits
25 subtriangles per nearby triangle, sampling the diffuse texture at mip 2
with the material UV transform. Light areas rise up to 16 mm on paving
and 12 mm on walls. Displacement fades between 6 and 12 units of camera
depth. The log reports the first matching draw per material slot.

Brightness approximates height, so painted details may appear raised.
The original face covers gaps and remains the ray acceleration geometry.
The original normal maps still drive shading. This option is off by default.
Run python tools/test_ray_capture.py to validate the shader variants.

### Blended stepping stones

A compatible HD pack can provide a linear height field in the otherwise
unused alpha channel of the path albedo (8592a4810605abf8). Black is ground
level and white raises the stone by 35 mm. Supply a matching tangent-space
normal map (5ff244a5f437da1d) for edge shading. Only set
LARECOMP_PATH_HEIGHT=1 with such a pack and the stone relief options above.
An opaque alpha channel will raise the entire path. Example bake with a
grayscale height map and a base normal that contains only the fine detail:

    python tools/za/material_maps.py height.png out --path-albedo path.png --normal detail.png --strength 6.5 --wrap

Use albedo.png and normal.png under the original hashes in the HD pack.

Each nearby path triangle is subdivided into 225 triangles. The geometry
shader applies the material UV transform and fades height according to
the sand blend. Collision, shadow casters and ray geometry remain at
their original positions. Subdivision can be expensive on large paths.

### Traced stepping stones

The world renderer has a separate opt-in mode. Use `--path-height`
with `tools/play_traced.py` or set `LARECOMP_WORLD_PATH_HEIGHT=1`.
It requires the HD stepping-stone albedo described above with a real
height channel. Leave this off for ordinary opaque replacement textures.
The renderer recognizes the material and HD replacement flag but cannot
infer the meaning of arbitrary alpha values.

On the six-varying path pass, the geometry shader divides each nearby
triangle into 22 segments per edge. It uses the same displaced points
for rasterization and the live ray scene. Heights below 0.10 are flat,
those above 0.94 reach 70 mm, and the sand blend and distance fade
reduce the displacement. The combined `--scarlet-hd --painted-mist` preset
caps the Starter path at 35 mm. Use `--path-mm 12` for the earlier shallow
setting if raised stones intersect small feet. This adjusts both
raster and ray geometry. The cap accepts 1 to 70 mm and leaves smaller
paving and harbor surfaces unchanged. Flat subtriangles add no extra ray geometry.
The original face covers cracks and is the sole retained proxy when
the draw leaves the scene. Shadows from individual raised edges can
therefore disappear when the game culls the path. Gameplay collision
is unchanged.

Run `tools/test_ray_capture.py` to validate strip coverage and shader
compilation. For a live check, pass `--path-height` to
`tools/test_ray_world.py` with a Cabo Poco capture log.

### Exposed wet ground

`--wetness` controls the outdoor surface response independently of the
weather. On upward-facing, rough, nonmetallic scenery, an upward ray
checks for shelter in the captured scene. Wet surfaces darken and
reflect light in a narrower lobe. Rougher surfaces retain more scatter.
The adjusted base color and roughness feed lighting, temporal history
and reflection guides. No screen-space reflection pass is used.

The effect fades from 24 to 38 world units and skips detected rooms.
The pass uses the ray’s remaining visibility for partial canopy
coverage. Opaque roofs still give hard boundaries with one ray.
The pass also accepts zero-stencil surfaces with valid depth and
near-maximum roughness and specular level, as seen on outdoor soil.
The scenery stencil can include horizontal props and roofs. Missing geometry cannot
intercept rain. This is a material approximation without pooling or
a simulated water layer. With `LARECOMP_WORLD_RECEIVER_DUMP=1` and
the usual paired capture, use `tools/test_ray_world.py --log <capture>
--wet` to check the original and modified roughness on the same frame.

The shelter query ignores moving actor surfaces. During wet capture,
opacity marker 127 identifies outfits and accessories alongside the
existing skin and creature tags. Lighting rays continue to treat these
triangles as opaque where covered. The shelter ray compares the range of
actor hits with shadow proxy hits along that ray. A proxy within the
actor interval plus 12 cm on either end is treated as a duplicate.
Independent overhead proxies and ordinary roof triangles still block
rain. On silhouettes where only the proxy intersects, a few dry pixels
can remain. The first frame of a wet transition can still lack the
additional actor marker.

For the 1920 by 1080 Academy plaza view, use
`--wet-patch 880 962 179 73` on the paired receiver capture. This
checks for exposed paving around the trainer's shoes and requires
fewer than five percent of those samples to remain dry.

### Rain-driven wetness

With `--rain-wetness`, three consecutive frames submitting recognized
rain particles start a gradual buildup. The renderer reads the last
completed frame because particles arrive after opaque lighting. It
counts a frame once even if multiple rain shaders draw. Full buildup
takes 45 qualifying frames. After six missed frames, water dries over
180 frames. Detected rooms, long gaps and renderer resets clear this
history. A manual wetness value sets a minimum outdoors.

This is a draw-based estimate. Preloading a shader does not count.
The current detector ignores GPU-indirect draws. Effects rendered with
other shaders or culled particles can leave the ground dry. A submitted
draw can count even if the particles end up hidden. Timing depends on
rendered frames. With manual wetness off, add `--rain-state dry` or
`--rain-state rain` to the capture validator for a stable weather check.
The rain check requires the receiver dump. The state transition tests
in `test_ray_capture.py` run without waiting for in-game weather.

### Cabo Poco path edges

`--path-blend` includes `--path-height`. Set both
`LARECOMP_WORLD_PATH_HEIGHT=1` and `LARECOMP_WORLD_PATH_BLEND=1`
when running directly. This experiment targets one HD pack. The path
albedo, sand albedo and sand normal must all be replaced. The source
hashes identify the game materials, not the contents of the replacement
files. Different packs can produce a bright or dark border.

The path shader already samples a second sand layer. On the tested
stretch its vertex weight is zero right up to the edge. The new weight
uses distance to the repeating UV boundary and preserves stronger
authored weights. This fades both the color and the normal in material
space. The sand multiplier (1.25, 1.08, 1.02 in linear RGB) was calibrated
against the adjacent ground before lighting. The geometry stage uses
the same falloff for height. Secondary rays still see a single path
color sample per triangle, so the color transition is approximate in
indirect lighting.

Use `tools/test_ray_world.py --log <capture> --path-blend` to check
activation. Include the same `--path-mm` value when testing a capped draw.
The check requires a recorded indexed patch after PT starts. Compare the receiver color dump as well as gameplay to
distinguish material changes from lighting differences.

## Live world lighting for Scarlet

This experimental path is off by default. Launch the Vulkan renderer with
`LARECOMP_RAY_QUERY=1` and `LARECOMP_RAY_WORLD=1`. The ray-query probe must
pass and geometry shaders must be available. Keep geometry shell and
stone relief options off. The live capture stage uses that geometry slot.
The game, texture packs and saves are external.

On the tested outdoor renderer the mesh capture runs after skinning and
wind deformation. It covers the five-output material draws with compatible
camera buffers and vec4 outputs in locations 0 through 12. The capture
stage reserves locations 13 through 15 for position, classification and
identity. This includes the sparse ten-output vertex layout used by
arched windows and the upper academy facade. It also collects the two
sun cascade submissions to include casters outside the camera frustum.
Those draws emit no raster primitives in world mode. The half-size guest
cascade resolve is bypassed. The lighting pass reads a new t7 visibility
image, with no minimum or distance blend against the original. The
local light volume draws use finite rays to their interpolated centers.
The matched 16-texture lighting variant reads depth at t7. Its replacement
uses the spare t8 lookup and takes the inline shader's no-cascade branch.
The first present initializes the geometry buffer before any live build.
The sun and local lights use the same scene and transmission tests.

The build runs on the graphics queue before the first supported light.
The GPU clears unused primitives to NaN and builds a single BLAS and
identity TLAS each frame. It reserves 2,434,464 triangle slots for the
current frame and 65,536 for water. Water is submitted after lighting, so
the next frame uses the preceding water surface. Camera and cascade meshes
can overlap. The mask pass and bounce integrator tag shadow-only
proxies (opacity byte 253) and reject a proxy intersection if the
projected hit lies in front of the nearest of four camera depth samples.
This prevents a coarse invisible facade from sealing a visible door.
Hits beyond the camera frustum keep their original masks. This test
does not create occlusion, and it does not apply to ordinary geometry. The counter reports submissions, not distinct meshes.
Grass and actors are subsets of the totals. A sampled count over capacity
logs `OVERFLOW` and excess writes are dropped.

A GPU table keeps previously submitted static scenery (landscape and
stencil class 1) within a default 72 m of the camera. A triangle stays
eligible when its bounding box intersects that sphere, even if its first
vertex is outside. A larger radius costs traversal time and table space.
The retention budget stays fixed, and unseen geometry still requires an
initial game submission. Offscreen surfaces do not expire on
a timer when the camera remains in this neighborhood. It stores actual triangle positions, cutout coverage and color.
The key combines vertex buffer, material, instance, primitive and a 4 m
world cell. Geometry shaders claim a slot and publish the current source
index. After a barrier a compute dispatch refreshes each occupied slot
or emits its absent offscreen triangle into a separate three-million-primitive
region before the BLAS build. The current frame always takes priority.
Actor and cascade draws do not populate history. For a cached static
triangle that returns to the frustum without a live draw, the resolver
checks the current depth at its vertices and centroid. A fully hidden
triangle still casts shadows behind the foreground. If exactly one of
the twelve vertex depth samples straddles a silhouette, the resolver
retries that vertex up to 1.5 pixels toward the projected centroid,
with perspective-correct depth. The retry and centroid must both have
four blocking samples. An exposed tip or a gap at the center still
suppresses the stale triangle. This also covers static geometry
culled by occlusion within the frustum. The counter `occluded casters`
is a subset of the retained triangle count. With no depth view, or
`LARECOMP_WORLD_OCCLUDED=0`, this extra retention is disabled.
Other in-view stale triangles are excluded immediately and retired
after 16 consecutive visible misses. Offscreen and depth-occluded builds
reset this count without marking the surface fresh for color capture.
This avoids overlaying an older LOD or wind pose on a live surface.
After the primary pass, a compute shader projects the center of each fresh
cached triangle. When the measured depth matches it stores linear diffuse
color for later offscreen bounce hits. The albedo counters give the number
of refreshed samples and the number reused by retained triangles. A renderer reset or skipped build clears stale entries.
Frames without cascade draws can still reuse the cached scenery. The table is finite.
Index misses and retained counts are logged alongside capture statistics.
A CPU projection relative to the camera checks all three clip axes.
A triangle inside the screen rectangle but outside clip depth can still
cast a shadow, so the offscreen cache keeps it.
Wind and LOD changes can leave old silhouettes. The cache cannot supply
geometry never submitted. A warm-up turn helps populate it.

The outdoor cascade pass also read an animated cloud field. World mode
uses that independent texture and its world-space transform for sun and
secondary light transmission. The guest cascade depth and resolved
shadow image are not inputs to those rays.

The half-size GI pass samples cosine-weighted paths, testing visibility
to the sun at secondary hits. It uses depth-verified G-buffer colors,
then per-triangle material samples when available and a neutral fallback.
A diffuse path that escapes after a surface hit samples an approximate sky
gradient, scaled by sun power. The last bounce also checks sky visibility.
The renderer keeps the original material BRDF and specular probe. By
default it also keeps the diffuse environment probe. On the two verified
outdoor variants, the optional traced sky replaces a fraction of that
diffuse lookup with cosine-weighted rays that escape into the upper
hemisphere. It uses a daylight-dependent gradient, not the rendered clouds
or an HDR sky capture. It also lights secondary hits. At full replacement
the first-hit occlusion multiplier fades out to avoid darkening already
occluded surfaces twice. Changing the mix discards temporal history.
The sky contribution shares the diffuse GI gain. A camera-relative matrix
computed on the CPU projects bounce hits for material lookup.
The spatial filter and full-resolution reconstruction share the temporal
pass's surface metadata, including octahedral normals, depth and diffuse
brightness. Reconstruction uses the actual sample position (full-size
texel 2q + 1) and attenuates mismatches at geometry and material edges.
In isolated mode a half-resolution diffuse gather with less than 0.035
total weight looks for nearby compatible rays in a 4×4 neighborhood.
It fills only the missing fraction. Samples at a relative depth gap of
2.4% or more, normal agreement at or below 0.68, or a difference of
0.18 or more in square-root luminance contribute nothing. Specular
reflections never use this wider gather. Unsupported samples still
fade to zero. This does not address broad shadows on backlit actors.

With `LARECOMP_WORLD_GATHER_PAIR=1` and an isolated world pair,
`build/gather_before.png` and `build/gather_after.png` show the same
sample set without and with this fallback, before transmission and
Ray Reconstruction. The log test counts changed pixels and checks
for loss of exterior light. Expect sparse differences along silhouettes
and noise when viewing raw samples.

For half-resolution reflections, weight each glossy tap separately
using the roughness, metallic and metal tint at its original ray
position. Normalize only the accepted glossy weights. This avoids
spreading a mirror-like highlight across a neighboring matte material.
Diffuse weights and full-resolution transport are unchanged.
`LARECOMP_WORLD_GATHER_PAIR=2` uses the same two image paths for
a comparison with only this specular filter toggled. Reflected light
can increase or decrease as incompatible samples are removed.

A two-scale spatial filter precedes temporal reprojection.
Each frame rotates the path sequence. A double-precision solve maps this
frame's clip coordinates directly into the previous clip space, avoiding
a per-pixel matrix inverse and a round trip through large world coordinates.
Reprojection rejects inconsistent depth, normals and diffuse brightness.
It clamps retained light to the current neighborhood. Camera jumps over
eight metres, invalid transforms, resolution changes or skipped frames
start with fresh samples.
World lighting replaces the optional GTAO and SSGI passes on supported
frames. Other rendering paths may still use the base renderer.

| Variable | Default | Effect |
| --- | --- | --- |
| `LARECOMP_WORLD_HISTORY` | 1 | Cache static offscreen geometry on the GPU |
| `LARECOMP_WORLD_HISTORY_RADIUS` | 72 | Static caster retention radius in metres, accepts 8 to 256 |
| `LARECOMP_WORLD_WEATHER` | 1 | Attenuate sunlight under moving clouds |
| `LARECOMP_WORLD_TEMPORAL` | 1 | Reproject diffuse lighting and proximity occlusion |
| `LARECOMP_WORLD_RAYS` | 8 | Sun samples per visibility pixel, 1–32 |
| `LARECOMP_WORLD_COLOR_CACHE` | 1 | Save verified diffuse albedo for offscreen hits |
| `LARECOMP_SUN_RADIUS` | 0.005 | Sun disk radius as a slope |
| `LARECOMP_WORLD_PATHS` | 6 | Diffuse paths per GI pixel, 1–24 |
| `LARECOMP_WORLD_BOUNCES` | 2 | Secondary surfaces per path, 1–6 |
| `LARECOMP_WORLD_GI` | 0.7 | Indirect diffuse contribution |
| `LARECOMP_WORLD_OCCLUSION` | 0.74 | Proximity occlusion strength |
| `LARECOMP_WORLD_RELIGHT` | 0 | Replace lit opaque RGB with isolated ray-query sun and diffuse transport |
| `LARECOMP_WORLD_RELIGHT_FROM` | 0 | First frame using isolated lighting |
| `LARECOMP_WORLD_RAYLEIGH` | 0 | Vertical optical depth at 550 nm in isolated mode (0–1) |
| `LARECOMP_WORLD_AIR_ORDERS` | 5 | Atmospheric scatter orders (1–12), independent of the surface bounce limit |
| `LARECOMP_WORLD_LOCAL` | 0 | Opt into authored point volumes, including unanchored fill lights |
| `LARECOMP_WORLD_MESH_LIGHTS` | 1 in isolated mode | Direct sampling of observed emissive surfaces |
| `LARECOMP_WORLD_EXTERIOR` | 1 | Recognize the tested house backdrop and sample its windows in isolated mode |
| `LARECOMP_WORLD_ROOM_EV` | automatic | Override indoor metering with a fixed exposure gain in stops, 0–14 |
| `LARECOMP_WORLD_ROOM_BOUNCES` | inherited | Override the diffuse and glossy path limit only in recognized rooms, 1–6 |
| `LARECOMP_WORLD_ROOM_EMISSION` | 0 | Enable starting house fabric shades at night and measured wall lamps in enclosed halls |
| `LARECOMP_WORLD_SHADE_EV` | 1 | Scale emitted radiance from those shades in stops, −8 to +12 |
| `LARECOMP_WORLD_ACTOR_FACING` | 0 | Orient actor shading normals consistently for primary lighting, bounce rays and reconstruction |
| `LARECOMP_WORLD_FABRIC` | 0 | Widen selected dielectric outfit highlights in the traced material inputs |
| `LARECOMP_WORLD_ACTOR_RAMP` | 0 | Soft direct diffuse lighting bands on outdoor actors, 0 to 1 |
| `LARECOMP_WORLD_COAT` | 0 | Directional diffuse response on rough creature body surfaces, 0 to 1 |
| `LARECOMP_WORLD_DERMAL` | 0 | Outdoor direct diffuse exchange on visible skin, 0 to 1 |
| `LARECOMP_WORLD_TRANSMISSION` | 0 | Strength of the outdoor backlighting approximation for skin and red creature body material, 0 to 1 |
| `LARECOMP_WORLD_VARIANCE` | 0 | Adapt isolated temporal history and spatial filtering to luminance variance, requires temporal accumulation |
| `LARECOMP_WORLD_WIDE_FILTER` | 0 | Use four display passes for each variance-filtered lighting buffer |
| `LARECOMP_WORLD_FULL_SUN` | 0 | Match directional shadow rays to the full depth buffer in isolated mode without increasing diffuse or glossy ray counts |
| `LARECOMP_WORLD_FULL` | 0 | In isolated mode trace at the full depth-buffer size. This quadruples the number of ray origins and increases memory usage |
| `LARECOMP_WORLD_MATERIALS` | 1 | Decode the deferred shading model before isolated lighting. Skin and hair models (2 and 3 in stencil bits 3–5) retain diffuse color and dielectric reflectance. Set to 0 for comparison with raw green as metalness. |
| `LARECOMP_WORLD_GGX` | 1 | In isolated mode, evaluate the direct sun with material roughness, metalness and Smith GGX when the verified G-buffer is present |
| `LARECOMP_WORLD_SECONDARY_GGX` | 0 | Enable GGX at later hits when glossy paths are enabled and material data is available |
| `LARECOMP_WORLD_GLOSSY_ADAPTIVE` | 0 | With one glossy path, trace a second sample on smooth surfaces (roughness below 0.25) and polished metals (metalness above 0.5 and roughness below 0.5). Uses the deferred material, independent of water and the separate transparent window shader. |
| `LARECOMP_WORLD_GLOSSY` | 1 | Additional glossy paths per ray pixel (0–4) on matched GGX materials. Zero disables glossy paths and local highlights |
| `LARECOMP_WORLD_DARK_TEST` | 0 | Zero directional, local, emission and atmosphere power in isolated mode for light leak checks |
| `LARECOMP_WORLD_SKY` | 0 | Fraction of diffuse probe replaced by traced sky, 0 to 1 |
| `LARECOMP_WORLD_SKY_FROM` | 0 | First frame for the sky replacement, for controlled comparisons |
| `LARECOMP_WORLD_BALANCE` | 0 | With a sun dump, write the lighting contributions to `build/balance.png` |
| `LARECOMP_WORLD_DEBUG` | 0 | 1 shows indirect light, 2 shows visibility from occlusion |

For outdoor validation enable Vulkan validation, set `LARECOMP_SUN_FROM`
to a frame after loading and `LARECOMP_SUN_DUMP` to a later frame.
For a matched comparison set `LARECOMP_WORLD_PAIR` to the same positive
frame as the dump, with isolated lighting on and debug views off. On that
frame only, native cascades, point volumes and the deferred probe run
normally for the reference. The renderer saves the opaque scene before
and after replacing the lit RGB, both using the same display curve.
See `build/pair_native.png` and `build/pair_traced.png`. Both omit the
later sky, forward draws, post-processing and HUD. These captures cannot
measure frame cost since they execute both lighting paths and read back
the results.

In isolated mode, geometry pixels get visible direct sunlight and diffuse
bounces. The two verified outdoor variants use color alpha for roughness,
material green for metalness and normal alpha for dielectric reflectivity.
Direct specular uses the traced sun visibility and a GGX microfacet BRDF.
Other layouts fall back to Lambertian diffuse. The old RGB has zero
blend weight. With zero air density, misses return black. For nonzero optical depth,
the renderer treats the directional source as incident solar irradiance
above a plane-parallel atmosphere. Beer–Lambert attenuation reduces
direct light. The CPU tabulates first-order scattering analytically.
Each subsequent order propagates radiance in 24 directions through 32
optical layers, integrating the three azimuthal harmonics of the Rayleigh
phase function. The cache key includes solar elevation, power, optical
depth and order count. Upper-hemisphere rays that escape the BVH evaluate
these harmonics from a 257×3 table. The atmosphere assumes a black lower
boundary and ignores ground curvature, aerosols and polarization. Ground
reflections within the scene still use the material path integrator. The visible sky background
is separate. Setting the light power to zero also extinguishes the air.
Native probes, weather mask, additive
GI gain, post-process skin diffusion and AO are excluded. With `LARECOMP_WORLD_SKIP_NATIVE=1` (default), the two recognized
14/16-input deferred shaders keep their stencil tests and background
path, but return black before native lighting on matched depth pixels.
The traced composite supplies the lighting there. Matched point volumes
still supply their light data but discard their fragments after activation
is known from the previous frame. The first frame can still execute them.
Forward draws, the visible sky and shading painted into albedo remain.
Water has a separate experimental override below.
Set the switch to zero to run the original lighting before discarding it.

### Night lighting

Night grading is opt-in. The directional beam retains a high elevation
at night. Use its incoming spectrum before atmospheric attenuation as
a proxy. The smooth weight uses (blue minus red) divided by luminance,
from 0.35 to 1.0. It can also respond to strongly blue weather. No time
or map is hard-coded. The diagnostic log prints the weight.

| Variable | Default | Meaning |
| --- | --- | --- |
| `LARECOMP_WORLD_HAZE` | 0 | Exterior aerial perspective. Pass `--haze 0.75` before the executable to try it. Range 0 to 4. |
| `LARECOMP_WORLD_BEAMS` | 0 | Experimental direct and local scattering. Pass `--beams 1` before the executable. Range 0 to 4. |
| `LARECOMP_WORLD_DAY_KEY` | 0 | Enable outdoor daylight exposure adaptation. Try `--day-key 0.085` for shaded terrain. Range 0 to 0.18. |
| `LARECOMP_WORLD_RAIN_CLOUDS` | 0 | Optional rain coverage target. Pass `--rain-clouds 0.9` to increase cloud cover when rain is detected. |
| `LARECOMP_WORLD_RAIN_WET` | 0 | Maximum rain-driven wetness from 0 to 1. Use `--rain-wetness 0.8` to opt in. Works with `--native-rain` too. |
| `LARECOMP_WORLD_WET` | 0 | Manual wet ground amount from 0 to 1. In the traced launcher use `--wetness 1` for the strongest effect. Independent of rain particles. |
| `LARECOMP_WORLD_RAIN` | 0 | Soften coverage on the observed straight-alpha rain particle shaders. The traced launcher enables this. Pass `--native-rain` before the executable to keep original opacity. Weather timing, movement and depth fade remain game-controlled. This does not trace refraction through particles. |
| `LARECOMP_WORLD_CLOUDS` | 0 | Exterior cloud coverage from 0 (clear) to 1 with relighting, water and dome replacement active. The traced launcher uses 0.55. Pass `--clouds 0` before the executable to disable the volume. |
| `LARECOMP_WORLD_MOONLIGHT` | 1 | Nighttime multiplier (0–8) on the existing cold directional beam after night EV. Fades with the night weight. The traced launcher uses 2. Pass `--moonlight 1` before the executable to restore the earlier intensity. This does not depend on a visible lunar disc or change lamp power. |
| `LARECOMP_WORLD_ACTOR_SHADE` | 0 | Maximum extra exposure for actors in daylight shade with day metering, 0 to 2 stops |
| `LARECOMP_WORLD_ACTOR_STOPS` | 0 | Maximum extra exposure for dark actors in auto-metered rooms and outdoors at night, 0 to 2 stops |
| `LARECOMP_WORLD_NIGHT_SHADOWS` | 0 | Maximum extra exposure for deep shadows in stops (0 to 2). Requires the outdoor night meter. |
| `LARECOMP_WORLD_NIGHT_EV` | 0 | Attenuate the cold beam by up to eight stops, before calculating the atmosphere, reflections and GI. |
| `LARECOMP_WORLD_NIGHT_CHROMA` | 1 | Retain this fraction of the incoming beam chroma at fixed luminance. |
| `LARECOMP_WORLD_NIGHT_GRADE` | 0 | Fade the SDR pastel grade toward a less saturated shadow treatment and suppress pastel fog. Requires the pre-HUD pastel pass. |
| `LARECOMP_WORLD_EMISSION_EV` | 0 | Material emission adjustment in stops, also active in daylight. Applies once before direct display and sampling. |
| `LARECOMP_WORLD_NIGHT_KEY` | 0 | Optional log-average luminance target at the end of the traced outdoor water pass. Zero disables it. |

The outdoor meter samples a 32×18 grid of the HDR buffer, excluding
sky and zero radiance. Exposure increases by at most three stops.
It adapts more slowly to darkness than to brightness. The gain applies
to the camera image after transport, never to the light sources.
The water, sky and opaque diagnostic captures precede this step.
It shares the water pass's coverage limits.

For night visibility try `--night-shadows 1` in the traced launcher.
After the night meter applies global exposure, a luminance curve lifts
dark foreground pixels with a common RGB multiplier. The correction
fades with daylight and decreases as luminance rises above the meter
key. Zero remains zero. Sky pixels and later forward passes such as
glass and the HUD bypass this curve. The option leaves traced radiance,
reflections and source sampling unchanged. Large values can amplify
noise. When enabled with a water pair capture, compare
`build/night_before.png` and `build/night_after.png` on the same frame.

### Traced water

Optional forward window reflections

Enable LARECOMP_WORLD_GLASS=1 with isolated lighting, traced water and
atmospheric scattering. This selects the verified eleven-texture glass
pass after exposure on the same scene target and frame. The original
shader still computes layer coverage. Glass normals use camera-relative
position derivatives so nearby window reflections remain stable far from
the world origin. A ray from the pane follows the geometric reflection
direction and uses dielectric Fresnel for the reflected RGB.
It sees the shared atmosphere, visible emitter patches and direct sun
visibility on the first surface hit. A single visibility ray toward the
bisector of the hit normal and zenith samples the clouded sky. The
projected upper hemisphere weight is (1 + normal.y) / 2. This estimates
diffuse skylight on reflected geometry, without tracing further surface
bounces. It can miss skylight through narrow openings. This pass lacks
normal-map perturbation and refraction. Its RGB bypass removes a blue
window contribution that survived even with both native cubes disabled.

The traced launcher sets `LARECOMP_WORLD_GLASS_TRANSMISSION=0.36`
for straight source-over blending. The default without the launcher is
zero. An opaque curtain-shaped layer once blocked the entire lit pane
behind it even where the reflected ray returned black. With coverage A,
Fresnel F and transmission T, reflection receives A F and the underlying
surface receives 1 − A + A (1 − F) T. The remaining energy is absorbed.
Only the underlying traced image supplies transmitted light. This
approximation does not simulate scattering inside the curtain. Other
blend modes keep the original coverage. Run the world test with
`--glass 0.36` and a log to require the enabled pass and matching setting.

Set `LARECOMP_WORLD_GLASS_SKY=0` to disable the extra sky sample
while preserving sky reflections on misses. Check the log with
`--glass 0.36 --glass-sky on` or `--glass 0.36 --glass-sky off`.
For a separate diagnostic capture, `LARECOMP_WORLD_GLASS_AUDIT=1`
replaces the traced pane with opaque colors. Blue marks a reflection
miss, green marks a surface with positive diffuse skylight, and red
marks other surface hits. These colors precede the game display grade.

Check the log for both "glass rays enabled" and "traced forward glass".
A missing variant, inactive frame, different target or untranslated shader
retains native rendering. For a leak test, compare the unlit window area
with adjacent unlit wall pixels in the final gameplay capture as well as
checking the intermediate buffers. The HUD and display grade still run.

In isolated mode, `LARECOMP_WORLD_WATER=1` disables the screen and
planar reflection paths. After the water draws it replaces newly written
near-horizontal depth with dielectric reflection and refraction using
the same scene and atmosphere as the opaque pass. Water intersections
are ignored in these rays. Ripple normals come from a band of gravity
waves filtered by the projected pixel footprint. Set
`LARECOMP_WORLD_WAVES=0` for a flat interface.

This is a single interface with a homogeneous medium, estimated RGB
absorption and scattering coefficients in inverse metres, and one
visibility sample per incident direction for single scattering. Sun and
diffuse sky light reach both the water column and the first bottom hit.
The sky integral uses a vertical sample weighted by pi. For diffuse
reflection hits, one ray bisects the sky and surface normals, weighted
by the projected sky fraction. Both estimates use the same atmospheric
lookup and cloud field as the sky. A single direction can miss partial
occlusion or a bright patch of sky. Mirror hits also use cached diffuse
and emission, direct sun and shadowed point lights. With a nonzero local
radius, reflection rays also see the projected disk of in-range lamps before the first blocker. No local
light scattering underwater, multiple internal reflections or
displacement yet. The depth
test can miss shore pixels or accept other horizontal depth writes.
Without a matching outdoor world pass the original surface stays.

The experimental `--caustics` switch (`LARECOMP_WORLD_CAUSTICS=1`)
uses the same 24 gravity wave phases as the reflection normals. Short
waves bend gradually in world space to break up regular interference.
The surface normal and curvature include the derivatives of that bend. It estimates
the underwater footprint of a refracted sunbeam from the wave height
Hessian. Only direct light on the first traced bottom hit changes. The
approximation assumes a nearly horizontal interface, corrects the entry
point once and bounds the gain near folds. It fades with distance,
depth and low solar elevation. It does not resolve multiple overlapping
beams. Deep water, missing bottom geometry, the sky and flat wave mode
retain their original response. Add `LARECOMP_WORLD_CAUSTICS_PAIR=1`
to a water pair to isolate focusing. This takes precedence over the
diffuse sky comparison if both controls are requested. Validate this pair
with `test_ray_world.py --log <game.log> --water visible --caustics`.
The bottom query begins 12 mm before the interface to catch near-zero
depths along the waterline. The lead is removed from optical distances.

The optional `--surf` switch (`LARECOMP_WORLD_SURF=1`) uses the refracted
hit plane to estimate depth at the water surface. Noise moves the foam
band across gently sloping shelves in the first 16 cm of water. Its
lighting uses the same visibility and sky queries as the waterfall.
Flat mode, walls and horizontal floors are excluded. This is a visual
approximation, so similarly sloped submerged objects can still qualify.
Set `LARECOMP_WORLD_SURF_PAIR=1` during a water pair to compare just this
band. This takes precedence over the other water comparisons. Use
`test_ray_world.py --log <game.log> --water visible --surf` on the beach.

To isolate diffuse sky transport, add
`LARECOMP_WORLD_WATER_SKY_PAIR=1` to a water pair capture. This
renders the surface twice in the dump frame. The before image keeps
specular sky and direct light. The after image adds sky illumination to
the water column, bottom, waterfall foam and reflected diffuse surfaces. The capture
test checks that this additive pass does not reduce any channel by more
than one code value. Ordinary water pairs still start with native water.

When the water and opaque depths differ by at most 1e-7, a short
ray must confirm a captured water surface before shading the shoreline.
For waterfalls a short ray through the depth sample must intersect a
steep water triangle in the captured scene (material tag 18). The search
extends 0.8% of camera distance on either side, clamped to 8 cm–4 m.
This rejects unrelated slopes written by other forward passes. Aerated
water uses the triangle normal, cloud and geometry visibility, and two
sky directions. Both directions sample the cloud volume. The surface
sample uses the projected sky fraction, while the overhead sample
illuminates spray on near-vertical faces. To check a known waterfall,
add `--foam-sky X Y W H` to the visible water test with the diffuse
sky comparison enabled. Supply a rectangle inside the falling water.
Animated world-space noise approximates descending foam
with less detail at distance. This is an opaque scattering approximation.
Unconfirmed pixels retain their original shading, so a thin bright edge
can remain where raster coverage extends beyond captured geometry.
`LARECOMP_WORLD_WATER_PAIR=1` at the sun dump frame exports
`water_before.png` and `water_after.png`. Both share the traced opaque
scene. Run `tools/test_ray_world.py --log PATH --water visible` or
`--water absent` for a control facing inland. With `--dark` the test
also requires black at every changed pixel.

When the atmosphere pair is present, the dark test reports separate
pixel counts and bounding boxes for increases and decreases in any RGB
channel. Both must be zero. In a night coastline capture the opaque
buffer was black, but the atmosphere attenuated residual light near the
shore and horizon. Inspect `air_before.png` before attributing this to
a light source in the scattering pass. That capture still fails the
strict test. The origin of the residual is unresolved.

With the traced water pass active, `LARECOMP_WORLD_DOME=1` draws a
clear sky at zero depth using the same atmosphere as GI and water.
The disc radiance is directional irradiance divided by the projected
solid angle. This replaces native clouds and stars wherever the pass
runs. It depends on a recognized outdoor water submission even if the
water itself is outside the viewport. It can cover effects with no
depth writes. `dome_after.png` is saved as a third diagnostic view with
the water pair. The capture test checks for overlap with changed water.

### Exterior light scattering

Both options use the traced dome and water path. Haze integrates a
camera-relative exponential height profile beyond 18 metres and uses
the atmospheric lookup table for its color. The beam pass runs at a
quarter of each image dimension. Eight near samples and up to six
additional samples out to the cloud base or 1.4 km test directional
visibility through the triangle scene and cloud field. Each interval
gets the exact integral of exponential attenuation. The visibility
sample is drawn within that interval in proportion to transmittance.
This keeps a fully visible air column stable across jitter values.
Geometry and cloud shadow boundaries still have sampling noise.
The local approximation clips the view segment to a four-metre sphere
around each bright triangle and checks visibility at two angular
quadrature points. Sources fade between 56 and 64 metres. It skips
screen-only sources. A 224-texel mask selects nearby bright triangles
from all 14336 possible entries, independent of publication order. Upsampling uses a
quadratic B-spline with a compact depth gate. Distant background
samples cannot contribute to an isolated foreground silhouette. It can still show
noise or miss small lights. This is a camera effect and does not add
volume scattering to secondary rays.

With either effect enabled, a water pair capture also writes
`build/air_before.png` after the sky and before scattering. Compare
with `build/dome_after.png` from the same frame. Set
`LARECOMP_WORLD_AIR_PAIR=1` to capture a disabled control as well.

### Emission and local lights

`LARECOMP_WORLD_EMISSION=1` (default) carries the masked auxiliary
material emission on recognized outdoor stencil-1 pixels and smooth
stencil-0 window panes into primary
radiance and depth-validated on-screen secondary hits. It excludes the
room's baked target and character materials. The additional pane
selector requires roughness near 0.1 and the observed dielectric
finish. It passes through only the recorded emission, so daytime
panes with zero emission remain unlit.

To check individual windows in a plaza capture, pass repeated
`--lit-pane LEFT TOP RIGHT BOTTOM` or `--unlit-pane LEFT TOP RIGHT BOTTOM`
options to `tools/test_ray_world.py --log game.log --plaza`. Use pixel
coordinates from the top left of `build/emitters.png` with exclusive
right and bottom bounds. Keep signs and other fixtures outside each box.
For example, the 1920×1080 Levincia North view looking down the street
from the counter uses `--lit-pane 423 266 487 309` behind the palm and
`--lit-pane 750 182 866 230` for the roof windows. Repeat at daytime
with `--unlit-pane` at the same camera pose.

With `LARECOMP_WORLD_EMISSION_CACHE=1` (default), the static
geometry cache remembers emission at depth-validated triangle centers.
It packs RGB and a shared exponent into 24 bits alongside the age
counter. Only fully opaque triangles within two meters of their
centroid can carry the cached sample. A reserved opacity byte (254)
lets traversal distinguish the sample from a cutout mask. With mesh
lights and the emission cache active, a depth-matched screen sample
can refine an observed emitter but cannot turn an adjacent unlit
triangle into a light. Without the mesh proposal, visible hits use the
depth-matched screen sample directly. This is a per-triangle
approximation and offscreen changes are unknown until reobservation.
Disable it for comparisons or rapidly animated sources. The dark test suppresses this source as well.

Optional fixture calibration operates on existing emission before
display, caching and path sampling. It does not inject point lights.
With both LARECOMP_WORLD_LIGHT_DUMP=1 and LARECOMP_WORLD_FIXTURE_DUMP=1
the diagnostic frame also writes fixture_color.png (linear RGB8)
and fixture_material.png (roughness, metallic, specular) inside
the emitting mask. For outdoor captures add
`LARECOMP_WORLD_REJECTED_DUMP=1` to inspect nonzero auxiliary RGB
where the renderer accepted no emission. `rejected_aux.png` encodes
each positive channel as x/(1+x). `rejected_finish.png` stores the
stencil tag, roughness and decoded metalness as RGB bytes. The
capture test groups nonzero rejected RGB by tag, including tag zero. These images never feed lighting. Use them to investigate
possible omissions against both day and night references. Other shading
models also write auxiliary data, so a bright value alone is insufficient
evidence of a light.

With mesh lights and LARECOMP_WORLD_PAIR set,
build/mesh_sources.csv records each sampled proposal at the requested
frame. It lists world centroid XYZ, area, projected UV (possibly
offscreen), final sampling weight, cached RGB, packed finish, first vertex
and original luminance times area before duplicate removal.
Readback is asynchronous, so leave a few frames after the capture.
Use `tools/test_ray_world.py --log game.log --plaza --all-proposals`
to require a nonempty distribution with no capacity overflow at the
dump frame. This tests proposal storage, not lamp visibility or the
number of nonzero weights after duplicate removal.
Use LARECOMP_WORLD_FIXTURES=RRGGBB:EV for an exact
color match, for example AABBCC:1.0,112233:-0.5. For a known wet/dry
transition, RRGGBB-RRGGBB:EV matches the segment between two measured
colors to within one 8-bit step per channel. Up to seven rules
are accepted. The first match wins. LARECOMP_WORLD_LAMP_EV targets
warm emitting surfaces with metallic above 0.67 and roughness below
0.4.

Set `LARECOMP_WORLD_SIGN_EV` to separate illuminated metal displays from
street lamps. The traced launcher uses +7.25 stops for displays and
+8.55 for street lamps. Without the sign setting, the renderer uses the older lamp and panel
rules. The display selector measures near-metallic backing at roughness
0.314 and bright lettering in the surrounding finish range. It blends
the exposure in stops and applies the same gain to warm and cool ink
on a matching surface. No new emission is inferred from base color.
This changes transported light, including shadows and reflections.
The existing RGB rules still apply afterward.

For these displays only, the camera uses a logarithmic shoulder above
7.5% of the emission knee to keep product and lettering detail visible.
This second operation leaves sampled energy unchanged. Set
`LARECOMP_WORLD_EMISSION_KNEE=0` to bypass all emission shoulders.
The classifier can still mistake other emissive metal finishes for signs.

The traced launcher sets `LARECOMP_WORLD_PANE_KNEE=0.11` to retain
texture and gradients in warm backlit windows. Above this luminance the
camera can use a logarithmic shoulder, limited by the general emission
curve. The selector checks specular level and the observed roughness and
metallic combinations for frosted, smooth and coated panes. It only
affects directly viewed emission on exterior surfaces. Other objects
with the same finish and emission can match. Set this control to zero
to disable it independently. With a world pair, emission and light dump
on the same frame, `LARECOMP_WORLD_GATHER_PAIR=3` stores the original
and adjusted opaque passes in the gather image paths. These precede
reconstruction, transparent layers and the game's own exposure.

LARECOMP_WORLD_DOWNLIGHT_EV calibrates the rough gold reflectors above
outdoor counters. It requires an already emitting warm surface and a
matching finish. LARECOMP_WORLD_PANEL_EV scales the colored counter
panels, fading out for white graphics and other finishes. Both settings
scale the existing linear RGB before mesh sampling and reflection. They
do not add point lights. Both default to zero in the renderer and use
1/64 stop increments. Set both to zero to compare with unscaled panels
and downlights. Inspect the emitter and fixture dumps for false matches
when testing new areas or texture packs.

Adjustments are additive in stops with the global emission EV,
clamped to -8 through +12 for the selectors and +/-8 for global
emission. They default to zero. The selectors are
material heuristics. Other objects sharing the material can match too.

LARECOMP_WORLD_UNIQUE_LIGHTS=1 merges repeated proposals from the same
emitting face before drawing samples. Draw IDs can change as the camera
moves. This compares the three ordered positions within 2.5 mm in a
shared 25 cm centroid bin. It keeps the observation with the largest
measured area and redirects the other triangles to its sampling density,
emitting mask and radiance. A near match to a face that is itself
being merged is left separate to avoid chains of uncertain matches.
The geometry remains in the BVH. Adjacent bins, reordered faces and
sources past the 14336 proposal limit are outside this check. It defaults
off. Compare the duplicate count and the two power columns in the audit.

With LARECOMP_WORLD_LIGHT_GRID=1 and emission patches enabled, the
renderer builds a separate sampling distribution for each of 64
world-aligned cells around the camera. Each 6 m cell weights measured
power by softened inverse squared distance to its center. The true
surface distance, cosine, visibility and radiance still determine light
transport. Both explicit connections and BSDF hits use the distribution
at the path vertex that spawned the ray. Outside the grid the ordinary
power table remains active. This option is off by default. It requires
about 7 MiB beyond the full patch-history layout and an extra compute
dispatch. Sampling variance can change at cell boundaries.

Geometry-backed indoor lamp shades switch this layout to 16×16 cells
of 2 m, reusing the same allocation. Each cell has one header and room
for 1023 proposals. A scene with 1024 or more proposals falls back
to the 8×8 layout. The grid header selects the same scale and stride
for both halves of MIS. These shades keep their calibrated emission
on secondary hits even when a nearby screen pixel belongs to a different
surface. The GPU tests check every cell at both sides of the capacity
boundary and at the full outdoor capacity.

LARECOMP_WORLD_LANTERN_PROXY=1 is a narrow diagnostic for the
academy lantern. On connections to bright sources it skips only a
shadow-only face matching the measured shell slope and area within
40 cm of the sampled point. Real surfaces and the post remain active.
It defaults off. The remaining real housing can still obstruct that ray.

LARECOMP_WORLD_LIGHT_RAYS defaults to 1 and accepts up to 16 direct
mesh connections per primary path. Each samples a disjoint interval of
the cumulative emitted power and can still use a separate candidate
reservoir. Their average uses the existing full-distribution PDF so
BRDF hits retain their original MIS weights. This increases the work
per illuminated pixel. Secondary paths still use one connection.

With the ray scene enabled, LARECOMP_WORLD_WIDE_GLOW controls the
second glow chain separately after the switch. It takes a percentage
from 0 to 100. Unset, it follows LARECOMP_BLOOM as usual. For example,
use primary bloom 0 with wide glow 28 to keep some halo while suppressing
the hexagonal lens ghosts seen near the porch. These are native lens
effects after tracing and have no influence on surface illumination.

LARECOMP_WORLD_CONNECTION_DUMP writes connections.png at the sun
dump frame in isolated mode with material emission enabled. It estimates
direct diffuse connections at transport resolution, with 16 samples
per pixel, before filtering and exposure. The diagnostic separates
bright material samples (peak linear RGB above 10) from other emitters.
This threshold is for inspection only. It does not identify a fixture.

* 1 shows blocked bright energy in red, visible bright energy in green,
  and other visible emission in blue.
* 2 groups blocked bright energy by the distance from the blocker
  to the sampled light. Red is under 2 cm, green is 2 to 25 cm,
  blue is beyond that.
* 3 groups blocked bright energy by the type of blocker. Red marks
  a shadow proxy, green a triangle carrying a nonzero emission payload,
  blue another surface. This labels a triangle, not a particular texel.
* 4 separates sampled light points by projection, including partial
  triangles across the viewport edge. Red shows blocked offscreen energy,
  green shows visible offscreen energy and blue shows visible onscreen
  energy. The classification uses the actual endpoint of each connection
  even if the triangle center falls on the opposite side of the edge.

The shadow query can terminate on any accepted opaque hit. It does
not report the nearest one. For linear comparisons undo the diagnostic
curve by raising the normalized channel to 2.2, then dividing by one
minus that result. Saturated samples cannot be recovered exactly.

LARECOMP_WORLD_EMISSION_KNEE (default 0, disabled) sets a luminance
threshold for directly viewed material emission before lens effects.
Above a positive threshold k the display luminance follows k*(2-k/Y).
It preserves color ratios, the slope at k, and the full energy for path
sampling. This is a camera control, not a change to source power.

LARECOMP_WORLD_LIGHT_CANDIDATES=1..8 (default 1) resamples the
primary mesh-light estimate. It selects a candidate in proportion to
unoccluded luminance, then tests visibility once and compensates for
the selection probability. Zero and blocked samples still count in
the average. Subsequent vertices use one candidate. More candidates
can help when a few nearby lights dominate a large scene, at the cost
of additional proposal lookups. Noise can increase if the brightest
proposals are frequently hidden.

Optional LARECOMP_WORLD_EMISSION_PATCHES=1 subdivides the emission
footprint into 16 equal-area cells per opaque triangle. It requires
history, emission caching and mesh lighting. The same coverage mask
controls source sampling, BRDF hits and cached water reflections. The
sampler picks an occupied cell uniformly and uses its share of total
area for the solid-angle PDF. The extra history storage is 16 MiB.

A supplemental scan of live opaque geometry checks faces missing a
cached sample. Near large surfaces use up to 4,096 depth checks, allowing
a lit pane to be observed even if the triangle center is occluded.
For opaque faces whose centers project far outside the viewport or
behind the camera, the scan tests all three vertices against the side
planes before discarding the face. The individual samples still require
a positive projection depth and a match against the visible surface.
Faces up to 40 m from their center can use a finer 16 by 16 triangular
proposal mask in a separate buffer (448 KiB including reserved audit space).
Both light sampling and BRDF hits use this same mask and occupied area.
These large or partially obscured sources require on-screen confirmation
at the sampled point and contribute nothing to offscreen reflections.
Coverage below the sampling grid may still be missed.

LARECOMP_WORLD_PATCH_HISTORY=1 additionally lets keyed static geometry
retain the fine mask when it leaves the view. A 3 MiB sparse table
stores ownership and two 128-bit masks per slot. Each frame the mask
is copied into that frame's sampling distribution with a new proposal
ID. Occupied area and shared-exponent radiance are retained, including
for water reflection hits. When a pane is partially visible, each
previously lit cell missing from the new samples is checked against
scene depth. An exposed dark cell retires immediately. Cells behind
occluders or outside the view keep their previous coverage. The face
shares one radiance estimate weighted by retained and fresh cell counts.
If all 14,336 sampling slots are occupied,
a retained fine face instead carries its 22-bit history key. Ordinary
path hits and water reflections consult the original 16×16 mask only
while the sparse bucket still belongs to that face. This avoids
spreading a small window over a coarse region at full brightness.
These overflow faces have no direct sampling PDF and can remain noisy. Collisions use live sampling without taking
over another surface's slot. Eviction releases ownership. A hidden
source may remain stale until observed again. Unkeyed live surfaces
still require a visible match. The audit area
is the proposal area, which can include gaps within a cell.

The fixture diagnostic also saves fixture_hits.png. On an emitting
pixel, green marks a matching mesh proposal, orange an emitting hit
without a sampling slot, yellow a cached non-emitting
region, blue an unmarked opaque surface, magenta a shadow proxy, cyan
other geometry and red no hit near camera depth. This measures geometric
coverage, not whether a shadow ray to the proposal is unobstructed.
To diagnose a miss, set LARECOMP_WORLD_FIXTURE_DEPTH to a positive
search distance in metres (maximum 20). In that mode the same image
shows the first intersection within that distance on either side of
camera depth. Green matches depth. Red is closer, blue farther and
magenta indicates no hit. A brighter red or blue means a larger error.

For radiance rays a material-bearing hit within 15 mm behind a simplified
shadow caster takes precedence. An isolated proxy still occludes the
path. This tie break does not change shadow-ray visibility.

With `LARECOMP_WORLD_MESH_LIGHTS=1`, a GPU scan builds a cumulative
distribution over up to 14,336 cached emissive triangles. Weights are
area times linear luminance. The scan sums each lane locally before
adding its offset, so a group of dim lights after a bright panel
does not transfer its combined probability to a disabled face.
Both sampling techniques use the difference between adjacent cumulative
weights for the PDF. If that difference rounds to zero, the triangle
can still be reached by a BRDF sample without a competing light sample.
At each eligible path vertex, a sample
on a triangle is tested against the BVH. Light and BRDF sampling
use the power heuristic in solid angle. With
`LARECOMP_WORLD_TERMINAL_LIGHTS=1`, the last scattering vertex also
samples emissive triangles. Its outgoing BRDF ray can reach an emitter
or the sky. Both estimates use the same MIS as earlier segments.
The terminal ray stops before another scattering event. The traced
launcher enables this feature. Without a positive mesh distribution
the last segment still uses the original sky visibility query.

Set `LARECOMP_WORLD_TERMINAL_PAIR=1` with a sun dump to compare the
raw diffuse estimates in `build/terminal_before.png` and
`build/terminal_after.png`. Both captures use the same primary paths.
The last ray uses stochastic coverage through leaves instead of the
shadow query's fractional visibility, so individual pixels can get
darker. Use `--terminal lit` on a known lit capture to check for a net
increase in preview brightness or `--terminal empty` to require identical
results when there are no available sources. The previews are tone
mapped and cannot measure linear energy.

Isolated diffuse paths use a stratified spiral for the first ray.
A separate random radial shift keeps the distance within each stratum
independent of the spiral rotation. Each path advances its own direction
stream on subsequent bounces. This avoids repeating a fixed turn between
bounces and keeps light sampling on one path from shifting another path.

For isolated transport a low-throughput diffuse continuation uses
Russian roulette. Below 0.02 peak throughput (0.0001 for paths from
the glossy pass), the survival probability scales with throughput and
has a 25% floor. Zero throughput terminates immediately. A surviving
path divides its throughput by that probability so even a dim surface
can reflect a bright light without losing its BRDF contribution.

Triangles outside the proposal set are still reachable by ordinary paths. Coverage can
change as the cache is populated, including a one-frame delay for
newly observed surfaces. Small or masked details can be missed.
This requires history and emission. Disable direct sources separately
with `LARECOMP_WORLD_DIRECTIONAL=0` and `LARECOMP_WORLD_LOCAL=0`
to inspect the indirect contribution of emitting surfaces. The
directional switch also switches off atmospheric scattering.

Isolated mode defaults to observed emissive surfaces and the directional
source. Authored point volumes can illuminate large areas without any
fixture at their origin. To audit them, enable `LARECOMP_WORLD_LOCAL=1`
and `LARECOMP_WORLD_LIGHT_DUMP=1` on a sun dump frame. Read the emitter
coordinates from the log and compare with `build/emitters.png` (material
radiance before lighting). Repeat with `LARECOMP_WORLD_OMIT_LIGHT=x,y,z`
to exclude sources within 10 cm of a world position. Draw order is
unstable across camera moves. The filter only affects the traced pass.

The matched instanced point-light draw supplies up to 1024 positive
emitters per frame. The transport pass evaluates distance attenuation
and a finite visibility ray to each in-range source, including secondary
diffuse hits. By default the source is a point. Set
`LARECOMP_WORLD_LOCAL_RADIUS` to an assumed emitting radius in metres
(0–2) to sample the sphere subtended at each receiver. The source
range and attenuation parameters do not encode a known physical size.
The ray stops at the near surface, with a solid-angle correction to
preserve the irradiance on a facing diffuse plane. Up to four primary
samples and one secondary sample per light are used. For 128 or more sources, a stackless tree skips whole
groups whose bounding boxes exclude the hit. Set
`LARECOMP_WORLD_LIGHT_TREE=0` for exhaustive lookup or 1 to force
the tree above four lights. The `--gpu` suite also checks the CPU
layout against exhaustive sphere membership. A source must be submitted before the deferred pass. This
does not reconstruct arbitrary emissive meshes. A submitted source
may be far outside the loaded scene. The log reports both the number
of source ranges covering the eye and those intersecting a sphere of
radius 72 m around it. Neither indicates visibility at a given surface.
`LARECOMP_WORLD_LIGHT_DUMP=1` logs source positions, ranges, and
radiometric parameters on the sun dump frame.

In isolated mode, `LARECOMP_WORLD_VARIANCE=1` reuses the unused AO
channel for a running estimate of luminance variance. Diffuse and glossy
histories are independent. High relative variance permits longer history
and wider neighborhood clipping. An additional spatial pass only filters
the displayed estimate, leaving the reprojected samples untouched.
Depth, normal and albedo brightness guide both history rejection
and the current neighborhood clamp. A bright background sample cannot
widen a foreground clamp across a large depth discontinuity. The next
variance estimate uses the accepted history after clipping. Raw Ray
Reconstruction input bypasses this temporal filter.
Animation without object motion vectors can leave some lag.

The portable glossy filter also records roughness, metallic weight and
metallic chroma at the ray origin in a pair of alternating RGBA8 images.
These guide the initial blur, history rejection, neighborhood clamp and
adaptive passes. A coplanar metal trim and matte wall can have the same
base luminance but very different reflected radiance. Diffuse filtering
ignores this extra guide. Raw Ray Reconstruction skips its allocation.

Glossy history also accounts for camera translation. The filter
estimates how far the view direction at the receiver has moved relative
to the GGX width (roughness squared, with a 0.006 floor). Between 0.35
and 1.5 lobe widths it fades both history confidence and old variance.
This keeps a moving reflection from inheriting a bright sample solely
because its floor tile reprojected correctly. The angular estimate uses
reverse depth without the far-plane term. Pure rotation about the eye
and a straight approach along the viewing ray preserve the old weight.
This is a receiver test and does not track moving reflected objects.

With variance enabled, `LARECOMP_WORLD_WIDE_FILTER=1` runs the adaptive
filter at strides 1, 2, 4 and 8 in lighting-buffer pixels. Starting
with adjacent samples reduces gaps around rare bright lamp paths.
The passes reuse the existing scratch image. They do not clamp sample
energy or change emitter power. The three extra passes per lobe cost
bandwidth and can soften small reflections or contact shadows.

For a same-frame comparison, enable `LARECOMP_WORLD_FILTER_PAIR=1`
with a sun dump, glossy transport, temporal accumulation and variance
filtering. Leave Ray Reconstruction off. The dump adds `bounce_raw.png`
and `gloss_raw.png` before spatial filtering. Compare each to the
corresponding `bounce.png` or `gloss.png` from the same frame. Run
`tools/test_ray_world.py --log game.log --portable` on a lit scene
after history has accumulated. This checks both histories, the material
guide and a change to both nonempty lighting buffers. Use `--denoise`
as well to test the separate direct shadow filter.

The first glossy segment samples visible GGX normals in stretched
view space. Fresnel and the correlated Smith masking ratio weight its
contribution. The same material responds to finite lights, including
visibility to the source. Further hits are diffuse by default.
With secondary GGX enabled, depth-matched hits use the unlit G-buffer.
For retained triangles with a fully opaque mask, the high byte of
the cached color stores 14 roughness levels and four levels each of
metalness and dielectric specular strength. The published payload
uses marker 254 even when emission is zero. Cutout masks are preserved.
The solver evaluates both lobes for direct sources, chooses one lobe
for continuation, then divides its contribution by the selection
probability. Window and BRDF sampling use that same lobe. The secondary
normal is the geometric triangle normal. Unobserved hits without
material data remain diffuse. The glossy pass
has separate filtering and history so the diffuse color can still be
applied at full resolution. In rooms, window area sampling competes
with the glossy direction using the two solid-angle densities. A sun
dump also saves `build/gloss.png`, a compressed preview of reflected
radiance before exposure. The GPU test checks the actual sampler
against analytical white-furnace integrals at two view angles and
the mirror limit.
For a source-off control, capture a nonzero sun dump frame with relighting
and dark test enabled, then run `tools/test_ray_world.py --log LOG --dark`.
This checks the raw bounce visualization independently of the final HUD.

### Receiver inspection

With isolated lighting, material and stencil inputs and a sun dump frame,
`LARECOMP_WORLD_RECEIVER_DUMP=1` saves three full-resolution images under
`build/`. These images inspect the inputs before lighting, and use the same
decoded metallic channel as the renderer.

* `receiver_color.png` shows base color with a 1/2.2 display exponent.
* `receiver_finish.png` packs roughness, metallic and specular level in RGB.
* `receiver_tags.png` stores the stencil byte in red. Green and blue show
  the signed normal dot products with the view and directional light.
  Decode each dot product as twice the normalized channel minus one.
  By default the normal is sampled before any facing correction.

Pixels with no scene depth are black. Only enable these diagnostics
for local testing.

### Forward surfaces after deferred lighting

Non-additive, depth-tested color draws can share the deferred lighting
attachments. When isolated relighting is pending, the renderer closes
the pass before these surfaces. Additive light volumes stay in the
deferred pass, where the traced result replaces them. This preserves
the game's later forward shading. It does not convert it to path tracing.

For a photo-mode regression, frame Quaxly against a warm path. Enable
`LARECOMP_WORLD_WATER_PAIR=1` and capture the sun and lighting pair
on one frame. Pass `--crest X Y W H` to `tools/test_ray_world.py` with
`--log` and a tight pixel rectangle around the blue crest. The opaque
controls should still show the path there. The pre-water capture must
include the crest. This check is specific to the color contrast in
this scene.

### Actor silhouette normals

`LARECOMP_WORLD_ACTOR_FACING=1` corrects normals facing away from the
camera on stencils 4, 21, 22 and 31. The pass reflects the view component
while preserving the tangent direction. It runs on a private packed
normal image and preserves the specular channel. The sun visibility
trace still uses its own geometric offset. Use the receiver dump to
compare `receiver_unfaced.png` with `receiver_tags.png`.

With the receiver dump and a paired frame, `LARECOMP_WORLD_GATHER_PAIR=4`
saves `gather_before.png` and `gather_after.png`. Both images use the
same traced light samples and guides. Only the full-resolution resolve
uses the original normals in the first image. This isolates the resolve
and cannot show changes in ray directions or reconstruction history.

### Outfit finish and skin shading

Pass `--skin` before the executable in `tools/play_traced.py` to enable
both direct diffusion and outdoor transmission. Use `--fabric` for
outfit roughness. These options work independently.

`LARECOMP_WORLD_FABRIC=1` broadens the microfacet lobe on stencil 0x04.
The mask fades out for polished surfaces, metals and already rough cloth.
It includes some leather and accessories because the stencil identifies
a draw class. This option allocates an extra full-resolution RGBA16F
image to keep the traced inputs and reconstruction guides consistent.
Receiver dumps include `receiver_original.png` for direct comparison
with `receiver_finish.png` on the same frame. Use
`tools/test_ray_world.py --log game.log --fabric` on a capture with a
visible outfit to require a positive change and verify that protected
materials, metalness and specular strength are unchanged.

`LARECOMP_WORLD_DERMAL=1` redistributes directional diffuse irradiance
before transmission and reconstruction. The filter exchanges light
between visible samples of stencil 0x15. A normalized Gaussian envelope
scales with render height. At 1080p the radius is three pixels and at
2160p it is five pixels. The radius is capped at six to bound the number
of taps. Interior samples on the path from both endpoints must pass the
skin stencil check, so a strand of hair or a gap can stop the exchange.

World-space distance and normal agreement further attenuate each pair,
with widths of 4, 2 and 1.2 mm for red, green and blue. Rejected weight
stays at the center. A uniform incident field gives zero correction.
Glossy highlights and indirect lighting bypass this filter. The screen
radius limits the physical reach at close range. Hidden surfaces cannot
contribute to this exchange.

To validate a capture with a lit face, enable the receiver dump and
set `LARECOMP_WORLD_PAIR` and `LARECOMP_SUN_DUMP` to the same frame.
Run `python tools/test_ray_world.py --log game.log --dermal`. The test
requires both gains and losses in `dermal_on.png` versus `dermal_off.png`
and checks that all changes lie within the skin stencil.

### Skin reflectance

Use `--skin-ior 1.40` or `LARECOMP_WORLD_SKIN_IOR=1.40` to try a
dielectric interface on the skin stencil (21). The control is off by
default. Indices from 1.30 to 1.50 set normal-incidence reflectance
to `((ior - 1) / (ior + 1))²` times the authored specular level.
For example, 1.40 gives about 2.78% at full level, while 1.50 retains
the original 4%. This sets the input to the existing GGX model and
diffuse energy split. It does not generate additional illumination.
The normal direction and the roughness map remain independent.

Use a receiver dump with `LARECOMP_WORLD_GATHER_PAIR=4` and leave
actor facing correction disabled to compare the original and revised
surface response with identical transport samples. This comparison
isolates the final resolve. The earlier transport pass already uses
the selected index in both views. With facing correction also enabled
the pair includes both changes. Run
`python tools/test_ray_world.py --log game.log --skin-ior` on a
capture with visible skin. The test compares the specular channel
against the requested ratio and rejects changes outside that stencil.

### Trainer eye finish

Use `--eyes` or `LARECOMP_WORLD_EYES=1` for an experimental smoother
GGX lobe on the trainer's eye surface. In the lighthouse captures stencil
5 follows the visible eyes and 7 follows the eyebrows. Only stencil 5
with metalness below 0.12 and roughness between 0.14 and 0.50 is
eligible. The weight fades at the upper limits. The pass shares the
outfit material stage, runs independently of `--fabric`, and preserves
the base color, specular level and metalness. It adds no light.

This approximates a film using the existing surface normal. There is
no second refracting surface or iris depth. Highlights from later
forward draws can remain visible even when the opaque pass has none.
With `LARECOMP_WORLD_RECEIVER_DUMP=1` and a paired sun capture, use
`tools/test_ray_world.py --log game.log --eyes` to check the original
and adjusted roughness. Inspect a frame with open eyes. The test
checks material selection, not the appearance of later highlights.

### Soft actor lighting

Try `--actor-ramp 0.7` with `tools/play_traced.py`. This blends the
outdoor key light's cosine with three smooth lighting bands. The ramp
starts at zero and the same traced visibility multiplies both responses,
so it cannot light the back of a face or erase a cast shadow. The change
is confined to outfit (4), skin (21) and creature body (22) stencils.
These classify surfaces, so some accessories can also be affected.
There is no outline or color quantization. Skin diffusion exchanges the
remapped direct irradiance between samples. In split captures the last
pass exchanges just the difference, keeping the previous control intact.
Indirect light, glossy reflections, coat and transmission retain their own responses.

With paired receiver diagnostics, compare `planes_off.png` and
`planes_on.png` after the coat pass and before transmission. The normal
render path folds this into the existing diffuse correction when active.
The capture test checks continuity between passes and stencil isolation.

An optional `--actor-shade 1.25` for daylight raises
existing shadow detail on trainers, NPCs and creatures under canopies,
with less gain on bright pixels. The two actor controls blend through
twilight. Use `--actor-shade 0` to leave daylight metering unchanged.

For a night scene, try `--actor-stops 1.5`. This is a camera adjustment
after scene metering, separate from the direct lighting ramp. It uses
the existing shadow curve at 1.5 times the metering key for tags 4-7,
21, 22 and 31. These include eyes and hair so the face stays together.
Outdoors the effect fades with night weight. In recognized rooms it
uses a fixed 0.065 key after the indoor tone curve and skips manual
room exposure. Zero stays zero. Sky, buildings and HUD stay unchanged. It does not change what the character reflects into
other surfaces. When both global and actor adjustments are active,
`night_before.png` includes the global curve and `night_after.png`
adds the actor adjustment. With a receiver dump the capture validator
checks that the second adjustment stays inside the tagged region.

### Rough creature surfaces

`tools/play_traced.py --coat` enables an experimental outdoor diffuse
lobe on stencil 22. It uses the two projected view and light directions
to shift some diffuse energy toward the source. Directions at opposite
azimuths have equal and opposite corrections. The response is reciprocal
and integrates to the same energy as Lambert under uniform illumination.
The weight fades to zero below roughness 0.42. Eye stencils, glossy
reflections, indirect lighting and later transparent draws are unchanged.
The pass shares the skin dispatch during play. It cannot distinguish
scales from fur on a shared rough body material.

Use the receiver dump with a paired sun frame and
`tools/test_ray_world.py --log game.log --coat` to check a sunlit
creature. Compare `dermal_on.png` (before the coat contribution) with
`coat_on.png` on that frame. Both precede slab transmission and RR.

### Outdoor transmission

The optional transmission pass runs on the full-resolution depth grid.
It considers stencil 0x15 and red regions of 0x16. For backlit pixels
a ray follows the directional source through the body. The first hit
must carry the same material class (opacity tags 252 and 251), within
75 mm. The exit normal is oriented toward the light. The model favors
opposing surface normals and rejects short grazing paths along the same
surface. A second ray tests whether the exit can see the source.
A straight slab with approximate RGB attenuation lengths estimates
the transmitted diffuse light. This cannot disambiguate touching meshes
of the same material, or model a full scattering random walk. The
previous screen-space diffusion filter remains excluded in isolated mode.

A sun dump records eligibility, accepted exit and visibility in the
red, green and blue channels of `build/transmission.png`. On a paired
frame it records `build/transmission_off.png` and `build/transmission_on.png`
on either side of the pass, both before Ray Reconstruction.
The comparison test verifies that changes stay inside illuminated exits.

### House validation

In the tested home interior the base directional channel is black. The
forward scenery visible outside the windows reads a separate channel
selected by its material. The renderer carries that selector forward
one frame, then uses the current source direction and spectral RGB power.
It does not read the room's baked illumination target. Use nonzero
`LARECOMP_WORLD_RAYLEIGH` (tested at 0.1) to scatter daylight.

The room is a cutaway. Rays escaping through its absent camera wall
would flood the house with sunlight. Bounds of the matched curtain
meshes define up to 16 approximate axis-aligned openings. The renderer
tests rays against the scene BVH and samples the sky through these openings
using both BRDF and area samples. Both branches of the power heuristic
use the combined solid-angle density of all openings along that ray.
A second curtain draw or two windows that overlap in projection should
not brighten the room twice. The sampled rectangle contributes directly
to the density to avoid losing it at a rounded edge. Headless checks
cover duplicate, aligned and disjoint projections for diffuse paths,
and duplicate and aligned projections for glossy paths. Cloth transmission
remains unmodeled. The exterior backdrop itself remains a forward draw.
Unrecognized rooms or missing window submissions can still go dark.

A 32 by 18 grid meters the geometric mean luminance of opaque surfaces
from the path buffer, albedo and direct visibility. The meter targets
18% gray, smooths changes and compresses highlights in the opaque pass.
With the night fabric setting, the target moves toward 6.5% gray and
the meter floors the input to the logarithm at 0.001. This limits the
effect of missing a small source on a noisy path. The floor only affects
the exposure calculation. HUD and translucent effects are drawn later.
For a fixed exposure comparison, set the room override.

The Academy hall can have curtain geometry, no active exterior channel
and zero directional power. With room emission enabled and at least two
current apertures, the renderer checks stencil zero for warm and white
bulbs by roughness, metal level and measured auxiliary RGB. The lamps use
the existing lamp gain and room bounce count. Auxiliary light on the
floor and walls is excluded. Painted PT broadens the varnish response
on mid-roughness dielectric surfaces with stencil 32 in this case.
Check both the entrance view and the right-hand shelves. A dark player
against the lamps can still occur, especially near the entrance.

For the starting house, enable `LARECOMP_WORLD_ROOM_EMISSION=1` with
isolated lighting, history, mesh lighting, emission and both color and
emission caches. Test with late-game progress. Story sequences can lock
the lighting. The four fixtures share two draw layouts. A shader,
material hash, stride and index-count match selects each layout. The
height span of the triangles separates the outer cloth from the inner
lining, post and trim. This is specific to the tested assets. Different
meshes and material hashes need their own verification.

The visible fabric pass traces an 8 mm segment around the primary
surface and accepts only flagged triangles. The path sampler publishes
the same surfaces directly from submitted geometry, including the back
of the lampshade and fixtures outside the viewport. The emitted power
and warm color are calibrated estimates. The game supplies the night
weight via the incoming directional spectrum. Room lightmaps and
authored fill volumes do not supply radiance. A missing draw cannot
supply lamp triangles. This does not discover fixtures in arbitrary
interiors or model individual switches.

For a regression test enable the pair, emitter and mesh audit dumps.
Run `tools/test_ray_world.py --log LOG --room --shades entry` at the
front door looking toward the stairs. Walk right and up to the stairs,
then repeat with `--shades stairs`. The two views should contain 64 and
32 projected shade triangles respectively, with 128 contributing to
the distribution in both views. Use `--shades off` in daylight, or add
`--dark` when testing with every source disabled.

For a 4K check use 6 paths, 5 bounces, a fixed camera and at least 100
frames after switching lighting. Check `tools/test_ray_world.py --room --log LOG`
with Vulkan validation and a sun dump. Repeat with the dark test enabled
and add `--dark`. The latter requires a completely black path buffer.

The optional balance image stores linear fractions as UNORM8. Blue marks
geometry. Red is the traced diffuse share (including any traced sky) of the composite luminance, and
green is the fraction of existing light removed by occlusion. For red below
one, the relative luminance change from the GI pass is approximately
`(red - green) / (1 - red)`. This measures the deferred buffer before tone
mapping and excludes the change from replacing the sun mask.
Capture gameplay before and after the switch. The renderer writes
`build/sun.png` (white is visible) and `build/bounce.png` (filtered
irradiance, mapped to SDR). Leave at least two 30-frame sampling intervals
after the switch. Run these checks with glslc and spirv-val on PATH.

    python tools/test_ray_capture.py
    python tools/test_ray_sun.py
    python tools/test_ray_world.py --log path/to/test.log

Run `python tools/test_ray_world.py --gpu` with a C compiler and Vulkan
1.2 development files for a headless retention check. The production
compute shader runs on a synthetic triangle through 2,048 missed builds.
The check covers positions, opacity masks, cached color and eviction.
A second dispatch exercises the same lookup function as geometry capture.
It removes the first key in a collision chain and updates a displaced
triangle before reusing the hole, then inserts 32 colliding keys in
parallel. Tombstones preserve probe chains until a later insertion.

For a retention test, enable world mode before turning the camera. Set
`LARECOMP_HISTORY_COMPARE=1` and pick a nonzero `LARECOMP_SUN_DUMP` frame
after the turn. The diagnostic retraces the same rays while skipping only
the retained primitive range and saves `build/current.png`. Compare with
`build/sun.png`. Run the world test with `--history` for a known view
where offscreen casters affect the mask. It checks visibility is monotonic
and that the cache contributed, with no sampled table misses or overflow.

The test targets an outdoor save with water, actors, grass and sunlight.
It cannot prove coverage of every map or shader. Camera and cascade
culling, unsubmitted objects, transparent effects, alternate lighting
programs and geometry with incompatible varyings remain limitations.
Cutout visibility uses 64 samples per triangle. Solid variants without
a discard read albedo once and preserve full coverage. Matched cutout
variants use the material threshold from CB7 or the grass cutoff of
0.5. Covered samples are opaque by default. Pampas grass and the
small flowering plant passes use the first texture with the CB8 UV
transform and CB7 threshold. This removes solid shadows from the
transparent area around plumes even with leaf transmission disabled.

Use `tools/play_traced.py --grass-clusters` or set
`LARECOMP_WORLD_GRASS_CLUSTERS=1` to add one neighboring clump per
recognized short or tall grass instance. The extra indexed draw shifts
each root by 10 to 18 cm before the game's height and interaction lookups.
The extra layer varies from 50 to 94 percent of original blade height
and 68 to 94 percent of width. Both scale and offset use the original
root as a seed, so reordering instances does not change them. The translated wind
program also runs during motion replay, and the extra triangles enter the
live ray scene with the same cutout and transmission rules. Budget extra
triangle capacity in dense areas. This does not extend the culling range.

Use `--grass-layers 2` for two extra clumps per root. Each added
clump uses a slimmer profile with a sideways lean. The second grows
7 to 15 cm from the original root, at a different angle and about
32 to 59 percent of the original height. Both copies participate in
wind replay and ray capture. The stylized preset stays at one extra
clump. Use `--grass-layers 0` to disable both.

This option is independent of terrain shells. It requires the captured
grass program, its XZ instance reads, the expected blade index counts,
per-vertex streams and a direct scenery draw. Other surfaces get no
new roots. Blades can still lean past a path edge or cross a discontinuity
within the offset radius. Inspect narrow ledges and cliff edges when
testing another biome.

For the identified grass blade pass only, LARECOMP_WORLD_GRASS_TRANSMISSION
accepts a normal-incidence fraction between 0.02 and 0.50. Other values
keep blades opaque. Oblique rays travel through more tissue and transmit
less light. Overlapping blades multiply transmission on visibility rays.
Bounce rays sample that same probability. The opacity byte is kept in
the stored triangle, without changing its cutout bits. This is a scalar
thin-sheet approximation and does not model spectral scattering.

A separate opt-in setting, `LARECOMP_WORLD_LEAF_TRANSMISSION`, accepts
the same range for stencil 1 cutout foliage. It requires a recognized
foliage pass, an alpha discard and at least one hole in the triangle's
coverage mask. Fully covered triangles remain opaque even when adjacent
triangles transmit light. This conservative rule can cause variation
within a leaf, but protects solid parts of mixed meshes. The setting
does not change depth proxies or the color of visible surfaces.

Set LARECOMP_WORLD_GRASS_COMPARE=1 alongside a sun dump to write
opaque_blades.png for the same frame and rays as sun.png. The field
log check verifies increased visibility and rejects darker control
differences of three or more levels from the transmission pass.
The control makes both blades and leaves opaque. For a leaf-only
regression set grass transmission to zero, enable leaf transmission
and the comparison, then run `tools/test_ray_world.py --log game.log
--leaves` with an outdoor view containing cutout plants. Set
`LARECOMP_MATERIAL_FRAME` to the capture frame for the additional
plant draw checks when those passes appear.

Painted PT also covers known oak, cypress and cliff-grass draws whose
coverage comes from a separate pass. These draws retain the cutout mask
when packing the requested leaf opacity. A triangle without holes stays
opaque. `SCARLET_WARM_LEAF` controls the warm backlit response (0.58 by
default with the paint preset). Set it to zero to disable the response
and return the separate masks to their original cutout-only behavior.
Keep leaf transmission enabled for this check. Lowering paint strength
alone retains the preset's transport for a matched shading comparison.
Compare the sun-facing cypress tips against the shaded body and check the
trunk and nearby mint paving for color leakage.

Coarse silhouettes,
faceted shadow boundaries and camera-dependent color at disocclusions
can still be visible.

## Shadow filtering and Ray Reconstruction

All switches in this section are opt-in. Use the isolated world lighting path
(`LARECOMP_WORLD_RELIGHT=1`) with full-resolution sunlight
(`LARECOMP_WORLD_FULL_SUN=1`). The color target can be larger than the
stochastic diffuse and glossy buffers.

### Portable Vulkan filters

* `LARECOMP_WORLD_DENOISE=1` rotates the sun sample pattern across frames
  and reprojects visibility. Four previous pixels are evaluated separately
  against reversed depth and decoded 3D normals. Comparing the decoded
  directions avoids rejecting matching surfaces across the fold of the
  octahedral encoding. Valid history is clipped
  to the current receiver's visibility range. A large change in solar
  direction, a frame gap or a resize discards history. The pass uses two
  RGBA16F targets, about 127 MiB combined at 3840 × 2160.
* For indirect lighting, enable `LARECOMP_WORLD_TEMPORAL=1`,
  `LARECOMP_WORLD_VARIANCE=1` and `LARECOMP_WORLD_WIDE_FILTER=1`.
  Diffuse and glossy histories remain separate. The spatial wavelet
  passes filter the displayed radiance without accumulating blur.
* The preset sets `LARECOMP_WORLD_DEPTH_BIAS=1`. Reversed 24-bit
  normalized depth can place the reconstructed receiver behind its own
  triangle, leaving striped sun shadows on distant cliffs. Move the
  shadow ray origin toward the near end of the quantization interval by
  up to half a depth step, capped at 0.3% of view distance. This fades
  in over 70 to 130 world units and leaves floating-point depth alone.
  To compare the same rays, enable `LARECOMP_WORLD_DEPTH_COMPARE=1`
  with a sun dump. Compare `original_bias.png` against `sun.png` before
  filtering. Disable grass and contact comparisons for this test since
  all three controls share one dump target.
* `LARECOMP_WORLD_CONTACT=1` tests a smaller ray origin offset on
  continuous geometric planes. It can expose self-intersections on
  foliage. With `LARECOMP_WORLD_CONTACT_COMPARE=1`, the sun dump also
  includes `original_bias.png`. Grass comparison takes priority when
  both controls request the same image.

### NVIDIA Vulkan path

Use a supported NVIDIA GPU on Windows with the driver NGX runtime.
Place NVIDIA's signed `nvngx_dlssd.dll` beside the executable and
select DLAA for camera jitter and object motion support. Keep the
DLAA library available for ordinary frames. No NVIDIA library is
included here. The optional Neural Rendering component has a separate
feature ID and library. See the [NGX Vulkan interface](https://github.com/NVIDIA/DLSS/blob/main/include/nvsdk_ngx_helpers_dlssd_vk.h)
and [Ray Reconstruction input guide](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_RR.md).

Set `LARECOMP_WORLD_RR=1` before launch. The renderer requests the
driver extensions at startup, queries feature 13 and records an HDR
evaluation at the opaque target's resolution. This does not upscale
the frame. The inputs include reversed depth, jitter in pixels, motion
in pixels from current to previous frame, world normals with packed
roughness, diffuse albedo, specular F0 and camera matrices. The output
replaces RGB on opaque receivers before forward effects and the HUD.
Camera motion covers the frame. Per-object vectors are available only
for compatible draws with a previous sample and a compiled variant.
Transparent objects and later effects have no motion guide here.

* Experimental `LARECOMP_WORLD_RR_SKY=1` includes the outdoor traced dome
  in RR before compositing sky pixels. This can reduce silhouette shimmer
  against bright clouds. Foliage motion and thin horizon streaks can remain.
  Requires both the dome and successful ray reconstruction.
* `LARECOMP_WORLD_RR_RAW=1` bypasses prefiltering the stochastic
  diffuse and glossy lobes before reconstruction. Direct sun filtering
  remains independent. Leave this off to compare with prefiltered input.
* With glossy transport enabled, the first valid specular hit distance
  is taken from the path before filtering. The guide selects a compatible
  receiver at edges when transport runs at a lower resolution. Depth,
  decoded normal, albedo, roughness and distance to the true sample
  position determine the match. The last sample is clamped at odd image
  dimensions. A missing match gives zero distance.
  `LARECOMP_WORLD_RR_HIT=0` disables the guide for diagnostics.
* A capability failure leaves Vulkan filters active. A failed evaluation
  keeps the current HDR input and disables RR for the rest of the run.
  A raw input can therefore be noisy on the failure frame.
* Look for `[rr] evaluated HDR` followed by a later `reset=0` event.
  A capability message alone does not demonstrate reconstruction.
  Motion and reconstruction quality need checking in motion, especially
  at thin foliage, rapid turns and newly visible surfaces.

### Distant shadow regression

For the specific Academy night view facing the cliffs with the academy
on the right, capture the same-frame D24 control described above. Run
`python tools/test_cliff_shadows.py path/to/build` on the folder with
both raw masks. It requires Pillow. At 1080p the cliff rectangle is
(430, 230) to (560, 400) and the near paving is (500, 600) to
(1450, 992), excluding right and bottom edges. At 4K these double.
The reference view must show clear diagonal stripes in the control.
The check requires at least a 75% reduction in horizontal contrast and
identical foreground pixels. It is specific to this composition and
cannot detect all light leaks. Inspect the remaining cliff detail too.

### Paired diagnostics

Set `LARECOMP_WORLD_PAIR` and `LARECOMP_SUN_DUMP` to the same steady
frame after startup. Compare `pair_pre_rr.png` with `pair_traced.png`
using the same display transform. The regular `pair_native.png` is the
original deferred lighting comparison. Compare `sun.png` with
`denoised_sun.png` for direct visibility alone. These are intermediate
buffers. Capture the gameplay frame separately for final color and HUD.

Run `python tools/test_ray_world.py --log PATH --rr` on a reconstruction
capture. Add `--plaza` for a city or `--room` for a house. Add
`--denoise` for a sunlit scene with distinct shadows and highlights.
For wind replay, capture several stationary frames with
`LARECOMP_OBJMV_LOG=1` and add `--wind` to the RR check. It requires
two frames where the renderer replayed every draw, including grass.
An explicit `LARECOMP_OBJMV_WIND` list overrides grass discovery.
For a daytime city with all lamp surfaces off, use
`--plaza --unlit-fixtures` to test the absence of residual emission.
Use `--plaza --offscreen-fixtures` after turning away from a lit street.
It requires a black source buffer and a mesh audit with positive final
sampling weights only for light centers outside the viewport. This checks
proposal retention, without asserting that light reaches the camera.

To check illumination with both visible and offscreen sources, use
`LARECOMP_WORLD_CONNECTION_DUMP=4` with the sun and mesh audits on the
same frame and run `--plaza --offscreen-light`. At least 0.1% of transport
pixels must receive a visible connection from an offscreen emitter
(green at least 16/255 in the diagnostic). For a view without visible
emitters add `--offscreen-fixtures`. This also permits mode 1 where
green only counts visible connections to bright sources. This threshold
tests a known illuminated scene. It does not measure final exposure.

### Outdoor daylight exposure

The optional daylight target shares the night exposure meter. It
measures the geometric mean of positive scene luminance on a 32 by
18 grid and skips the sky. The meter can increase exposure by up to
1.5 stops in daylight. It leaves bright scenes at their original
exposure once adaptation settles. At twilight the target and stop
limit transition to the active night settings. This changes camera
exposure after transport, without increasing the power of light
sources. It affects the sky as well as opaque surfaces. Bright sky
detail can clip when the foreground is dark.

Use `LARECOMP_WORLD_WATER_PAIR=1` with the usual sun dump, then run
`tools/test_ray_world.py --log <capture> --day-meter` to validate the
same-frame previews `dome_after.png` and `day_after.png`. A neutral
result is expected when the scene already meets the target.

### Volumetric sky

Aerial perspective also applies between a reflective surface and a
traced geometry hit in water, supported forward glass and the first
glossy path segment. It skips the first 18 m once along the combined
path. Rays missing the scene keep their existing sky radiance. The
density model uses a 160 m scale height relative to the camera and
limits extreme elevation differences. This approximation excludes
interiors and does not model volumetric shafts in reflections.

The optional `--sky-palette` setting (`LARECOMP_WORLD_SKY_PALETTE`,
0 to 1, 0.85 with `--stylized`) shifts daylight toward cyan at higher
elevations. A linear transform redistributes red into green and blue
across the three Rayleigh coefficients while preserving luminance.
It fades out at the horizon and with the measured night weight. The
sky, reflections and diffuse transport read the same lookup table.
On its own this leaves direct solar radiance unchanged.

Use `--solar-arc` (`LARECOMP_WORLD_SOLAR_ARC=1`) to vary elevation with
the in-game light bearing. The game normally keeps the beam near 40
degrees. The two arcs run from about 5 degrees above the horizon to
57 degrees at noon or 40 degrees at midnight. This assumes the typical
outdoor east and west crossings. Scripted lighting may differ. The
direction feeds traced shadows, atmospheric extinction, cloud lighting
and secondary rays together. With the sky palette enabled, a low
daylight beam also shifts toward peach before scattering, preserving
its luminance. The arc is opt-in even with `--stylized`.

In the traced outdoor preset, weather row zero keeps the native cloud
shadow mask disabled. Its next two components carry coverage and wind
time. The replacement sky integrates a 420 m thick noise field starting
at 980 m world height. Offset ellipsoidal lobes on two rotated grid scales
break up the larger regions. A shared seed varies their height and
radius. Two finer noise bands erode their edges. Long horizontal
march steps fade the finest band and soften the density threshold to
reduce aliasing near the horizon.
Dense lower regions receive less sky illumination. Cool scattered
light and a soft direct-light ramp separate the shaded and sunlit
volumes. The primary ray takes extra samples toward the horizon, with
a fractional last interval to avoid sudden changes as the camera tilts.
Turning off Distance blur also disables the far-field blur weight for
sky pixels. Short focus ramps and lens-driven passes are unchanged.
At low elevations, longer cloud shadow paths gain extra intervals.
Extinction along the light direction affects
surface shadows, secondary lighting and transmission. The same field
is sampled on sky misses in water, glossy transport and the recognized
forward glass shader. Shorter paths use fewer integration steps than
the sky view, so reflection detail can differ.

Coverage stays manual unless you set `--rain-clouds`. For example,
`--clouds 0.55 --rain-clouds 0.9` raises coverage toward 0.9 when
the renderer detects rain. The target never reduces dry coverage.
This follows the buildup and drying times of rain-driven wetness and
can run independently of ground shading. Sky, shadows and reflections
share the same coverage. During the tested downpour the game reduced
incoming directional power to about 35 percent of the dry value before
cloud attenuation. A target near 1 can make the scene quite dark.
Wind advances
with rendered frames. This first version assumes an observer below
the layer, excludes room portals, and fades the volume near the horizon.
It adds shader cost, especially with several glossy samples. The native
and hybrid presets retain their previous weather paths.

### Paired roughness trials

Use `python tools/bake_roughness.py inputs.csv path/to/hd new-overlay --texconv path/to/texconv.exe` with reviewed scalar maps. The CSV columns are `hash,albedo,normal,kind,name` with three lowercase 16-character texture hashes, a recipe key from the script and a descriptive name. Optional `source_sha256` checks the original roughness file. Use a fresh directory. Leave packed maps and unknown aliases out. Check results.jsonl for each completed map. Avoid stacking additional runtime roughness gains.

For a diagnostic run, enable HD textures, world relighting and synchronous uploads (`LARECOMP_TEX_HD_ASYNC=0`). Set `LARECOMP_MATERIAL_OVERLAY` to the overlay directory and `LARECOMP_MATERIAL_PAIR` to a positive frame N after streaming settles. Request captures N and N+32 using `LARECOMP_SHOT_AT`. The renderer holds the directional key, swaps matching live HD images after N and saves the finish buffers to build/finish-before.png and build/finish-after.png. Inspect red for roughness. The swap applies only to resident images and lasts until reload. Confirm both key vectors in the pair log, then compare static surfaces. Animation, weather and temporal noise may vary. A binding alone cannot establish visible coverage.

For a blend containing stock layers, set `LARECOMP_MATERIAL_PAIR_NATIVE=1`
to include matching, uploaded single-layer images that pass the normal
HD eligibility checks. Dynamic textures stay excluded. When a stone map
is supplied with a pair, the renderer also holds that map until after N.
Look for `[pair] installed` for the DDS files and `[paint] stone map bound`
for the optional PNG. Omit the stone map to isolate the albedo swap.
