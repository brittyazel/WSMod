// script_checks.c - has Lua call the game after so many instructions, not at every line (see script_checks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "script_checks.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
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

/// The start of FUN_1400f45f0, which returns at once unless it is called for a new line.
static constexpr uint32_t CHECK_RVA = 0xf45f0;
static constexpr uint8_t CHECK_BYTES[] = {
        0x40, 0x57, // push rdi
        0x48, 0x83, 0xec, 0x40, // sub rsp, 0x40
        0x83, 0x3a, 0x02, // cmp dword ptr [rdx], 2    (LUA_HOOKLINE)
    };
static constexpr size_t EVENT_OFFSET = 8;

static constexpr uint8_t MASK_COUNT = 8; ///< LUA_MASKCOUNT
static constexpr uint8_t HOOK_COUNT = 3; ///< LUA_HOOKCOUNT
static constexpr uint32_t INSTRUCTIONS = 10000;

/// What is used of a lua_State: how many instructions there are from one call to the next, and to the next one. Lua
/// sets the second back to the first before each call.
typedef struct {
    uint8_t unused[0x68];
    int32_t every; ///< basehookcount
    int32_t left; ///< hookcount
} LuaState;

static_assert(offsetof(LuaState, every) == 0x68 && offsetof(LuaState, left) == 0x6c);

/// FUN_1400f45f0: raises an error in the script if its handler has run for too long. It does not return then.
///
/// @param state  The Lua state the script runs in.
/// @param event  What it is called for (a lua_Debug, which starts with the number of the event).
typedef void CheckScript(LuaState* state, const int32_t* event);

static CheckScript check_script_detour;
static CheckScript* g_real_check_script;

/// Replacement for FUN_1400f45f0 (see CheckScript). A script can catch the error (pcall) and go on. In a loop the next
/// look, a fixed number of instructions later, can fall on the same place inside the pcall each time, and the script
/// is never stopped. So after an error the next instruction is looked at, as the game does with the next line: the one
/// after the pcall raises it again, and so on out of the handler.
///
/// @param state  The Lua state the script runs in.
/// @param event  What it is called for.
static void check_script_detour(LuaState* state, const int32_t* event) {
    state->left = 1;
    g_real_check_script(state, event);
    state->left = state->every; // not reached after an error
}

/// Checks both places, then changes them, before the game has run any of its own code. The place that starts the
/// calls comes last: until then the game's own way goes on, or no script is stopped, but none is hurt.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    uint8_t* const set_call = wsmod_game_image_rva_to_ptr(SET_CALL_RVA, sizeof SET_CALL_BYTES);
    uint8_t* const check = wsmod_game_image_rva_to_ptr(CHECK_RVA, sizeof CHECK_BYTES);
    if (set_call == nullptr || check == nullptr ||
        !wsmod_game_image_matches(SET_CALL_RVA, SET_CALL_BYTES, sizeof SET_CALL_BYTES) ||
        !wsmod_game_image_matches(CHECK_RVA, CHECK_BYTES, sizeof CHECK_BYTES)) {
        wsmod_log("script_checks: the code that starts the scripts is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(CHECK_RVA, (void*)check_script_detour, (void**)&g_real_check_script)) {
        wsmod_log("script_checks: hooking the check failed, nothing changed");
        return;
    }
    uint8_t changed[sizeof SET_CALL_BYTES];
    memcpy(changed, SET_CALL_BYTES, sizeof changed);
    changed[MASK_OFFSET] = MASK_COUNT;
    memcpy(changed + EVERY_OFFSET, &INSTRUCTIONS, sizeof INSTRUCTIONS);
    memcpy(changed + LEFT_OFFSET, &INSTRUCTIONS, sizeof INSTRUCTIONS);
    if (!wsmod_memory_write_code(check + EVENT_OFFSET, &HOOK_COUNT, sizeof HOOK_COUNT) ||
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
        "# in it, it looks whether one does at every single line, and runs all scripts as if they were being\n"
        "# debugged. This has it look after every 10,000 instructions: it still stops one that hangs, and the scripts\n"
        "# take less time.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
