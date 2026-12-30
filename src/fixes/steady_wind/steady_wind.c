// steady_wind.c - the hook on the game's simulation of the wind (see steady_wind.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "steady_wind.h"

#include "wind_damping.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// The simulation's start, up to where it sets registers aside.
static constexpr uint32_t STEP_RVA = 0x35dbe0;
static constexpr uint8_t STEP_BYTES[] = {
        0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x70, 0x18, 0x55, 0x57, 0x41, 0x56, 0x48, 0x8d, 0xa8,
        0x68, 0xfc, 0xff, 0xff, 0x48, 0x81, 0xec, 0x80, 0x04, 0x00, 0x00,
    };

/// Where it takes the loss a frame from its setting (whose address is in there), and then the frame's time.
static constexpr uint32_t READ_RVA = 0x35e72a;
static constexpr uint8_t READ_BYTES[] = {
        0xf3, 0x41, 0x0f, 0x5c, 0x84, 0x8e, 0xb0, 0x44, 0xc4, 0x00, 0xf3, 0x0f, 0x11, 0x00, 0xf3, 0x0f, 0x10, 0x8b,
        0x7c, 0x03, 0x00, 0x00,
    };

/// The setting's values, one for each level of quality; which one the game takes makes no difference here.
#define LEVELS 4
static constexpr uint32_t LOSS_RVA = 0xc444b0;

/// Where a scene has the time of its frame, in seconds, and the longest the simulation goes by.
static constexpr size_t SCENE_FRAME_TIME = 0x37c;
static constexpr float LONGEST_FRAME_S = 0.05f;

/// The frame rate whose look grass has at any other: a matter of taste, chosen in the game (steady_wind.h).
static constexpr float LOOK_OF_FPS = 30.0f;

/// FUN_14035dbe0: moves the wind on by a frame.
///
/// @param scene  The scene.
/// @return 0.
typedef uint64_t WindStep(const uint8_t* scene);

static WindStep wind_step_detour;
static WindStep* g_real_wind_step;
static float* g_loss;
static WSModFileSwitch g_off_switch;

/// Replacement for FUN_14035dbe0 (see WindStep), on the main thread: the game's own, with the loss for this frame's
/// time in its setting.
///
/// @param scene  The scene.
/// @return What the game's returns.
static uint64_t wind_step_detour(const uint8_t* scene) {
    if (g_off_switch.on) {
        return g_real_wind_step(scene);
    }
    float frame_s;
    memcpy(&frame_s, scene + SCENE_FRAME_TIME, sizeof frame_s);
    if (frame_s > LONGEST_FRAME_S) {
        frame_s = LONGEST_FRAME_S;
    }
    float before[LEVELS];
    for (size_t i = 0; i < LEVELS; i++) {
        before[i] = g_loss[i];
        g_loss[i] = wsmod_wind_damping(before[i], LOOK_OF_FPS, frame_s);
    }
    static bool said;
    if (!said && frame_s > 0.0f) {
        said = true;
        wsmod_log("steady_wind: a frame took %.1f ms: %.4f of the wind's movement is lost in it, not %.4f",
                  (double)frame_s * 1000.0, (double)g_loss[0], (double)before[0]);
    }
    const uint64_t result = g_real_wind_step(scene);
    memcpy(g_loss, before, sizeof before);
    return result;
}

/// Listener: a frame is finished. Looks at the switch.
///
/// @param swap_chain  Not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    wsmod_file_switch_follow(&g_off_switch, GetTickCount64(),
                             "steady_wind: off: the game's own wind", "steady_wind: on again");
}

static const WSModD3D11Listener LISTENER = {.before_present = before_present};

/// Checks the simulation's code, then hooks it.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    g_loss = wsmod_game_image_rva_to_ptr(LOSS_RVA, LEVELS * sizeof *g_loss);
    if (!g_loss || !wsmod_game_image_matches(STEP_RVA, STEP_BYTES, sizeof STEP_BYTES) ||
        !wsmod_game_image_matches(READ_RVA, READ_BYTES, sizeof READ_BYTES)) {
        wsmod_log("steady_wind: the wind's code is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(STEP_RVA, (void*)wind_step_detour, (void**)&g_real_wind_step)) {
        wsmod_log("steady_wind: hooking the wind's code failed, nothing changed");
        return;
    }
    wsmod_log("steady_wind: grass bends in the wind as at %.0f FPS, at any frame rate", (double)LOOK_OF_FPS);
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\steady_wind_off") ||
        !wsmod_d3d11_listen("steady_wind", &LISTENER)) {
        wsmod_log("steady_wind: the frames cannot be watched: it cannot be turned off while the game runs");
    }
}

const WSModFeature wsmod_steady_wind_feature = {
        .name = "steady_wind",
        .enabled_by_default = true,
        .description =
        "# On by default. The game bends grass in the wind less the higher the frame rate: at 165 FPS about a\n"
        "# sixth as far as at 30. This has it bend as at 30 at any. While the game runs, creating the file\n"
        "# wsmod\\steady_wind_off in the game folder turns it off, to compare (deleting it turns it back on).\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
