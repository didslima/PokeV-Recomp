// Exercise the actual parser/resolver/save path with isolated configuration files.
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "settings.h"

bool bind_settings_load(const char *key, const char *val) { (void)key; (void)val; return false; }
void bind_settings_save(FILE *file) { (void)file; }

int main(int argc, char **argv) {
    if (argc == 5 && !strcmp(argv[1], "video")) {  // the first start's preset by the GPU (vendor, name, preset after)
        // (a small host or a Steam Deck lowers or replaces it whatever the GPU: nothing to check there)
        if (SDL_GetNumLogicalCPUCores() < 8 || SDL_GetSystemRAM() < 15800 || settings_on_steam_deck()) return 0;
        settings_video_recommend((unsigned)strtoul(argv[2], NULL, 0), false, 16ull << 30, argv[3]);
        if (graphics_preset_current() != atoi(argv[4])) {
            fprintf(stderr, "%s: preset %d, not %s\n", argv[3], graphics_preset_current(), argv[4]);
            return 1;
        }
        assert(g_settings.video_rec == VREC_DONE);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "install-dirs")) {
        settings_load();
        assert(!strcmp(g_settings.game_dir_violet, "/SSD A/Violet"));
        assert(!strcmp(g_settings.game_dir_scarlet, "/SSD B/Scarlet"));
        assert(settings_save_checked());
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "upscaler-auto")) {  // "upscaler = auto" / no upscaler line: the GPU's default
        settings_load();
        assert(g_settings.upscaler_auto);
        settings_resolve_defaults(true);
        assert(g_settings.upscaler == UPSCALE_BILINEAR && g_default_upscaler == UPSCALE_BILINEAR);
        settings_resolve_defaults(false);
        assert(g_settings.upscaler == UPSCALE_SHARP);
        settings_save();  // (still "auto")
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "res-auto")) {  // "resolution = auto" / none: Match display on every GPU (Dynamic is no default yet)
        settings_load();
        assert(g_settings.res_auto);
        settings_resolve_defaults(true);
        assert(g_settings.res_mode == RES_MATCH && g_default_res_mode == RES_MATCH && g_gpu_integrated);
        settings_resolve_defaults(false);
        assert(g_settings.res_mode == RES_MATCH && !g_gpu_integrated);
        settings_save();  // (still "auto")
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "res-chosen")) {  // a saved resolution is kept on an integrated GPU
        settings_load();
        assert(!g_settings.res_auto);
        int mode = g_settings.res_mode;
        settings_resolve_defaults(true);
        assert(g_settings.res_mode == mode);
        settings_save();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "upscaler-chosen")) {  // a choice is kept on an integrated GPU
        settings_load();
        assert(!g_settings.upscaler_auto);
        settings_resolve_defaults(true);
        assert(g_settings.upscaler == UPSCALE_SHARP);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "colours")) {  // Cosmetics colour rows: palette names, #RRGGBB, older names
        settings_load();
        assert(g_settings.tunic.pick == 3);                                          // Yellow (older tunic) -> Gold
        assert(g_settings.hearts.pick == 9);                                         // Pink
        assert(g_settings.hair.pick == COL_CUSTOM && g_settings.hair.rgb == 0x12AB34);
        assert(g_settings.shield.pick == COL_DEFAULT);                               // unknown -> Default
        assert(g_settings.skin.pick == COL_RANDOM);
        settings_save();
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "rando-options")) {  // the New seed options (an opaque seed ID), kept as saved
        settings_load();
        assert(!strcmp(g_settings.rando_options, argv[2]));
        settings_save();
        return 0;
    }
    if (argc == 8 && !strcmp(argv[1], "world")) {  // World detail's parts: far objects, land, models, trees, buildings; world_detail
        settings_load();
        for (int i = 0; i < 5; i++) {
            if (g_settings.world_parts[i] != atoi(argv[2 + i]))
                fprintf(stderr, "part %d: %d, not %s\n", i, g_settings.world_parts[i], argv[2 + i]);
            assert(g_settings.world_parts[i] == atoi(argv[2 + i]));
        }
        assert(g_settings.world_detail == atoi(argv[7]));
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "fg-toggle")) {
        settings_load();
        assert(g_settings.frame_generation == atoi(argv[2]));
        assert(g_settings.taa == TAA_FSR2);
        g_settings.frame_generation = atoi(argv[3]);
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "net-toggle")) {  // Generic networking opt-in persistence: default 0, on/off roundtrip
        settings_load();
        assert(g_settings.net_enabled == (atoi(argv[2]) != 0));
        g_settings.net_enabled = (atoi(argv[3]) != 0);
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "shiny-toggles")) {  // Shiny Cheats' runtime options: independent, default off
        settings_load();
        int want = atoi(argv[2]), set = atoi(argv[3]);  // bit 0 Higher Shiny Rate, bit 1 Tera Raid Shiny Cheat
        assert(g_settings.sv_higher_shiny_rate == ((want & 1) != 0));
        assert(g_settings.sv_tera_raid_shiny == ((want & 2) != 0));
        g_settings.sv_higher_shiny_rate = (set & 1) != 0;
        g_settings.sv_tera_raid_shiny = (set & 2) != 0;
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "shiny-slots")) {  // Per-game Higher Shiny Rate isolation (bit 0 Violet, bit 1 Scarlet)
        settings_load();
        int want = atoi(argv[2]), set = atoi(argv[3]);
        assert(settings_sv_higher_shiny_rate_for(&g_settings, "violet") == ((want & 1) != 0));
        assert(settings_sv_higher_shiny_rate_for(&g_settings, "scarlet") == ((want & 2) != 0));
        assert(!settings_sv_higher_shiny_rate_for(NULL, "violet"));
        settings_set_sv_higher_shiny_rate_for(&g_settings, "violet", (set & 1) != 0);
        settings_set_sv_higher_shiny_rate_for(&g_settings, "scarlet", (set & 2) != 0);
        // Legacy global key stays deterministically synced as (violet || scarlet)
        assert(g_settings.sv_higher_shiny_rate == (((set & 1) != 0) || ((set & 2) != 0)));
        settings_save();
        return 0;
    }
    if (argc == 6 && !strcmp(argv[1], "shiny-rates")) {  // Per-game Higher Shiny Rate tiers (Violet & Scarlet)
        settings_load();
        int want_v = atoi(argv[2]), want_s = atoi(argv[3]);
        int set_v = atoi(argv[4]), set_s = atoi(argv[5]);
        int got_v = settings_sv_higher_shiny_rate_for(&g_settings, "violet")
                        ? settings_sv_shiny_rate_for(&g_settings, "violet") : 1;
        int got_s = settings_sv_higher_shiny_rate_for(&g_settings, "scarlet")
                        ? settings_sv_shiny_rate_for(&g_settings, "scarlet") : 1;
        assert(got_v == want_v);
        assert(got_s == want_s);
        // Re-enabling a slot via bool toggle after rate was set to 1 must restore default 64x without affecting the other slot.
        {
            Settings tmp = g_settings;
            settings_set_sv_shiny_rate_for(&tmp, "violet", 8);
            settings_set_sv_shiny_rate_for(&tmp, "scarlet", 1);
            assert(settings_sv_shiny_rate_for(&tmp, "scarlet") == 1 && !settings_sv_higher_shiny_rate_for(&tmp, "scarlet"));
            settings_set_sv_higher_shiny_rate_for(&tmp, "scarlet", true);
            assert(settings_sv_higher_shiny_rate_for(&tmp, "scarlet"));
            assert(settings_sv_shiny_rate_for(&tmp, "scarlet") == 64);
            assert(settings_sv_shiny_rate_for(&tmp, "violet") == 8);
        }
        settings_set_sv_shiny_rate_for(&g_settings, "violet", set_v);
        settings_set_sv_shiny_rate_for(&g_settings, "scarlet", set_s);
        settings_save();
        return 0;
    }
    if (argc == 6 && !strcmp(argv[1], "tower")) {  // Battle Tower: off by default; a mode out of range is the climb
        settings_load();
        assert(g_settings.battle_tower == (atoi(argv[2]) != 0) && g_settings.battle_tower_mode == atoi(argv[3]));
        g_settings.battle_tower = atoi(argv[4]) != 0;
        g_settings.battle_tower_mode = atoi(argv[5]);
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "nuzlocke-mark")) {  // the Nuzlocke mode's mark: on unless turned off
        settings_load();
        assert(g_settings.nuzlocke_watermark == (atoi(argv[2]) != 0));
        g_settings.nuzlocke_watermark = atoi(argv[3]) != 0;
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "iv-judge")) {  // the Boxes' Judge with numbers: off unless turned on
        settings_load();
        assert(g_settings.sv_iv_judge == (atoi(argv[2]) != 0));
        g_settings.sv_iv_judge = atoi(argv[3]) != 0;
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "trade-evo")) {  // trade evolutions by level: off unless turned on
        settings_load();
        assert(g_settings.sv_trade_evo_level == (atoi(argv[2]) != 0));
        g_settings.sv_trade_evo_level = atoi(argv[3]) != 0;
        settings_save();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "units")) {  // Pokédex units: auto / imperial / metric, anything else auto
        settings_load();
        assert(g_settings.units == atoi(argv[2]) && g_settings.units_asked == (atoi(argv[2]) != 0));
        g_settings.units = atoi(argv[3]);
        g_settings.units_asked = atoi(argv[3]) != 0;  // (asked: absent = not yet, for older files too)
        settings_save();
        return 0;
    }
    assert(argc == 3);
    settings_load();
    assert(!g_settings.upscaler_auto);
    assert(!strcmp(settings_language(), argv[1]));
    assert(!strcmp(g_settings.rando_seed, argv[2]));
    assert(g_settings.aspect == ASPECT_ORIGINAL);
    assert(g_settings.upscaler == UPSCALE_BILINEAR);
    assert(g_settings.prompts == PROMPTS_XBOX);
    assert(g_settings.volume == 1.25f);
    settings_save();
    return 0;
}
