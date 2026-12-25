// script_checks.c - has Lua call the game after so many instructions, not at every line (see script_checks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "script_checks.h"

#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// Where FUN_1400f1a80 (build 16042) has just made the Lua state all scripts run in (rbx), and sets when it is called.
/// The coroutines scripts make take it over.
static constexpr uint32_t SET_CALL_RVA = 0xf1aef;
static constexpr uint8_t SET_CALL_BYTES[] = {
        0xb8, 0x04, 0x00, 0x00, 0x00, // mov eax, 4                         (LUA_MASKLINE)
        0x48, 0x85, 0xc9, // test rcx, rcx                                  (FUN_1400f45f0: never 0)
        0x75, 0x04, // jne set
        0x33, 0xc0, // xor eax, eax
        0x8b, 0xc8, // mov ecx, eax
        0x88, 0x43, 0x64, // set: mov [rbx + 0x64], al                      (hookmask)
        0x48, 0x89, 0x4b, 0x70, // mov [rbx + 0x70], rcx                    (hook)
        0xc7, 0x43, 0x68, 0x64, 0x00, 0x00, 0x00, // mov dword ptr [rbx + 0x68], 100    (basehookcount)
        0xc7, 0x43, 0x6c, 0x64, 0x00, 0x00, 0x00, // mov dword ptr [rbx + 0x6c], 100    (hookcount)
    };
static constexpr size_t MASK_OFFSET = 1; ///< Of the mask in it,
static constexpr size_t EVERY_OFFSET = 24; ///< of how many instructions,
static constexpr size_t LEFT_OFFSET = 31; ///< and of how many are left until the first call.

/// Where FUN_1400f45f0 returns at once unless it is called for a new line.
static constexpr uint32_t CALLED_FOR_RVA = 0xf45f6;
static constexpr uint8_t CALLED_FOR_BYTES[] = {0x83, 0x3a, 0x02}; // cmp dword ptr [rdx], 2    (LUA_HOOKLINE)
static constexpr size_t EVENT_OFFSET = 2;

static constexpr uint8_t MASK_COUNT = 8; ///< LUA_MASKCOUNT
static constexpr uint8_t HOOK_COUNT = 3; ///< LUA_HOOKCOUNT
static constexpr uint32_t INSTRUCTIONS = 10000;

/// Checks both places, then writes them, before the game has run any of its own code. The function first: with only
/// that one written no script is stopped, but none is hurt.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    uint8_t* const set_call = wsmod_game_image_rva_to_ptr(SET_CALL_RVA, sizeof SET_CALL_BYTES);
    uint8_t* const called_for = wsmod_game_image_rva_to_ptr(CALLED_FOR_RVA, sizeof CALLED_FOR_BYTES);
    if (set_call == nullptr || called_for == nullptr ||
        !wsmod_game_image_matches(SET_CALL_RVA, SET_CALL_BYTES, sizeof SET_CALL_BYTES) ||
        !wsmod_game_image_matches(CALLED_FOR_RVA, CALLED_FOR_BYTES, sizeof CALLED_FOR_BYTES)) {
        wsmod_log("script_checks: the code that starts the scripts is not the build this knows, nothing changed");
        return;
    }
    uint8_t changed[sizeof SET_CALL_BYTES];
    memcpy(changed, SET_CALL_BYTES, sizeof changed);
    changed[MASK_OFFSET] = MASK_COUNT;
    memcpy(changed + EVERY_OFFSET, &INSTRUCTIONS, sizeof INSTRUCTIONS);
    memcpy(changed + LEFT_OFFSET, &INSTRUCTIONS, sizeof INSTRUCTIONS);
    if (!wsmod_memory_write_code(called_for + EVENT_OFFSET, &HOOK_COUNT, sizeof HOOK_COUNT) ||
        !wsmod_memory_write_code(set_call, changed, sizeof changed)) {
        wsmod_log("script_checks: could not write to the code that starts the scripts");
        return;
    }
    wsmod_log("script_checks: whether a script hangs is looked at every %u instructions, not at every line of it",
              INSTRUCTIONS);
}

const WSModFeature wsmod_script_checks_feature = {
        .name = "script_checks",
        .enabled_by_default = true,
        .description =
        "# Experimental, on by default. The game stops a script of the interface or an addon that hangs. By a mistake\n"
        "# in it, it looks whether one does at every single line, and runs all scripts as if they were being debugged.\n"
        "# This has it look after every 10,000 instructions: it still stops one that hangs, and the scripts take less\n"
        "# time.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
