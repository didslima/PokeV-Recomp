"""Validate live ray-query passes and optionally check a renderer capture."""
import argparse
import ast
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--crest", type=int, nargs=4, metavar=("X", "Y", "W", "H"),
                    help="Check a blue crest over warm ground between the opaque and water captures")
parser.add_argument("--day-meter", action="store_true", help="Require a daylight exposure pair")
parser.add_argument("--rain-state", choices=("dry","rain"), help="Require a stable weather capture with manual wetness off")
parser.add_argument("--foam-sky", type=int, nargs=4, metavar=("X","Y","W","H"),
                    help="Require a diffuse sky contribution within a waterfall patch")
parser.add_argument("--wet-patch", type=int, nargs=4, metavar=("X","Y","W","H"),
                    help="Check exposed paving around the trainer's shoes in a wet capture")
parser.add_argument("--wet", action="store_true", help="Require a wet ground receiver pair")
parser.add_argument("--path-blend", action="store_true", help="Require live displacement and the HD sand blend")
parser.add_argument("--path-mm", type=float, help="Expected recorded HD path patch height, in mm")
parser.add_argument("--path-height", action="store_true", help="Require a compatible stepping stone draw with live world capture")
parser.add_argument("--leaves", action="store_true", help="Require a leaf-only increase in direct visibility with opaque blades")
parser.add_argument("--fabric", action="store_true", help="Require a roughness increase confined to eligible outfit pixels")
parser.add_argument("--coat", action="store_true", help="Require a changed rough creature body and intact eyes")
parser.add_argument("--skin-ior", action="store_true", help="Require a skin-only change in dielectric reflectance")
parser.add_argument("--eyes", action="store_true", help="Require a narrower lobe on the trainer eye surface")
parser.add_argument("--dermal", action="store_true", help="Require bidirectional diffuse exchange confined to visible skin")
parser.add_argument("--dark", action="store_true", help="Verify an isolated light-off capture")
parser.add_argument("--terminal", choices=("lit", "empty"), help="Check the last-segment lighting pair")
parser.add_argument("--all-proposals", action="store_true", help="Require a nonempty mesh audit with no dropped proposals")
parser.add_argument("--glass-sky", choices=("on","off"), help="Require a reflected sky lighting setting in a glass capture")
parser.add_argument("--glass", type=float, help="Require a traced forward glass pass with the specified transmission")
parser.add_argument("--plaza", action="store_true", help="Check urban geometry and a material emission dump")
parser.add_argument("--room", action="store_true", help="Check a house capture with traced window lighting")
parser.add_argument("--gpu", action="store_true", help="Run headless Vulkan retention tests")
parser.add_argument("--log", type=Path)
parser.add_argument("--surf", action="store_true", help="Require a shoreline foam comparison")
parser.add_argument("--caustics", action="store_true", help="Require a sunlit shallow-water focusing comparison")
parser.add_argument("--water", choices=("visible", "absent"), help="Require a paired water capture")
parser.add_argument("--history", action="store_true", help="Require a paired offscreen-caster test after a camera turn")
parser.add_argument("--offscreen-light", action="store_true", help="Require visible diffuse connections to offscreen sources")
parser.add_argument("--offscreen-fixtures", action="store_true", help="Require only offscreen light proposals after a turn")
parser.add_argument("--unlit-fixtures", action="store_true", help="Daytime plaza with all sampled lamps off")
parser.add_argument("--denoise", action="store_true", help="Require a reprojected, nontrivial sun mask")
parser.add_argument("--wind", action="store_true", help="Require repeated wind motion replay with active RR")
parser.add_argument("--portable", action="store_true", help="Require a paired portable diffuse and glossy filter capture")
parser.add_argument("--rr", action="store_true", help="Require repeated successful HDR Ray Reconstruction")
parser.add_argument("--shades", choices=("entry", "stairs", "off"),
                    help="Check night lamp coverage or an unlit control in the starting house")
for state in ("lit", "unlit"):
    parser.add_argument(f"--{state}-pane", type=int, nargs=4, action="append", default=[],
                        metavar=("LEFT", "TOP", "RIGHT", "BOTTOM"),
                        help=f"Check a {state} window region in the emission dump (repeatable)")
args = parser.parse_args()
if (args.lit_pane or args.unlit_pane) and not (args.log and args.plaza):
    parser.error("window checks require --log and --plaza")
if args.glass_sky and args.glass is None:
    parser.error("--glass-sky requires --glass")
if args.glass is not None and (not args.log or not 0 <= args.glass <= 1):
    parser.error("--glass requires --log and a transmission between 0 and 1")
if args.shades and not args.room:
    parser.error("--shades requires --room")
if args.wind and not args.rr:
    parser.error("--wind requires --rr")
if args.offscreen_light or args.offscreen_fixtures:
    if not (args.log and args.plaza) or args.dark or args.room or args.unlit_fixtures or args.lit_pane or args.unlit_pane:
        parser.error("offscreen lighting checks require --log and --plaza without other fixture checks")
if args.unlit_fixtures and not args.plaza:
    parser.error("--unlit-fixtures requires --plaza")
if args.day_meter and not args.log:
    parser.error("--day-meter needs a capture log")
if args.wet_patch:
    args.wet = True
if args.rain_state:
    if not args.log or (args.rain_state == "dry" and args.wet):
        parser.error("--rain-state needs a capture log and dry excludes --wet")
    args.wet = args.rain_state == "rain"
if args.wet and not args.log:
    parser.error("--wet requires --log")
if args.path_mm is not None and not 1 <= args.path_mm <= 70:
    parser.error("--path-mm must be between 1 and 70")
if args.path_blend or args.path_mm is not None:
    args.path_height = True
if args.path_height and not args.log:
    parser.error("--path-height requires --log")
if args.crest and not args.log:
    parser.error("--crest requires --log")
if args.coat and not args.log:
    parser.error("--coat requires --log")
if args.leaves and not args.log:
    parser.error("--leaves requires --log")
if args.fabric and not args.log:
    parser.error("--fabric requires --log")
if args.skin_ior and not args.log:
    parser.error("--skin-ior requires --log")
if args.eyes and not args.log:
    parser.error("--eyes requires --log")
if args.dermal and not args.log:
    parser.error("--dermal requires --log")
if args.portable and (not args.log or args.rr):
    parser.error("--portable requires --log without --rr")
if (args.denoise or args.rr) and not args.log:
    parser.error("--denoise and --rr require --log")
if args.terminal and not args.log:
    parser.error("--terminal requires --log")
if args.all_proposals and not args.log:
    parser.error("--all-proposals requires --log")
if args.foam_sky and args.water != "visible":
    parser.error("--foam-sky requires --water visible")
if args.surf and args.caustics:
    parser.error("Use separate comparisons for --surf and --caustics")
shore = args.surf or args.caustics
if shore and (args.water != "visible" or args.room or args.plaza or args.dark or args.foam_sky):
    parser.error("Shore tests require a separate --water visible capture")
if args.water and not args.log:
    parser.error("--water requires --log")
if args.dark and not args.log:
    parser.error("--dark requires --log")
if args.plaza and (not args.log or args.room or args.history):
    parser.error("--plaza requires a separate urban capture")
if args.room and (not args.log or args.history):
    parser.error("--room requires --log and is separate from the outdoor --history check")
if args.history and not args.log:
    parser.error("--history requires --log")

root = Path(__file__).resolve().parents[1]
src = (root / "runtime/nvn/vulkan/shaders.c").read_text(encoding="utf-8")
query = (root / "runtime/nvn/vulkan/world_query.h").read_text(encoding="utf-8")
query, water_hit = query.split("#define WORLD_CAPTURED_WATER")
src = src.replace("            WORLD_QUERY", query).replace("            WORLD_CAPTURED_WATER", water_hit)
paint = (root / "runtime/nvn/vulkan/world_paint_glsl.h").read_text(encoding="utf-8")
for part in paint.split("#define PAINT_")[1:]:
    name, body = part.split(" ", 1)
    src = src.replace("            PAINT_" + name, body)
