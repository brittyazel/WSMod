// weather.c - following the files and the time, and the frame's draws (see weather.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "weather.h"

#include "options.h"
#include "weather_effects/rain_drawing.h"
#include "weather_effects/rain_fall.h"
#include "weather_effects/roofs.h"
#include "weather_effects/sky_weather.h"
#include "zone_forecast/weather_file.h"
#include "zone_forecast/weather_state.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/files.h"
#include "../../platform/game/lighting_shaders.h"
#include "../../platform/game/outdoor_light.h"
#include "../../platform/game/picture_shaders.h"
#include "../../platform/game/sky_things.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <math.h>
#include <stdint.h>

#define FILE_PATH "wsmod\\weather.txt"
#define TUNE_PATH "wsmod\\weather_tune.txt"
#define OFF_SWITCH_PATH "wsmod\\weather_off"

// what a shader is to us is noted on it (a Role)
static constexpr GUID ROLE_GUID = {
        .Data1 = 0x2f7a91d4, .Data2 = 0x60be, .Data3 = 0x4c1b, .Data4 = {0x8e, 0x53, 0x1a, 0xd7, 0x46, 0x0c, 0xb9, 0x72}
    };

/// What a pixel shader of the game's is to us.
typedef enum {
    ROLE_LIGHTS = 1, ///< The sun's and sky's lighting, which reads the solid world's depth.
    ROLE_READS_LIGHT, ///< One of the first to read the finished light.
} Role;

// all on the thread that renders, but for g_options
static WSModWeatherOptions g_options;
static WSModRainLook g_look;
static WSModFileText g_file;
static WSModFileText g_tune;
static WSModFileSwitch g_off_switch;
static uint64_t g_last_ms;
static ID3D11DeviceContext* g_context;
static WSModD3D11MarkCache g_role_cache;
static bool g_roofs_worked; ///< In this frame.
static uint32_t g_roofs_taken; ///< The version of the map of roofs that the graphics card has; 0: none.
static uint64_t g_next_log_ms;

/// Has every region get the weather the file asks for now, and logs it.
static void use_file() {
    WSModWeatherWish wish;
    const bool asks = wsmod_weather_file_read(g_file.text, &wish);
    for (WSModWeatherRegion region = 0; region < WSMOD_WEATHER_REGIONS; region++) {
        wsmod_weather_wish(WSMOD_WEATHER_BY_FILE, region, asks ? &wish : nullptr);
    }
    if (asks) {
        wsmod_log("weather: %.0f%% clouds and %.0f%% rain in %.0f seconds", (double)wish.to.clouds * 100.0,
                  (double)wish.to.rain * 100.0, (double)wish.seconds);
    }
    else if (g_file.text[0]) {
        wsmod_log("weather: " FILE_PATH " not understood (clear, clouds, rain, rain 50, or rain 50 5)");
    }
    else {
        wsmod_log("weather: the file is gone, it clears up");
    }
}

/// Uses what debug_tune's file has now.
static void use_tune_file() {
    char error[160];
    if (!wsmod_weather_look_read(g_tune.text, &g_look, error, sizeof error)) {
        wsmod_log("weather: " TUNE_PATH " not used (%s)", error);
        return;
    }
    wsmod_log("weather: tuned: %.0f drops, opacity %.2f, %.0f mm wide, %.2f m long, %.1f m/s, slant %.2f, from %.1f m, "
              "light %.2f; %.0f splashes, %.0f mm, opacity %.2f", (double)g_look.drops, (double)g_look.opacity, (double)g_look.width_m * 1000.0,
              (double)g_look.length_m, (double)g_look.speed, (double)g_look.slant, (double)g_look.near_m,
              (double)g_look.light, (double)g_look.splashes, (double)g_look.splash_m * 1000.0,
              (double)g_look.splash_opacity);
}

/// How hard it rains to be drawn: from inside a room too, once roofs are known.
///
/// @return 0 to 1.
static float rain_to_draw() {
    return wsmod_sky_weather_rain(wsmod_roofs_map(nullptr) != nullptr);
}

/// Goes on with the map of roofs, once a frame.
static void work_on_roofs() {
    const uint8_t* scene = wsmod_world_scene();
    float player[3];
    if (g_roofs_worked || !scene || !wsmod_world_player_place(player)) {
        return;
    }
    g_roofs_worked = true;
    float slant[2];
    wsmod_rain_slant(&g_look, slant);
    wsmod_roofs_work(scene, player, slant, GetTickCount64());
}

/// The map of roofs, once the graphics card has it too.
///
/// @param context  The immediate context.
/// @return It, or nullptr.
static const WSModRoofMap* roofs_to_draw(ID3D11DeviceContext* context) {
    uint32_t version = 0;
    const WSModRoofMap* roofs = wsmod_roofs_map(&version);
    if (!roofs) {
        return nullptr;
    }
    if (version != g_roofs_taken) {
        if (!wsmod_rain_drawing_take_roofs(context, roofs)) {
            return nullptr;
        }
        g_roofs_taken = version;
    }
    return roofs;
}

/// Logs what the map of roofs costs, now and then.
///
/// @param now_ms  The time.
static void log_cost(const uint64_t now_ms) {
    if (now_ms < g_next_log_ms) {
        return;
    }
    unsigned maps;
    const double took_ms = wsmod_roofs_took_ms(&maps);
    if (g_next_log_ms != 0 && maps > 0) {
        wsmod_log("weather: %u maps of roofs in 10 s, %.2f ms of the main thread each", maps, took_ms / maps);
    }
    g_next_log_ms = now_ms + WSMOD_LOG_INTERVAL_MS;
}

