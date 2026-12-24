// light_targets.c - the hook that changes the light targets' format (see light_targets.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "light_targets.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>

// the Direct3D 11 renderer's create-target method (slot 11 of its vtable), and its first bytes
static constexpr uint32_t CREATE_TARGET_RVA = 0x27b1d0;
static const uint8_t CREATE_TARGET_BYTES[] = {
        0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57,
    };

// where the calls that make the three light targets return to, in FUN_140254810
static constexpr uint32_t LIGHT_CALL_RETURNS[] = {0x254907, 0x254955, 0x2549a3};
// what each has there: the call itself (call [r10+0x58]) in the 4 bytes before, then mov ebx,eax and test eax,eax
static const uint8_t LIGHT_CALL_BYTES[] = {0x41, 0xff, 0x52, 0x58, 0x8b, 0xd8, 0x85, 0xc0};
static constexpr uint32_t LIGHT_CALL_SIZE = 4;

// the engine's own numbers for the formats
static constexpr int32_t ENGINE_BGRA8 = 0;
static constexpr int32_t ENGINE_RGBA16_FLOAT = 0x12;

/// The create-target method. `flag` and the two after it are passed on as they are.
///
/// @param renderer  The renderer.
/// @param width     The target's width in pixels.
/// @param height    Its height.
/// @param mips      Its mip levels.
/// @param format    Its format, by the engine's number.
/// @param usage     How it is used, by the engine's number (5: drawn into and read).
/// @param target    Receives the engine's texture object.
/// @return An HRESULT.
typedef int32_t WINAPI CreateTarget(void* renderer, int32_t width, int32_t height, int32_t mips, int32_t format,
                                    int32_t usage, int32_t flag, int32_t unknown_8, int32_t unknown_9,
                                    void** target);

static CreateTarget* g_real_create_target;
static CreateTarget create_target_detour;

static atomic_bool g_stopped;
static atomic_bool g_said_made;
static atomic_bool g_said_failed;

/// Whether a call of the method is one of the three that make a light target.
///
/// @param return_address  Where the call returns to.
/// @return True if it is.
static bool is_light_call(const void* return_address) {
    const uint32_t rva = wsmod_game_image_rva_of(return_address);
    for (size_t i = 0; i < sizeof LIGHT_CALL_RETURNS / sizeof LIGHT_CALL_RETURNS[0]; i++) {
        if (rva == LIGHT_CALL_RETURNS[i]) {
            return true;
        }
    }
    return false;
}

/// Replacement for the create-target method: a light target is made as 16-bit float, or as the game asked if that
/// fails; every other target as the game asked. The parameters and result are CreateTarget's.
static int32_t WINAPI create_target_detour(void* renderer, const int32_t width, const int32_t height,
                                           const int32_t mips, const int32_t format, const int32_t usage,
                                           const int32_t flag, const int32_t unknown_8, const int32_t unknown_9,
                                           void** target) {
    if (!atomic_load(&g_stopped) && format == ENGINE_BGRA8 && is_light_call(__builtin_return_address(0))) {
        const int32_t result = g_real_create_target(renderer, width, height, mips, ENGINE_RGBA16_FLOAT, usage, flag,
                                                    unknown_8, unknown_9, target);
        if (result >= 0) {
            if (!atomic_exchange(&g_said_made, true)) {
                wsmod_log("lighting: the game's light targets are 16-bit float (%dx%d)", width, height);
            }
            return result;
        }
        if (!atomic_exchange(&g_said_failed, true)) {
            wsmod_log("lighting: a 16-bit float light target could not be made (0x%08lx); made as the game asked",
                      (unsigned long)result);
        }
    }
    return g_real_create_target(renderer, width, height, mips, format, usage, flag, unknown_8, unknown_9, target);
}

/// Compares the method's first bytes and the three calls.
bool wsmod_light_targets_known() {
    if (!wsmod_game_image_matches(CREATE_TARGET_RVA, CREATE_TARGET_BYTES, sizeof CREATE_TARGET_BYTES)) {
        return false;
    }
    for (size_t i = 0; i < sizeof LIGHT_CALL_RETURNS / sizeof LIGHT_CALL_RETURNS[0]; i++) {
        const uint32_t call = LIGHT_CALL_RETURNS[i] - LIGHT_CALL_SIZE;
        if (!wsmod_game_image_matches(call, LIGHT_CALL_BYTES, sizeof LIGHT_CALL_BYTES)) {
            return false;
        }
    }
    return true;
}

/// Hooks the method.
bool wsmod_light_targets_install() {
    return wsmod_hook_install(CREATE_TARGET_RVA, (void*)create_target_detour, (void**)&g_real_create_target);
}

/// The detour reads it.
void wsmod_light_targets_stop() {
    atomic_store(&g_stopped, true);
}
