// Process startup for the Video page. The Vulkan device, shader selection
// and per-call-site ENV caches all need the same immutable settings.
#include "pt_preset.h"
#include "nvn/hd_read.h"
#include "nvn/tex_hash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HD "textures/hd"
#define PAINT "textures/painted"
static PtStatus status;
static bool applied, applied_maps;

// Fast identification of the Scarlet pack, not a full integrity scan.
// Check all names once and open only representative colour, linear and
// height maps. tools/scarlet-pbr/verify_pack.py verifies every byte.
static bool dds(const char *file, unsigned format) {
    FILE *f = fopen(file, "rb");
    if (!f) return false;
    unsigned char hdr[HD_DDS_HEADER];
    size_t n = fread(hdr, 1, sizeof hdr, f);
    long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    fclose(f);
    HdDds info;
    return size > 0 && hd_dds_layout(hdr, n, (uint64_t)size, &info) == HD_DDS_OK &&
           info.w == 2048 && info.h == 2048 && info.levels == 12 && info.dxgi == format;
}

static bool png(const char *file, unsigned size) {
    FILE *f = fopen(file, "rb");
    if (!f) return false;
    unsigned char hdr[24], end[12];
    bool complete = fread(hdr, 1, sizeof hdr, f) == sizeof hdr && !fseek(f, -12, SEEK_END) &&
                    fread(end, 1, sizeof end, f) == sizeof end;
    fclose(f);
    return complete && !memcmp(hdr, "\x89PNG\r\n\x1a\n", 8) &&
           !memcmp(hdr + 12, "IHDR", 4) && !memcmp(end + 4, "IEND", 4) &&
           !memcmp(hdr + 16, hdr + 20, 4) && !hdr[16] && !hdr[17] && hdr[18] * 256u + hdr[19] == size;
}

static int count_maps(const char *folder) {
    HdSet set = {0};
    int n = hd_set_scan(&set, folder);
    free(set.h);
    return n;
}

static bool exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

static int check_pack(void) {
    if (!exists(HD "/pack.txt")) {
        if (exists(HD "/hd/pack.txt") || exists(HD "/textures/hd/pack.txt")) return PT_PACK_NESTED;
        return exists(HD "/8592a4810605abf8.png") ? PT_PACK_INCOMPLETE : PT_PACK_MISSING;
    }
    char why[384];
    if (!tex_fast_hash() || !hd_pack_check(HD, "tex_hash_full", TEX_HASH_PACK_VERSION, why, sizeof why))
        return PT_PACK_VERSION;
    if (!png(HD "/8592a4810605abf8.png", 2048) ||
        !dds(HD "/aa2371c5caa69fbb.dds", HD_DXGI_BC7_SRGB) ||
        !dds(HD "/5ff244a5f437da1d.dds", HD_DXGI_BC7) ||
        !dds(HD "/716b9e8fbc047cd8.dds", HD_DXGI_BC7) ||
        !dds(HD "/f41c51fd49e28adf.dds", HD_DXGI_BC7_SRGB) ||
        !dds(HD "/1923a0fb90f0ace4.dds", HD_DXGI_BC7_SRGB) ||
        !dds(HD "/bb5bbf459cfbad31.dds", HD_DXGI_BC7_SRGB) ||
        count_maps(HD) < 12610) return PT_PACK_INCOMPLETE;
    return PT_PACK_READY;
}

const PtStatus *pt_status(bool rescan) {
    if (!status.pack || rescan) {
        status.pack = check_pack();
        status.painted_maps = status.pack == PT_PACK_READY &&
            png(PAINT "/Maps/TurfLevels.png", 2048) && png(PAINT "/Maps/earthTile.png", 2048) &&
            png(PAINT "/Maps/badlands.png", 512) && count_maps(PAINT "/Combined120") >= 120;
    }
    return &status;
}

void pt_device_capabilities(bool capable) { status.device_checked = true; status.capable = capable; }
void pt_device_status(bool running, bool rr_active) { status.running = running; status.rr_active = running && rr_active; }

bool pt_restart_pending(void) {
    PtOptions a = g_settings.pt, b = status.startup;
    if (status.external) return false;
    if (!a.look) return applied;
    return !applied || a.look != b.look || a.paths != b.paths || a.rr != b.rr ||
           a.relief_mm != b.relief_mm || (a.look == PT_PAINTED &&
           (a.paint_percent != b.paint_percent || applied_maps != status.painted_maps));
}

