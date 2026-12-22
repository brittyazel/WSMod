// test_character_list.c - host unit tests of `game/character_list`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/character_list.h"

#include <math.h>
#include <string.h>

static constexpr size_t PROPS = 5;
static uint8_t g_scene[WSMOD_CHARACTER_LIST + 8];
static uint8_t g_props[PROPS][0x450];
static uint8_t g_models[PROPS];

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Loads a pointer.
///
/// @param at  Where.
/// @return The pointer.
static const void* get(const uint8_t* at) {
    const void* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Builds the scene's list: a prop standing at each x, in order.
///
/// @param x  Their places.
static void build(const float x[PROPS]) {
    uint8_t* link = g_scene + WSMOD_CHARACTER_LIST;
    for (size_t i = 0; i < PROPS; i++) {
        uint8_t* prop = g_props[i];
        const float min[3] = {x[i] - 0.5f, 0.0f, -0.5f};
        const float max[3] = {x[i] + 0.5f, 2.0f, 0.5f};
        memcpy(prop + 0x100, min, sizeof min);
        memcpy(prop + 0x110, max, sizeof max);
        put(prop + 0x20, &g_models[i]);
        put(prop + 0x440, link);
        put(link, prop);
        link = prop + 0x448;
    }
    put(link, nullptr);
}

/// Whether the list holds exactly the props of `kept`, in order, each linked both ways, and the others have no links.
///
/// @param kept  One flag a prop.
/// @return True if so.
static bool list_is(const bool kept[PROPS]) {
    const uint8_t* link = g_scene + WSMOD_CHARACTER_LIST;
    for (size_t i = 0; i < PROPS; i++) {
        const uint8_t* prop = g_props[i];
        if (!kept[i]) {
            if (get(prop + 0x440) || get(prop + 0x448)) {
                return false;
            }
            continue;
        }
        if (get(link) != prop || get(prop + 0x440) != link) {
            return false;
        }
        link = prop + 0x448;
    }
    return get(link) == nullptr;
}

static size_t g_asked; ///< Characters the decision was asked about.

/// Leaves out every character standing past x = 10.
///
/// @param context    A pointer to g_asked.
/// @param character  Its box is checked against the one handed over.
/// @param min        Its box: the smallest corner.
/// @param max        The largest.
/// @return True past x = 10.
static bool past_ten(void* context, uint8_t* character, const float min[3], const float max[3]) {
    CHECK(context == &g_asked);
    CHECK(memcmp(character + 0x100, min, 3 * sizeof(float)) == 0 && memcmp(character + 0x110, max,
        3 * sizeof(float)) == 0);
    g_asked++;
    return min[0] > 10.0f;
}

/// The first, a middle and the last character come off, and the rest stay linked.
static void test_filter() {
    const float x[PROPS] = {20, 0, 30, -20, 40};
    const bool kept[PROPS] = {false, true, false, true, false};
    build(x);
    const WSModCharactersLeftOut result = wsmod_character_list_filter(g_scene, past_ten, &g_asked);
    CHECK(result.listed == PROPS && result.left_out == 3 && g_asked == PROPS);
    CHECK(list_is(kept));
}

/// A list left out whole empties; an empty one is fine; a character with no model, one whose box is not numbers and one
/// whose box is empty stay without being asked about.
static void test_edges() {
    const float away[PROPS] = {20, 21, 22, 23, 24};
    const bool none[PROPS] = {};
    build(away);
    CHECK(wsmod_character_list_filter(g_scene, past_ten, &g_asked).left_out == PROPS && list_is(none));
    CHECK(wsmod_character_list_filter(g_scene, past_ten, &g_asked).listed == 0);
    const float mixed[PROPS] = {0, 20, 20, 20, 20};
    const bool kept[PROPS] = {true, true, true, true, false};
    build(mixed);
    put(g_props[1] + 0x20, nullptr);
    const float not_a_number = NAN;
    memcpy(g_props[2] + 0x100, &not_a_number, sizeof not_a_number);
    memcpy(g_props[3] + 0x110, g_props[3] + 0x100, 3 * sizeof(float)); // empty
    g_asked = 0;
    CHECK(wsmod_character_list_filter(g_scene, past_ten, &g_asked).left_out == 1 && list_is(kept) && g_asked == 2);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_filter();
    test_edges();
    return check_report();
}
