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
#include "../../platform/game/outdoor_light.h"
#include "../../platform/game/picture_shaders.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../utils/shader_scan.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// what a shader is to us is noted on it (a Role)
static constexpr GUID ROLE_GUID = {
        .Data1 = 0x5b1f0c6e, .Data2 = 0x9a37, .Data3 = 0x4d82, .Data4 = {0xb4, 0x0e, 0x73, 0xc8, 0x1d, 0x96, 0x2a, 0xf5}
    };

/// What a pixel shader of the game's is to us.
typedef enum {
    ROLE_LIGHTS = 1, ///< Lighting that reads the sun's shadow map.
    ROLE_READS_LIGHT, ///< One of the first to read the finished light: the bloom's first step or the last color pass.
} Role;

#define OFF_SWITCH_PATH "wsmod\\godrays_off"
#define TUNE_PATH "wsmod\\godrays_tune.txt"

static WSModGodraysOptions g_options;
static WSModFileSwitch g_off_switch;
static ID3D11DeviceContext* g_context; // the game's immediate context, which it keeps for as long as it runs
static WSModD3D11MarkCache g_role_cache; // only touched on the thread that renders
static float g_reach_m; // how far from the camera beams are looked for
static float g_none_below_m; // up to this height above the player's feet there are none
static bool g_in_world; // the player's character is in the world

static float g_feet = INFINITY; // the height the player stands at, in the world, followed slowly
static uint64_t g_followed_ms;

static bool g_map_seen; ///< In this frame the light was drawn by the sun's shadow map,
static uint64_t g_map_ms; ///< and in the last that it was; 0: never.
/// For so long after that beams count as there: a frame can come without the world.
static constexpr uint64_t MAP_LASTS_MS = 1000;

static WSModFileText g_tune; // debug_tune's file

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
    else if (wsmod_picture_shader(bytecode, size) != WSMOD_PICTURE_NONE) {
        role = ROLE_READS_LIGHT;
    }
    if (role != 0) {
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &ROLE_GUID, &role, sizeof role);
    }
}

/// Follows the height the player stands at. While the world is drawn, as `shadows` reads it: not in a loading screen.
/// (By the time that passed: at a frame's second lighting draw that is none.)
static void follow_player() {
    const uint64_t now_ms = GetTickCount64();
    float at[3];
    if (wsmod_world_player_place(at)) {
        g_feet = wsmod_beam_height_follow(g_feet, at[1], (float)(now_ms - g_followed_ms) / 1000.0f);
    }
    g_followed_ms = now_ms;
}

/// How strong beams are by the light: how much it gives, and how high it stands.
///
/// @return 0 to 1; 1 for the game's own light.
static float by_the_light() {
    float to_light[3];
    const float share = wsmod_sky_light_share();
    return wsmod_sky_light_cast_from(to_light) ? share * wsmod_beam_height_share(to_light[1]) : share;
}

/// How much of the game's light the sun or moon has kept.
///
/// @return 0 to 1; 1 where the game has it.
static float kept_of_the_light() {
    float to_light[3];
    float kept;
    return wsmod_sky_light_games(to_light, &kept) ? kept : 1.0f;
}

/// Works the beams out, unless the camera is under water, where the game draws light shafts of its own.
///
/// @param context  The immediate context, at a lighting draw.
static void work_out(ID3D11DeviceContext* context) {
    follow_player();
    const uint8_t* scene = wsmod_world_scene();
    if (!scene || !isfinite(g_feet)) {
        return;
    }
    const bool under_water = wsmod_outdoor_light_of(scene)[WSMOD_SUN_BLOCK_UNDER_WATER] > 0.0f;
    if (under_water) {
        return;
    }
    float eye[3];
    memcpy(eye, scene + WSMOD_SCENE_EYE, sizeof eye);
    const WSModBeamFrame frame = {
            .feet_m = g_feet - eye[1], .light_share = by_the_light(), .light_kept = kept_of_the_light(),
        };
    wsmod_beam_passes_work_out(context, &frame);
}

/// Before each of the game's draws: works the beams out at the lighting, and adds them before the light is first read.
///
/// @param context  The immediate context.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* context) {
    if (!g_in_world || g_off_switch.on) {
        return nullptr;
    }
    uint32_t role;
    if (!wsmod_d3d11_mark_drawn(&g_role_cache, context, &ROLE_GUID, &role, sizeof role)) {
        return nullptr;
    }
    if (role == ROLE_LIGHTS) {
        g_map_seen = g_map_seen || wsmod_beam_passes_sees_map(context);
        work_out(context);
        return nullptr;
    }
    ID3D11ShaderResourceView* light = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 0, 1, &light);
    wsmod_beam_passes_add(context, light);
    WSMOD_RELEASE(light);
    return nullptr;
}

/// Hands a look to the passes: percentages become shares.
///
/// @param look  The look.
static void use_look(const WSModGodraysLook* look) {
    const WSModBeamLook passes = {
            .strength = (float)look->strength_percent / 100.0f, .reach_m = (float)look->reach_m,
            .haze = (float)look->haze_percent / 100.0f,
            .none_below_m = (float)look->none_below_m, .full_above_m = (float)look->full_above_m,
        };
    g_reach_m = passes.reach_m;
    g_none_below_m = passes.none_below_m;
    wsmod_beam_passes_set_look(&passes);
}

/// Uses what debug_tune's file has now.
static void read_tune_file() {
    WSModGodraysLook look;
    char error[160];
    if (!wsmod_godrays_look_read(g_tune.text, &look, error, sizeof error)) {
        wsmod_log("godrays: " TUNE_PATH " not used (%s)", error);
        return;
    }
    use_look(&look);
    wsmod_log("godrays: tuned: strength_percent %u, reach_m %u, haze_percent %u, none_below_m %u, full_above_m %u",
              look.strength_percent, look.reach_m, look.haze_percent, look.none_below_m, look.full_above_m);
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
    g_in_world = wsmod_world_player() != nullptr;
    if (g_options.debug_tune && wsmod_file_text_changed(&g_tune, now_ms)) {
        read_tune_file();
    }
    if (g_map_seen) {
        g_map_seen = false;
        g_map_ms = now_ms;
    }
    // not while the game draws no shadows: the light on things would turn with the sun for beams that cannot be, and
    // leap from it to the moon, as it is `shadows` that lets the light go out meanwhile
    const bool has_map = g_map_ms != 0 && now_ms - g_map_ms < MAP_LASTS_MS;
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_BEAMS, !g_off_switch.on && has_map);
    const bool shown = g_in_world && !g_off_switch.on && by_the_light() > 0.0f; // from a low sun there are none
    wsmod_scene_view_set_air_distance(shown ? g_reach_m : 0.0f, g_feet + g_none_below_m);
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
    wsmod_scene_view_set_air_distance(0.0f, 0.0f);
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
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH);
    (void)wsmod_file_text_init(&g_tune, TUNE_PATH);
    use_look(&g_options.look);
    if (wsmod_d3d11_listen("godrays", &LISTENER)) {
        wsmod_log("godrays: on%s%s", g_options.debug_tune ? ", debug_tune (" TUNE_PATH ")" : "",
                  g_options.debug_log_cost ? ", debug_log_cost" : "");
    }
}

const WSModFeature wsmod_godrays_feature = {
        .name = "godrays",
        .enabled_by_default = true,
        .description = WSMOD_GODRAYS_DESCRIPTION,
        .default_settings = WSMOD_GODRAYS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_GODRAYS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_GODRAYS_KEYS,
        .apply = apply,
    };
