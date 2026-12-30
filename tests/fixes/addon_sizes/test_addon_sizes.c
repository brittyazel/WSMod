// test_addon_sizes.c - what a value is measured as with addon_sizes, and that Lua's stack is left as it was
// (src/fixes/addon_sizes/addon_sizes.c), on stand-ins for Lua's stack and the game's function that measures
//
// The stand-in for the game's function has its mistake: it goes through whatever is in the second place from the top
// once it has put a nil there. Where that is no table the game crashes; here it is noted. Lua's stack moves each time
// room is asked for, so that the sanitizer finds a place that was kept from before.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"
#include "../../support/stand_in_log.h"

#include "fixes/addon_sizes/addon_sizes.h"
#include "platform/game/image.h"
#include "platform/hook.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static constexpr uint32_t MEASURE_RVA = 0x1342e0;
static constexpr uint32_t MAKE_ROOM_RVA = 0x58190;

/// Lua's types, as far as they are used here.
enum { NIL = 0, BOOLEAN = 1, NUMBER = 3, STRING = 4, TABLE = 5, FUNCTION = 6 };

/// What the stand-in counts for a table without what is in it, and for any value that is none.
enum { TABLE_BYTES = 100, VALUE_BYTES = 8 };

enum { MOST_PAIRS = 3, MOST_SEEN = 32 };

typedef struct {
    uint64_t value;
    int32_t type;
    int32_t unused;
} Value;

typedef struct {
    uint8_t unused[0x10];
    Value* top;
    Value* base;
} State;

static_assert(offsetof(State, top) == 0x10 && offsetof(State, base) == 0x18);

typedef struct {
    Value key;
    Value value;
} Pair;

typedef struct {
    size_t count;
    Pair pairs[MOST_PAIRS];
} Table;

/// The set of what was measured.
typedef struct {
    size_t count;
    uint64_t objects[MOST_SEEN];
} Seen;

typedef int32_t Measure(Seen* seen, State* state, int32_t index, bool is_key);

static bool g_known_code; ///< Whether the game is the build the feature knows.
static bool g_hooks_work;
static Measure* g_detour; ///< What the feature hooked the game's function with.
static ptrdiff_t g_most_values; ///< How many Lua's stack can hold.
static uint32_t g_crashes; ///< How often something that is no table was gone through.

// the game

/// The game's lua_checkstack, which here always moves the stack.
static int32_t make_room(State* state, const int32_t count) {
    const ptrdiff_t used = state->top - state->base;
    if (used + count > g_most_values) {
        return 0;
    }
    Value* const moved = malloc((size_t)(used + count) * sizeof *moved);
    CHECK(moved != nullptr);
    memcpy(moved, state->base, (size_t)used * sizeof *moved);
    free(state->base);
    state->base = moved;
    state->top = moved + used;
    return 1;
}

/// Adds an object to the set.
///
/// @param seen    The set.
/// @param object  It.
/// @return False if it was there.
static bool add(Seen* seen, const uint64_t object) {
    for (size_t i = 0; i < seen->count; i++) {
        if (seen->objects[i] == object) {
            return false;
        }
    }
    CHECK(seen->count < MOST_SEEN);
    seen->objects[seen->count] = object;
    seen->count++;
    return true;
}

/// The game's function, with its mistake. It calls itself through the feature's, once that is in place.
static int32_t game_measure(Seen* seen, State* state, const int32_t index, const bool is_key) {
    const Value* const place = index > 0 ? state->base + (index - 1) : state->top + index;
    if (place < state->base || place >= state->top) {
        return 0;
    }
    const Value value = *place;
    const bool is_object = value.type >= STRING;
    if (is_object && !add(seen, value.value)) {
        return 0;
    }
    if (!is_object && is_key) {
        return 0;
    }
    if (value.type != TABLE) {
        return VALUE_BYTES;
    }
    int32_t size = TABLE_BYTES;
    if (make_room(state, 2) == 0) {
        return size;
    }
    const Value nil = {.type = NIL};
    *state->top = nil;
    state->top++;
    const Value gone_through = state->top[-2]; // the mistake: not always the table
    state->top--;
    if (gone_through.type != TABLE) {
        g_crashes++;
        return size;
    }
    Measure* const measure = g_detour != nullptr ? g_detour : game_measure;
    const Table* const table = (const Table*)(uintptr_t)gone_through.value;
    for (size_t i = 0; i < table->count; i++) {
        state->top[0] = table->pairs[i].key;
        state->top[1] = table->pairs[i].value;
        state->top += 2;
        size += measure(seen, state, -2, true);
        size += measure(seen, state, -1, false);
        state->top -= 2;
    }
    return size;
}

// the platform

/// The only function the feature asks for by its address.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    CHECK(rva == MAKE_ROOM_RVA);
    return (void*)make_room;
}

/// As the test says.
bool wsmod_game_image_matches([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    return g_known_code;
}

/// Keeps the detour, if the test lets it.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == MEASURE_RVA);
    if (!g_hooks_work) {
        return false;
    }
    g_detour = (Measure*)detour;
    *original = (void*)game_measure;
    return true;
}

// the tests

/// Makes a value that is no table. Objects get an address of their own.
///
/// @param type  Its type.
/// @return It.
static Value plain(const int32_t type) {
    static uint64_t objects = 0x1000;
    objects += 0x10;
    const Value value = {.value = type >= STRING ? objects : 1, .type = type};
    return value;
}

