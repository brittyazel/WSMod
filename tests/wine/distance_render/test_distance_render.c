// test_distance_render.c - tests of when `distance_render` changes the distance: in the world, not switched off, on the
// first device, and on a graphics card with room for it and for `lod`
//
// A Windows program, run under Wine by run_wine_test.sh. Its own parts, the map's squares, and the game are stood in for.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/distance_render.h"
#include "graphics/distance_render/far_land.h"
#include "graphics/distance_render/haze_hook.h"
#include "graphics/distance_render/land_ground.h"
#include "graphics/distance_render/object_list.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/video_memory.h"
#include "platform/files.h"
#include "platform/game/loading_screen.h"
#include "platform/game/map_squares.h"
#include "platform/game/scene_view.h"
#include "platform/game/world.h"
#include "platform/log.h"

static const uint8_t WORLD = 0; ///< Stands for the scene, the player, and the device.
static const WSModD3D11Listener* g_listener;
static WSModStillLoading* g_still_loading;
static unsigned g_hurries; ///< How often the squares were to be read faster.
static uint64_t g_memory;
static bool g_off;
static bool g_in_world = true;
static bool g_land_there; ///< The land around is there.
// what was made of it
static int g_inits;
static int g_reads; ///< How often the map's squares were asked for.
static bool g_paused;
static bool g_thin;
static bool g_land;
static bool g_far_land;
static const uint8_t* g_objects;
static int g_haze_set; ///< How often the haze was said to be anything.

void wsmod_log([[maybe_unused]] const char* format, ...) {
}

bool wsmod_d3d11_listen([[maybe_unused]] const char* name, const WSModD3D11Listener* listener) {
    g_listener = listener;
    return true;
}

uint64_t wsmod_d3d11_video_memory(ID3D11DeviceContext* context) {
    CHECK(context == (ID3D11DeviceContext*)&WORLD);
    return g_memory;
}

bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, [[maybe_unused]] const char* relative) {
    return true;
}

bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_off;
    file_switch->on = g_off;
    return changed;
}

bool wsmod_scene_view_known() {
    return true;
}

const uint8_t* wsmod_world_scene() {
    return &WORLD;
}

const uint8_t* wsmod_world_player() {
    return g_in_world ? &WORLD : nullptr;
}

bool wsmod_loading_screen_wait_for([[maybe_unused]] const char* name, WSModStillLoading* still) {
    g_still_loading = still;
    return true;
}

void wsmod_map_squares_update(ID3D11DeviceContext* context, const uint8_t* scene) {
    CHECK(context == (ID3D11DeviceContext*)&WORLD && scene == &WORLD);
    g_reads++;
    g_paused = false;
}

void wsmod_map_squares_pause() {
    g_paused = true;
}

/// Counts it.
void wsmod_map_squares_hurry() {
    g_hurries++;
}

/// Known once they are read, and there when the test says so.
WSModSquaresThere wsmod_map_squares_there() {
    const WSModSquaresThere there = {.known = g_reads > 0 && !g_paused, .all = g_land_there};
    return there;
}

bool wsmod_haze_hook_install() {
    return true;
}

void wsmod_haze_hook_set(const bool thin, const bool land) {
    g_thin = thin;
    g_land = land;
    g_haze_set++;
}

bool wsmod_far_land_install() {
    return true;
}

bool wsmod_far_land_init([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] ID3D11DeviceContext* immediate) {
    g_inits++;
    return true;
}

void wsmod_far_land_set(const bool on) {
    g_far_land = on;
}

bool wsmod_land_ground_known() {
    return true;
}

bool wsmod_land_ground_read() {
    return true;
}

bool wsmod_land_ground_ready() {
    return g_land_there && !g_paused;
}

void wsmod_land_ground_say() {
}

bool wsmod_object_list_install() {
    return true;
}

void wsmod_object_list_frame(const uint8_t* scene) {
    g_objects = scene;
}

/// The game makes its device, on a card with so much memory, and shows a frame.
///
/// @param memory  That, in bytes; 0: it does not say.
static void start(const uint64_t memory) {
    g_memory = memory;
    g_inits = 0;
    g_reads = 0;
    g_haze_set = 0;
    g_listener->device_made((ID3D11Device*)&WORLD, (ID3D11DeviceContext*)&WORLD);
    g_listener->before_present(nullptr);
}

/// On a card without the room everything stays the game's: nothing is made, the haze is never touched, and the map is
/// not read, so `lod` has nothing either and no loading screen waits.
static void test_no_room() {
    start(4095ull << 20); // a card with 4 GB
    CHECK(g_inits == 0 && g_reads == 0 && g_haze_set == 0 && !g_objects && !g_far_land);
    CHECK(!g_still_loading() && g_hurries == 0);
    g_listener->before_present(nullptr);
    CHECK(g_reads == 0 && g_haze_set == 0);
}

/// With it the land is read, and changed to once it is there.
///
/// @param memory  What the card has.
static void test_room(const uint64_t memory) {
    g_land_there = false;
    g_hurries = 0;
    start(memory);
    CHECK(g_inits == 1 && g_reads == 1 && g_thin && !g_land && !g_far_land && !g_objects);
    CHECK(g_still_loading() && g_hurries == 1); // while it is waited for
    g_land_there = true;
    g_listener->before_present(nullptr);
    CHECK(g_thin && g_land && g_far_land && g_objects == &WORLD);
    CHECK(!g_still_loading() && g_hurries == 1);
    g_off = true;
    g_listener->before_present(nullptr);
    CHECK(!g_thin && !g_land && !g_far_land && !g_objects && g_paused);
    g_off = false;
    g_listener->before_present(nullptr);
    CHECK(g_thin && g_land && !g_paused);
    g_in_world = false;
    g_listener->before_present(nullptr);
    CHECK(!g_thin && g_paused);
    g_in_world = true;
    g_listener->before_present(nullptr);
    CHECK(g_thin);
    g_listener->device_lost();
    CHECK(!g_thin && !g_land && !g_far_land && !g_objects && g_paused);
    const int said = g_haze_set;
    g_listener->before_present(nullptr);
    CHECK(g_haze_set == said); // no more after that
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const WSModIniSection section = {.name = "distance_render"};
    wsmod_distance_render_feature.apply(&section);
    CHECK(g_listener && g_still_loading);
    test_no_room();
    test_room(5900ull << 20); // a card with 6 GB
    test_room(0); // one that does not say
    return check_report();
}
