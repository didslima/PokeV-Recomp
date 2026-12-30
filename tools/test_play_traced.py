"""Exercise the PT launcher without starting a game or requiring Vulkan."""

import contextlib
import io
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

import play_traced


class TracedLaunch(unittest.TestCase):
    game = str(Path(__file__).resolve())

    def launch(self, *args, extra=(), inherited=None):
        with patch.dict(os.environ, inherited or {}, clear=True), \
                patch.object(sys, "argv", ["play_traced.py", *args, self.game, *extra]), \
                patch.object(play_traced.subprocess, "call", return_value=7) as run:
            self.assertEqual(play_traced.main(), 7)
            self.assertEqual(dict(os.environ), inherited or {})
            run.assert_called_once()
            self.assertEqual(run.call_args.args[0],
                             [self.game, *(extra or ("--play", "--game-slot", "scarlet"))])
            return run.call_args.kwargs["env"]

    def test_external_painted_pack(self):
        preset = ("--scarlet-hd", "--painted-mist")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            args = (*preset, "--painted-pack", tmp)
            for bad in (("--painted-expanded",), ("--painted-pack", tmp), args):
                with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                    self.launch(*bad)
            for name in ("Combined120", "AllPainted"):
                (root / name).mkdir()
                (root / name / "0000000000000000.dds").touch()
            (root / "Maps").mkdir()
            for name in ("TurfLevels.png", "earthTile.png", "badlands.png"):
                (root / "Maps" / name).touch()
            env = self.launch(*args)
            self.assertEqual(env["LARECOMP_PAINTED_MATERIALS"], str(root / "Combined120"))
            self.assertEqual(env["LARECOMP_WORLD_PAINT_TURF_MAP"], str(root / "Maps" / "TurfLevels.png"))
            for key in ("SCRUB", "RAISED_GRASS", "TURF_RELIEF"):
                self.assertEqual(env["LARECOMP_WORLD_PAINT_" + key], "1")
            switch = "LARECOMP_WORLD_PAINT_TURF_RELIEF"
            env = self.launch(*args, "--painted-expanded", inherited={switch: "0"})
            self.assertEqual(env["LARECOMP_PAINTED_MATERIALS"], str(root / "AllPainted"))
            self.assertEqual(env[switch], "0")
            self.assertEqual(env["LARECOMP_WORLD_PAINT_RAISED_GRASS"], "1")
            (root / "Maps" / "earthTile.png").unlink()
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.launch(*args)

    def test_path_mm(self):
        self.assertNotIn("LARECOMP_WORLD_PATH_MM", self.launch("--scarlet-hd"))
        for mm in ("1", "12", "70"):
            env = self.launch("--path-mm", mm)
            self.assertEqual(env["LARECOMP_WORLD_PATH_HEIGHT"], "1")
            self.assertEqual(float(env["LARECOMP_WORLD_PATH_MM"]), float(mm))
        for bad in ("0", "nan", "71"):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.launch("--path-mm", bad)

    def test_painted_path_cap(self):
        preset = ("--scarlet-hd", "--painted-mist")
        key = "LARECOMP_WORLD_PATH_MM"
        self.assertNotIn(key, self.launch("--painted-mist"))
        env = self.launch(*preset)
        self.assertEqual(env[key], "35")
        self.assertEqual(env["SCARLET_PAVEMENT_MM"], "7")
        self.assertEqual(self.launch(*preset, inherited={key: "12"})[key], "12")
        override = self.launch(*preset, "--path-mm", "70", inherited={key: "12"})
        self.assertEqual(float(override[key]), 70.)

    def test_scarlet_hd(self):
        for args in ((), ("--painted-mist",)):
            baseline = self.launch(*args)
            self.assertNotIn("LARECOMP_WORLD_PATH_FACE", baseline)
            self.assertNotIn("SCARLET_PAVEMENT_MM", baseline)
            hd = self.launch(*args, "--scarlet-hd", inherited={"LARECOMP_WORLD_SURFACES": "stale"})
            self.assertNotIn("LARECOMP_WORLD_SURFACES", hd)
            self.assertEqual(hd["LARECOMP_WORLD_PATHS"], baseline["LARECOMP_WORLD_PATHS"])
            self.assertEqual(hd["LARECOMP_WORLD_RAIN_WET"], "0.65")
            self.assertNotIn("LARECOMP_WORLD_SWASH", hd)
            self.assertNotIn("LARECOMP_WORLD_STEADY_LENS", hd)
        launch = self.launch("--painted-mist", "--rr", "--surf", "--scarlet-hd",
                             "--diffuse-paths", "1", "--rain-wetness", "0")
        for suffix in ("PATH_HEIGHT", "PATH_BLEND", "PATH_FACE", "LED_SHOULDER", "SWASH",
                       "STEADY_LENS", "PATHS", "DIFFUSE_PHASE"):
            self.assertEqual(launch["LARECOMP_WORLD_" + suffix], "1", suffix)
        self.assertEqual(launch["LARECOMP_WORLD_TERRAIN_FACE"], "3")
        self.assertEqual(launch["LARECOMP_TEX_HD"], "1")
        self.assertEqual(launch["LARECOMP_TEX_HD_ASYNC"], "0")
        self.assertEqual(launch["SCARLET_PAVEMENT_MM"], "7")
        self.assertEqual(launch["LARECOMP_WORLD_RAIN_WET"], "0.0")
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            self.launch("--scarlet-hd", "--surface-profiles", self.game)

    def test_painted_mist(self):
        for args in ((), ("--stylized",)):
            self.assertNotIn("LARECOMP_WORLD_PAINT", self.launch(*args))
        ink = self.launch("--painted-mist")
        self.assertEqual(ink, dict(self.launch("--stylized"), LARECOMP_WORLD_PAINT="1.0", LARECOMP_SHADER_PREP="0"))
        zero = self.launch("--painted-mist", "--paint-strength", "0")
        self.assertEqual(zero, dict(self.launch("--stylized"), LARECOMP_WORLD_PAINT="0.0"))
        for key in ("rock", "air", "field", "cast", "ink", "lines", "water"):
            env = self.launch("--paint-" + key, "0", "--painted-mist", "--actor-ramp", ".33")
            self.assertEqual(env["LARECOMP_WORLD_PAINT_" + key.upper()], "0.0")
            self.assertEqual(env["LARECOMP_WORLD_ACTOR_RAMP"], "0.33")
        for args in (("--paint-air", "1"), ("--painted-mist", "--paint-strength", "nan"),
                     ("--painted-mist", "--paint-ink", "1.1"), ("--painted-mist", "--paint-cast", "-1"), ("--painted-mist", "--paint-rock", "1.1")):
            with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
                self.launch(*args)

    def test_surface_profiles(self):
        self.assertNotIn("LARECOMP_WORLD_SURFACES", self.launch())
        env = self.launch("--surface-profiles", self.game)
        self.assertEqual(env["LARECOMP_WORLD_SURFACES"], self.game)
        self.assertEqual(env["LARECOMP_TEX_HD"], "1")
        self.assertEqual(env["LARECOMP_SHADER_PREP"], "0")

    def test_defaults(self):
        env = self.launch()
        self.assertEqual(env["LARECOMP_WORLD_RAYS"], "6")
        self.assertEqual(env["LARECOMP_WORLD_PATHS"], "3")
        self.assertEqual(env["LARECOMP_WORLD_GRASS_TRANSMISSION"], "0.25")
        self.assertNotIn("LARECOMP_WORLD_LEAF_TRANSMISSION", env)
        self.assertEqual(env["LARECOMP_WORLD_RR"], "0")
        self.assertEqual(env["LARECOMP_WORLD_DENOISE"], "1")

    def test_eye_finish_is_independent(self):
        default = self.launch()
        self.assertNotIn("LARECOMP_WORLD_EYES", default)
        self.assertEqual(self.launch("--eyes"), dict(default, LARECOMP_WORLD_EYES="1"))
        self.assertEqual(self.launch("--eyes", "--fabric"),
                         dict(default, LARECOMP_WORLD_EYES="1", LARECOMP_WORLD_FABRIC="1"))

    def test_solar_arc(self):
        for opts in ((), ("--stylized",)):
            baseline = self.launch(*opts)
            self.assertNotIn("LARECOMP_WORLD_SOLAR_ARC", baseline)
            self.assertEqual(self.launch(*opts, "--solar-arc"), dict(baseline, LARECOMP_WORLD_SOLAR_ARC="1"))

    def test_sky_palette(self):
        key = "LARECOMP_WORLD_SKY_PALETTE"
        self.assertNotIn(key, self.launch())
        self.assertEqual(self.launch("--stylized")[key], "0.85")
        self.assertEqual(self.launch("--sky-palette", "0", "--stylized")[key], "0.0")
        self.assertEqual(self.launch("--sky-palette", "1")[key], "1.0")
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            self.launch("--sky-palette", "1.1")

    def test_surf(self):
        default = self.launch()
        self.assertNotIn("LARECOMP_WORLD_SURF", default)
        self.assertEqual(self.launch("--surf"), dict(default, LARECOMP_WORLD_SURF="1"))
        self.assertEqual(self.launch("--surf", "--caustics"),
                         dict(default, LARECOMP_WORLD_SURF="1", LARECOMP_WORLD_CAUSTICS="1"))

    def test_caustics(self):
        default = self.launch()
        self.assertNotIn("LARECOMP_WORLD_CAUSTICS", default)
        self.assertEqual(self.launch("--caustics"), dict(default, LARECOMP_WORLD_CAUSTICS="1"))

    def test_stylized(self):
        env = self.launch("--stylized")
        self.assertEqual(env["LARECOMP_WORLD_ACTOR_RAMP"], "0.72")
        self.assertNotIn("LARECOMP_WORLD_ACTOR_SHADE", env)
        self.assertEqual(self.launch("--stylized", "--actor-shade", "0"), dict(env, LARECOMP_WORLD_ACTOR_SHADE="0.0"))
        self.assertNotIn("LARECOMP_WORLD_ACTOR_STOPS", env)
        self.assertEqual(env["LARECOMP_FAR_BLUR"], "-1")
        self.assertEqual(env["LARECOMP_WORLD_GRASS_CLUSTERS"], "1")
        for layers in ("0", "2"):
            self.assertEqual(self.launch("--stylized", "--grass-layers", layers),
                             dict(env, LARECOMP_WORLD_GRASS_CLUSTERS=layers))
        self.assertNotIn("LARECOMP_GRASS_SHELLS", env)
        self.assertNotIn("LARECOMP_WORLD_PATH_HEIGHT", env)
        self.assertEqual(env["LARECOMP_WORLD_RR"], "0")
        for args in (("--stylized", "--haze", "0"), ("--haze", "0", "--stylized")):
            self.assertEqual(self.launch(*args), dict(env, LARECOMP_WORLD_HAZE="0.0"))
        self.assertEqual(self.launch("--stylized", "--actor-ramp", "0", "--actor-stops", "0"),
                         dict(env, LARECOMP_WORLD_ACTOR_RAMP="0.0", LARECOMP_WORLD_ACTOR_STOPS="0.0"))

    def test_native_grass(self):
        default = self.launch()
        self.assertNotIn("LARECOMP_WORLD_GRASS_CLUSTERS", default)
        self.assertEqual(self.launch("--grass-clusters"), dict(default, LARECOMP_WORLD_GRASS_CLUSTERS="1"))

    def test_actor_exposure(self):
        default = self.launch("--night-shadows", "0.8")
        self.assertNotIn("LARECOMP_WORLD_ACTOR_SHADE", default)
        self.assertNotIn("LARECOMP_WORLD_ACTOR_STOPS", default)
        self.assertEqual(self.launch("--night-shadows", "0.8", "--actor-stops", "1.5"),
                         dict(default, LARECOMP_WORLD_ACTOR_STOPS="1.5"))

    def test_rock_and_palette_opt_in(self):
        default = self.launch("--stylized")
        self.assertNotIn("LARECOMP_WORLD_RIDGE", default)
        self.assertNotIn("LARECOMP_WORLD_ACTOR_PALETTE", default)
        self.assertEqual(self.launch("--stylized", "--cliff-detail", "80", "--actor-palette", ".5"),
                         dict(default, LARECOMP_WORLD_RIDGE="80", LARECOMP_WORLD_ACTOR_PALETTE="0.5"))
        self.assertNotIn("LARECOMP_WORLD_RIDGE_SHAPE", default)
        self.assertEqual(self.launch("--cliff-detail", "70", "--cliff-shape", "50"),
                         dict(self.launch("--cliff-detail", "70"), LARECOMP_WORLD_RIDGE_SHAPE="50"))
        for key, value in (("--cliff-shape", "50"), ("--cliff-shape", "101"), ("--cliff-detail", "101"), ("--actor-palette", "-0.1")):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.launch(key, value)

    def test_actor_ramp(self):
        default = self.launch("--skin", "--coat")
        self.assertNotIn("LARECOMP_WORLD_ACTOR_RAMP", default)
        self.assertEqual(self.launch("--skin", "--coat", "--actor-ramp", "0.75"),
                         dict(default, LARECOMP_WORLD_ACTOR_RAMP="0.75"))

    def test_skin_reflectance(self):
        default = self.launch("--skin")
        self.assertNotIn("LARECOMP_WORLD_SKIN_IOR", default)
        self.assertEqual(self.launch("--skin", "--skin-ior", "1.40"),
                         dict(default, LARECOMP_WORLD_SKIN_IOR="1.4"))

    def test_preview(self):
        options = ("--sun-rays", "2", "--diffuse-paths", "1", "--leaf-transmission", "0.25",
                   "--skin", "--coat", "--fabric", "--path-blend", "--haze", "0.75", "--beams", "1",
                   "--day-key", "0.085", "--rain-clouds", "0.85", "--rain-wetness", "0.65")
        env = self.launch(*options)
        self.assertEqual(env["LARECOMP_WORLD_RAYS"], "2")
        self.assertEqual(env["LARECOMP_WORLD_PATHS"], "1")
        self.assertEqual(env["LARECOMP_WORLD_LEAF_TRANSMISSION"], "0.25")
        for name in ("PATH_BLEND", "PATH_HEIGHT", "DERMAL", "TRANSMISSION", "COAT", "FABRIC"):
            self.assertEqual(env["LARECOMP_WORLD_" + name], "1")
        rr = self.launch("--rr", *options)
        self.assertEqual(rr, dict(env, LARECOMP_WORLD_RR="1", LARECOMP_WORLD_RR_RAW="1"))

    def test_override_and_forward(self):
        key = "LARECOMP_WORLD_LEAF_TRANSMISSION"
        base = {key: "0.12"}
        self.assertEqual(self.launch(inherited=base)[key], "0.12")
        env = self.launch("--leaf-transmission", "0", "--grass-transmission", "0.02",
                          "--sun-rays", "32", "--diffuse-paths", "24",
                          extra=("--play", "--game-slot", "scarlet", "--rr"), inherited=base)
        self.assertEqual(float(env[key]), 0)
        self.assertEqual(env["LARECOMP_WORLD_GRASS_TRANSMISSION"], "0.02")
        self.assertEqual(env["LARECOMP_WORLD_RR"], "0")
        self.assertEqual(env["LARECOMP_WORLD_RAYS"], "32")
        self.assertEqual(env["LARECOMP_WORLD_PATHS"], "24")

    def test_invalid(self):
        for option, values in (("--sun-rays", ("0", "33", "1.5")),
                               ("--grass-layers", ("-1", "3", "1.5")),
                               ("--actor-shade", ("-0.1", "2.1", "nan")),
                               ("--actor-stops", ("-0.1", "2.1", "nan")),
                               ("--actor-ramp", ("-0.1", "1.1", "nan")),
                               ("--skin-ior", ("1.29", "1.501", "nan")),
                               ("--diffuse-paths", ("0", "25", "nan")),
                               ("--grass-transmission", ("0.01", "-1", "inf")),
                               ("--leaf-transmission", ("0.51", "0.001", "nan"))):
            for value in values:
                with self.subTest(option=option, value=value), contextlib.redirect_stderr(io.StringIO()):
                    with self.assertRaises(SystemExit) as failure:
                        self.launch(option, value)
                    self.assertEqual(failure.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
