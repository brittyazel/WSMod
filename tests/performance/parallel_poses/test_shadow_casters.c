// test_shadow_casters.c - host unit tests of `parallel_poses`' `shadow_casters` and `shadow_reach`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_poses/shadow_casters.h"
#include "performance/parallel_poses/shadow_reach.h"

#include <math.h>
#include <string.h>

/// A view that is a box: x and z from -10 to 10, y from -5 to 20.
static const float VIEW[6][4] = {
        {1, 0, 0, -10}, {-1, 0, 0, -10}, {0, 1, 0, -20}, {0, -1, 0, -5}, {0, 0, 1, -10}, {0, 0, -1, -10},
    };
/// The game's light: down, towards +x and +z.
static const float FROM_SUN[3] = {0.5f, -0.70710677f, 0.5f};

static constexpr size_t PROPS = 5;
static uint8_t g_scene[WSMOD_CASTERS_LIST + 8];
static uint8_t g_props[PROPS][0x450];
static uint8_t g_models[PROPS];

/// Whether a 1 x 2 x 1 m box standing at x, y, 0 passes through the view when moved along the light.
///
/// @param x       Its middle.
/// @param y       Its bottom.
/// @param length  How far it moves.
/// @return What wsmod_shadow_reach_in_view says.
static bool reaches(const float x, const float y, const float length) {
    const float min[3] = {x - 0.5f, y, -0.5f};
    const float max[3] = {x + 0.5f, y + 2.0f, 0.5f};
    return wsmod_shadow_reach_in_view(VIEW, min, max, FROM_SUN, length);
}

/// A box alone, a shadow that comes in after a distance, one that falls away from the view, from above and below.
static void test_reach() {
    CHECK(reaches(0, 0, 0));
    CHECK(!reaches(-12, 0, 0) && !reaches(-12, 0, 1) && reaches(-12, 0, 7) && reaches(-12, 0, INFINITY));
    CHECK(!reaches(12, 0, 0) && !reaches(12, 0, INFINITY));
    CHECK(!reaches(0, 30, 5) && reaches(0, 30, INFINITY));
    CHECK(!reaches(0, -9, INFINITY));
}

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
    uint8_t* link = g_scene + WSMOD_CASTERS_LIST;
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
    const uint8_t* link = g_scene + WSMOD_CASTERS_LIST;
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

/// The first, a middle and the last prop come off, the set holds their models only, and the rest stay linked.
static void test_drop() {
    static WSModModelSet unseen;
    const float x[PROPS] = {20, 0, 30, -20, 40}; // -20: out of view, its shadow falls towards it
    const bool kept[PROPS] = {false, true, false, true, false};
    build(x);
    wsmod_model_set_clear(&unseen);
    const WSModCastersDropped dropped = wsmod_shadow_casters_drop(g_scene, VIEW, FROM_SUN, &unseen);
    CHECK(dropped.listed == PROPS && dropped.dropped == 3);
    CHECK(list_is(kept));
    for (size_t i = 0; i < PROPS; i++) {
        CHECK(wsmod_model_set_find(&unseen, &g_models[i], nullptr) == !kept[i]);
    }
}

/// A list wholly unseen empties; an empty one is fine; a prop just past the edge (within the margin), one with no
/// model and one whose box is not numbers stay.
static void test_edges() {
    static WSModModelSet unseen;
    const float away[PROPS] = {20, 21, 22, 23, 24};
    const bool none[PROPS] = {};
    build(away);
    wsmod_model_set_clear(&unseen);
    CHECK(wsmod_shadow_casters_drop(g_scene, VIEW, FROM_SUN, &unseen).dropped == PROPS && list_is(none));
    CHECK(wsmod_shadow_casters_drop(g_scene, VIEW, FROM_SUN, &unseen).listed == 0);
    const float mixed[PROPS] = {11, 20, 20, 20, 20};
    const bool kept[PROPS] = {true, true, true, true, false};
    build(mixed);
    put(g_props[1] + 0x20, nullptr);
    const float not_a_number = NAN;
    memcpy(g_props[2] + 0x100, &not_a_number, sizeof not_a_number);
    memcpy(g_props[3] + 0x110, g_props[3] + 0x100, 3 * sizeof(float)); // empty
    wsmod_model_set_clear(&unseen);
    CHECK(wsmod_shadow_casters_drop(g_scene, VIEW, FROM_SUN, &unseen).dropped == 1 && list_is(kept));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_reach();
    test_drop();
    test_edges();
    return check_report();
}
