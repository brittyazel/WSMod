// addon_sizes.c - the hook on the game's function that measures a Lua value (see addon_sizes.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "addon_sizes.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>

/// The start of the function that measures, up to where it looks the value up.
static constexpr uint32_t MEASURE_RVA = 0x1342e0;
static constexpr uint8_t MEASURE_BYTES[] = {
        0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x57, 0x48, 0x83,
        0xec, 0x20, 0x49, 0x63, 0xe8, 0x48, 0x8b, 0xf2, 0x4c, 0x8b, 0xd1, 0x45, 0x85, 0xc0, 0x7e, 0x26, 0x8d, 0x45,
        0xff, 0x48, 0x63, 0xf8, 0x48, 0xc1, 0xe7, 0x04, 0x48, 0x03, 0x7a, 0x18, 0x48, 0x3b, 0x7a, 0x10,
    };

/// Its loop over a table: it measures the key (at -2) and the value (at -1), takes the value off the stack, and has
/// lua_next look for the table at -2.
static constexpr uint32_t LOOP_RVA = 0x134410;
static constexpr uint8_t LOOP_BYTES[] = {
        0x41, 0xb1, 0x01, 0x41, 0xb8, 0xfe, 0xff, 0xff, 0xff, 0x48, 0x8b, 0xd6, 0x48, 0x8b, 0xcf, 0xe8, 0xbc, 0xfe,
        0xff, 0xff, 0x45, 0x33, 0xc9, 0x41, 0x83, 0xc8, 0xff, 0x48, 0x63, 0xc8, 0x48, 0x8b, 0xd6, 0x48, 0x03, 0xd9,
        0x48, 0x8b, 0xcf, 0xe8, 0xa4, 0xfe, 0xff, 0xff, 0x48, 0x83, 0x46, 0x10, 0xf0, 0xba, 0xfe, 0xff, 0xff, 0xff,
        0x48, 0x63, 0xc8, 0x48, 0x03, 0xd9, 0x48, 0x8b, 0xce, 0xe8, 0x4c, 0x4c, 0xf2, 0xff, 0x85, 0xc0, 0x75, 0xb8,
    };

/// The start of lua_checkstack.
static constexpr uint32_t MAKE_ROOM_RVA = 0x58190;
static constexpr uint8_t MAKE_ROOM_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x81, 0xfa, 0x40, 0x1f, 0x00,
        0x00, 0x0f, 0x8f, 0x83, 0x00, 0x00, 0x00, 0x4c, 0x8b, 0x41, 0x10, 0x48, 0x63, 0xfa,
    };

static constexpr int32_t TYPE_TABLE = 5; ///< LUA_TTABLE

/// A value on Lua's stack (TValue).
typedef struct {
    uint64_t value; ///< For a table, the pointer to it.
    int32_t type;
    int32_t unused;
} LuaValue;

static_assert(sizeof(LuaValue) == 0x10);

/// What is used of a lua_State.
typedef struct {
    uint8_t unused[0x10];
    LuaValue* top; ///< Where the next value goes.
    LuaValue* base; ///< The first value of the function that runs.
} LuaState;

static_assert(offsetof(LuaState, top) == 0x10 && offsetof(LuaState, base) == 0x18);

/// FUN_1401342e0: works out how much memory a value takes, with all that is in it. It calls itself for what is in a
/// table.
///
/// @param seen    The set of what was measured already, which counts as nothing.
/// @param state   The Lua state.
/// @param index   Where the value is on Lua's stack: from 1 up from the function's first, from -1 down from the top.
/// @param is_key  Whether it is the key of something: one that is no object of its own then counts as nothing.
/// @return How many bytes; 0 if there is no such value.
typedef int32_t Measure(void* seen, LuaState* state, int32_t index, bool is_key);

/// lua_checkstack: makes room on Lua's stack, for which it may move it.
///
/// @param state  The Lua state.
/// @param count  For how many values more.
/// @return 0 if the stack would get too large.
typedef int32_t MakeRoom(LuaState* state, int32_t count);

static Measure measure_detour;
static Measure* g_real_measure;
static MakeRoom* g_make_room;

/// Finds a value on Lua's stack.
///
/// @param state  The Lua state.
/// @param index  Where, as for Measure.
/// @return Its place, which may be outside the stack.
static LuaValue* value_at(const LuaState* state, const int32_t index) {
    if (index > 0) {
        return state->base + (index - 1);
    }
    return state->top + index;
}

/// Measures a table that is not on top of the stack. Not inlined, so that measure_detour, which is there once for each
/// table inside another, takes nothing of the thread's stack for those that are on top.
///
/// @param seen    As for Measure, as are the others.
/// @param state   The Lua state.
/// @param index   Where the table is.
/// @param is_key  Whether it is a key.
/// @return How many bytes.
[[gnu::noinline]] static int32_t measure_copy(void* seen, LuaState* state, const int32_t index, const bool is_key) {
    if (g_make_room(state, 1) == 0) {
        // the game then finds no room to go through the table either, and counts it without what is in it
        return g_real_measure(seen, state, index, is_key);
    }
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("addon_sizes: measured a table that is a key or not the only value given, by a copy on top");
    }
    const LuaValue table = *value_at(state, index); // only now: the stack may have moved
    *state->top = table;
    state->top++;
    const int32_t size = g_real_measure(seen, state, -1, is_key);
    state->top--;
    return size;
}

/// Replacement for FUN_1401342e0 (see Measure), which also gets the calls it makes to itself.
///
/// @param seen    The set of what was measured already.
/// @param state   The Lua state.
/// @param index   Where the value is on Lua's stack.
/// @param is_key  Whether it is a key.
/// @return How many bytes.
static int32_t measure_detour(void* seen, LuaState* state, const int32_t index, const bool is_key) {
    const LuaValue* const value = value_at(state, index);
    const bool is_below_top = value >= state->base && value < state->top - 1;
    if (is_below_top && value->type == TYPE_TABLE) {
        return measure_copy(seen, state, index, is_key);
    }
    return g_real_measure(seen, state, index, is_key);
}

/// Checks the game's code, then hooks it.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    g_make_room = (MakeRoom*)wsmod_game_image_rva_to_ptr(MAKE_ROOM_RVA, 1);
    if (g_make_room == nullptr || !wsmod_game_image_matches(MEASURE_RVA, MEASURE_BYTES, sizeof MEASURE_BYTES) ||
        !wsmod_game_image_matches(LOOP_RVA, LOOP_BYTES, sizeof LOOP_BYTES) ||
        !wsmod_game_image_matches(MAKE_ROOM_RVA, MAKE_ROOM_BYTES, sizeof MAKE_ROOM_BYTES)) {
        wsmod_log("addon_sizes: the code that measures addons is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(MEASURE_RVA, (void*)measure_detour, (void**)&g_real_measure)) {
        wsmod_log("addon_sizes: hooking the code that measures addons failed, nothing changed");
        return;
    }
    wsmod_log("addon_sizes: tables used as keys are measured as tables");
}

const WSModFeature wsmod_addon_sizes_feature = {
        .name = "addon_sizes",
        .enabled_by_default = true,
        .description =
        "# On by default. The game crashes when an addon asks how much memory an addon takes (Apollo.GetAddonInfo) that\n"
        "# uses a table as the key of another, or counts too little. This has it measure such tables as it does others.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
