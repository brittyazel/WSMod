// test_render_stage.c - who is told at which step of the main pass (src/platform/game/render_stage.c)
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "platform/game/image.h"
#include "platform/game/render_stage.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <string.h>

typedef uint64_t RenderStage(void* helper, int32_t stage);

static RenderStage* g_detour; ///< What it was hooked with.
static unsigned g_hooks;
static bool g_known; ///< The calls are those of this build.
static uint32_t g_site; ///< Where the call being made returns to.
static char g_order[16]; ///< Who ran: s and h the two steps' functions, g the game's.

/// Notes who ran.
///
/// @param who  The letter.
static void ran(const char who) {
    const size_t length = strlen(g_order);
    CHECK(length + 1 < sizeof g_order);
    g_order[length] = who;
}

/// The game's function.
static uint64_t game_stage([[maybe_unused]] void* helper, const int32_t stage) {
    ran('g');
    return (uint64_t)stage + 100;
}

static void solid_drawn() {
    ran('s');
}

static void haze_laid() {
    ran('h');
}

/// All of the function, and the calls once they are known: `mov edx, <stage>` tells which each is.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t length) {
    const uint8_t* expected = bytes;
    CHECK(length > 4);
    if (rva == 0x3603c0 || rva == 0x36073d) {
        CHECK(expected[0] == 0xba && expected[1] == (rva == 0x3603c0 ? 1 : 10));
        return g_known;
    }
    return rva == 0x25a310;
}

/// Where the call being made returns to.
uint32_t wsmod_game_image_rva_of([[maybe_unused]] const void* address) {
    return g_site;
}

/// Keeps the detour.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x25a310);
    g_hooks++;
    g_detour = (RenderStage*)detour;
    *original = (void*)game_stage;
    return true;
}

/// Says nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// Makes a call of the game's.
///
/// @param site   Where it returns to.
/// @param stage  The stage.
/// @return Who ran, in order.
static const char* call(const uint32_t site, const int32_t stage) {
    memset(g_order, 0, sizeof g_order);
    g_site = site;
    CHECK(g_detour(nullptr, stage) == (uint64_t)stage + 100);
    return g_order;
}

int main() {
    CHECK(!wsmod_render_stage_watch(WSMOD_STAGE_HAZE_LAID, haze_laid) && g_hooks == 0); // another build
    g_known = true;
    CHECK(wsmod_render_stage_watch(WSMOD_STAGE_HAZE_LAID, haze_laid));
    CHECK(wsmod_render_stage_watch(WSMOD_STAGE_SOLID_DRAWN, solid_drawn) && g_hooks == 1);
    // each before the game's step, and only at its own
    CHECK(strcmp(call(0x3603cb, 1), "sg") == 0);
    CHECK(strcmp(call(0x360748, 10), "hg") == 0);
    CHECK(strcmp(call(0x360672, 9), "g") == 0); // the haze is still to come
    CHECK(strcmp(call(0x123456, 10), "g") == 0); // another picture's
    for (int i = 0; i < 3; i++) {
        CHECK(wsmod_render_stage_watch(WSMOD_STAGE_HAZE_LAID, haze_laid));
    }
    CHECK(!wsmod_render_stage_watch(WSMOD_STAGE_HAZE_LAID, haze_laid)); // no room
    return check_report();
}