sky = (root / "runtime/nvn/vulkan/world_sky_glsl.h").read_text(encoding="utf-8")
src = src.replace("            WORLD_SKY_GLSL", sky)
cloud = (root / "runtime/nvn/vulkan/world_cloud_glsl.h").read_text(encoding="utf-8")
density, view = cloud.split("#define WORLD_CLOUD_VIEW")
src = src.replace("            WORLD_CLOUD_DENSITY", density).replace("            WORLD_CLOUD_VIEW", view)
brdf = (root / "runtime/nvn/vulkan/world_brdf_glsl.h").read_text(encoding="utf-8")
src = src.replace("            WORLD_BRDF_GLSL", brdf)
normal_source = (root / "runtime/nvn/vulkan/world_normal_glsl.h").read_text(encoding="utf-8")
src = src.replace("            WORLD_NORMAL_GLSL", normal_source)
finish_source = (root / "runtime/nvn/vulkan/world_finish_glsl.h").read_text(encoding="utf-8")
src = src.replace("            WORLD_FINISH_GLSL", finish_source)
display = (root / "runtime/nvn/vulkan/world_display_glsl.h").read_text(encoding="utf-8")
src = src.replace("            WORLD_DISPLAY_GLSL", display)
with tempfile.TemporaryDirectory() as folder:
    for filename in ("tuft.vert", "tuft.frag", "tuft_site.frag"):
        path = Path(folder) / filename
        body = src.split('if (!strcmp(name, "' + filename + '")) {', 1)[1].split("\n    }", 1)[0]
        shader = "".join(ast.literal_eval(s) for s in re.findall(r'"(?:\\.|[^"\\])*"', body.split("return ", 1)[1]))
        path.write_text(shader, encoding="utf-8")
        spv = Path(folder) / (filename + ".spv")
        subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
    for name in ("paint_profile", "paint_pigment", "paint_block", "paint_world", "paint_copy", "world", "world_water", "world_dome", "world_air_sources", "world_beams", "world_beam_view", "world_adapt", "world_night_curve", "world_actor_exposure", "world_actor_tags", "world_actor_accents", "world_actor_palette", "world_gain", "bounce", "world_sun_history", "world_sun_view", "world_rr", "world_rr_hit", "world_rr_copy", "world_filter", "world_finish", "world_apply", "world_apply_lamp", "bounce_view", "world_temporal", "world_surface", "world_weather", "world_meter", "world_dermal", "world_transmission", "world_gloss", "world_fixture", "world_facing", "world_fabric", "world_wet", "world_receiver", "world_rejected", "world_source_hits", "world_material", "world_emission"):
        path = Path(folder) / (name + ".frag")
        if name in ("world_apply", "world_apply_lamp"):
            # Both variants share a body. The lamp program replaces its version line.
            variant = src.split('if (!strcmp(name,"world_apply.frag") ||', 1)[1].split("\n    }", 1)[0]
            body, prefix = variant.split("static const char prefix[]=", 1)
            prefix = prefix.split("static __thread", 1)[0]
        else:
            body = src.split('if (!strcmp(name, "' + path.name + '")) {', 1)[1].split("\n    }", 1)[0]
        shader = "".join(ast.literal_eval(s) for s in re.findall(r'^\s*("(?:\\.|[^"\\])*")', body, re.M))
        if name == "world_apply_lamp":
            shader = "".join(ast.literal_eval(s) for s in re.findall(r'^\s*("(?:\\.|[^"\\])*")', prefix, re.M)) + shader.split("\n", 1)[1]
        path.write_text(shader, encoding="utf-8")
        spv = path.with_suffix(".spv")
        subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
        if name in ("world", "bounce", "world_water", "world_beams", "paint_world"):
            assert b"SPV_KHR_ray_query" in spv.read_bytes()
            assert "rayQueryConfirmIntersectionEXT" in shader
        if name == "world_beams":
            air_bits = shader[shader.index("uint airHalf("):shader.index("// Integrate compact")]
        if name == "world_beam_view":
            air_bits += shader[shader.index("float airSpline("):shader.index("void main(")]
        if name == "world_transmission":
            slab = shader[shader.index("float slabSupport("):shader.index("void main(")]
        if name == "world_dermal":
            dermal = shader[shader.index("float dermalSigma("):shader.index("vec3 unpackN(")]
        if name == "world_facing":
            facing = shader[shader.index("vec3 normalOf("):shader.index("void main(")]
        if name == "world_wet":
            wet_surface = shader[shader.index("vec4 wetSurface("):shader.index("void main(")]
        if name == "world_fabric":
            fabric = shader[shader.index("float fabricRoughness("):shader.index("void main(")]
        if name == "world_night_curve":
            curve = shader[shader.index("float shadowStops("):shader.index("void main(")]
        if name == "world_dome":
            volume = shader[shader.index("float cloudRand("):shader.index("layout(binding=0)")]
            volume += shader[shader.index("float airOpacity("):shader.index("vec3 airHorizon(")]
            volume += shader[shader.index("vec3 cloudSky("):shader.index("void main(")]
        if name == "world_emission":
            downlight = shader[shader.index("bool recessedLight("):shader.index("void main(")]
        if name == "world_material":
            decode = shader[shader.index("vec4 decodeSurface("):shader.index("void main(")]
        if name == "world_apply":
            gather = shader[shader.index("vec2 f=fract(coord);"):shader.index("vec4 gi=sum/")]
        if name == "world_rr_hit":
            guide = shader[shader.index("layout(location=0) out float hit;"):]
        if name == "world_filter":
            spatial = shader[shader.index("void main("):]
        if name == "world_temporal":
            temporal = shader[shader.index("vec3 normalOf("):]
        if name == "world_sun_history":
            shadow = shader[shader.index("vec3 normalOf("):]
        if name == "world_water":
            glow_hit = shader[shader.index("vec2 hitBary;"):shader.index("bool trace(")]
            water = shader[shader.index("const float eta="):shader.index("vec3 positionAt(")]
            water += shader[shader.index("float dielectric("):shader.index("vec3 sky(")]
            water += shader[shader.index("vec2 waveSlope("):shader.index("vec3 waterNormal(")]
            water += shader[shader.index("vec3 reflectedSources("):shader.index("vec3 mirror(")]
        if name == "bounce":
            glossy = shader[shader.index("vec3 fresnel("):shader.index("float random01(inout uint state);")]
            random = shader[shader.index("float random01(inout uint state){"):].split("}", 1)[0] + "}"
            sampled_entry = shader[shader.index("uvec4 sampledEntry("):shader.index("vec3 proposeEmitter(")]
            portals = shader[shader.index("// Balance the diffuse"):shader.index("float glossPdf(")]
            portals += shader[shader.index("vec3 incoming("):shader.index("void main(")]
            reservoir = shader[shader.index("vec3 sampleEmitter("):shader.index("vec3 incoming(")]
            glossy += shader[shader.index("int glossySamples("):shader.index("// Next-event estimation")]
        if name == "world":
            assert "original" not in shader and "binding=2" not in shader

    source = (root / "runtime/nvn/vulkan/ray.c").read_text(encoding="utf-8")
    for name, end in (("history", "static const char color_source"), ("color", "static bool color_init")):
        compute = source.split(f"static const char {name}_source[] =", 1)[1].split(end, 1)[0]
        path = Path(folder) / (name + ".comp")
        spv = path.with_suffix(".spv")
        path.write_text("".join(ast.literal_eval(s) for s in re.findall(r'^\s*("(?:\\.|[^"\\])*")', compute, re.M)), encoding="utf-8")
        subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
        if name == "color" and args.gpu:
            # Exercise the production proposal builder with a tiny emitting
            # patch in the lower-left and foreground over the face center.
            fixture = re.sub(r"layout\(binding=[0-9]\) uniform sampler2D \w+;", "", path.read_text())
            fixture = fixture.replace("textureSize(dep,0)", "ivec2(256)")
            fixture = fixture.replace("texelFetch(dep,pixel,0).r", "(pc.audit==3u?.5:.25)").replace("texelFetch(dep,s,0).r", "(pc.audit==4u||((pc.audit==2u||pc.audit==3u)&&s.x<44)?.25:.5)")
            for loc in ("pixel", "s"):
                fixture = fixture.replace(f"texelFetch(albedo,{loc},0)", "vec4(.8)")
                fixture = fixture.replace(f"texelFetch(normals,{loc},0)", "vec4(.5)")
                fixture = fixture.replace(f"texelFetch(radiance,{loc},0)", f"vec4((pc.audit==6u||pc.audit==9u)?1.:pc.audit<=2u&&{loc}.x<59&&{loc}.y>196?(pc.audit==1u?1.:.5):0.)")
            path.write_text(fixture)
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            subprocess.run([exe, spv, "surface"], check=True)
        if name == "history" and args.gpu:
            exe = Path(folder) / ("history.exe" if os.name == "nt" else "history")
            cc = shlex.split(os.environ.get("CC", "clang"))
            lights = exe.with_name("lights" + exe.suffix)
            subprocess.run(cc + ["-std=c11", "-Wall", "-Wextra", "-Werror", str(root / "tools/test_world_lights.c"),
                                 "-o", str(lights)], check=True)
            subprocess.run([lights], check=True)
            air = exe.with_name("air" + exe.suffix)
            subprocess.run(cc + ["-std=c11", "-Wall", "-Wextra", "-Werror", str(root / "tools/test_world_air.c"),
                                 "-lm", "-o", str(air)], check=True)
            subprocess.run([air], check=True)
            lib = "-lvulkan-1" if os.name == "nt" else "-lvulkan"
            subprocess.run(cc + ["-std=c11", "-Wall", "-Wextra", "-Werror", str(root / "tools/test_ray_history.c"),
                                 lib, "-o", str(exe)], check=True)
            subprocess.run([exe, spv], check=True)
            subprocess.run([exe, spv, "emission"], check=True)
            subprocess.run([exe, spv, "patches"], check=True)
            subprocess.run([exe, spv, "persistent"], check=True)
            subprocess.run([exe, spv, "finish"], check=True)
            # Validate the production depth sampler, then replace just its input
            # with deterministic 2x2 neighborhoods for the buffer-only harness.
            occluded = path.read_text(encoding="utf-8").replace("#version 460", "#version 460\n#define WORLD_OCCLUDED")
            # One tip projects to (0.65, 0.5). Distinguish an isolated
            # 2x2 gather straddling a silhouette from actual exposure.
            depths = (
                (None, False),
                ("vec4(.8)", True),
                ("vec4(.8,.8,0.,.8)", False),
                ("vec4(.3)", False),
                ("vec4(0.)", False),
                ("(uv.x>.6499?vec4(.8,.8,.8,0.):vec4(.8))", True),
                ("(uv.x>.648?vec4(.8,.8,.8,0.):vec4(.8))", False),
                ("(uv.x>.6499?vec4(0.):vec4(.8))", False),
                ("(uv.y>.4999?vec4(.8,.8,.8,0.):vec4(.8))", False),
                ("(abs(uv.y-.41667)<.001?vec4(0.):vec4(.8))", False),
            )
            for depth, hidden in depths:
                fixture = occluded
                if depth:
                    fixture = fixture.replace("layout(binding=0) uniform sampler2D cameraDepth;", "")
                    fixture = fixture.replace("textureGather(cameraDepth,uv)", depth)
                    fixture = fixture.replace("textureSize(cameraDepth,0)", "ivec2(1920,1080)")
                path.write_text(fixture, encoding="utf-8")
                subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
                subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
                if depth:
                    subprocess.run([exe, spv] + (["hidden"] if hidden else []), check=True)
            path = Path(folder) / "distribution.comp"
            body = source.split("static const char distribution_source[] =", 1)[1].split("static bool history_init", 1)[0]
            path.write_text("".join(ast.literal_eval(s) for s in re.findall(r'^\s*("(?:\\.|[^"\\])*")', body, re.M)), encoding="utf-8")
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            for count in (0, 1, 127, 129, 1237, 4096, 5000, 7168, 8000, 14336, 16000, "hdr", "merge", "mergefull", "grid", "fine", "overflow"):
                subprocess.run([exe, spv, f"cdf{count}"], check=True)
            # Run the production reprojection function with deterministic
            # 4x4 receiver neighborhoods. Change one rejection cue per lane.
            path = Path(folder) / "shadow.comp"
            shadow = shadow.replace("void main()", "void resolve()")
            shadow = shadow.replace("gl_FragCoord.xy", "vec2(1.5)")
            shadow = shadow.replace("texelFetch(normals,p,0).rgb", "(lane>=8?(lane==9&&p.x!=1?vec3(0,15,255)/255.:vec3(1)):vec3(128,8,0)/255.)")
            shadow = shadow.replace("texelFetch(visibility,p,0).r", ".25")
            shadow = shadow.replace("texelFetch(visibility,q,0).r", "(lane==4||(lane==9&&q.x==1)?.25:.5)")
            shadow = shadow.replace("texelFetch(dep,p,0).r", "(lane==7?0.:.5)")
            shadow = shadow.replace("texelFetch(dep,q,0).r", ".5")
            shadow = shadow.replace("texelFetch(history,q,0)", "vec4(.5,lane==3?vec2(1.):lane==8?vec2(-1,1):n,lane==2||(lane==6&&q.x>1)?.1:.5)")
            path.write_text("""#version 460
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x=10) in;
layout(buffer_reference,std430) buffer Results {vec4 sums[];};
layout(push_constant) uniform Test {uvec2 outAddr;} outputData;
struct Params {mat4 prev; vec4 dims;};
Params pc;
int lane;
vec4 result;
""" + shadow + """
void main(){
    lane=int(gl_LocalInvocationID.x);
    pc.prev=mat4(1.);
    pc.prev[3].x=lane==5?3.:lane==6?.25:0.;
    pc.dims=vec4(4,4,lane==1?0:1,0);
    resolve();
    Results(outputData.outAddr).sums[lane]=result;
}
""", encoding="utf-8")
            spv = path.with_suffix(".spv")
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            subprocess.run([exe, spv, "shadow"], check=True)
            # Run the production indirect resolve with a dark foreground
            # point adjacent to bright samples on either side of an edge.
            path = Path(folder) / "temporal.comp"
            temporal = temporal.replace("layout(location=0) out vec4 color;", "vec4 color;")
            temporal = temporal.replace("void main()", "void resolve()").replace("gl_FragCoord.xy", "vec2(1.5)")
            spatial = spatial.replace("void main()", "void blur()").replace("gl_FragCoord.xy", "vec2(1.5)")
            path.write_text("""#version 460
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x=23) in;
layout(buffer_reference,std430) buffer Results {vec4 sums[];};
layout(push_constant) uniform Test {uvec2 outAddr;} outputData;
struct Params {mat4 toPrevious; vec4 dims; vec4 prm; vec4 rayX,rayY,rayZ;};
Params pc;
int lane;
#define textureSize(a,b) ivec2(4)
#define texelFetch(a,b,c) read_ ## a(b)
vec4 read_light(ivec2 p){return vec4(vec3(all(equal(p,ivec2(1)))?.25:2.),1.);}
vec4 read_previous(ivec2 p){return vec4(1.,1.,1.,lane>=17?1.:0.);}
vec4 read_finish(ivec2 p){
    return vec4(lane==19?.8:.2,1.,.5,(lane==11||lane>=13)&&any(notEqual(p,ivec2(1)))?.9:.5);
}
vec4 read_oldFinish(ivec2 p){
    return vec4(lane==8||lane==19?.8:.2,lane==9?0.:1.,lane==10?.9:.5,.5);
}
vec4 read_oldSurface(ivec2 p){return vec4(0.,0.,.4,lane==4?.1:.5);}
vec4 read_surface(ivec2 p){
    vec4 m=vec4(0.,0.,.4,.5);
    if(any(notEqual(p,ivec2(1)))){
        if(lane==1||lane==5)m.w=.1;
        if(lane==2)m.xy=vec2(1.);
        if(lane==3)m.z=.95;
    }
    return m;
}
""" + temporal + spatial + """
void main(){
    lane=int(gl_LocalInvocationID.x);
    pc.toPrevious=mat4(1.);
    pc.dims=vec4(4,4,lane==6?0:(lane>=8?2:1),lane==5||lane==7?-.8:.8);
    // Equal-depth, equal-luminance neighbors differ only in metallic tint.
    // Test fixed and adaptive blur with glossy and diffuse weights.
    // A previous bright reflection seen on a flat receiver. A sideways
    // eye shift moves the lobe for polished surfaces. Pure rotation, axial
    // translation, rough reflections and diffuse light retain history.
    pc.rayX=pc.rayY=vec4(0.);
    pc.rayZ=vec4(0.,0.,1.,0.);
    if(lane>=17){
        pc.dims.w=-.8;
        if(lane==18)pc.toPrevious[3].x=.3;
        else if(lane==20)pc.rayZ.w=.3;
        else pc.rayX.w=.3;
        if(lane==21)pc.dims.z=1.;
        if(lane==22)pc.rayX.w=.001;
    }
    pc.prm=vec4(lane>=15?-1.:1.,float(lane&1),0.,0.);
    if(lane>=13&&lane<17)blur();else resolve();
    Results(outputData.outAddr).sums[lane]=color;
}
""", encoding="utf-8")
            spv = path.with_suffix(".spv")
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            subprocess.run([exe, spv, "temporal"], check=True)
            path = Path(folder) / "guide.comp"
            guide = guide.replace("layout(location=0) out float hit;", "float hit;")
            guide = guide.replace("void main()", "void resolve()").replace("gl_FragCoord.xy", "point")
            path.write_text("""#version 460
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x=8) in;
layout(buffer_reference,std430) buffer Results {vec4 sums[];};
layout(push_constant) uniform Test {uvec2 outAddr;} outputData;
int lane;
vec2 point;
#define textureSize(a,b) size_ ## a()
#define texelFetch(a,b,c) read_ ## a(b)
ivec2 size_dep(){return ivec2(lane==6?3:lane==7?5:6);}
ivec2 size_guide(){return ivec2(3);}
vec4 read_dep(ivec2 p){return vec4(lane==5?0.:.5);}
vec4 read_normals(ivec2 p){return vec4(1.);}
vec4 read_albedo(ivec2 p){
    if(all(equal(p,ivec2(1)))){
        if(lane==2)return vec4(.2,.3,.4,.9);
        if(lane==3)return vec4(.98,.02,.02,.12);
    }
    return vec4(.2,.3,.4,.12);
}
vec4 read_guide(ivec2 q){
    if(lane==4)return vec4(0.,0.,.5,.5);
    if(lane==0)return vec4(-1.,1.,.5,.5);
    if(lane==1&&all(equal(q,ivec2(0))))return vec4(1.,1.,.5,.2);
    return vec4(1.,1.,.5,.5);
}
vec4 read_glossy(ivec2 q){return vec4(float(1+q.x+3*q.y));}
""" + guide + """
void main(){
    lane=int(gl_LocalInvocationID.x);
    point=vec2(lane==7?4.5:2.5);
    resolve();
    Results(outputData.outAddr).sums[lane]=vec4(hit);
}
""", encoding="utf-8")
            spv = path.with_suffix(".spv")
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            subprocess.run([exe, spv, "guide"], check=True)
            # Four coplanar samples. Only the first is bright. Change
            # one material cue at its original full-resolution position.
            path = Path(folder) / "gather.comp"
            path.write_text("""#version 460
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x=8) in;
layout(buffer_reference,std430) buffer Results {vec4 sums[];};
layout(push_constant) uniform Test {uvec2 outAddr;} outputData;
struct Params {vec4 opts; vec4 eye;};
Params pc;
int lane;
#define texelFetch(a,b,c) read_ ## a(b)
vec3 normalOf(vec2 e){return vec3(0,0,1);}
vec4 read_surface(ivec2 q){return vec4(0.,0.,.5,.5);}
vec4 read_light(ivec2 q){return vec4(1.);}
vec4 read_visibility(ivec2 q){return vec4(all(equal(q,ivec2(0)))?5.:1.);}
vec4 read_albedo(ivec2 p){
    bool first=all(equal(p,ivec2(1)));
    if(first&&lane==3)return vec4(.9,.1,.1,.5);
    float r=first&&(lane==1||lane==4)?.9:.5;
    return vec4(.25,.25,.25,r);
}
vec4 read_lightingOrMaterial(ivec2 p){
    float m=lane==3||((lane==2||lane==5)&&all(equal(p,ivec2(1))))?1.:0.;
    return vec4(0.,m,0.,lane==7&&all(equal(p,ivec2(1)))?1.:0.);
}
void main(){
    lane=int(gl_LocalInvocationID.x);
    pc.opts=vec4(0.,lane==5||lane==7?-1.:0.,lane==4?4.:0.,1.);
    pc.eye=vec4(2.);
    ivec2 full=ivec2(4),p=ivec2(2),hi=ivec2(1);
    vec2 coord=lane==6?vec2(0.):vec2(.5);
    bool nativeSize=lane==6;
    vec3 N=vec3(0,0,1);
    float z=.5,luma=.5;
""" + gather + """
    Results(outputData.outAddr).sums[lane]=vec4(reflected/max(.035,glossWeight),weight);
}
""", encoding="utf-8")
            spv = path.with_suffix(".spv")
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            subprocess.run([exe, spv, "gather"], check=True)
            capture = (root / "runtime/nvn/vulkan/ray_capture.c").read_text(encoding="utf-8")
            layer = capture[capture.index('"vec4 glassLayer('):capture.index('"vec4 glassMirror(')]
            glass_layer = "".join(ast.literal_eval(line.strip()) for line in layer.splitlines() if line.strip())
            path = Path(folder) / "gloss.comp"
            spv = path.with_suffix(".spv")
            path.write_text("""#version 460
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x=128) in;
layout(buffer_reference,std430) buffer Results {vec4 sums[];};
layout(push_constant) uniform Test {uvec2 outAddr;} pc;
vec3 airLight(vec3 d,vec3 l){return vec3(0);}
float random01(inout uint state);
""" + glossy + facing + slab + dermal + fabric + wet_surface + decode + downlight + volume + air_bits + curve + glass_layer + """
// Exercise the live mirror code with one unit source, no falloff
// clamp, range 2, radius 0.25, behind a tree node containing the eye.
const int weather=0,emitters=1,WORLD_LIGHT_COUNT=2;
vec4 sampleLight(int bindingIndex,ivec2 p,int lod){
    if(bindingIndex==weather)return vec4(0.,0.,.25,0.);
    if(p.y==0)return p.x==0?vec4(-2.):vec4(2.);
    return p.x==0?vec4(0.,0.,1.,2.):vec4(1.,.5,.25,0.);
}
#define texelFetch sampleLight
""" + water + random + """
layout(buffer_reference,std430) buffer Mesh {uvec4 v[];};
""" + glow_hit + sampled_entry + """
bool overflowMask(){
    Mesh m=Mesh(pc.outAddr);
    if(uintBitsToFloat(sampledEntry(m,1032u,0u).z)!=1024. ||
       sampledEntry(m,1032u,1u).z!=0u ||
       uintBitsToFloat(sampledEntry(m,1032u,2u).z)!=1./8192.)return false;
    hitBary=vec2(.01);
    if(hitGlow(m,1024u,pc.outAddr)!=0x123456u || hitGlow(m,1027u,pc.outAddr)!=0u)return false;
    hitBary=vec2(.05); // folded cell 255
    if(hitGlow(m,1024u,pc.outAddr)!=0x123456u)return false;
    hitBary=vec2(.1,.01); // cell 1 is dark
    return hitGlow(m,1024u,pc.outAddr)==0u;
}
#define Mesh int
int candidate;
vec3 proposeEmitter(int m,int l,uint c,float s,vec3 p,vec3 n,vec3 v,vec3 f,float w,inout uint rng,out vec4 ray){
    float x=float[4](0.,1.,2.,5.)[candidate++];
    ray=vec4(0.,0.,1.,x);
    return vec3(x);
}
void trace(vec3 p,vec3 d,float t,bool anyHit,out uint id,out float dist,out float visible){
    id=0;dist=t;visible=t<5.?1.:0.;
}
""" + reservoir + """
#undef texelFetch
#define texelFetch(binding,p,lod) opening(p)
#define cloudSky(p,d,l,c,a,w,n) vec3(1.)
#define sunlit(p,d) 1.
int arrangement;
vec4 opening(ivec2 p){
    // Identical projections from a duplicate draw or a larger, farther pane.
    float scale=p.y==1&&arrangement==1?2.:1.;
    float offset=p.y==1&&arrangement==2?10.:0.;
    return p.x==0?vec4(offset,.5*scale,2.*scale,2.):vec4(scale,scale,0.,4.*scale*scale);
}
""" + portals + """
#undef sunlit
#undef cloudSky
#undef texelFetch
#define texelFetch sampleLight
float paneError(uint k){
    vec3 n=vec3(0,0,1),p=vec3(0),uv=vec3((float(k)+.5)/128.,.65,.25);
    vec3 d=normalize(vec3(2.*uv.x-1.,.8,2.));
    float density=d.z/3.14159265;
    float pdf=1./(d.z*d.z*d.z);
    float error=0.;
    for(int i=0;i<3;i++){
        arrangement=i;
        float proposal=i==2?pdf*.5:pdf;
        float balance=portalMIS(p,d,density,2);
        float diffuse=incoming(p,n,n,2,uv,n,vec3(.04),0.).x;
        // The two power-heuristic weights must sum to one.
        error=max(error,abs(diffuse*proposal/density+balance-1.));
        if(i==2)continue;
        float gloss=incoming(p,n,n,1,uv,n,vec3(.04),.5).x;
        error=max(error,abs(incoming(p,n,n,2,uv,n,vec3(.04),.5).x-gloss));
        error=max(error,abs(incoming(p,n,n,2,uv+vec3(0,0,.5),n,vec3(.04),.5).x-gloss));
    }
    return error;
}
void main(){
    uint k=gl_LocalInvocationID.x;
    vec3 sum=vec3(0);
    float disk=0.,lambert=0.,error=0.;
    float estimate=0.;
    uint seed=k;
    // At a fixed primary sample the old continuation rotated by the
    // same 0.43 turns on every bounce. Its phase coherence was one.
    vec4 moments=vec4(0);
    for(uint i=0u;i<512u;i++){
        uint key=(i*128u+k)*65537u;
        uint state=key^0x64fc29e1u;
        vec2 a=diffuseStep(state);
        vec2 b=diffuseStep(state);
        float delta=6.283185*(a.x-b.x);
        moments+=vec4(cos(delta),sin(delta),radialShift(key),a.y*b.y);
    }
    Results(pc.outAddr).sums[k+384u]=moments/512.;
    for(int trial=0;trial<1024;trial++){
        candidate=0;
        estimate+=sampleEmitter(0,0,4u,1.,vec3(0),vec3(0),vec3(0),vec3(0),0.,seed,4).x;
    }
    // Each stratum spans an equal probability interval. A small
    // high-radiance triangle owns just 1/8 of the total power.
    float splitError=0.;
    float integral=0.;
    for(int bands=1;bands<=16;bands++){
        float bins=0.;
        for(int j=0;j<bands;j++){
            vec2 band=vec2(float(j),1./float(bands));
            float x=emitterPick(band,(float(k)+.5)/128.,8.);
            float u=x*float(bands)/8.;
            splitError=max(splitError,max(0.,max(float(j)-u,u-float(j+1))));
            bins+=x<1.?8.:0.;
        }
        splitError=max(splitError,abs(emitterPick(vec2(0,1),.375,8.)-3.));
        integral+=bins/float(bands);
    }
    Results(pc.outAddr).sums[k+256u]=vec4(estimate/1024.,splitError,integral/16.,paneError(k));
    const float pi=3.14159265;
    uvec4 source=uvec4(0u,floatBitsToUint(pi),floatBitsToUint(1.),0u);
    for(int i=0;i<256;i++){
        // Unit radiance disk at unit distance. The power heuristic should
        // integrate to sin^2(pi/4) across the two overlapping proposals.
        float u=(float(k*256u+uint(i))+.5)/32768.;
        float t,scale;
        float radius=.9;
        vec3 axis=vec3(0,0,1);
        vec3 L=sphereSample(axis,1.,radius,vec2(u,fract(219.33*u)),t,scale);
        lambert+=L.z*scale;
        error=max(error,max(abs(length(L)-1.),abs(length(t*L-axis)-radius)));
        float c=inversesqrt(1.+u);
        disk+=c/pi*emitterWeight(lightPdf(source,1.,1.+u,c),c/pi);
        if(u<.5){
            float cosTheta=sqrt(1.-u);
            disk+=hitWeight(lightPdf(source,1.,1./(1.-u),cosTheta),cosTheta/pi);
        }
        vec2 xi=vec2((float(k)+.5)/128.,(float(i)+.5)/256.);
        for(int j=0;j<3;j++){
            float z=j==1?.25:1.;
            vec3 V=vec3(sqrt(1.-z*z),0.,z);
            vec3 weight;
            vec3 D=glossyDirection(mat3(1),V,j==2?.002025:1.,vec3(1),xi,weight);
            if(D.z>0.)sum[j]+=weight.x;
        }
    }
    Results(pc.outAddr).sums[k]=vec4(sum/256.,disk/256.);
    vec3 p=vec3(0),d=vec3(0,0,1);
    vec3 energy=reflectedSources(p,d,2.)*(pi*.25*.25);
    float residual=length(energy-vec3(.5,.25,.125));
    // Integrate the compensation exactly over survival probabilities
    // 0, 1/4, 1/2, 3/4 and 1, including a very faint path.
    for(int j=0;j<=5;j++){
        float peak=j==5?.00001:float(j)*.005;
        float gain=0.;
        for(int i=0;i<16;i++)
            gain+=continuationWeight(peak,.02,(float(i)+.5)/16.)/16.;
        residual+=abs(gain-(j==0?0.:1.));
    }
    // With no scattering source, a view toward the sun must see the
    // shadow transmittance for the same ray and integration step count.
    vec3 up=vec3(0,1,0), at=vec3(float(k)*61.,100.,512.);
    vec2 weatherTest=vec2(.8,13.);
    vec3 parcel=vec3(at.x,cloudBase+cloudDepth*(float(k)+.5)/128.,at.z);
    float massAtPoint=cloudDensity(parcel,weatherTest);
    // Compare the same parcel eight seconds later in the advected field.
    float carried=cloudDensity(parcel-vec3(48,0,16),weatherTest+vec2(0,8));
    if(!(massAtPoint>=0.&&massAtPoint<=1.) || abs(massAtPoint-carried)>.0001 ||
       cloudDensity(vec3(at.x,cloudBase+.01,at.z),weatherTest)>.00001 ||
       cloudDensity(vec3(at.x,cloudBase+cloudDepth-.01,at.z),weatherTest)>.00001)residual+=1.;
    for(int band=0;band<=4;band++){
        float span=float(band)*16.;
        float filtered=cloudMass(parcel,weatherTest,span);
        if(!(filtered>=0.&&filtered<=1.) || (band==0 && filtered!=massAtPoint) ||
           cloudMass(parcel,vec2(.4,13.),span)>filtered ||
           abs(filtered-cloudMass(parcel-vec3(48,0,16),weatherTest+vec2(0,8),span))>.0001)residual+=1.;
    }
    float slope=float(k)/64.-1.;
    float splitAt=1.+float(k);
    float segmentA=airOpacity(.75,0.,slope,splitAt,0.);
    float segmentB=airOpacity(.75,slope*splitAt,slope,180.-splitAt,splitAt);
    float entire=airOpacity(.75,0.,slope,180.,0.);
    if(abs(entire-(segmentA+(1.-segmentA)*segmentB))>.00001 ||
       airOpacity(.75,0.,slope,18.,0.)!=0. || airOpacity(0.,0.,slope,400.,0.)!=0. ||
       !(entire>0. && entire<1.))residual+=1.;
    float trans=cloudShadow(at,up,weatherTest);
    vec3 seen=cloudSky(at,up,up,vec3(0),vec3(1),weatherTest,6);
    if(!(trans>0. && trans<=1.) || abs(seen.r-trans)>.004 ||
       cloudShadow(at,up,vec2(0))!=1. ||
       cloudShadow(at,up,vec2(.4,13.))<trans ||
       cloudSky(at,up,up,vec3(1),vec3(.5),vec2(0),6).r!=.5) residual+=1.;
    if(glossySamples(1,512,.1,0.)!=2 || glossySamples(1,512,.4,.9)!=2 ||
       glossySamples(1,512,.4,0.)!=1 || glossySamples(1,512,.8,1.)!=1 ||
       glossySamples(1,256,.1,1.)!=1 || glossySamples(0,512,.1,1.)!=0 ||
       glossySamples(4,512,.1,1.)!=4) residual+=1.;
    if(!overflowMask())residual+=1.;
    float level=.0001*exp2(float(k)*.125);
    float stops=shadowStops(level,.012,2.);
    float higher=level*1.01;
    if(!(stops>=0.&&stops<=2.&&shadowStops(level,.012,0.)==0.&&
         level*exp2(stops)<higher*exp2(shadowStops(higher,.012,2.))))residual+=1.;
    // Exercise every bit after the mask attachment's float round trip.
    for(uint h=0u;h<2u;h++){
        uint bits=airHalf(uvec4(vec4(65535.)),h);
        for(uint b=0u;b<32u;b++){
            if(bits==0u || airTake(bits,k%224u,h)!=64u*(k%224u)+32u*h+b)residual+=1.;
        }
        if(bits!=0u)residual+=1.;
    }
    // A clear path must integrate to the same value for every jitter.
    for(int segment=0;segment<3;segment++){
        float limit=segment==0?1.1:(segment==1?160.:1400.);
        float rate=.00125+float(k%128u)/128000.;
        float trans=1.,total=0.,previous=0.;
        for(int j=0;j<(segment==2?14:8);j++){
            vec2 tap=airStep(j,float(k%128u)/128.,min(limit,160.),limit,rate,trans);
            if(!(tap.x>=previous-.001 && tap.x<=limit+.001 && tap.y>=0.))residual+=1.;
            previous=tap.x;
            total+=tap.y;
        }
        if(!(abs(total*rate-(1.-exp(-limit*rate)))<.00001))residual+=1.;
    }
    // Upsampling should reproduce linear ramps without a grid and
    // reject a 25% depth jump even if no other sample is available.
    vec2 phaseUV=vec2(float(k)/127.,float((k*17u)%128u)/127.)-.5;
    vec3 moment=vec3(0.);
    for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
        vec2 d=vec2(x,y)-phaseUV;
        moment+=vec3(d,1.)*airWeight(d,20.,20.);
    }
    if(!(length(moment-vec3(0,0,1))<.00001) ||
       airWeight(vec2(0),25.,20.)!=0. || airWeight(vec2(0),20.,25.)!=0. ||
       airWeight(vec2(0),1400.,1.)!=0.)residual+=1.;
    vec2 chord=airInterval(8.,0.,20.,1.);
    vec2 clipped=airInterval(8.,0.,7.,1.);
    vec2 behind=airInterval(-1.,0.,7.,1.);
    vec2 blocked=airInterval(8.,0.,3.,1.);
    if(length(chord-vec2(-atan(4.),atan(4.)))>.0001 ||
       length(clipped-vec2(-atan(4.),-atan(1.)))>.0001 ||
       length(behind-vec2(atan(1.),atan(4.)))>.0001 ||
       blocked.x!=blocked.y)residual+=1.;
    vec4 pane=vec4(.15,.24,.68,25./255.);
    vec3 clearFinish=vec3(1.,0.,64./255.);
    if(!windowPane(0u,pane,clearFinish) || windowPane(21u,pane,clearFinish) ||
       windowPane(0u,pane,vec3(1.,.8,.25)) ||
       windowPane(0u,vec4(.5),clearFinish)) residual+=1.;
    vec4 reflector=vec4(.64,.56,.34,.58);
    vec3 warm=vec3(6.,5.,3.);
    vec3 amberLamp=vec3(2.5,1.10,.36);
    if(!hallBulb(.266,.647,amberLamp)||!hallBulb(.604,0.,vec3(2.5))||
       hallBulb(.266,0.,amberLamp)||hallBulb(.604,.647,vec3(2.5))||
       hallBulb(.604,0.,amberLamp)||hallBulb(.266,.647,vec3(.1))||
       hallBulb(.431,0.,vec3(2.5)))residual+=1.;
    if(!recessedLight(reflector,.72,warm) ||
       recessedLight(reflector,.72,vec3(0)) ||
       recessedLight(reflector,.72,warm.bgr) ||
       recessedLight(vec4(.1,.2,.45,.125),.55,warm) ||
       recessedLight(vec4(.8,.1,.2,.1),0.,warm)) residual+=1.;
    float key=-(16.*64.+2048.*11.*64.+1.);
    vec4 panel=vec4(.8,.1,.2,.314);
    residual+=abs(fixtureGain(key,reflector,.72,warm)-256.)/256.;
    residual+=abs(fixtureGain(key,panel,.2,vec3(1.,0.,0.))-8.)/8.;
    residual+=abs(fixtureGain(key,panel,.2,vec3(0.,0.,1.))-8.)/8.;
    residual+=abs(fixtureGain(key,panel,.2,vec3(1.))-1.);
    residual+=abs(fixtureGain(key,vec4(.1),0.,warm)-1.);
    residual+=abs(fixtureGain(0.,panel,.2,warm)-1.);
    // Apply the actual source-over factors. No extra light from the
    // transmission control and no second attenuation of reflected light.
    float coatF=mix(.04,1.,float(k%8u)/7.);
    float coverage=float(k/8u)/15.;
    for(int t=0;t<=4;t++){
        float passThrough=float(t)*.25;
        vec4 layer=glassLayer(vec3(2.,0.,1.),coatF,coverage,passThrough);
        vec3 finalRGB=layer.rgb*layer.a+vec3(0.,1.,1.)*(1.-layer.a);
        residual+=abs(finalRGB.r-2.*coverage*coatF);
        residual+=abs(finalRGB.g-(1.-coverage+coverage*(1.-coatF)*passThrough));
        if(finalRGB.b>1.00001||layer.a>coverage||layer.a<0.)residual+=1.;
    }
    vec3 entry=vec3(0.,0.,-1.), keyDir=vec3(0.,0.,1.);
    vec3 tangentExit=normalize(vec3(1.,0.,.01));
    residual+=abs(slabSupport(entry,-entry,keyDir)-1.);
    residual+=abs(slabSupport(entry,entry,keyDir)-1.);
    vec3 sideEntry=normalize(vec3(1.,0.,-.01));
    residual+=slabSupport(sideEntry,tangentExit,keyDir);
    residual+=slabSupport(sideEntry,-tangentExit,keyDir);
    residual+=abs(slabSupport(sideEntry,-sideEntry,keyDir)-1.);
    // Normal packing, reflected view component and preserved tangent.
    for(int t=0;t<32;t++){
        vec3 faceV=normalize(vec3(cos(float(t)),sin(float(t)),float(t%5)-2.));
        float angle=6.2831853*float(k)/128.;
        vec3 faceN=normalize(vec3(cos(angle),sin(angle),float(t%7)-3.));
        if(t==0)faceN=vec3(0,0,-1);
        vec3 packedN=actorPack(faceN);
        vec3 rawN=actorUnpack(packedN);
        vec3 corrected=actorFacing(packedN,faceV);
        vec3 checkN=actorUnpack(corrected);
        if(distance(rawN,faceN)>.0012 || dot(checkN,faceV)<0.)residual+=1.;
        if(dot(rawN,faceV)>=0. && any(notEqual(corrected,packedN)))residual+=1.;
        if(distance(checkN,rawN-2.*min(0.,dot(rawN,faceV))*faceV)>.0035)residual+=1.;
        if(actorFacingTag(uint(t))!=(t==4||t==21||t==22||t==31))residual+=1.;
    }
    float cosine=float(k)/128.;
    float ramp=actorRamp(cosine);
    if(actorRamp(0.)!=0. || ramp<0. || ramp>1. || ramp>actorRamp(cosine+1./128.) ||
       abs(ramp-cosine)>.17 || abs(ramp+actorRamp(1.-cosine)-1.)>1e-5)residual+=1.;
    float centerFlux=skinFlux(cosine,cosine,1.,.72);
    residual+=abs(centerFlux-mix(cosine,ramp,.72));
    residual+=abs(centerFlux-(skinFlux(cosine,cosine,1.,0.)+skinFlux(cosine,cosine,0.,.72)));
    if(centerFlux<0. || skinFlux(0.,cosine,1.,1.)!=0.)residual+=1.;
    // Reciprocity, nonnegative BRDF, smooth lacquer and white furnace.
    vec3 coatN=vec3(0.,0.,1.);
    float coatCos=(float(k)+.5)/128.;
    vec3 coatV=vec3(sqrt(1.-coatCos*coatCos),0.,coatCos);
    for(int q=0;q<32;q++){
        float zc=(float(q)+.5)/32.;
        vec3 coatL=vec3(sqrt(1.-zc*zc),0.,zc);
        float change=coatDelta(coatN,coatV,coatL,1.);
        if(change<0. || change>.641)residual+=1.;
        residual+=abs(change-coatDelta(coatN,coatL,coatV,1.));
        residual+=abs(change+coatDelta(coatN,coatV,coatL*vec3(-1,-1,1),1.));
        residual+=abs(coatDelta(coatN,coatV,coatL,.4));
    }
    vec3 mass=vec3(0.);
    int height=int(k%5u)==0?720:int(k%5u)==1?1080:int(k%5u)==2?1440:int(k%5u)==3?2160:4320;
    float sigma=dermalSigma(height);
    int radius=dermalRadius(sigma);
    float norm=dermalNorm(sigma,radius);
    if(radius<2||radius>6||(height==2160&&radius!=5))residual+=1.;
    for(int i=-radius;i<=radius;i++)for(int j=-radius;j<=radius;j++){
        ivec2 d=ivec2(i,j);
        mass+=dermalWeight(d,0.,1.,sigma,norm);
        vec3 w=dermalWeight(d,float(k)*1.e-6,1.,sigma,norm);
        residual+=length(w-dermalWeight(-d,float(k)*1.e-6,1.,sigma,norm));
        if(w.r<w.g || w.g<w.b || w.b<0.)residual+=1.;
        residual+=length(dermalWeight(d,0.,.1,sigma,norm));
    }
    residual+=length(mass-vec3(1.));
    float skinLevel=float(k)/127.;
    for(uint tag=0u;tag<32u;tag++){
        float f0=skinSpecular(tag,skinLevel,1.4);
        residual+=abs(f0-(tag==21u?skinLevel*25./36.:skinLevel));
        residual+=abs(skinSpecular(tag,skinLevel,0.)-skinLevel);
        residual+=abs(skinSpecular(tag,skinLevel,1.5)-skinLevel);
    }
    float rCloth=float(k)/127.;
    vec4 dryTile=vec4(.9,.6,.3,rCloth);
    vec4 wetTile=wetSurface(dryTile,1.,1.);
    residual+=length(wetSurface(dryTile,1.,0.)-dryTile);
    residual+=length(wetSurface(dryTile,0.,1.)-dryTile);
    residual+=length(wetSurface(dryTile,1.,.5)-mix(dryTile,wetTile,.5));
    if(rCloth<=.24)residual+=length(wetTile-dryTile);
    if(any(greaterThan(wetTile,dryTile)) || any(lessThan(wetTile,vec4(0.))))residual+=1.;
    if(rCloth>.4 && wetTile.a>=rCloth)residual+=1.;
    for(uint tag=0u;tag<32u;tag++){
        if(tag!=4u)residual+=abs(fabricRoughness(tag,rCloth,0.)-rCloth);
    }
    residual+=abs(fabricRoughness(4u,rCloth,.18)-rCloth);
    for(uint tag=0u;tag<32u;tag++){
        float eye=eyeRoughness(tag,rCloth,0.);
        if(tag!=5u||rCloth<=.14||rCloth>=.5)residual+=abs(eye-rCloth);
        if(eye>rCloth||eye<min(rCloth,.14))residual+=1.;
        residual+=abs(eyeRoughness(tag,rCloth,.12)-rCloth);
    }
    if(eyeRoughness(5u,.25,0.)>=.19)residual+=1.;
    float hall=hallFinish(32u,rCloth,0.,.46);
    if(hall<rCloth||hall>hallFinish(32u,min(1.,rCloth+1./255.),0.,.46)||
       hallFinish(32u,rCloth,.05,.46)!=rCloth||hallFinish(32u,rCloth,0.,0.)!=rCloth||
       hallFinish(4u,rCloth,0.,.46)!=rCloth||hallFinish(32u,.42,0.,.46)<.5)residual+=1.;
    float widened=fabricRoughness(4u,rCloth,0.);
    if(widened<rCloth || widened>1. || fabricRoughness(4u,.35,0.)<.49)residual+=1.;
    if(widened>fabricRoughness(4u,min(1.,rCloth+1./255.),0.))residual+=1.;
    if(rCloth<=.16||rCloth>=.7)residual+=abs(widened-rCloth);
    vec4 frosted=vec4(.2,.3,.6,1.);
    residual+=abs(paneMask(frosted,0.,1.,warm)-1.);
    residual+=abs(paneMask(frosted,.5,1.,warm)-1.);
    residual+=abs(paneMask(vec4(.3,.2,.1,.1),0.,1.,warm)-1.);
    residual+=abs(paneMask(vec4(.1,.2,.4,.125),.55,1.,warm)-1.);
    residual+=abs(paneMask(pane,0.,1.,vec3(6.,5.,1.2))-1.);
    residual+=paneMask(pane,0.,1.,vec3(6.,5.,0.));
    residual+=paneMask(panel,.2,1.,warm)+paneMask(frosted,.8,1.,warm);
    residual+=paneMask(frosted,0.,1.,warm.bgr)+paneMask(frosted,0.,1.,vec3(0));
    residual+=paneMask(frosted,0.,.5,warm);
    float yPane=exp2(float(k)/8.-8.);
    float exposed=yPane*paneScale(yPane,.04,1.,1.);
    if(exposed>yPane||exposed<.95*yPane*paneScale(.95*yPane,.04,1.,1.)||
       paneScale(yPane,0.,1.,1.)!=1.||paneScale(yPane,.04,.5,0.)!=.5)residual+=1.;
    // 7 RGB rules plus an independent +5 EV metallic display gain.
    vec3 cfg=vec3(7.+(1.+13.*64.)/2048.,256.,key);
    vec4 printInk=vec4(.17,.05,.03,.314);
    residual+=abs(exteriorGain(cfg,printInk,1.,warm)-32.)/32.;
    residual+=abs(exteriorGain(cfg,printInk,1.,warm.bgr)-32.)/32.;
    residual+=abs(exteriorGain(cfg,vec4(.94,.88,.84,.35),.78,warm)-32.)/32.;
    residual+=abs(exteriorGain(cfg,vec4(.26,.25,.22,.21),.94,warm)-256.)/256.;
    residual+=abs(exteriorGain(cfg,panel,.2,vec3(1.,0.,0.))-8.)/8.;
    residual+=abs(exteriorGain(cfg,reflector,.72,warm)-256.)/256.;
    cfg.x=7.;
    residual+=abs(exteriorGain(cfg,printInk,1.,warm)-256.)/256.;
    residual+=abs(exteriorGain(cfg,printInk,1.,warm.bgr)-1.);
    // Two stencil values per lane cover all 256 tags, including flag bits.
    for(uint tag=uint(k);tag<256u;tag+=128u){
        vec4 packedValue=vec4(.7,.9,.3,.2);
        uint low=tag%64u;
        vec4 expected=packedValue;
        if(low>=16u && low<32u) expected.g=0.;
        residual+=length(decodeSurface(tag,packedValue)-expected);
    }
    residual+=length(reflectedSources(p,d,.74));
    residual+=length(reflectedSources(p,-d,2.));
    residual+=length(reflectedSources(p,d.yzx,2.));
    residual+=length(reflectedSources(vec3(0,0,-3),d,10.));
    vec2 sampleXZ=vec2(float(k)*.073,1.34);
    mat2 bend,unusedBend;
    vec2 axisX=vec2(.1,0.),axisZ=axisX.yx;
    waveSlope(sampleXZ,axisX,axisZ,1.,bend);
    for(int axis=0;axis<2;axis++){
        vec2 stepXZ=(axis==0?axisX:axisZ)*.01;
        vec2 dp=waveSlope(sampleXZ+stepXZ,axisX,axisZ,1.,unusedBend);
        vec2 dm=waveSlope(sampleXZ-stepXZ,axisX,axisZ,1.,unusedBend);
        if(distance((dp-dm)*500.,bend[axis])>.007) residual+=1.;
    }
    float focus=waveFocus(sampleXZ,up,2.,.02,1.);
    if(!(focus>=.58 && focus<=2.06) || waveFocus(sampleXZ,up,0.,0.,1.)!=1. ||
       waveFocus(sampleXZ,up,8.,0.,1.)!=1. || waveFocus(sampleXZ,up,1.,.35,1.)!=1. ||
       waveFocus(sampleXZ,vec3(1,0,0),2.,.02,1.)!=1.)residual+=1.;
    float edge=dielectric(float(k)/127.);
    float reflectionError=abs(dielectric(0.)-1.)+abs(dielectric(1.)-.02037319);
    Results(pc.outAddr).sums[k+128u]=vec4(lambert/256.,error,residual,reflectionError+abs(edge-clamp(edge,0.,1.)));
}
""", encoding="utf-8")
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            subprocess.run([exe, spv, "gloss"], check=True)
            capture = (root / "runtime/nvn/vulkan/ray_capture.c").read_text(encoding="utf-8")
            body = capture.split("char *world_geometry(", 1)[1]
            lines = "".join(ast.literal_eval(s) for s in re.findall(r'^\s*("(?:\\.|[^"\\])*")', body, re.M))
            claim = lines[lines.index("layout(buffer_reference"):lines.index("layout(location=15)")]
            path = Path(folder) / "publish.comp"
            path.write_text("""#version 460
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x=128) in;
layout(push_constant) uniform Test {uvec2 mesh,indexTable;} pc;
""" + claim + """
void main(){
    Index table=Index(pc.indexTable);
    uint j=gl_LocalInvocationID.x;
    if(j==0u){
        bool updated=publishTriangle(table,127u,128u,7u);
        bool reused=publishTriangle(table,127u,256u,8u);
        table.entry[128].x=(updated&&reused)?1u:0u;
    }
    memoryBarrierBuffer();
    barrier();
    if(j>0u&&j<=32u)publishTriangle(table,127u,128u*j+64u,j);
}
""", encoding="utf-8")
            subprocess.run(["glslc", "--target-env=vulkan1.2", path, "-o", spv], check=True)
            subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)
            for scenario in ("collision", "saturated"):
                subprocess.run([exe, spv, scenario], check=True)