/// Makes a table's value.
///
/// @param table  The table.
/// @return It.
static Value reference(const Table* table) {
    const Value value = {.value = (uintptr_t)table, .type = TABLE};
    return value;
}

/// Puts a pair into a table.
///
/// @param table  The table.
/// @param key    The key.
/// @param value  The value.
static void put(Table* table, const Value key, const Value value) {
    CHECK(table->count < MOST_PAIRS);
    const Pair pair = {.key = key, .value = value};
    table->pairs[table->count] = pair;
    table->count++;
}

/// Measures one of the values on a new stack, as the game does for a script, and checks the stack after.
///
/// @param values  The values.
/// @param count   How many.
/// @param index   Where the one to measure is.
/// @return How many bytes.
static int32_t measured(const Value* values, const size_t count, const int32_t index) {
    State state = {};
    state.base = malloc(count * sizeof *values);
    CHECK(state.base != nullptr);
    memcpy(state.base, values, count * sizeof *values);
    state.top = state.base + count;
    Seen seen = {};
    g_crashes = 0;
    Measure* const measure = g_detour != nullptr ? g_detour : game_measure;
    const int32_t size = measure(&seen, &state, index, false);
    CHECK(state.top == state.base + count);
    CHECK(memcmp(state.base, values, count * sizeof *values) == 0);
    free(state.base);
    return size;
}

/// Measures a table that is the only value, as Apollo.GetAddonInfo does.
///
/// @param table  The table.
/// @return How many bytes.
static int32_t size_of(const Table* table) {
    const Value value = reference(table);
    return measured(&value, 1, -1);
}

/// The stand-in has the mistake, or the other tests say nothing; another build, or a hook that fails, is left alone.
static void test_nothing_changed() {
    const Table key = {};
    Table set = {};
    put(&set, reference(&key), plain(NUMBER));
    (void)size_of(&set);
    CHECK(g_crashes == 1);

    g_known_code = false;
    g_hooks_work = true;
    wsmod_addon_sizes_feature.apply(nullptr);
    CHECK(strstr(stand_in_log_last(), "not the build this knows, nothing changed") != nullptr);
    g_known_code = true;
    g_hooks_work = false;
    wsmod_addon_sizes_feature.apply(nullptr);
    CHECK(strstr(stand_in_log_last(), "failed, nothing changed") != nullptr);
    CHECK(g_detour == nullptr);
}

/// A table as a key is counted with what is in it, whatever its value is.
static void test_keys() {
    static const int32_t TYPES[] = {BOOLEAN, NUMBER, STRING, FUNCTION};
    Table key = {};
    put(&key, plain(NUMBER), plain(STRING));
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++) {
        Table set = {};
        put(&set, reference(&key), plain(TYPES[i]));
        CHECK(size_of(&set) == 2 * TABLE_BYTES + 2 * VALUE_BYTES);
        CHECK(g_crashes == 0);
    }
    Table value = {};
    put(&value, plain(NUMBER), plain(NUMBER));
    put(&value, plain(NUMBER), plain(NUMBER));
    Table map = {};
    put(&map, reference(&key), reference(&value));
    CHECK(size_of(&map) == 3 * TABLE_BYTES + 3 * VALUE_BYTES);
}

/// Keys in keys, and a table that is there twice, or holds itself, which is counted once.
static void test_nested() {
    const Table inner = {};
    Table middle = {};
    put(&middle, reference(&inner), plain(BOOLEAN));
    Table outer = {};
    put(&outer, reference(&middle), plain(NUMBER));
    put(&outer, plain(STRING), reference(&middle));
    put(&outer, reference(&outer), reference(&inner));
    CHECK(size_of(&outer) == 3 * TABLE_BYTES + 3 * VALUE_BYTES);
    CHECK(g_crashes == 0);
}

/// Apollo.GetObjectSize measures its first value: with others after it, and with none.
static void test_first_of_several() {
    Table table = {};
    put(&table, plain(NUMBER), plain(NUMBER));
    const Value values[] = {reference(&table), plain(NUMBER), plain(STRING)};
    CHECK(measured(values, 1, 1) == TABLE_BYTES + VALUE_BYTES);
    CHECK(measured(values, 3, 1) == TABLE_BYTES + VALUE_BYTES);
    CHECK(measured(values, 3, 2) == VALUE_BYTES);
    CHECK(g_crashes == 0);
    CHECK(measured(values, 3, 4) == 0);
    CHECK(measured(values, 3, -4) == 0);
}

/// With no room left on Lua's stack a table is counted without what is in it, as the game does.
static void test_full_stack() {
    Table key = {};
    put(&key, plain(NUMBER), plain(NUMBER));
    Table set = {};
    put(&set, reference(&key), plain(NUMBER));
    const ptrdiff_t most = g_most_values;
    g_most_values = 3; // the set, its key, and the value
    CHECK(size_of(&set) == 2 * TABLE_BYTES + VALUE_BYTES);
    CHECK(g_crashes == 0);
    g_most_values = 4; // and the copy, but nothing that is in it
    CHECK(size_of(&set) == 2 * TABLE_BYTES + VALUE_BYTES);
    CHECK(g_crashes == 0);
    g_most_values = most;
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_most_values = 100;
    test_nothing_changed();
    g_hooks_work = true;
    wsmod_addon_sizes_feature.apply(nullptr);
    CHECK(g_detour != nullptr);
    if (g_detour != nullptr) {
        test_keys();
        test_nested();
        test_first_of_several();
        test_full_stack();
    }
    return check_report();
}
