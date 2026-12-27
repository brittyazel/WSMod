// test_object_list.c - test of how solid `distance_render`'s object_list has things, in the camera's view and in the
// sun's shadow map
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: a scene and two things in it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/object_list.h"
#include "platform/clock.h"
#include "platform/game/game_setting.h"
#include "platform/game/image.h"
#include "platform/game/object_solid.h"
#include "platform/game/scene_view.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <stdint.h>
#include <string.h>

/// What the hook calls (object_list.c).
float object_list_solidity(const uint8_t* thing, const uint8_t* scene);

static constexpr size_t SCENE_BYTES = 0x1900;
static alignas(16) uint8_t g_world[SCENE_BYTES];
static alignas(16) uint8_t g_other[SCENE_BYTES]; ///< A picture's in the interface.
static alignas(16) uint8_t g_near[0x500];
static alignas(16) uint8_t g_far[0x500];
static const uint8_t* g_shadow_scene; ///< The scene whose shadow map is drawn; nullptr: none is.

/// Drops the line.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// It is the build the hooks know.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// Somewhere.
void* wsmod_game_image_rva_to_ptr([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const size_t size) {
    return g_other;
}

/// Hooks nothing.
bool wsmod_hook_install([[maybe_unused]] const uint32_t rva, [[maybe_unused]] void* detour,
                        [[maybe_unused]] void** original) {
    return true;
}

/// Tells of nothing.
bool wsmod_scene_view_watch_props([[maybe_unused]] WSModPropsListing* listing) {
    return true;
}

/// As the test says.
const WSModShadowCamera* wsmod_scene_view_shadow_camera(const uint8_t* scene) {
    static const WSModShadowCamera camera;
    return scene == g_shadow_scene ? &camera : nullptr;
}

/// Asks nothing.
void wsmod_object_solid_tell([[maybe_unused]] WSModObjectSolid* solid) {
}

/// There is one.
const WSModGameSetting* wsmod_game_setting([[maybe_unused]] const uint32_t rva,
                                           [[maybe_unused]] const uint16_t* name) {
    return (const WSModGameSetting*)g_other;
}

/// One percent of the screen.
float wsmod_game_setting_number([[maybe_unused]] const WSModGameSetting* setting) {
    return 1.0f;
}

/// Writes a number of the game's.
///
/// @param object  The object.
/// @param at      Where in it.
/// @param number  The number.
static void put(uint8_t* object, const size_t at, const float number) {
    memcpy(object + at, &number, sizeof number);
}

/// Says which kind of view a scene is drawn for.
///
/// @param scene  The scene.
/// @param view   1: the camera's; 2: the shadow map's.
static void draw_for(uint8_t* scene, const int32_t view) {
    memcpy(scene + 0x1818, &view, sizeof view);
    g_shadow_scene = view == 2 ? scene : nullptr;
}

/// Makes a scene that is drawn to 600 m from its middle, the world's origin.
///
/// @param scene  Receives it.
static void make_scene(uint8_t* scene) {
    put(scene, 0x88, 600.0f);
    put(scene, 0x514, 1.0f);
    put(scene, 0x52c, 1.0f);
}

/// Makes a thing 100 m high and wide.
///
/// @param thing  Receives it.
/// @param x      Its nearest edge.
static void make_thing(uint8_t* thing, const float x) {
    for (size_t axis = 0; axis < 3; axis++) {
        const float least = axis == 0 ? x : -50.0f;
        put(thing, 0x2b0 + axis * sizeof(float), least);
        put(thing, 0x2c0 + axis * sizeof(float), least + 100.0f);
        put(thing, 0x290 + axis * sizeof(float), least + 50.0f);
    }
    put(thing, 0x2a0, 87.0f);
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    make_scene(g_world);
    make_scene(g_other);
    make_thing(g_near, 100.0f);
    make_thing(g_far, 601.0f);
    CHECK(wsmod_object_list_install());
    draw_for(g_world, 2);
    CHECK(object_list_solidity(g_far, g_world) < 0.0f); // not on yet: the game's

    wsmod_object_list_frame(g_world);
    draw_for(g_world, 1);
    CHECK(object_list_solidity(g_near, g_world) == 1.0f && object_list_solidity(g_far, g_world) == 0.0f);
    // the camera has no more of the far one, but its shadow falls where it is seen
    draw_for(g_world, 2);
    CHECK(object_list_solidity(g_near, g_world) == 1.0f && object_list_solidity(g_far, g_world) == 1.0f);
    g_shadow_scene = nullptr; // only what is around the player is drawn into its map
    CHECK(object_list_solidity(g_far, g_world) < 0.0f);
    draw_for(g_other, 2);
    CHECK(object_list_solidity(g_far, g_other) < 0.0f);

    wsmod_object_list_frame(nullptr); // switched off
    draw_for(g_world, 2);
    CHECK(object_list_solidity(g_far, g_world) < 0.0f);
    return check_report();
}
