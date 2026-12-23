// blob_draws.c - the hook on the blob shadows' draws (see blob_draws.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "blob_draws.h"

#include "shadow_switch.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>

static constexpr uint32_t DRAW_BLOBS_RVA = 0x364970;
static constexpr uint8_t DRAW_BLOBS_BYTES[] = {
        0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x78, 0x20, 0x55, 0x48, 0x8d, 0xa8, 0x08,
        0xfe, 0xff, 0xff, 0x48, 0x81, 0xec, 0xf0, 0x02, 0x00, 0x00,
    };

/// How long after the shadow map was last bound the blobs are left out: longer than any frame it is not bound in, and
/// than a hitch.
static constexpr uint64_t MAP_IN_USE_MS = 1000;

/// FUN_140364970: draws the blob shadow of each character listed for the scene's view (main thread).
///
/// @param scene      The scene.
/// @param passed_on  Handed on as it came.
/// @param kind       The kind of decal they are drawn as.
/// @return An HRESULT; 0 with no character listed.
typedef uint64_t DrawBlobs(uint8_t* scene, uint64_t passed_on, uint32_t kind);

static DrawBlobs draw_blobs_detour;
static DrawBlobs* g_real_draw_blobs;
static WSModFileSwitch g_off_switch;
// main thread
static bool g_map_bound; ///< The shadow map was bound...
static uint64_t g_map_bound_ms; ///< ...last then.

/// Replacement for FUN_140364970 (see DrawBlobs): nothing while the shadow map is in use, else the
/// game's.
///
/// @param scene      The scene.
/// @param passed_on  Handed on as it came.
/// @param kind       The kind of decal they are drawn as.
/// @return 0, or what the game's function returns.
static uint64_t draw_blobs_detour(uint8_t* scene, const uint64_t passed_on, const uint32_t kind) {
    const uint64_t now_ms = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("shadows: the blob shadows are %s", g_off_switch.on ? "drawn" : "left out again");
    }
    if (g_map_bound && now_ms - g_map_bound_ms < MAP_IN_USE_MS && !g_off_switch.on && !wsmod_shadow_switch_off()) {
        return 0;
    }
    return g_real_draw_blobs(scene, passed_on, kind);
}

/// Checks the bytes, then hooks it.
void wsmod_blob_draws_install() {
    if (!wsmod_game_image_matches(DRAW_BLOBS_RVA, DRAW_BLOBS_BYTES, sizeof DRAW_BLOBS_BYTES)) {
        wsmod_log("shadows: the blob shadows' code is not the build this knows; they are still drawn");
        return;
    }
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\skip_blobs_off", 1000);
    if (!wsmod_hook_install(DRAW_BLOBS_RVA, (void*)draw_blobs_detour, (void**)&g_real_draw_blobs)) {
        wsmod_log("shadows: hooking the blob shadows' draws failed; they are still drawn");
    }
}

/// Keeps the time; logs the first.
void wsmod_blob_draws_map_bound(const uint64_t now_ms) {
    if (!g_map_bound && g_real_draw_blobs) {
        wsmod_log("shadows: the game draws its shadow map: its blob shadows are left out while it does");
    }
    g_map_bound = true;
    g_map_bound_ms = now_ms;
}