// The second column is the common preset. The third overrides it for
// Painted PT. tools/test_pt_preset.py compares both to play_traced.py.
static const struct { const char *key, *base, *paint; } preset[] = {
    {"LARECOMP_RAY_QUERY", "1", NULL},
    {"LARECOMP_RAY_WORLD", "1", NULL},
    {"LARECOMP_WORLD_HISTORY", "1", NULL},
    {"LARECOMP_WORLD_COLOR_CACHE", "1", NULL},
    {"LARECOMP_WORLD_HISTORY_RADIUS", "96", NULL},
    {"LARECOMP_WORLD_PATCH_HISTORY", "1", NULL},
    {"LARECOMP_WORLD_RELIGHT", "1", NULL},
    {"LARECOMP_WORLD_SKIP_NATIVE", "1", NULL},
    {"LARECOMP_WORLD_LOCAL", "0", NULL},
    {"LARECOMP_WORLD_GLASS", "1", NULL},
    {"LARECOMP_WORLD_GLASS_TRANSMISSION", "0.36", NULL},
    {"LARECOMP_WORLD_RAIN", "1", NULL},
    {"LARECOMP_WORLD_GRASS_TRANSMISSION", "0.25", NULL},
    {"LARECOMP_WORLD_WATER", "1", NULL},
    {"LARECOMP_WORLD_GGX", "1", NULL},
    {"LARECOMP_WORLD_GLOSSY", "1", NULL},
    {"LARECOMP_WORLD_GLOSSY_ADAPTIVE", "1", NULL},
    {"LARECOMP_WORLD_SECONDARY_GGX", "1", NULL},
    {"LARECOMP_WORLD_MESH_LIGHTS", "1", NULL},
    {"LARECOMP_WORLD_TERMINAL_LIGHTS", "1", NULL},
    {"LARECOMP_WORLD_EMISSION_EV", "1.35", NULL},
    {"LARECOMP_WORLD_LAMP_EV", "8.55", NULL},
    {"LARECOMP_WORLD_SIGN_EV", "7.25", NULL},
    {"LARECOMP_WORLD_DOWNLIGHT_EV", "6", NULL},
    {"LARECOMP_WORLD_PANEL_EV", "1", NULL},
    {"LARECOMP_WORLD_FIXTURES", "D6CEAD-ABA48B:8.6", NULL},
    {"LARECOMP_WORLD_EMISSION_KNEE", "1.5", NULL},
    {"LARECOMP_WORLD_PANE_KNEE", "0.11", NULL},
    {"LARECOMP_WORLD_EMISSION_PATCHES", "1", NULL},
    {"LARECOMP_WORLD_LIGHT_GRID", "1", NULL},
    {"LARECOMP_WORLD_UNIQUE_LIGHTS", "1", NULL},
    {"LARECOMP_WORLD_LIGHT_RAYS", "2", NULL},
    {"LARECOMP_WORLD_LIGHT_CANDIDATES", "1", NULL},
    {"LARECOMP_WORLD_WIDE_FILTER", "1", NULL},
    {"LARECOMP_WORLD_WIDE_GLOW", "28", NULL},
    {"LARECOMP_WORLD_ROOM_EMISSION", "1", NULL},
    {"LARECOMP_WORLD_SHADE_EV", "1", NULL},
    {"LARECOMP_WORLD_DOME", "1", NULL},
    {"LARECOMP_WORLD_CLOUDS", "0.45", NULL},
    {"LARECOMP_WORLD_RAYLEIGH", "0.1", NULL},
    {"LARECOMP_WORLD_MOONLIGHT", "2.0", NULL},
    {"LARECOMP_WORLD_NIGHT_EV", "-2.85", NULL},
    {"LARECOMP_WORLD_NIGHT_CHROMA", "0.36", NULL},
    {"LARECOMP_WORLD_NIGHT_GRADE", "0.62", NULL},
    {"LARECOMP_WORLD_NIGHT_KEY", "0.012", "0.018"},
    {"LARECOMP_BLOOM", "0", NULL},
    {"LARECOMP_WORLD_FULL_SUN", "1", NULL},
    {"LARECOMP_WORLD_DEPTH_BIAS", "1", NULL},
    {"LARECOMP_WORLD_FULL", "0", NULL},
    {"LARECOMP_SUN_RADIUS", "0.005", NULL},
    {"LARECOMP_WORLD_RAYS", "6", NULL},
    {"LARECOMP_WORLD_BOUNCES", "2", NULL},
    {"LARECOMP_WORLD_ROOM_BOUNCES", "5", NULL},
    {"LARECOMP_WORLD_DENOISE", "1", NULL},
    {"LARECOMP_WORLD_TEMPORAL", "1", NULL},
    {"LARECOMP_WORLD_VARIANCE", "1", NULL},
    {"LARECOMP_DLSSNR", "0", NULL},
    {"LARECOMP_TEX_HD", "1", NULL},
    {"LARECOMP_TEX_HD_ASYNC", "0", NULL},
    {"LARECOMP_SHADER_PREP", "0", NULL},
    {"LARECOMP_WORLD_PATH_FACE", "1", NULL},
    {"LARECOMP_WORLD_TERRAIN_FACE", "3", NULL},
    {"SCARLET_ROCK_FACE", "1", NULL},
    {"SCARLET_PAVEMENT_MM", "7", NULL},
    {"LARECOMP_WORLD_LED_SHOULDER", "1", NULL},
    {"LARECOMP_WORLD_LAMP_SHOULDER", "0.035", NULL},
    {"LARECOMP_WORLD_DIFFUSE_PHASE", "1", NULL},
    {"LARECOMP_WORLD_SWASH", "1", NULL},
    {"LARECOMP_FAR_BLUR", NULL, "-1"},
    {"LARECOMP_WORLD_ACTOR_FACING", NULL, "1"},
    {"LARECOMP_WORLD_SURF", "1", NULL},
    {"LARECOMP_WORLD_CAUSTICS", "1", NULL},
    {"LARECOMP_WORLD_GRASS_CLUSTERS", NULL, "1"},
    {"LARECOMP_WORLD_LEAF_TRANSMISSION", NULL, "0.25"},
    {"LARECOMP_WORLD_HAZE", "0.0", "0.75"},
    {"LARECOMP_WORLD_BEAMS", "0.0", "1.0"},
    {"LARECOMP_WORLD_RAIN_CLOUDS", "0.0", "0.85"},
    {"LARECOMP_WORLD_RAIN_WET", "0.65", NULL},
    {"LARECOMP_WORLD_WET", "0.0", NULL},
    {"LARECOMP_WORLD_PATH_BLEND", "1", NULL},
    {"LARECOMP_WORLD_PATH_HEIGHT", "1", NULL},
    {"LARECOMP_WORLD_ACTOR_RAMP", NULL, "0.72"},
    {"LARECOMP_WORLD_COAT", NULL, "1"},
    {"LARECOMP_WORLD_SKIN_IOR", NULL, "1.4"},
    {"LARECOMP_WORLD_DERMAL", NULL, "1"},
    {"LARECOMP_WORLD_TRANSMISSION", NULL, "1"},
    {"LARECOMP_WORLD_EYES", NULL, "1"},
    {"LARECOMP_WORLD_FABRIC", NULL, "1"},
    {"LARECOMP_WORLD_SOLAR_ARC", "1", NULL},
    {"LARECOMP_WORLD_SKY_PALETTE", NULL, "0.85"},
    {"LARECOMP_WORLD_DAY_KEY", "0.0", "0.085"},
    {"LARECOMP_WORLD_NIGHT_SHADOWS", "0.0", "0.8"},
};

