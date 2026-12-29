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
static uint8_t g_models[PROPS][0x640];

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
/// @param places  How far along x each stands.
static void build(const float places[PROPS]) {
    uint8_t* link = g_scene + WSMOD_CHARACTER_LIST;
    for (size_t i = 0; i < PROPS; i++) {
        uint8_t* prop = g_props[i];
        const float min[3] = {places[i] - 0.5f, 0.0f, -0.5f};
        const float max[3] = {places[i] + 0.5f, 2.0f, 0.5f};
        memcpy(prop + 0x100, min, sizeof min);
        memcpy(prop + 0x110, max, sizeof max);
        memset(g_models[i], 0, sizeof g_models[i]);
        put(prop + 0x20, g_models[i]);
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

/// The first, a middle, and the last character come off, and the rest stay linked.
static void test_filter() {
    const float places[PROPS] = {20, 0, 30, -20, 40};
    const bool kept[PROPS] = {false, true, false, true, false};
    build(places);
    const WSModCharactersLeftOut result = wsmod_character_list_filter(g_scene, 1.0f, past_ten, &g_asked);
    CHECK(result.listed == PROPS && result.left_out == 3 && g_asked == PROPS);
    CHECK(list_is(kept));
}

/// A list left out whole empties; an empty one is fine; a character with no model, one whose box is not numbers, and
/// one whose box is empty stay without being asked about.
static void test_edges() {
    const float away[PROPS] = {20, 21, 22, 23, 24};
    const bool none[PROPS] = {};
    build(away);
    CHECK(wsmod_character_list_filter(g_scene, 1.0f, past_ten, &g_asked).left_out == PROPS && list_is(none));
    CHECK(wsmod_character_list_filter(g_scene, 1.0f, past_ten, &g_asked).listed == 0);
    const float mixed[PROPS] = {0, 20, 20, 20, 20};
    const bool kept[PROPS] = {true, true, true, true, false};
    build(mixed);
    put(g_props[1] + 0x20, nullptr);
    const float not_a_number = NAN;
    memcpy(g_props[2] + 0x100, &not_a_number, sizeof not_a_number);
    memcpy(g_props[3] + 0x110, g_props[3] + 0x100, 3 * sizeof(float)); // empty
    g_asked = 0;
    CHECK(wsmod_character_list_filter(g_scene, 1.0f, past_ten, &g_asked).left_out == 1);
    CHECK(list_is(kept) && g_asked == 2);
}

/// Gives a prop's model a place and a box around its body.
///
/// @param index  Which.
/// @param x      Where it stands.
/// @param half   Half the body's size across.
static void give_body(const size_t index, const float x, const float half) {
    const float matrix[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {x, 0, 0, 1}};
    const float min[3] = {-half, 0.0f, -half};
    const float max[3] = {half, 2.0f, half};
    memcpy(g_models[index] + 0x50, matrix, sizeof matrix);
    memcpy(g_models[index] + 0x610, min, sizeof min);
    memcpy(g_models[index] + 0x620, max, sizeof max);
    constexpr uint32_t holds = 1;
    memcpy(g_models[index] + 0x630, &holds, sizeof holds);
}

static uint8_t g_data[0x430]; ///< A model's data.
static uint8_t g_animations[3][0x60];
static uint8_t g_playing[3][0x68];
static uint8_t g_channels[2][0x20];
static const uint8_t* g_channel_list[2] = {g_channels[0], g_channels[1]};

/// Starts animations on the first prop's model as the game does: the box it keeps no longer holds. Two play in its
/// first channel (the second of them nothing at all), one in its second.
///
/// @param tall  How high the first reaches.
/// @param wide  How far the last reaches along x.
static void start_animations(const float tall, const float wide) {
    const float corners[2][2][3] = {
            {{-0.5f, 0.0f, -0.5f}, {0.5f, tall, 0.5f}}, {{-1.0f, 0.0f, -0.5f}, {wide, 1.0f, 0.5f}},
        };
    memcpy(g_animations[0] + 0x40, corners[0][0], sizeof corners[0][0]);
    memcpy(g_animations[0] + 0x50, corners[0][1], sizeof corners[0][1]);
    memcpy(g_animations[2] + 0x40, corners[1][0], sizeof corners[1][0]);
    memcpy(g_animations[2] + 0x50, corners[1][1], sizeof corners[1][1]);
    memset(g_playing, 0, sizeof g_playing);
    put(g_playing[0] + 0x20, g_animations[0]);
    put(g_playing[0] + 0x60, g_playing[1]);
    put(g_playing[2] + 0x20, g_animations[2]);
    put(g_channels[0] + 0x8, g_playing[0]);
    put(g_channels[1] + 0x8, g_playing[2]);
    constexpr uint64_t count = 2;
    constexpr uint32_t holds = 0;
    put(g_models[0] + 0x40, g_data);
    put(g_models[0] + 0x368, g_channel_list);
    memcpy(g_models[0] + 0x370, &count, sizeof count);
    memcpy(g_models[0] + 0x630, &holds, sizeof holds);
}

/// Once an animation was started, the box is what all those playing need, not the one kept from before, and the model
/// is left as it is; one that plays nothing has its data's; one that is not loaded, or whose list has no end, the
/// scene's.
static void test_started_animation() {
    const float places[PROPS] = {};
    build(places);
    const float scene_min[3] = {-10.0f, 0.0f, -10.0f};
    const float scene_max[3] = {10.0f, 12.0f, 10.0f};
    memcpy(g_props[0] + 0x100, scene_min, sizeof scene_min);
    memcpy(g_props[0] + 0x110, scene_max, sizeof scene_max);
    float min[3];
    float max[3];
    give_body(0, 0.0f, 0.5f);
    start_animations(6.0f, 4.0f);
    uint8_t before[sizeof g_models[0]];
    memcpy(before, g_models[0], sizeof before);
    CHECK(wsmod_character_box(g_props[0], 1.0f, min, max));
    CHECK(min[0] == -2.0f && max[0] == 5.0f && max[1] == 7.0f && min[2] == -1.5f && max[2] == 1.5f);
    CHECK(memcmp(before, g_models[0], sizeof before) == 0);

    const float data_min[3] = {-3.0f, 0.0f, -3.0f};
    const float data_max[3] = {3.0f, 3.0f, 3.0f};
    memcpy(g_data + 0x410, data_min, sizeof data_min);
    memcpy(g_data + 0x420, data_max, sizeof data_max);
    put(g_playing[0] + 0x20, nullptr);
    put(g_playing[2] + 0x20, nullptr);
    CHECK(wsmod_character_box(g_props[0], 1.0f, min, max) && min[0] == -4.0f && max[1] == 4.0f);

    put(g_playing[1] + 0x60, g_playing[0]);
    CHECK(wsmod_character_box(g_props[0], 1.0f, min, max) && min[0] == -10.0f && max[1] == 12.0f);
    put(g_playing[1] + 0x60, nullptr);
    put(g_models[0] + 0x40, nullptr);
    CHECK(wsmod_character_box(g_props[0], 1.0f, min, max) && min[0] == -10.0f && max[1] == 12.0f);
}

/// The box is the body's with its margin, cut to the scene's; the scene's without a body, or with one that lies
/// elsewhere; and none without a model.
static void test_box() {
    const float places[PROPS] = {};
    build(places);
    const float scene_min[3] = {-10.0f, 0.0f, -10.0f};
    const float scene_max[3] = {10.0f, 12.0f, 10.0f};
    memcpy(g_props[0] + 0x100, scene_min, sizeof scene_min);
    memcpy(g_props[0] + 0x110, scene_max, sizeof scene_max);
    float min[3];
    float max[3];
    CHECK(wsmod_character_box(g_props[0], 1.0f, min, max) && min[0] == -10.0f && max[1] == 12.0f);
    give_body(0, 4.0f, 0.5f);
    CHECK(wsmod_character_box(g_props[0], 1.0f, min, max));
    CHECK(min[0] == 2.5f && max[0] == 5.5f && min[2] == -1.5f && max[2] == 1.5f);
    CHECK(min[1] == 0.0f && max[1] == 3.0f); // a meter below its feet is outside the scene's
    give_body(0, 50.0f, 0.5f);
    CHECK(wsmod_character_box(g_props[0], 1.0f, min, max) && min[0] == -10.0f && max[0] == 10.0f && max[1] == 12.0f);
    put(g_props[0] + 0x20, nullptr);
    CHECK(!wsmod_character_box(g_props[0], 1.0f, min, max));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_filter();
    test_edges();
    test_box();
    test_started_animation();
    return check_report();
}