/// Draws the frame's rain, unless there is none, or the camera is under water.
///
/// @param context  The immediate context, at a draw that reads the finished light.
/// @param light    That draw's view of the light.
static void draw_rain(ID3D11DeviceContext* context, ID3D11ShaderResourceView* light) {
    const float rain = rain_to_draw();
    if (!(rain > 0.0f)) {
        return;
    }
    const UINT height = wsmod_rain_drawing_ready(light);
    const uint8_t* scene = wsmod_world_scene();
    WSModOutdoorLight around;
    if (height == 0 || !scene || !wsmod_outdoor_light_get(&around) ||
        around.block[WSMOD_SUN_BLOCK_UNDER_WATER] > 0.0f) {
        return;
    }
    float in_drops[3];
    wsmod_rain_light(around.block, in_drops);
    float player[3] = {};
    const bool has_player = wsmod_world_player_place(player);
    const WSModRainView view = {
            .to_clip = (const float*)(scene + WSMOD_SCENE_TO_CLIP), .eye = (const float*)(scene + WSMOD_SCENE_EYE),
            .player = player, .light = in_drops, .height = height,
            .roofs = roofs_to_draw(context),
        };
    WSModRainRows rows;
    WSModRainAmount amount = wsmod_rain_rows(&g_look, rain, &view, &rows);
    if (!has_player) {
        amount.splashes = 0;
    }
    wsmod_rain_drawing_draw(context, light, &rows, amount);
}

/// When the game makes a pixel shader: notes on it what it is to us.
///
/// @param device    Unused.
/// @param bytecode  Its bytecode.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    uint32_t role = 0;
    if (wsmod_lighting_shader(bytecode, size).role == WSMOD_LIGHTING_SUN_DEPTH) {
        role = ROLE_LIGHTS;
    }
    else if (wsmod_picture_shader(bytecode, size) != WSMOD_PICTURE_NONE) {
        role = ROLE_READS_LIGHT;
    }
    if (role != 0) {
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &ROLE_GUID, &role, sizeof role);
    }
}

/// Before each of the game's draws: keeps the depth at the lighting, and draws the rain before the light is first read.
///
/// @param context  The immediate context.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* context) {
    if (!(wsmod_sky_weather_rain(true) > 0.0f)) {
        return nullptr; // a fine day costs nothing
    }
    work_on_roofs(); // at the frame's first draw: the thread has until its end
    uint32_t role;
    if (!wsmod_d3d11_mark_drawn(&g_role_cache, context, &ROLE_GUID, &role, sizeof role)) {
        return nullptr;
    }
    if (role == ROLE_LIGHTS) {
        wsmod_rain_drawing_keep_depth(context);
        return nullptr;
    }
    ID3D11ShaderResourceView* light = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 0, 1, &light);
    draw_rain(context, light);
    WSMOD_RELEASE(light);
    return nullptr;
}

/// Once a frame: looks at the files and the switch, and moves the weather and the rain on.
///
/// @param swap_chain  Not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    static constexpr float LONGEST_STEP = 0.1f; // a loading screen is no part of a shower
    const uint64_t now_ms = GetTickCount64();
    const float seconds = fminf((float)(now_ms - g_last_ms) / 1000.0f, LONGEST_STEP);
    g_last_ms = now_ms;
    wsmod_sky_things_age();
    wsmod_file_switch_follow(&g_off_switch, now_ms, "weather: off (" OFF_SWITCH_PATH " is there)", "weather: back on");
    if (wsmod_file_text_changed(&g_file, now_ms)) {
        use_file();
    }
    if (g_options.debug_tune && wsmod_file_text_changed(&g_tune, now_ms)) {
        use_tune_file();
    }
    wsmod_roofs_frame_end();
    g_roofs_worked = false;
    if (g_options.debug_log_cost) {
        log_cost(now_ms);
    }
    wsmod_rain_fall(&g_look, rain_to_draw(), seconds);
    wsmod_sky_weather_frame_end();
    wsmod_rain_drawing_frame_end(g_context);
    wsmod_weather_step(seconds);
    wsmod_sky_weather_show(!g_off_switch.on);
}

/// When the game makes its device.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context = immediate;
    wsmod_rain_drawing_device_made(device, wsmod_d3d11_context1(immediate), g_options.debug_log_cost);
}

/// When the game replaces its device: there is no more weather, as nothing more is told.
static void device_lost() {
    g_context = nullptr;
    wsmod_sky_weather_show(false);
    wsmod_roofs_frame_end();
    wsmod_rain_drawing_frame_end(nullptr);
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw, .before_present = before_present,
    };

/// Reads the settings, hooks in, and asks to be told about the game's draws and frames.
///
/// @param settings  The [weather] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_weather_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("weather: [weather] rejected, nothing changed (%s)", error);
        return;
    }
    g_look = g_options.look;
    if (!wsmod_file_text_init(&g_file, FILE_PATH) || !wsmod_sky_weather_install()) {
        wsmod_log("weather: nothing changed");
        return;
    }
    (void)wsmod_roofs_start(); // else: it rains through them
    // else: never there
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH);
    (void)wsmod_file_text_init(&g_tune, TUNE_PATH);
    if (wsmod_d3d11_listen("weather", &LISTENER)) {
        wsmod_log("weather: on in Galeras, as " FILE_PATH " says%s", g_options.debug_tune ? ", debug_tune" : "");
    }
}

const WSModFeature wsmod_weather_feature = {
        .name = "weather",
        .enabled_by_default = false,
        .description = WSMOD_WEATHER_DESCRIPTION,
        .default_settings = WSMOD_WEATHER_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_WEATHER_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_WEATHER_KEYS,
        .apply = apply,
    };