static void option(const char *key, const char *value) {
    if (!value) return;
#ifdef _WIN32
    _putenv_s(key, value);
#else
    setenv(key, value, 1);
#endif
}

void pt_startup(void) {
    status.startup = g_settings.pt;
    // Keep diagnostic launches and scripted comparisons authoritative.
    status.external = getenv("LARECOMP_RAY_QUERY") || getenv("LARECOMP_RAY_WORLD") ||
                      getenv("LARECOMP_WORLD_PAINT") || getenv("LARECOMP_WORLD_SURFACES");
    PtOptions p = status.startup;
    if (status.external || !p.look) return;
    if (pt_status(true)->pack != PT_PACK_READY) {
        fprintf(stderr, "[pt] PBR texture check failed (%d), keeping standard rendering\n", status.pack);
        return;
    }
    bool painted = p.look == PT_PAINTED;
    for (size_t i = 0; i < sizeof preset / sizeof *preset; i++)
        option(preset[i].key, painted && preset[i].paint ? preset[i].paint : preset[i].base);
    char number[24];
    snprintf(number, sizeof number, "%d", p.paths);
    option("LARECOMP_WORLD_PATHS", number);
    snprintf(number, sizeof number, "%d", p.relief_mm);
    option("LARECOMP_WORLD_PATH_MM", number);
    bool rr = false;
#ifdef _WIN32
    rr = p.rr;
#endif
    option("LARECOMP_WORLD_RR", rr ? "1" : "0");
    option("LARECOMP_WORLD_RR_RAW", rr ? "1" : "0");
    if (rr) option("LARECOMP_WORLD_STEADY_LENS", "1");
    if (painted) {
        snprintf(number, sizeof number, "%d.%02d", p.paint_percent / 100, p.paint_percent % 100);
        option("LARECOMP_WORLD_PAINT", number);
        if (status.painted_maps) {
            option("LARECOMP_PAINTED_MATERIALS", PAINT "/Combined120");
            option("LARECOMP_PAINTED_NATIVE", "1");
            option("LARECOMP_WORLD_PAINT_TURF_MAP", PAINT "/Maps/TurfLevels.png");
            option("LARECOMP_WORLD_PAINT_EARTH_MAP", PAINT "/Maps/earthTile.png");
            option("LARECOMP_WORLD_PAINT_STONE_MAP", PAINT "/Maps/badlands.png");
            option("LARECOMP_WORLD_PAINT_SCRUB", "1");
            option("LARECOMP_WORLD_PAINT_RAISED_GRASS", "1");
            option("LARECOMP_WORLD_PAINT_TURF_RELIEF", "1");
        }
    }
    applied = true;
    applied_maps = painted && status.painted_maps;
    fprintf(stderr, "[pt] %s PT, paths %d, relief %d mm, RR requested %d, extra painted maps %d\n",
            painted ? "Painted" : "Realistic", p.paths, p.relief_mm, rr, painted && status.painted_maps);
}