if args.log:
    log = args.log.read_text(encoding="utf-8", errors="replace")
    for marker in ("validation enabled (stop on error)", "validation run: ending", "[world] live BVH ready",
                   "[sun] active frame", "[world] diffuse paths", "[world] native cascade resolve bypassed",
                   "[world] local light visibility active"):
        if marker not in log:
            raise SystemExit("Missing " + marker)
    if re.search(r"VUID-|validation error|device lost|scene build failed|shader compilation failed|\[world\].* OVERFLOW", log, re.I):
        raise SystemExit("Validation failure or scene overflow")
    if args.glass is not None:
        assert "[world] glass rays enabled" in log
        passes = re.findall(r"\[world\] traced forward glass (\d+)x(\d+) transmission ([\d.]+)", log)
        assert passes and any(abs(float(t) - args.glass) <= .00051 for w, h, t in passes), passes
        if args.glass_sky:
            mode = int(args.glass_sky == "on")
            pairs = re.findall(r"\[world\] traced forward glass \d+x\d+ transmission ([\d.]+) sky ([01])", log)
            assert any(abs(float(t) - args.glass) <= .00051 and int(sky) == mode for t,sky in pairs), pairs
        print("Forward glass transmission", args.glass)
    counts = re.findall(r"\[world\] frame \d+ triangles (\d+)/(\d+) terrain (\d+) foliage (\d+) other (\d+) cascade (\d+)", log)
    outdoor = 0
    for row in counts:
        total, capacity, *parts = map(int, row)
        assert total == sum(parts) and total <= capacity
        if min(parts) > 0:
            outdoor += 1
    if args.room:
        assert "[world] isolated sun transport frame" in log
        apertures = re.findall(r"\[world\] sampling (\d+) apertures", log)
        assert apertures and all(0 < int(n) <= 16 for n in apertures)
        assert sum(int(row[4]) > 0 and int(row[5]) > 0 for row in counts) >= 2
    elif args.plaza:
        assert sum(min(map(int, row[3:])) > 0 for row in counts) >= 2
        # Older builds log the active pass once per 120 frames. Short
        # captures between ticks can instead prove it ran via both fixture
        # dumps, which are written only inside the same emission pass.
        assert "[world] masked emission active" in log or all(
            f"[vk] saved build/fixture_{kind}.png" in log for kind in ("color", "material"))
        assert "[world] mesh lights " in log
        assert "[vk] saved build/emitters.png" in log
    elif shore:
        assert ("[world] water focusing control" if args.caustics else "[world] shore foam control") in log
        # A sand shelf can contain no blades or foliage. Require terrain,
        # solid geometry and cascade triangles in at least two samples.
        assert sum(min(int(row[2]), int(row[4]), int(row[5])) > 0 for row in counts) >= 2
    else:
        assert outdoor >= 2, "Need multiple outdoor frames with all geometry classes"
    from PIL import Image
    with Image.open(args.log.parent / "build" / "sun.png") as im:
        rgb = im.convert("RGB")
        assert rgb.getextrema() == ((0, 255),) * 3
        r, g, b = rgb.split()
        assert r.tobytes() == g.tobytes() == b.tobytes()
    control = args.log.parent / "build" / "opaque_blades.png"
    blades = "[world] blade normal transmittance" in log
    leaves = "[world] leaf normal transmittance" in log
    if args.leaves:
        assert leaves and not blades, "Enable leaves with grass transmission set to zero"
        assert control.exists() and "[vk] saved build/opaque_blades.png" in log, "Enable the grass comparison"
    if control.exists() and (blades or leaves):
        from PIL import ImageChops
        with Image.open(control) as im:
            opaque = im.convert("RGB").getchannel(0)
        assert opaque.size == r.size
        brighter = sum(ImageChops.subtract(r, opaque).histogram()[3:])
        darker = sum(ImageChops.subtract(opaque, r).histogram()[3:])
        print(f"Sheet transmission increased visibility at {brighter} pixels and reduced it at {darker}")
        assert darker == 0, "Sheet transmission must not reduce direct visibility"
        if args.leaves:
            assert brighter > 0, "No leaf shadows changed"
        if blades and not (args.room or args.plaza) and re.search(r'grass [1-9][0-9]* actors', log):
            assert brighter > 0, "Expected visible blade shadows in the field control"
    if "[world] paired deferred lighting at " in log:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        with Image.open(folder / "pair_native.png") as original, Image.open(folder / "pair_traced.png") as traced:
            assert original.size == traced.size
            assert rgb.size in (original.size, tuple((n + 1) // 2 for n in original.size))
            assert ImageChops.difference(original.convert("RGB"), traced.convert("RGB")).getbbox()
            if args.dark:
                assert not traced.convert("RGB").getbbox(), "Residual light after replacing native RGB"
            print("Paired lighting views", traced.size)
    if args.day_meter:
        assert "[world] day meter key" in log and "saved build/day_after.png" in log
    if "[vk] saved build/day_after.png" in log:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        with Image.open(folder / "dome_after.png") as control, Image.open(folder / "day_after.png") as adjusted:
            assert control.size == adjusted.size
            old, new = control.convert("RGB"), adjusted.convert("RGB")
            assert not ImageChops.subtract(old, new, offset=-1).getbbox(), "Day meter reduced exposure"
            if args.dark:
                assert not new.getbbox(), "Day exposure added light in darkness"
            print("Day meter difference", ImageChops.difference(old, new).getextrema())
    if "[vk] saved build/night_before.png" in log:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        assert "[vk] saved build/night_after.png" in log
        with Image.open(folder / "night_before.png") as control, Image.open(folder / "night_after.png") as adjusted:
            assert control.size == adjusted.size
            old, new = control.convert("RGB"), adjusted.convert("RGB")
            assert not ImageChops.subtract(old, new, offset=-1).getbbox(), "Night curve lost light"
            if args.dark:
                assert not new.getbbox(), "Night curve added light in darkness"
            actor_mask = "actor_tags.png" if "[vk] saved build/actor_tags.png" in log else "receiver_tags.png"
            if "[world] actor meter comparison" in log and f"[vk] saved build/{actor_mask}" in log:
                with Image.open(folder / actor_mask) as tags:
                    keep = tags.getchannel(0).point(lambda t: 255 if t in (4, 5, 6, 7, 21, 22, 31) else 0)
                    r, g, b = ImageChops.difference(old, new).split()
                    delta = ImageChops.lighter(r, ImageChops.lighter(g, b))
                    assert not ImageChops.subtract(delta, keep).getbbox(), "Night exposure crossed actor boundary"
                    print("Actor exposure changed", sum(delta.histogram()[1:]))
            print("Night curve bounds", ImageChops.difference(old, new).getbbox())
    if args.rain_state:
        samples = re.findall(r"\[world\] rain surface frame (\d+) last (\d+) streak (\d+) amount ([\d.]+)", log)
        assert samples, "No automatic wetness sample"
        frame, last, streak, amount = samples[-1]
        if args.rain_state == "dry":
            assert int(streak) == 0 and float(amount) == 0 and "[world] ground wetness " not in log
        else:
            assert int(frame) == int(last)+1 and int(streak) == 3 and 0 < float(amount) <= 1
        print("Weather", args.rain_state, "amount", amount)
    if args.wet:
        assert "[world] ground wetness " in log and "[vk] saved build/receiver_original.png" in log
    if args.path_blend:
        assert "[stone] path shoulder blend active" in log, "No calibrated path draw"
    if args.path_height:
        height = 70.0 if args.path_mm is None else args.path_mm
        assert f"[stone] relief draw 8592a4810605abf8, max {height:.1f} mm" in log, "No compatible HD path draw"
        patches = re.findall(r"\[stone\] triangle patch draw recorded, (\d+) indices, max ([\d.]+) mm, shoulder (\d+)", log)
        assert any(int(n) >= 3 and abs(float(h)-height) <= .051 and (blend == "1" or not args.path_blend)
                   for n, h, blend in patches), "HD path patch was not recorded"
        assert "[world] isolated sun transport frame" in log
    if args.coat:
        assert "[vk] saved build/receiver_tags.png" in log and "[vk] saved build/coat_on.png" in log
    if args.fabric:
        for name in ("original", "finish", "tags"):
            assert f"[vk] saved build/receiver_{name}.png" in log, "Enable the receiver dump and fabric finish"
    if args.skin_ior:
        assert "[vk] saved build/receiver_original.png" in log and "[world] skin IOR " in log
    if args.eyes:
        assert "[vk] saved build/receiver_tags.png" in log, "Enable the receiver dump"
    if args.dermal:
        assert "[vk] saved build/receiver_tags.png" in log and "[vk] saved build/dermal_off.png" in log, "Enable the receiver dump, dermal diffusion and the lighting pair"
    if "[vk] saved build/receiver_" in log:
        folder = args.log.parent / "build"
        shape = None
        for key in ("color", "finish", "tags"):
            file = f"receiver_{key}.png"
            assert f"[vk] saved build/{file}" in log
            with Image.open(folder / file) as data:
                assert shape in (None, data.size) and data.convert("RGB").getbbox(), file
                shape = data.size
                if key == "tags":
                    counts_by_tag = data.getchannel(0).histogram()
                    print("Receiver stencil counts", {i: count for i, count in enumerate(counts_by_tag) if count})
        if "[vk] saved build/receiver_unfaced.png" in log:
            from PIL import ImageChops
            with Image.open(folder / "receiver_unfaced.png") as control, Image.open(folder / "receiver_tags.png") as fixed:
                tag, old, old_sun = control.convert("RGB").split()
                new_tag, new, new_sun = fixed.convert("RGB").split()
                assert tag.tobytes() == new_tag.tobytes()
                actors = tag.point(lambda x: 255 if x in (4, 21, 22, 31) else 0)
                change = ImageChops.lighter(ImageChops.difference(old, new), ImageChops.difference(old_sun, new_sun))
                allowed = ImageChops.multiply(actors, old.point(lambda x: 255 if x <= 128 else 0))
                assert not ImageChops.subtract(change, allowed).getbbox(), "Facing changed a protected receiver"
                assert not ImageChops.multiply(actors, new.point(lambda x: 255 if x < 127 else 0)).getbbox(), "Reversed actor normal"
                print("Corrected silhouette normals", sum(change.histogram()[1:]))
        if args.eyes:
            assert "[vk] saved build/receiver_original.png" in log and "[world] eye surface finish enabled" in log
        if "[vk] saved build/receiver_original.png" in log:
            from PIL import ImageChops
            with Image.open(folder / "receiver_original.png") as control, Image.open(folder / "receiver_finish.png") as fixed, Image.open(folder / "receiver_tags.png") as tags:
                r, m, f = control.convert("RGB").split()
                new, metal, spec = fixed.convert("RGB").split()
                assert m.tobytes() == metal.tobytes()
                ior_match = re.search(r"\[world\] skin IOR ([0-9.]+)", log)
                if ior_match:
                    ior = float(ior_match[1])
                    assert 1.30 <= ior <= 1.50
                    scale = 25 * ((ior - 1) / (ior + 1))**2
                    skin = tags.getchannel(0).point(lambda x: 255 if x == 21 else 0)
                    expected = Image.composite(f.point(lambda x: round(x * scale)), f, skin)
                    assert ImageChops.difference(expected, spec).getextrema()[1] <= 1
                    changed_spec = ImageChops.difference(f, spec)
                    assert not ImageChops.subtract(changed_spec, skin).getbbox(), "Specular change outside skin"
                    if args.skin_ior:
                        assert changed_spec.getbbox(), "No skin specular response"
                    print("Skin specular changes", sum(changed_spec.histogram()[1:]))
                else:
                    assert f.tobytes() == spec.tobytes()
                wet_change = ImageChops.subtract(r, new)
                if "[world] eye surface finish enabled" in log:
                    eyes = tags.getchannel(0).point(lambda x: 255 if x == 5 else 0)
                    eye_change = ImageChops.multiply(wet_change, eyes)
                    possible = ImageChops.multiply(m.point(lambda x: 255 if x <= 31 else 0),
                                                   r.point(lambda x: 255 if 35 <= x <= 128 else 0))
                    assert not ImageChops.subtract(eye_change, possible).getbbox(), "Eye finish escaped its range"
                    if args.eyes:
                        assert eye_change.getbbox(), "No visible eye response"
                    print("Eye roughness changed", sum(eye_change.histogram()[1:]))
                    wet_change = ImageChops.subtract(wet_change, eye_change)
                if "[world] ground wetness " in log:
                    ground = tags.getchannel(0).point(lambda x: 255 if x == 1 else 0)
                    terrain = tags.getchannel(0).point(lambda x: 255 if x == 0 else 0)
                    terrain = ImageChops.multiply(terrain, r.point(lambda x: 255 if x >= 253 else 0))
                    terrain = ImageChops.multiply(terrain, f.point(lambda x: 255 if x >= 253 else 0))
                    print("Wet terrain samples", sum(ImageChops.multiply(wet_change, terrain).histogram()[1:]))
                    ground = ImageChops.lighter(ground, terrain)
                    ground = ImageChops.multiply(ground, m.point(lambda x: 255 if x <= 13 else 0))
                    ground = ImageChops.multiply(ground, r.point(lambda x: 255 if x >= 61 else 0))
                    assert not ImageChops.subtract(wet_change, ground).getbbox(), "Wetness changed a protected finish"
                    if args.wet:
                        assert wet_change.getbbox(), "No ground material changed"
                    print("Wet ground samples", sum(wet_change.histogram()[1:]))
                    if args.wet_patch:
                        x, y, w, h = args.wet_patch
                        assert 0 <= x < x+w <= r.width and 0 <= y < y+h <= r.height
                        box = (x, y, x+w, y+h)
                        tiles = tags.getchannel(0).crop(box)
                        assert tiles.histogram()[4] >= 100, "Missing shoes in test patch"
                        dry = r.crop(box)
                        metal = m.crop(box)
                        delta = wet_change.crop(box)
                        samples = [v for tag, a, b, v in zip(tiles.tobytes(), dry.tobytes(),
                                   metal.tobytes(), delta.tobytes()) if tag == 1 and a >= 95 and b < 10]
                        assert len(samples) >= 500, "Missing rough paving in test patch"
                        print("Dry samples by shoes", samples.count(0), "of", len(samples))
                        assert samples.count(0) < .05 * len(samples), "Moving actor leaves a dry patch"
                else:
                    assert not wet_change.getbbox(), "Fabric narrowed a lobe"
                change = ImageChops.subtract(new, r)
                keep = tags.getchannel(0).point(lambda x: 255 if x == 4 else 0)
                keep = ImageChops.multiply(keep, m.point(lambda x: 255 if x <= 46 else 0))
                keep = ImageChops.multiply(keep, r.point(lambda x: 255 if 40 <= x <= 179 else 0))
                assert not ImageChops.subtract(change, keep).getbbox(), "Fabric changed a protected finish"
                if args.fabric:
                    assert change.getbbox(), "No outfit pixels gained roughness"
                print("Outfit roughness changed", sum(change.histogram()[1:]))
        if "[vk] saved build/dermal_off.png" in log:
            from PIL import ImageChops
            assert "[vk] saved build/dermal_on.png" in log
            with Image.open(folder / "dermal_off.png") as control, Image.open(folder / "dermal_on.png") as fixed, Image.open(folder / "receiver_tags.png") as tags:
                keep = tags.getchannel(0).point(lambda x: 255 if x == 21 else 0)
                for label, high, low in (("gains", fixed, control), ("losses", control, fixed)):
                    r, g, b = ImageChops.subtract(high.convert("RGB"), low.convert("RGB")).split()
                    change = ImageChops.lighter(r, ImageChops.lighter(g, b))
                    assert not ImageChops.subtract(change, keep).getbbox(), "Diffusion crossed a skin boundary"
                    if args.dermal:
                        assert change.getbbox(), f"Missing skin diffusion {label}"
                    print("Skin diffusion", label, sum(change.histogram()[1:]), "peak", change.getextrema()[1])
                result = fixed.convert("RGB")
                if "[vk] saved build/coat_on.png" in log:
                    with Image.open(folder / "coat_on.png") as coat, Image.open(folder / "receiver_finish.png") as finish:
                        after = coat.convert("RGB")
                        r, g, b = ImageChops.difference(after, result).split()
                        change = ImageChops.lighter(r, ImageChops.lighter(g, b))
                        allowed = tags.getchannel(0).point(lambda x: 255 if x == 22 else 0)
                        allowed = ImageChops.multiply(allowed, finish.getchannel(0).point(lambda x: 255 if x >= 107 else 0))
                        assert not ImageChops.subtract(change, allowed).getbbox(), "Coat changed a protected material"
                        if args.coat:
                            assert change.getbbox(), "No visible rough body response"
                        print("Rough coat changes", sum(change.histogram()[1:]), "peak", change.getextrema()[1])
                        result = after
                if "[vk] saved build/planes_off.png" in log:
                    with Image.open(folder / "planes_off.png") as control, Image.open(folder / "planes_on.png") as fixed:
                        assert result.tobytes() == control.convert("RGB").tobytes(), "Actor ramp changed control"
                        after = fixed.convert("RGB")
                        r, g, b = ImageChops.difference(after, result).split()
                        change = ImageChops.lighter(r, ImageChops.lighter(g, b))
                        allowed = tags.getchannel(0).point(lambda x: 255 if x in (4, 21, 22) else 0)
                        assert not ImageChops.subtract(change, allowed).getbbox(), "Actor ramp leaked"
                        print("Actor ramp changes", sum(change.histogram()[1:]), "peak", change.getextrema()[1])
                        result = after
                if "[vk] saved build/transmission_off.png" in log:
                    with Image.open(folder / "transmission_off.png") as slab:
                        assert result.tobytes() == slab.convert("RGB").tobytes(), "Skin controls used different inputs"
    if "[vk] saved build/palette_on.png" in log and "[vk] saved build/receiver_tags.png" in log:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        with Image.open(folder / "palette_off.png") as control, Image.open(folder / "palette_on.png") as fixed, \
                Image.open(folder / "receiver_tags.png") as tags:
            r, g, b = ImageChops.difference(control.convert("RGB"), fixed.convert("RGB")).split()
            change = ImageChops.lighter(r, ImageChops.lighter(g, b))
            allowed = tags.getchannel(0).point(lambda t: 255 if t in (4, 21, 22, 31) else 0)
            assert not ImageChops.subtract(change, allowed).getbbox(), "Actor palette crossed the material mask"
            print("Actor palette changes", sum(change.histogram()[1:]), "peak", change.getextrema()[1])
    if "[vk] saved build/gather_before.png" in log:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        assert "[vk] saved build/gather_after.png" in log
        with Image.open(folder / "gather_before.png") as control, Image.open(folder / "gather_after.png") as fixed:
            assert control.size == fixed.size
            old, new = control.convert("RGB"), fixed.convert("RGB")
            channels = ImageChops.difference(old, new).split()
            changed = ImageChops.lighter(channels[0], ImageChops.lighter(*channels[1:]))
            specular = "[world] glossy material gather comparison" in log
            glass = "[world] glass highlight comparison" in log
            actor = "[world] actor facing resolve comparison" in log
            skin_resolve = "[world] skin IOR resolve comparison" in log
            print("Skin resolve" if skin_resolve else "Actor resolve" if actor else "Glass shoulder" if glass else "Glossy gather" if specular else "Diffuse gather", "changed",
                  control.width * control.height - changed.histogram()[0], "pixels")
            if args.dark:
                assert not new.getbbox(), "Residual gather lighting"
            if skin_resolve and not actor:
                assert "[vk] saved build/receiver_tags.png" in log
                with Image.open(folder / "receiver_tags.png") as original:
                    allowed = original.getchannel(0).point(lambda x: 255 if x == 21 else 0)
                    assert not ImageChops.subtract(changed, allowed).getbbox(), "Changed a non-skin resolve pixel"
            elif actor:
                assert "[vk] saved build/receiver_unfaced.png" in log, "Enable the receiver audit for a facing comparison"
                with Image.open(folder / "receiver_unfaced.png") as original:
                    tag, nv, _ = original.convert("RGB").split()
                    allowed = ImageChops.multiply(tag.point(lambda x: 255 if x in (4, 21, 22, 31) else 0),
                                                  nv.point(lambda x: 255 if x <= 128 else 0))
                    if skin_resolve:
                        allowed = ImageChops.lighter(allowed, tag.point(lambda x: 255 if x == 21 else 0))
                    assert not ImageChops.subtract(changed, allowed).getbbox(), "Changed a protected resolve pixel"
            elif glass:
                assert not ImageChops.subtract(new, old, offset=-1).getbbox(), "Glass shoulder brightened a pixel"
                assert "[vk] saved build/emitters.png" in log, "Glass check requires a matching light dump"
                with Image.open(folder / "emitters.png") as sources:
                    assert sources.size == old.size
                    dark = sources.convert("RGB").convert("L").point(lambda x: 255 if x == 0 else 0)
                    assert not ImageChops.multiply(dark, changed).getbbox(), "Changed non-emissive pixel"
            elif not args.room and not specular:
                # The exterior pass adds missing diffuse energy. The indoor
                # exposure shoulder can redistribute individual channels.
                assert not ImageChops.subtract(old, new, offset=-1).getbbox(), "Gather darkened an exterior"
    if args.crest:
        folder = args.log.parent / "build"
        x, y, w, h = args.crest
        counts = []
        for stage in ("pair_native", "pair_traced", "water_before"):
            assert f"[vk] saved build/{stage}.png" in log
            with Image.open(folder / f"{stage}.png") as image:
                assert 0 <= x < x+w <= image.width and 0 <= y < y+h <= image.height
                patch = image.crop((x, y, x+w, y+h)).convert("RGB")
                counts.append(sum(b > r+40 and g > r+30 for r, g, b in zip(*[c.tobytes() for c in patch.split()])))
        print("Crest pixels at native resolve, traced resolve and before water", *counts)
        assert max(counts[:2]) < .05*w*h, "Forward material submitted before opaque resolve"
        assert counts[2] > .20*w*h, "Missing forward crest after opaque resolve"
    if args.water:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        for phase in ("before", "after"):
            assert f"saved build/water_{phase}.png" in log
        with Image.open(folder / "water_before.png") as original, Image.open(folder / "water_after.png") as traced:
            assert original.size == traced.size
            assert f"[world] traced water {traced.width}x{traced.height}" in log
            after = traced.convert("RGB")
            r, g, b = ImageChops.difference(original.convert("RGB"), after).split()
            changed = ImageChops.lighter(r, ImageChops.lighter(g, b)).point(lambda x: 255 if x else 0)
            pixels = changed.histogram()[255]
            assert bool(pixels) == (args.water == "visible")
            if args.dark and pixels:
                assert not Image.composite(
                    after, Image.new("RGB", after.size), changed).getbbox(), "Residual water light"
            if args.foam_sky:
                assert "[world] diffuse sky water control" in log, "Enable the diffuse sky water control"
                x, y, w, h = args.foam_sky
                assert 0 <= x < x+w <= after.width and 0 <= y < y+h <= after.height
                gain = ImageChops.subtract(after, original.convert("RGB")).crop((x, y, x+w, y+h))
                gains = sum(gain.convert("L").histogram()[3:])
                assert gains, "Missing skylight on waterfall foam"
                print("Foam skylight samples", gains)
            if args.surf:
                assert 0 < pixels < after.width * after.height // 4, "Expected localized foam on beach route"
            if args.caustics:
                before = original.convert("RGB")
                for high, low in ((after, before), (before, after)):
                    delta = ImageChops.subtract(high, low)
                    assert max(hi for _, hi in delta.getextrema()) >= 2, "Need both concentrated and dispersed light"
            if "[world] diffuse sky water control" in log:
                # The control disables an additive term and preserves all
                # direct, emissive and specular paths. Allow a code of rounding.
                loss = ImageChops.subtract(original.convert("RGB"), after)
                assert all(hi <= 1 for _, hi in loss.getextrema()), "Sky transport darkened the water"
            print("Water pixels changed", pixels)
            if "[world] traced background" in log:
                assert "saved build/dome_after.png" in log
                with Image.open(folder / "dome_after.png") as sky:
                    assert sky.size == after.size
                    final = sky.convert("RGB")
                    sky_only = final
                    if "saved build/air_before.png" in log:
                        with Image.open(folder / "air_before.png") as control:
                            assert control.size == after.size
                            sky_only = control.convert("RGB")
                        air = ImageChops.difference(sky_only, final)
                        if args.dark:
                            # Extinction can reduce a native forward contribution
                            # already present before the atmosphere. Keep the
                            # strict check, but report the source of the failure.
                            def light_delta(label, src, dst):
                                red, green, blue = ImageChops.subtract(src, dst).split()
                                peak = ImageChops.lighter(red, ImageChops.lighter(green, blue))
                                count = sum(peak.histogram()[1:])
                                print(f"Atmosphere {label} light at {count} pixels, bounds {peak.getbbox()}")
                                return count
                            added = light_delta("added", final, sky_only)
                            attenuated = light_delta("attenuated", sky_only, final)
                            assert not added, "Atmosphere added light"
                            assert not attenuated, "Atmosphere attenuated residual forward light"
                        print("Air scattering bounds", air.getbbox())
                    r, g, b = ImageChops.difference(after, sky_only).split()
                    sky_mask = ImageChops.lighter(r, ImageChops.lighter(g, b)).point(lambda x: 255 if x else 0)
                    assert not ImageChops.multiply(changed, sky_mask).getbbox(), "Sky overwrote water"
                    if args.dark:
                        assert not Image.composite(final, Image.new("RGB", final.size), sky_mask).getbbox()
                    print("Sky pixels changed", sky_mask.histogram()[255])
    if args.history:
        rows = re.findall(r"retained (\d+)/(\d+) index-misses (\d+)", log)
        assert any(int(n) > 0 for n, cap, misses in rows), "No offscreen geometry retained"
        assert all(int(n) <= int(cap) and int(misses) == 0 for n, cap, misses in rows)
        from PIL import ImageChops
        with Image.open(args.log.parent / "build" / "current.png") as im:
            live = im.convert("RGB").getchannel(0)
            # Optional material, water and sky checks reuse r for their own red channel.
            retained_visibility = rgb.getchannel(0)
            assert live.size == retained_visibility.size
            darkened = sum(ImageChops.subtract(live, retained_visibility).histogram()[3:])
            brightened = sum(ImageChops.subtract(retained_visibility, live).histogram()[3:])
        print(f"Retained geometry darkened {darkened} shadow pixels, brightened {brightened}")
        assert darkened > 0 and brightened == 0, "Inconsistent history visibility"
        assert "[world] weather 1 transform" in log
        colors = re.findall(r"albedo refreshed (\d+) retained (\d+)", log)
        assert any(int(a) and int(b) for a,b in colors), "No offscreen albedo reused"
    stats = re.findall(r"grass (\d+) actors (\d+) water-next (\d+)/(\d+)", log)
    if shore:
        assert sum(int(actor) > 0 and int(n) > 0 for _, actor, n, _ in stats) >= 2
    else:
        assert any((args.room or args.plaza or int(grass)) and int(actor) for grass, actor, _, _ in stats)
    assert all(int(n) <= int(cap) for _, _, n, cap in stats)
    with Image.open(args.log.parent / "build" / "bounce.png") as im:
        transport = im.size
        resolution = re.search(r"\[world\] resolutions sun (\d+)x(\d+) transport (\d+)x(\d+)", log)
        if resolution:
            assert tuple(map(int, resolution.groups())) == rgb.size + transport
            assert transport in (rgb.size, tuple((n + 1) // 2 for n in rgb.size))
            if transport != rgb.size and "[world] paired deferred lighting at " in log:
                with Image.open(args.log.parent / "build" / "pair_native.png") as original:
                    assert original.size == rgb.size
        else:
            assert transport == rgb.size
        if args.dark:
            assert "[world] isolated sun transport frame" in log
            assert "sun 0.00 0.00 0.00" in log
            assert im.convert("RGB").getextrema() == ((0, 0),) * 3, "Unexpected radiance with no source"
            print("Isolated path buffer is black with the light source disabled")
        else:
            assert all(high - low > 20 for low, high in im.convert("RGB").getextrema())
    if "[vk] saved build/transmission.png" in log:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        with Image.open(folder / "transmission.png") as im:
            r, g, b = im.convert("RGB").split()
            assert not ImageChops.subtract(g, r).getbbox()
            assert not ImageChops.subtract(b, g).getbbox()
            print("Transmission candidates, exits and lit exits", *(sum(x.histogram()[1:]) for x in (r, g, b)))
        if "[vk] saved build/transmission_off.png" in log:
            result = "transmission_on.png" if "[vk] saved build/transmission_on.png" in log else "pair_traced.png"
            with Image.open(folder / "transmission_off.png") as before, Image.open(folder / result) as after:
                delta = ImageChops.difference(before.convert("RGB"), after.convert("RGB"))
                dr, dg, db = delta.split()
                changed = ImageChops.lighter(dr, ImageChops.lighter(dg, db))
                print("Transmission pixels changed", sum(changed.histogram()[1:]))
                delta.paste((0, 0, 0), (0, 0, *delta.size), b.point(lambda x: 255 if x else 0))
                assert not delta.getbbox(), "Transmission outside illuminated exits"
    if "[world] glossy paths " in log:
        with Image.open(args.log.parent / "build" / "gloss.png") as im:
            assert im.size == transport
            peaks = im.convert("RGB").getextrema()
            if args.dark:
                assert peaks == ((0, 0),) * 3, "Unexpected glossy radiance with no source"
            else:
                assert any(high > 0 for low, high in peaks), "No glossy transport"
            print("Glossy radiance range", peaks)
    if args.all_proposals:
        counts_at_dump = re.search(r"\[world\] saved build/mesh_sources.csv at \d+\s+"
                                   r"\[world\] mesh lights (\d+)/(\d+) weight", log)
        assert counts_at_dump, "Missing mesh proposal audit"
        used, requested = map(int, counts_at_dump.groups())
        assert 0 < used == requested, f"Mesh proposal coverage {used}/{requested}"
    if "[world] saved build/mesh_sources.csv" in log:
        import csv, math
        with (args.log.parent / "build" / "mesh_sources.csv").open(newline="") as stream:
            records = list(csv.DictReader(stream))
        assert len(records) <= 14336
        for row in records:
            assert all(math.isfinite(float(row[k])) for k in ("x", "y", "z", "area", "u", "v", "power"))
            assert float(row["area"]) >= 0 and float(row["power"]) >= 0
            assert len(row["rgb"]) == 6 and 0 <= int(row["finish"]) <= 255
        # Before duplicate removal the CSV reported only original power.
        # Newer captures include the final PDF weights and vertex indices.
        if records and "original_power" in records[0]:
            for row in records:
                weight, original = float(row["power"]), float(row["original_power"])
                assert math.isfinite(original) and original >= 0
                assert weight == 0 or weight == original
                assert int(row["vertex"]) >= 0 and int(row["vertex"]) % 3 == 0
            info = re.search(
                r"(?:\[world\] duplicate emitter proposals (\d+)/(\d+)\s+)?"
                r"\[world\] saved build/mesh_sources.csv at \d+\s+"
                r"\[world\] mesh lights (\d+)/(\d+) weight (\S+)", log)
            assert info and int(info[3]) == len(records), "Audit does not match the proposal count"
            if info[1]:
                assert int(info[2]) == len(records)
                assert int(info[1]) <= sum(float(row["power"]) == 0 for row in records)
            total = math.fsum(float(row["power"]) for row in records)
            assert math.isclose(total, float(info[5]), rel_tol=2e-5, abs_tol=1e-8), "PDF normalization mismatch"
        print(len(records), "sampled mesh light records")
    if args.terminal:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        assert "[world] saved build/mesh_sources.csv" in log
        for phase in ("before", "after"):
            assert f"[vk] saved build/terminal_{phase}.png" in log
        with Image.open(folder / "terminal_before.png") as control, Image.open(folder / "terminal_after.png") as fixed:
            assert control.size == fixed.size
            old, new = control.convert("RGB"), fixed.convert("RGB")
            assert old.getbbox(), "Expected an illuminated control scene"
            if args.terminal == "empty":
                assert not any(float(r["power"]) > 0 for r in records)
                assert not ImageChops.difference(old, new).getbbox(), "Unexpected energy without emitters"
            else:
                assert any(float(r["power"]) > 0 for r in records)
                # Foliage transmission on a closest-hit path is stochastic.
                # A few paths through leaves can lose sky radiance.
                def preview_sum(image):
                    return sum(i % 256 * count for i, count in enumerate(image.histogram()))
                assert preview_sum(new) > preview_sum(old), "No net increase from terminal emitters"
                print("Terminal connection increases integrated preview brightness", control.size)
    if "[vk] saved build/fixture_color.png" in log:
        from PIL import ImageChops
        folder = args.log.parent / "build"
        def mask(name):
            with Image.open(folder / name) as im:
                r, g, b = im.convert("RGB").split()
                return ImageChops.lighter(r, ImageChops.lighter(g, b)).point(lambda x: 255 if x else 0)
        source = mask("emitters.png")
        if "[vk] saved build/rejected_aux.png" in log:
            assert "[vk] saved build/rejected_finish.png" in log
            for name in ("rejected_aux.png", "rejected_finish.png"):
                rejected = mask(name)
                assert rejected.size == source.size
                assert not ImageChops.multiply(rejected, source).getbbox(), name
                print(name, rejected.histogram()[255], "nonzero pixels")
            with Image.open(folder / "rejected_finish.png") as finish:
                tags = finish.convert("RGB").getchannel(0)
                # Tag zero is meaningful. Restrict its count to nonzero RGB.
                histogram = tags.histogram(mask=mask("rejected_aux.png"))
                print("Rejected auxiliary RGB by stencil tag",
                      {tag: n for tag, n in enumerate(histogram) if n})
        if "[vk] saved build/fixture_hits.png" in log:
            assert not ImageChops.difference(mask("fixture_hits.png"), source).getbbox()
            with Image.open(folder / "fixture_hits.png") as hits:
                colors = hits.convert("RGB").getcolors(maxcolors=16)
                if colors:
                    counts = {rgb: n for n, rgb in colors}
                    unsampled = sum(counts.get((255, g, 0), 0) for g in (127, 128))
                    if unsampled:
                        print("Fixture pixels with a proposal", counts.get((0, 255, 0), 0),
                              "emitting without a proposal", unsampled)
        for filename in ("fixture_color.png", "fixture_material.png"):
            observed = mask(filename)
            assert observed.size == source.size
            assert not ImageChops.subtract(observed, source).getbbox(), filename
            if args.plaza and not args.unlit_fixtures and not args.offscreen_fixtures:
                assert observed.getbbox(), filename
    if args.denoise:
        from PIL import ImageChops, ImageStat
        dims = re.search(r"shadow denoiser history=1 at (\d+)x(\d+)", log)
        assert dims, "No valid shadow history"
        def shadow(name):
            with Image.open(args.log.parent / "build" / name) as im:
                assert im.size == tuple(map(int, dims.groups()))
                return im.convert("L")
        noisy, clean = shadow("sun.png"), shadow("denoised_sun.png")
        assert ImageChops.difference(noisy, clean).getbbox(), "Unchanged shadow mask"
        assert abs(ImageStat.Stat(noisy).mean[0]-ImageStat.Stat(clean).mean[0]) < 2, "Visibility drift"
        assert clean.getextrema()[0] < 32 and clean.getextrema()[1] > 220
    if args.portable:
        from PIL import ImageChops
        assert "[rr] evaluated HDR" not in log and "[rr] stochastic" not in log
        assert "[world] transport filter diffuse=1 glossy=1 guided=1 variance=1" in log, "Missing valid guided histories"
        folder = args.log.parent / "build"
        for lobe in ("bounce", "gloss"):
            for name in (lobe, lobe + "_raw"):
                assert f"[vk] saved build/{name}.png" in log, f"Missing {name} capture"
            with Image.open(folder / f"{lobe}_raw.png") as raw, Image.open(folder / f"{lobe}.png") as result:
                assert raw.size == result.size == transport
                first, last = raw.convert("RGB"), result.convert("RGB")
                assert first.getbbox() and last.getbbox(), f"Empty {lobe} signal"
                delta = ImageChops.difference(first, last)
                assert delta.getbbox(), f"Unchanged {lobe} transport"
                print("Portable filter", lobe, "difference", delta.getextrema())
    if args.wind:
        start = log.index("[rr] evaluated HDR")
        draws = re.findall(r"\[objmv\] frame (\d+): (\d+) character draws kept \((\d+) without last frame.s; of them (\d+) wind\), (\d+) drawn again, (\d+) without a variant", log[start:])
        matched = {frame for frame, count, new, wind, replay, failed in draws
                   if int(wind) > 0 and int(replay) == int(count) and int(failed) == 0}
        assert len(matched) >= 2, "Need two full wind replays with LARECOMP_OBJMV_LOG=1"
        print(len(matched), "complete motion replays including wind")
    if args.rr:
        assert not re.search(r"\[rr\].*failed", log)
        assert re.search(r"\[rr\] evaluated HDR \d+x\d+ result=[0-9a-f]+ count=\d+ reset=0", log)
        with Image.open(args.log.parent / "build" / "pair_pre_rr.png") as a, Image.open(args.log.parent / "build" / "pair_traced.png") as b:
            from PIL import ImageChops
            assert a.size == b.size and b.convert("RGB").getbbox()
            assert ImageChops.difference(a.convert("RGB"), b.convert("RGB")).getbbox()
    if args.leaves:
        plants = re.findall(r"^\[world-draw\] \w+ \w+ (5aac009b4db97cc1|580e43a9f214ad9c|0cb1d3fcce9f0e6d) "
                            r"slots=9 kind=(\d+) .*stencil=01 .*cap=(\d+)$", log, re.M)
        if plants:
            assert all(kind == "1" and 384 <= int(cap) <= 506 for _, kind, cap in plants), \
                "Plant geometry missing from thin foliage capture"
            print(len(plants), "cutout plant draws with leaf transmission")
    cascades = [line for line in log.splitlines() if line.startswith("[world-draw]") and "depth=1024x1024x2" in line]
    if cascades:
        assert all("cap=3" in line for line in cascades), "Native caster rasterized"
        print(len(cascades), "capture-only cascade draws")
    if args.room:
        print(len(apertures), "indoor samples with window geometry")
        if args.shades:
            samples = re.findall(r"\[world\] mesh lights (\d+)/(\d+) weight (\S+)", log)
            assert len(samples) >= 2
            if args.shades == "off":
                assert "indoor fabric emission" not in log
                assert all(int(n) == int(total) == 0 and float(w) == 0 for n, total, w in samples)
            else:
                assert "indoor fabric emission" in log and "saved build/mesh_sources.csv" in log
                # Four fixtures with 16 segments, two triangles per segment.
                assert all(int(n) == int(total) == 128 for n, total, w in samples)
                weights = [float(w) for n, total, w in samples]
                assert min(weights) > 0 and max(weights) < 1.001 * min(weights)
                # The entrance sees both lamps. Moving to the stairs puts
                # the standing lamp outside the frame, still in the PDF.
                visible = sum(all(0 <= float(row[k]) <= 1 for k in ("u", "v")) for row in records)
                assert visible == (64 if args.shades == "entry" else 32), visible
                with Image.open(args.log.parent / "build" / "emitters.png") as im:
                    mask = im.convert("RGB")
                    coverage = 1 - mask.getchannel(0).histogram()[0] / (mask.width * mask.height)
                    assert .0005 < coverage < .02, coverage
                print(f"{visible} visible and {128-visible} offscreen fabric triangles")
    elif args.plaza:
        with Image.open(args.log.parent / "build" / "emitters.png") as im:
            for lit, boxes in ((True, args.lit_pane), (False, args.unlit_pane)):
                for box in boxes:
                    x, y, right, bottom = box
                    assert 0 <= x < right <= im.width and 0 <= y < bottom <= im.height, box
                    # Test the source before reconstruction, bloom or reflections.
                    region = im.crop(box).convert("RGB")
                    coverage = sum(region.convert("L").histogram()[90:]) / (region.width * region.height)
                    assert (coverage >= .02 if lit else coverage <= .001), (box, lit, coverage)
                    print("Pane", box, f"{coverage:.2%} emissive")
            if args.offscreen_fixtures:
                assert not im.convert("RGB").getbbox(), "Visible emission after turn"
                assert "[world] saved build/mesh_sources.csv" in log, "Missing mesh audit"
                active = [r for r in records if float(r["power"]) > 0]
                assert active and "original_power" in active[0], "No retained proposals with final weights"
                assert all(not (0 <= float(r["u"]) <= 1 and 0 <= float(r["v"]) <= 1)
                           for r in active), "Projected light center still in frame"
                print(len(active), "active offscreen light proposals")
            elif args.unlit_fixtures:
                assert not im.convert("RGB").getbbox(), "Unexpected lit fixture"
                assert re.search(r"diffuse paths \d+x\d+, sun [1-9]", log), "No daylight"
            else:
                assert im.convert("RGB").getbbox(), "No material sources"
            if args.offscreen_light:
                audit = re.search(r"\[world\] connection audit mode ([14]) at (\d+)", log)
                assert audit and f"saved build/mesh_sources.csv at {audit[2]}\n" in log, "Need matching connection and mesh audits"
                # Mode 1 can only demonstrate this when *all* proposals are offscreen.
                assert audit[1] == "4" or args.offscreen_fixtures, "Mixed views require connection mode 4"
                assert "saved build/connections.png" in log
                with Image.open(args.log.parent / "build" / "connections.png") as preview:
                    green = preview.convert("RGB").getchannel(1)
                    lit = sum(green.histogram()[16:])
                    ratio = lit / (green.width * green.height)
                    assert ratio >= .001, f"Insufficient offscreen illumination: {ratio:.3%}"
                    print(lit, "receivers with offscreen connections", f"{ratio:.3%}")
        print(len(counts), "plaza samples with fixtures", "offscreen" if args.offscreen_fixtures else "off" if args.unlit_fixtures else "on")
    elif shore:
        print("Shallow water with tracked geometry")
    else:
        print(outdoor, "outdoor samples with active geometry")
print("World shaders validated")
