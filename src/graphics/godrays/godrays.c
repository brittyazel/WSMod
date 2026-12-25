// godrays.c - finding the draws beams are worked out and added at (see godrays.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "godrays.h"

#include "beam_height.h"
#include "beam_passes.h"
#include "options.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/files.h"
#include "../../platform/game/character_list.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/log.h"
#include "../../utils/shader_scan.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// what a shader is to us is noted on it (a Role)
static constexpr GUID ROLE_GUID = {
        .Data1 = 0x5b1f0c6e, .Data2 = 0x9a37, .Data3 = 0x4d82, .Data4 = {0xb4, 0x0e, 0x73, 0xc8, 0x1d, 0x96, 0x2a, 0xf5}
    };

/// What a pixel shader of the game's is to us.
typedef enum {
    ROLE_LIGHTS = 1, ///< Lighting that reads the sun's shadow map.
    ROLE_READS_LIGHT, ///< One of the first to read the finished light: the bloom's first step or the last colour pass.
} Role;

// the DXBC checksums (bytes 4-19 of the bytecode) of WorldPS#0, WorldPS#1 and Downsample1_2PS#1
static constexpr size_t CHECKSUM_AT = 4;
static constexpr size_t CHECKSUM_SIZE = 16;
static const uint8_t READS_LIGHT[][CHECKSUM_SIZE] = {
        {0x37, 0x59, 0x7e, 0x1d, 0x35, 0xd6, 0x2f, 0xfb, 0x82, 0xf3, 0x51, 0x27, 0x56, 0xde, 0x34, 0xcc},
        {0xbd, 0x07, 0x61, 0x45, 0xc7, 0xce, 0xbc, 0x46, 0xe8, 0x56, 0x2e, 0x66, 0xf8, 0x8d, 0x91, 0x34},
        {0xff, 0x35, 0x7c, 0xe0, 0xe5, 0x32, 0x71, 0x37, 0xe1, 0xae, 0x4c, 0xee, 0x88, 0x1d, 0x7b, 0x05},
    };

#define OFF_SWITCH_PATH "wsmod\\godrays_off"
#define TUNE_PATH "wsmod\\godrays_tune.txt"
static constexpr uint64_t SWITCH_INTERVAL_MS = 250;
/// The most of debug_tune's file that is read.
static constexpr size_t MAX_TUNE_TEXT = 1024;

static WSModGodraysOptions g_options;
static WSModFileSwitch g_off_switch;
static ID3D11DeviceContext* g_context; // the game's immediate context, which it keeps for as long as it runs
static WSModD3D11MarkCache g_role_cache; // only touched on the thread that renders
static WSModBeamLook g_look; // the look chosen, in full light
static float g_sunlight = 1.0f; // how strong beams are by the light: how much it gives, and how high it stands
static float g_reach_m; // how far from the camera beams are looked for
static bool g_in_world; // the player's character is in the world

static float g_feet = INFINITY; // the height the player stands at, in the world, followed slowly
static uint64_t g_followed_ms;
static bool g_followed; // in this frame
static constexpr float FOLLOW_MS = 1500.0f; // how slowly
static constexpr float FOLLOW_MOST_M = 20.0f; // it is never further off than this: in a long fall, or another place

static char g_tune_text[MAX_TUNE_TEXT]; // debug_tune's file as it was last read; empty for none
static uint64_t g_next_tune_ms;

/// When the game makes a pixel shader: notes on it what it is to us.
///
/// @param device    Unused.
/// @param bytecode  Its bytecode.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    uint32_t role = 0;
    if (wsmod_shader_scan_compares(bytecode, size)) {
        role = ROLE_LIGHTS;
    }
    else if (bytecode && size >= CHECKSUM_AT + CHECKSUM_SIZE) {
        const uint8_t* checksum = (const uint8_t*)bytecode + CHECKSUM_AT;
        for (size_t i = 0; i < sizeof READS_LIGHT / sizeof READS_LIGHT[0]; i++) {
            if (memcmp(checksum, READS_LIGHT[i], CHECKSUM_SIZE) == 0) {
                role = ROLE_READS_LIGHT;
            }
        }
    }
    if (role != 0) {
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &ROLE_GUID, &role, sizeof role);
    }
}

/// Follows the height the player stands at, once a frame and slowly, so that the beams do not bob as they jump. At a
/// draw, where the game itself reads the characters' models (wsmod_character_box).
static void follow_player() {
    const uint8_t* player = wsmod_scene_view_player();
    float min[3];
    float max[3];
    if (g_followed || !player || !wsmod_character_box(player, 0.0f, min, max)) {
        return;
    }
    g_followed = true;
    const uint64_t now_ms = GetTickCount64();
    const float passed = (float)(now_ms - g_followed_ms) / FOLLOW_MS;
    const float feet = min[1];
    const float followed = isfinite(g_feet) ? g_feet + (feet - g_feet) * (1.0f - expf(-passed)) : feet;
    g_feet = fminf(fmaxf(followed, feet - FOLLOW_MOST_M), feet + FOLLOW_MOST_M);
    g_followed_ms = now_ms;
}

