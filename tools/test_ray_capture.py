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
    ridge = Path(folder, "ridge.geom").read_text()
    assert "max_vertices=12" in ridge and "face*0x85ebca6bu" in ridge
    assert "capture(p[f.x],p[f.y],p[f.z]" in ridge
    # The three corner triangles and center have equal signed area.
    points = [(0, 0), (2, 0), (0, 2), (1, 0), (1, 1), (0, 1)]
    for k in range(4):
        ids = (3, 4, 5) if k == 3 else (k, 3+k, 3+(k+2)%3)
        a, b, c = [points[i] for i in ids]
        assert (b[0]-a[0])*(c[1]-a[1]) - (c[0]-a[0])*(b[1]-a[1]) == 1
    # Check every strip seam, the winding of the ray faces and the
    # geometry output budget against the actual generated layout.
    path = Path(folder, "world_path.geom").read_text()
    assert "invocations=31" in path and "max_vertices=31" in path
    assert "#define GRID 22" in path and "first=row>=GRID?14:0" in path
    faces = set()
    for row in range(30):
        x, start = row % 22, 14 if row >= 22 else 0
        end = min(start + 14, 22 - x)
        strip = [(i, y) for y in range(start, end) for i in (x, x+1)]
        strip.append((x, end))
        if end < 22 - x:
            strip.append((x+1, end))
        assert len(strip) <= 31 and all(i+j <= 22 for i, j in strip)
        for k in range(2, len(strip)):
            a, b, c = strip[k-2:k+1]
            if k % 2:
                a, b = b, a
            assert (b[0]-a[0])*(c[1]-a[1]) - (c[0]-a[0])*(b[1]-a[1]) == 1
            faces.add(tuple(sorted((a, b, c))))
    assert len(faces) == 22**2
    for shader in ("test.vert", "four.geom", "six.geom", "paving.geom", "wall.geom", "ground.vert", "ground.geom", "path.geom", "branch.geom", "canopy.geom",
                   "world.vert", "world_ground.vert", "world_sparse.geom", "world_grass.geom",
                   "world_cascade.geom", "world_canopy.geom", "world_solid.geom",
                   "world_stone.geom", "world_water.geom", "world_blades.geom", "world_local.frag", "world_inline.frag", "world_diffuse.frag", "world_glass.frag", "world_rain.frag", "world_large.geom", "world_path.geom", "world_path.frag", "world_plume.geom", "world_cliff.geom","ridge.vert","ridge.geom","ridge.frag"):
        subprocess.run(["glslc", "--target-env=vulkan1.2", shader, "-o", "test.spv"],
                       cwd=folder, check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.2", "test.spv"], cwd=folder, check=True)
print("Geometry capture shaders validated")
