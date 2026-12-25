// bone_matrices.c - the hook on the function that works a bone's matrix out (see bone_matrices.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "bone_matrices.h"

#include "bone_matrix.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/// Its start, to where it has set the numbers aside it reads back first: the 0 at the end of each row.
static constexpr uint32_t MAKE_MATRIX_RVA = 0x2f13d0;
static constexpr uint8_t MAKE_MATRIX_BYTES[] = {
        0x48, 0x8b, 0xc4, 0x48, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00, 0xf3, 0x0f, 0x10, 0x05, 0x76, 0x8b, 0x88, 0x00,
        0x0f, 0x29, 0x70, 0xe8, 0x0f, 0x29, 0x78, 0xd8, 0xc7, 0x44, 0x24, 0x0c, 0x00, 0x00, 0x00, 0x00,
    };

/// FUN_1402f13d0: works a bone's matrix out.
///
/// @param bone  The bone.
typedef void MakeMatrix(uint8_t* bone);

static MakeMatrix make_matrix_detour;
static MakeMatrix* g_real_make_matrix;
static WSModFileSwitch g_off_switch;
static atomic_bool g_off; ///< The switch, for the job system's threads (main thread writes).

/// Replacement for FUN_1402f13d0 (see MakeMatrix), on any thread: ours, or the game's while switched off.
///
/// @param bone  The bone.
static void make_matrix_detour(uint8_t* bone) {
    if (atomic_load_explicit(&g_off, memory_order_relaxed)) {
        g_real_make_matrix(bone);
        return;
    }
    wsmod_bone_matrix_make(bone);
}

/// Once a frame, as the world's shadow map is due: looks at the switch.
///
/// @param rendered  Whether the map is rendered in this frame (not used).
static void frame_starts([[maybe_unused]] const bool rendered) {
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        atomic_store_explicit(&g_off, g_off_switch.on, memory_order_relaxed);
        wsmod_log("bone_matrices: %s", g_off_switch.on ? "off: the game works them out" : "on again");
    }
}

/// Checks the function's start, then hooks it.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches(MAKE_MATRIX_RVA, MAKE_MATRIX_BYTES, sizeof MAKE_MATRIX_BYTES)) {
        wsmod_log("bone_matrices: the bones' code is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(MAKE_MATRIX_RVA, (void*)make_matrix_detour, (void**)&g_real_make_matrix)) {
        wsmod_log("bone_matrices: hooking the bones' code failed, nothing changed");
        return;
    }
    wsmod_log("bone_matrices: the bones' matrices are worked out by WSMod's own function");
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\bone_matrices_off") ||
        !wsmod_scene_view_watch_shadows(frame_starts)) {
        wsmod_log("bone_matrices: the frames cannot be watched: it cannot be turned off while the game runs");
    }
}

const WSModFeature wsmod_bone_matrices_feature = {
        .name = "bone_matrices",
        .enabled_by_default = true,
        .description =
        "# Experimental, on by default. For every bone of every character that moves the game works out a matrix, in\n"
        "# a way that makes the processor wait for its own memory. This works out the same numbers without the wait.\n"
        "# While the game runs, creating the file wsmod\\bone_matrices_off in the game folder turns it off, to\n"
        "# compare (deleting it turns it back on).\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
