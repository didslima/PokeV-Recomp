"""Run an existing Scarlet installation with the integrated Vulkan PT preset."""

import argparse
import os
import subprocess
from pathlib import Path


PRESET = {
    # Scene capture and offscreen history
    "LARECOMP_RAY_QUERY": "1",
    "LARECOMP_RAY_WORLD": "1",
    "LARECOMP_WORLD_HISTORY": "1",
    "LARECOMP_WORLD_COLOR_CACHE": "1",
    "LARECOMP_WORLD_HISTORY_RADIUS": "96",
    "LARECOMP_WORLD_PATCH_HISTORY": "1",
    # Opaque lighting and material response
    "LARECOMP_WORLD_RELIGHT": "1",
    "LARECOMP_WORLD_SKIP_NATIVE": "1",
    "LARECOMP_WORLD_LOCAL": "0",
    "LARECOMP_WORLD_GLASS": "1",
    "LARECOMP_WORLD_GLASS_TRANSMISSION": "0.36",
    "LARECOMP_WORLD_RAIN": "1",
    "LARECOMP_WORLD_GRASS_TRANSMISSION": "0.25",
    "LARECOMP_WORLD_WATER": "1",
    "LARECOMP_WORLD_GGX": "1",
    "LARECOMP_WORLD_GLOSSY": "1",
    "LARECOMP_WORLD_GLOSSY_ADAPTIVE": "1",
    "LARECOMP_WORLD_SECONDARY_GGX": "1",
    # Emitting geometry and light sampling
    "LARECOMP_WORLD_MESH_LIGHTS": "1",
    "LARECOMP_WORLD_TERMINAL_LIGHTS": "1",
    "LARECOMP_WORLD_EMISSION_EV": "1.35",
    "LARECOMP_WORLD_LAMP_EV": "8.55",
    "LARECOMP_WORLD_SIGN_EV": "7.25",
    "LARECOMP_WORLD_DOWNLIGHT_EV": "6",
    "LARECOMP_WORLD_PANEL_EV": "1",
    "LARECOMP_WORLD_FIXTURES": "D6CEAD-ABA48B:8.6",
    "LARECOMP_WORLD_EMISSION_KNEE": "1.5",
    "LARECOMP_WORLD_PANE_KNEE": "0.11",
    "LARECOMP_WORLD_EMISSION_PATCHES": "1",
    "LARECOMP_WORLD_LIGHT_GRID": "1",
    "LARECOMP_WORLD_UNIQUE_LIGHTS": "1",
    "LARECOMP_WORLD_LIGHT_RAYS": "2",
    "LARECOMP_WORLD_LIGHT_CANDIDATES": "1",
    "LARECOMP_WORLD_WIDE_FILTER": "1",
    "LARECOMP_WORLD_WIDE_GLOW": "28",
    "LARECOMP_WORLD_ROOM_EMISSION": "1",
    "LARECOMP_WORLD_SHADE_EV": "1",
    # Sky and night exposure
    "LARECOMP_WORLD_DOME": "1",
    "LARECOMP_WORLD_CLOUDS": "0.55",
    "LARECOMP_WORLD_RAYLEIGH": "0.1",
    "LARECOMP_WORLD_MOONLIGHT": "2",
    "LARECOMP_WORLD_NIGHT_EV": "-2.85",
    "LARECOMP_WORLD_NIGHT_CHROMA": "0.36",
    "LARECOMP_WORLD_NIGHT_GRADE": "0.62",
    "LARECOMP_WORLD_NIGHT_KEY": "0.012",
    "LARECOMP_BLOOM": "0",
    # Sampling and reconstruction
    "LARECOMP_WORLD_FULL_SUN": "1",
    "LARECOMP_WORLD_DEPTH_BIAS": "1",
    "LARECOMP_WORLD_FULL": "0",
    "LARECOMP_SUN_RADIUS": "0.005",
    "LARECOMP_WORLD_RAYS": "6",
    "LARECOMP_WORLD_PATHS": "3",
    "LARECOMP_WORLD_BOUNCES": "2",
    "LARECOMP_WORLD_ROOM_BOUNCES": "5",
    "LARECOMP_WORLD_DENOISE": "1",
    "LARECOMP_WORLD_TEMPORAL": "1",
    "LARECOMP_WORLD_VARIANCE": "1",
    "LARECOMP_DLSSNR": "0",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scarlet-hd", action="store_true",
                        help="use a local Scarlet HD pack, relief blending and matching terrain normals")
    parser.add_argument("--painted-mist", action="store_true",
                        help="enable the outdoor gouache treatment on top of the stylized PT preset")
    parser.add_argument("--painted-pack", type=Path,
                        help="external Painted PT folder with Combined120 and Maps (requires --scarlet-hd --painted-mist)")
    parser.add_argument("--painted-expanded", action="store_true",
                        help="use AllPainted instead of Combined120 in --painted-pack")
    for option, description in (("strength", "overall blend"), ("rock", "rock planes and creases"),
                                ("air", "distance and sky palette"), ("field", "vegetation and soil"),
                                ("cast", "trainer and creature shading"), ("ink", "character line weight"),
                                ("lines", "scenery line weight"), ("water", "water and waterfall color")):
        parser.add_argument("--paint-" + option, type=float, metavar="0..1",
                            help="Painted Mist " + description + " (default 1)")
    parser.add_argument("--stylized", action="store_true",
                        help="soft actor lighting, fuller native grass, atmospheric perspective and night exposure")
    parser.add_argument("--rr", action="store_true", help="request NVIDIA Ray Reconstruction")
    parser.add_argument("--sun-rays", type=int, default=int(PRESET["LARECOMP_WORLD_RAYS"]),
                        help="samples per sun visibility pixel, 1 to 32 (default %(default)s)")
    parser.add_argument("--diffuse-paths", type=int, default=int(PRESET["LARECOMP_WORLD_PATHS"]),
                        help="paths per indirect lighting pixel, 1 to 24 (default %(default)s)")
    parser.add_argument("--surf", action="store_true", help="add wave foam along shallow sloping shores")
    parser.add_argument("--caustics", action="store_true", help="focus direct light on shallow underwater surfaces")
    grass = parser.add_mutually_exclusive_group()
    grass.add_argument("--grass-clusters", action="store_const", const=1, help="add one neighboring native grass clump")
    grass.add_argument("--grass-layers", dest="grass_clusters", type=int, choices=(0, 1, 2),
                       help="extra native grass clumps per root (2 adds shorter blades)")
    parser.add_argument("--grass-transmission", type=float, default=float(PRESET["LARECOMP_WORLD_GRASS_TRANSMISSION"]),
                        help="grass blade transmission, 0 or 0.02 to 0.5 (default %(default)s)")
    parser.add_argument("--leaf-transmission", type=float,
                        help="cutout leaf transmission, 0 or 0.02 to 0.5 (default inherits the environment)")
    parser.add_argument("--haze", type=float, help="aerial perspective strength (0 to 4)")
    parser.add_argument("--beams", type=float, help="experimental volumetric lighting (0 to 4)")
    parser.add_argument("--surface-profiles", type=Path,
                        help="HD normal and roughness calibration file generated by surface_profiles.py")
    parser.add_argument("--path-blend", action="store_true", help="include height and blend the calibrated HD sand shoulder")
    parser.add_argument("--rain-clouds", type=float, help="cloud coverage target during rain (0 to 1)")
    parser.add_argument("--rain-wetness", type=float, help="wetness driven by observed rain draws (0 to 1)")
    parser.add_argument("--wetness", type=float, default=0., help="manual outdoor surface wetness (0 to 1)")
    parser.add_argument("--path-mm", type=float, help="cap HD stepping stone relief at 1 to 70 mm (35 with --scarlet-hd --painted-mist)")
    parser.add_argument("--path-height", action="store_true", help="displace stepping stones with a compatible HD alpha height map")
    parser.add_argument("--cliff-detail", type=int, help="layered rock color and normal relief on identified gray cliffs (0 to 100, default off)")
    parser.add_argument("--cliff-shape", type=int, help="experimental subdivision and displacement with --cliff-detail (0 to 100, default off)")
    parser.add_argument("--actor-palette", type=float, help="luminance-preserving actor color shift (0 to 1, default off)")
    parser.add_argument("--actor-ramp", type=float, help="soft direct-light bands for actors (0 to 1)")
    parser.add_argument("--coat", action="store_true", help="enable rough diffuse shading on creature bodies")
    parser.add_argument("--skin-ior", type=float, help="skin refractive index for dielectric F0, 1.30 to 1.50")
    parser.add_argument("--skin", action="store_true", help="enable outdoor skin diffusion and thin-surface transmission")
    parser.add_argument("--eyes", action="store_true", help="refine trainer eye reflections and restore authored creature glints outdoors")
    parser.add_argument("--fabric", action="store_true", help="broaden highlights on selected outfit materials")
    parser.add_argument("--native-rain", action="store_true", help="keep the original rain opacity")
    parser.add_argument("--solar-arc", action="store_true", help="vary sun and moon elevation with the game's light direction")
    parser.add_argument("--sky-palette", type=float, help="cool daylight scattering without changing luminance (0 to 1)")
    parser.add_argument("--clouds", type=float, default=float(PRESET["LARECOMP_WORLD_CLOUDS"]),
                        help="volumetric coverage from 0 (clear) to 1 (default %(default)s)")
    parser.add_argument("--day-key", type=float, help="outdoor daylight exposure target (0 to 0.18, default off)")
    parser.add_argument("--actor-shade", type=float, help="daylight shadow exposure for actors (0 to 2 stops)")
    parser.add_argument("--actor-stops", type=float, help="extra actor shadow exposure indoors and at night (0 to 2 stops)")
    parser.add_argument("--night-shadows", type=float,
                        help="additional night shadow exposure in stops, 0 to 2 (default off)")
    parser.add_argument("--moonlight", type=float, default=float(PRESET["LARECOMP_WORLD_MOONLIGHT"]),
                        help="night beam multiplier from 0 to 8 (default %(default)s)")
    parser.add_argument("executable", type=Path, help="path to the built game executable")
    parser.add_argument("args", nargs=argparse.REMAINDER, help="game arguments")
    options = parser.parse_args()
    paint = {}
    for key in ("strength", "rock", "air", "field", "cast", "ink", "lines", "water"):
        value = getattr(options, "paint_" + key)
        if value is not None:
            if not options.painted_mist or not 0 <= value <= 1:
                parser.error("--paint-" + key + " requires --painted-mist and a value between 0 and 1")
            paint[key] = value
    if options.path_mm is not None:
        if not 1 <= options.path_mm <= 70:
            parser.error("--path-mm must be between 1 and 70")
        options.path_height = True
    if options.scarlet_hd:
        if options.surface_profiles:
            parser.error("--scarlet-hd needs the built-in material selectors, without --surface-profiles")
        options.path_blend = True
        if options.rain_wetness is None:
            options.rain_wetness = .65
    if options.painted_mist:
        options.stylized = True
    # Resolve preset-dependent defaults after parsing so an explicit zero wins
    # regardless of whether it appears before or after --stylized.
    for key, value in dict(haze=.75, beams=1., rain_clouds=.85, rain_wetness=.65,
                           day_key=.085, night_shadows=.8).items():
        if getattr(options, key) is None:
            setattr(options, key, value if options.stylized else 0.)
    if options.stylized:
        if options.grass_clusters is None:
            options.grass_clusters = 1
        options.skin = options.eyes = options.fabric = options.coat = True
        for key, value in dict(sky_palette=.85, actor_ramp=.72, skin_ior=1.4, leaf_transmission=.25).items():
            if getattr(options, key) is None:
                setattr(options, key, value)
    if options.skin_ior is not None and not 1.30 <= options.skin_ior <= 1.50:
        parser.error("--skin-ior must be between 1.30 and 1.50")
    if not 1 <= options.sun_rays <= 32:
        parser.error("--sun-rays must be between 1 and 32")
    if not 1 <= options.diffuse_paths <= 24:
        parser.error("--diffuse-paths must be between 1 and 24")
    for kind, value in (("grass", options.grass_transmission), ("leaf", options.leaf_transmission)):
        if value is not None and value != 0 and not 0.02 <= value <= 0.5:
            parser.error(f"--{kind}-transmission must be 0 or between 0.02 and 0.5")
    if not 0 <= options.haze <= 4 or not 0 <= options.beams <= 4:
        parser.error("--haze and --beams must be between 0 and 4")
    if not 0 <= options.rain_clouds <= 1:
        parser.error("--rain-clouds must be between 0 and 1")
    if not 0 <= options.rain_wetness <= 1:
        parser.error("--rain-wetness must be between 0 and 1")
    if not 0 <= options.wetness <= 1:
        parser.error("--wetness must be between 0 and 1")
    if options.cliff_detail is not None and not 0 <= options.cliff_detail <= 100:
        parser.error("--cliff-detail must be between 0 and 100")
    if options.cliff_shape is not None and not 0 <= options.cliff_shape <= 100:
        parser.error("--cliff-shape must be between 0 and 100")
    if options.cliff_shape and not options.cliff_detail:
        parser.error("--cliff-shape requires a positive --cliff-detail")
    if options.actor_palette is not None and not 0 <= options.actor_palette <= 1:
        parser.error("--actor-palette must be between 0 and 1")
    if options.actor_ramp is not None and not 0 <= options.actor_ramp <= 1:
        parser.error("--actor-ramp must be between 0 and 1")
    if options.sky_palette is not None and not 0 <= options.sky_palette <= 1:
        parser.error("--sky-palette must be between 0 and 1")
    if not 0 <= options.clouds <= 1:
        parser.error("--clouds must be between 0 and 1")
    if not 0 <= options.day_key <= .18:
        parser.error("--day-key must be between 0 and 0.18")
    if options.actor_shade is not None and not 0 <= options.actor_shade <= 2:
        parser.error("--actor-shade must be between 0 and 2")
    if options.actor_stops is not None and not 0 <= options.actor_stops <= 2:
        parser.error("--actor-stops must be between 0 and 2")
    if not 0 <= options.night_shadows <= 2:
        parser.error("--night-shadows must be between 0 and 2")
    if not 0 <= options.moonlight <= 8:
        parser.error("--moonlight must be between 0 and 8")
    game = options.executable.resolve()
    if not game.is_file():
        parser.error(f"missing executable {game}")

    env = os.environ.copy()
    env.update(PRESET)
    if options.painted_expanded and not options.painted_pack:
        parser.error("--painted-expanded requires --painted-pack")
    if options.painted_pack:
        if not (options.scarlet_hd and options.painted_mist):
            parser.error("--painted-pack requires --scarlet-hd and --painted-mist")
        root = options.painted_pack.resolve()
        layer = root / ("AllPainted" if options.painted_expanded else "Combined120")
        if not layer.is_dir() or not any(layer.glob("*.dds")):
            parser.error(f"missing painted materials in {layer}")
        env.update(LARECOMP_PAINTED_MATERIALS=str(layer), LARECOMP_PAINTED_NATIVE="1")
        for key, name in (("TURF", "TurfLevels.png"), ("EARTH", "earthTile.png"), ("STONE", "badlands.png")):
            path = root / "Maps" / name
            if not path.is_file():
                parser.error(f"missing painted map {path}")
            env[f"LARECOMP_WORLD_PAINT_{key}_MAP"] = str(path)
        for key in ("SCRUB", "RAISED_GRASS", "TURF_RELIEF"):
            env.setdefault("LARECOMP_WORLD_PAINT_" + key, "1")
    if options.scarlet_hd:
        # Keep the built-in selectors active, even in a shell used for an earlier pack.
        env.pop("LARECOMP_WORLD_SURFACES", None)
        env.update(LARECOMP_TEX_HD="1", LARECOMP_TEX_HD_ASYNC="0", LARECOMP_SHADER_PREP="0",
                   LARECOMP_WORLD_PATH_FACE="1", LARECOMP_WORLD_TERRAIN_FACE="3",
                   SCARLET_ROCK_FACE="1", SCARLET_PAVEMENT_MM="7",
                   LARECOMP_WORLD_LED_SHOULDER="1", LARECOMP_WORLD_LAMP_SHOULDER="0.035",
                   LARECOMP_WORLD_DIFFUSE_PHASE="1")
        if options.rr:
            env["LARECOMP_WORLD_STEADY_LENS"] = "1"
        if options.surf:
            env["LARECOMP_WORLD_SWASH"] = "1"
    if options.painted_mist:
        # The guest shader variant must be identified from its original program.
        env["LARECOMP_WORLD_PAINT"] = str(paint.pop("strength", 1.))
        if float(env["LARECOMP_WORLD_PAINT"]) > 0:
            env["LARECOMP_SHADER_PREP"] = "0"
        for key, value in paint.items():
            env["LARECOMP_WORLD_PAINT_" + key.upper()] = str(value)
    if options.stylized:
        env.update(LARECOMP_FAR_BLUR="-1", LARECOMP_WORLD_NIGHT_KEY="0.018",
                   LARECOMP_WORLD_ACTOR_FACING="1")
    env["LARECOMP_WORLD_RAYS"] = str(options.sun_rays)
    env["LARECOMP_WORLD_PATHS"] = str(options.diffuse_paths)
    env["LARECOMP_WORLD_GRASS_TRANSMISSION"] = str(options.grass_transmission)
    if options.surf:
        env["LARECOMP_WORLD_SURF"] = "1"
    if options.caustics:
        env["LARECOMP_WORLD_CAUSTICS"] = "1"
    if options.grass_clusters is not None:
        env["LARECOMP_WORLD_GRASS_CLUSTERS"] = str(options.grass_clusters)
    if options.leaf_transmission is not None:
        env["LARECOMP_WORLD_LEAF_TRANSMISSION"] = str(options.leaf_transmission)
    env["LARECOMP_WORLD_HAZE"] = str(options.haze)
    env["LARECOMP_WORLD_BEAMS"] = str(options.beams)
    env["LARECOMP_WORLD_RAIN_CLOUDS"] = str(options.rain_clouds)
    env["LARECOMP_WORLD_RAIN_WET"] = str(options.rain_wetness)
    env["LARECOMP_WORLD_WET"] = str(options.wetness)
    if options.surface_profiles:
        if not options.surface_profiles.is_file():
            parser.error("--surface-profiles requires a profile file")
        env["LARECOMP_WORLD_SURFACES"] = str(options.surface_profiles.resolve())
        env["LARECOMP_TEX_HD"] = "1"
        env["LARECOMP_SHADER_PREP"] = "0"
    if options.path_mm is not None:
        env["LARECOMP_WORLD_PATH_MM"] = str(options.path_mm)
    elif options.scarlet_hd and options.painted_mist:
        env.setdefault("LARECOMP_WORLD_PATH_MM", "35")
    if options.path_blend:
        env["LARECOMP_WORLD_PATH_BLEND"] = "1"
    if options.path_height or options.path_blend:
        env["LARECOMP_WORLD_PATH_HEIGHT"] = "1"
    if options.actor_shade is not None:
        env["LARECOMP_WORLD_ACTOR_SHADE"] = str(options.actor_shade)
    if options.actor_stops is not None:
        env["LARECOMP_WORLD_ACTOR_STOPS"] = str(options.actor_stops)
    if options.cliff_detail is not None:
        env["LARECOMP_WORLD_RIDGE"] = str(options.cliff_detail)
    if options.cliff_shape is not None:
        env["LARECOMP_WORLD_RIDGE_SHAPE"] = str(options.cliff_shape)
    if options.actor_palette is not None:
        env["LARECOMP_WORLD_ACTOR_PALETTE"] = str(options.actor_palette)
    if options.actor_ramp is not None:
        env["LARECOMP_WORLD_ACTOR_RAMP"] = str(options.actor_ramp)
    if options.coat:
        env["LARECOMP_WORLD_COAT"] = "1"
    if options.skin_ior is not None:
        env["LARECOMP_WORLD_SKIN_IOR"] = str(options.skin_ior)
    if options.skin:
        env["LARECOMP_WORLD_DERMAL"] = env["LARECOMP_WORLD_TRANSMISSION"] = "1"
    if options.eyes:
        env["LARECOMP_WORLD_EYES"] = "1"
    if options.fabric:
        env["LARECOMP_WORLD_FABRIC"] = "1"
    if options.native_rain:
        env["LARECOMP_WORLD_RAIN"] = "0"
    if options.solar_arc:
        env["LARECOMP_WORLD_SOLAR_ARC"] = "1"
    if options.sky_palette is not None:
        env["LARECOMP_WORLD_SKY_PALETTE"] = str(options.sky_palette)
    env["LARECOMP_WORLD_CLOUDS"] = str(options.clouds)
    env["LARECOMP_WORLD_MOONLIGHT"] = str(options.moonlight)
    env["LARECOMP_WORLD_DAY_KEY"] = str(options.day_key)
    env["LARECOMP_WORLD_NIGHT_SHADOWS"] = str(options.night_shadows)
    env["LARECOMP_WORLD_RR"] = env["LARECOMP_WORLD_RR_RAW"] = "1" if options.rr else "0"
    args = options.args or ["--play", "--game-slot", "scarlet"]
    return subprocess.call([str(game), *args], env=env)


if __name__ == "__main__":
    raise SystemExit(main())