/// Before each of the game's draws: works the beams out at the lighting, and adds them before the light is first read.
///
/// @param c  The immediate context.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (!g_in_world || g_off_switch.on) {
        return nullptr;
    }
    ID3D11PixelShader* shader = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &shader, nullptr, nullptr);
    uint32_t role = 0;
    const bool ours = wsmod_d3d11_mark_cached(&g_role_cache, (ID3D11DeviceChild*)shader, &ROLE_GUID, &role,
                                              sizeof role);
    WSMOD_RELEASE(shader);
    if (!ours) {
        return nullptr;
    }
    if (role == ROLE_LIGHTS) {
        follow_player();
        const uint8_t* scene = wsmod_scene_view_world();
        if (scene && isfinite(g_feet)) {
            float eye[3];
            float under_water_m;
            memcpy(eye, scene + WSMOD_SCENE_EYE, sizeof eye);
            memcpy(&under_water_m, scene + WSMOD_SCENE_UNDER_WATER, sizeof under_water_m);
            if (!(under_water_m > 0)) { // the game draws light shafts of its own there
                wsmod_beam_passes_work_out(c, g_feet - eye[1]);
            }
        }
        return nullptr;
    }
    ID3D11ShaderResourceView* light = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 0, 1, &light);
    wsmod_beam_passes_add(c, light);
    WSMOD_RELEASE(light);
    return nullptr;
}

/// How strong beams are by the light.
///
/// @return 0 to 1; 1 for the game's own light.
static float by_the_light() {
    float to_light[3];
    const float share = wsmod_sky_light_share();
    return wsmod_sky_light_cast_from(to_light) ? share * wsmod_beam_height_share(to_light[1]) : share;
}

/// Hands the look to the passes, as strong as the light is now.
static void send_look() {
    WSModBeamLook passes = g_look;
    passes.strength *= g_sunlight;
    wsmod_beam_passes_set_look(&passes);
}

/// Hands a look to the passes: percentages become shares.
///
/// @param look  The look.
static void use_look(const WSModGodraysLook* look) {
    const WSModBeamLook passes = {
            .strength = (float)look->strength_percent / 100.0f, .reach_m = (float)look->reach_m,
            .haze = (float)look->haze_percent / 100.0f,
            .none_below_m = (float)look->none_below_m, .full_above_m = (float)look->full_above_m,
            .only = look->show_only ? 1.0f : 0.0f,
        };
    g_look = passes;
    g_reach_m = passes.reach_m;
    send_look();
}

/// Reads debug_tune's file now and then, and uses it when it has changed.
///
/// @param now_ms  The time.
static void read_tune_file(const uint64_t now_ms) {
    if (now_ms < g_next_tune_ms) {
        return;
    }
    g_next_tune_ms = now_ms + SWITCH_INTERVAL_MS;
    char path[WSMOD_MAX_PATH];
    char* text = nullptr;
    if (wsmod_files_install_path(TUNE_PATH, path, sizeof path) && wsmod_files_exists(path)) {
        text = wsmod_files_read_text(path);
    }
    const char* now = text && strlen(text) < MAX_TUNE_TEXT ? text : "";
    if (strcmp(now, g_tune_text) != 0) {
        strcpy(g_tune_text, now);
        WSModGodraysLook look;
        char error[160];
        if (wsmod_godrays_look_read(now, &look, error, sizeof error)) {
            use_look(&look);
            wsmod_log("godrays: tuned: strength_percent %u, reach_m %u, haze_percent %u, none_below_m "
                      "%u, full_above_m %u%s",
                      look.strength_percent, look.reach_m, look.haze_percent, look.none_below_m, look.full_above_m,
                      look.show_only ? ", show_only" : "");
        }
        else {
            wsmod_log("godrays: " TUNE_PATH " not used (%s)", error);
        }
    }
    free(text);
}

/// At the end of each frame: looks for the files, and whether the player is in the world.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    if (!g_context) {
        return;
    }
    wsmod_beam_passes_frame_end(g_context);
    const uint64_t now_ms = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("godrays: %s", g_off_switch.on ? "off (" OFF_SWITCH_PATH " is there)" : "back on");
    }
    g_in_world = wsmod_scene_view_player() != nullptr;
    g_followed = false;
    if (g_options.debug_tune) {
        read_tune_file(now_ms);
    }
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_BEAMS, !g_off_switch.on);
    if (by_the_light() != g_sunlight) {
        g_sunlight = by_the_light();
        send_look();
    }
    const bool shown = g_in_world && !g_off_switch.on && g_sunlight > 0.0f; // under a high sun there are none
    wsmod_scene_view_set_air_distance(shown ? g_reach_m : 0.0f);
}

/// When the game makes its device: kept for the passes.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context = immediate;
    wsmod_beam_passes_device_made(device, wsmod_d3d11_context1(immediate), g_options.debug_log_cost);
}

/// When the game replaces its device: the old context is not used again, and there are no more beams.
static void device_lost() {
    g_context = nullptr;
    wsmod_scene_view_set_air_distance(0.0f);
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_BEAMS, false);
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw, .before_present = before_present,
    };

/// Reads the settings and asks to be told about the game's device.
///
/// @param settings  The [godrays] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_godrays_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("godrays: [godrays] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_scene_view_known()) {
        wsmod_log("godrays: the scene's code is not the build this knows, nothing changed");
        return;
    }
    // else: never there
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH, SWITCH_INTERVAL_MS);
    use_look(&g_options.look);
    if (wsmod_d3d11_listen("godrays", &LISTENER)) {
        wsmod_log("godrays: on%s%s", g_options.debug_tune ? ", debug_tune (" TUNE_PATH ")" : "",
                  g_options.debug_log_cost ? ", debug_log_cost" : "");
    }
}

const WSModFeature wsmod_godrays_feature = {
        .name = "godrays",
        .enabled_by_default = false,
        .description = WSMOD_GODRAYS_DESCRIPTION,
        .default_settings = WSMOD_GODRAYS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_GODRAYS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_GODRAYS_KEYS,
        .apply = apply,
    };
