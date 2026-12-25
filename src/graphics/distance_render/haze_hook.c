// haze_hook.c - see haze_hook.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "haze_hook.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <string.h>

/// FUN_140262750: writes a scene's fog into a draw's constants (any thread that draws).
///
/// @param block      The scene's block, the one its sun is in.
/// @param constants  Receives them.
/// @param view       The camera.
typedef void WriteFog(const float* block, float* constants, const void* view);
static constexpr uint32_t WRITE_FOG_RVA = 0x262750;
#define WRITE_FOG_START \
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 30 F3 0F 10 89 BC 02 00 00 F3 0F 10 81 B8 02 00 00"

static WriteFog write_fog_detour;
static WriteFog* g_real_write_fog;

static bool g_thin; ///< False: the game's own haze.
static bool g_land;

/// Replacement for FUN_140262750 (see WriteFog): the game's, with a changed copy of the block. Threads that record
/// draws come here too; what they read changes only between frames.
///
/// @param block      The scene's block.
/// @param constants  Passed through.
/// @param view       Passed through.
static void write_fog_detour(const float* block, float* constants, const void* view) {
    if (!g_thin) {
        g_real_write_fog(block, constants, view);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_haze_thin(changed, g_land);
    g_real_write_fog(changed, constants, view);
}

/// Checks the bytes, then hooks them.
bool wsmod_haze_hook_install() {
    if (!wsmod_game_image_matches_pattern(WRITE_FOG_RVA, WRITE_FOG_START)) {
        wsmod_log("distance_render: the haze's code is not the build this knows, nothing changed");
        return false;
    }
    if (!wsmod_hook_install(WRITE_FOG_RVA, (void*)write_fog_detour, (void**)&g_real_write_fog)) {
        wsmod_log("distance_render: could not hook the haze, nothing changed");
        return false;
    }
    return true;
}

/// From the next draw on.
void wsmod_haze_hook_set(const bool thin, const bool land) {
    g_thin = thin;
    g_land = land;
}
