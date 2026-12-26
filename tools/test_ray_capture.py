"""Check the world geometry capture guards and generated shaders on synthetic inputs."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
cc = shlex.split(os.environ.get("CC", "clang"))
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / ("test.exe" if os.name == "nt" else "test")
    subprocess.run(cc + ["-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Iruntime",
                         "runtime/nvn/vulkan/grass.c", "runtime/nvn/vulkan/ray_capture.c",
                         "tools/test_ray_capture.c", "-lm", "-o", str(exe)], cwd=root, check=True)
    subprocess.run([exe], cwd=folder, check=True)
    # The extra capture varyings must not overlap sparse guest varyings.
    vertex = Path(folder, "world.vert").read_text()
    geometry = Path(folder, "world_large.geom").read_text()
    for location, name in ((13, "world"), (14, "enabled"), (15, "objectKey")):
        for shader in (vertex, geometry):
            line = next(s for s in shader.split(";") if f"layout(location={location})" in s)
            assert name in line
    for i in range(13):
        assert (f"layout(location={i}) in vec4 a{i}[];" in geometry) == bool(0x1ef6 & (1 << i))
        assert (f"v{i}=a{i}[" in geometry) == bool(0x1ef6 & (1 << i))
    for shader in ("test.vert", "four.geom", "six.geom", "paving.geom", "wall.geom", "ground.vert", "ground.geom", "path.geom", "branch.geom", "canopy.geom",
                   "world.vert", "world_ground.vert", "world_sparse.geom", "world_grass.geom",
                   "world_cascade.geom", "world_canopy.geom", "world_solid.geom",
                   "world_stone.geom", "world_water.geom", "world_blades.geom", "world_local.frag", "world_inline.frag", "world_diffuse.frag", "world_glass.frag", "world_rain.frag", "world_large.geom"):
        subprocess.run(["glslc", "--target-env=vulkan1.2", shader, "-o", "test.spv"],
                       cwd=folder, check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.2", "test.spv"], cwd=folder, check=True)
print("Geometry capture shaders validated")
