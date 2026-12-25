// outdoor_light.c - see outdoor_light.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "outdoor_light.h"

#include "world.h"

#include <string.h>

/// Where the scene has the outdoors' block, as the camera sees it (FUN_14036e3a0 fills it each frame).
static constexpr size_t SCENE_LIGHT_BLOCK = 0xdb0;

static WSModOutdoorLight g_said;
static const uint8_t* g_said_of; ///< The world it was said in; nullptr: none was.

/// Copies the axes.
///
/// @param scene   The scene.
/// @param camera  Receives them.
static void read_camera(const uint8_t* scene, float camera[3][3]) {
    for (size_t axis = 0; axis < 3; axis++) {
        memcpy(camera[axis], scene + WSMOD_SCENE_VIEW_AXES + axis * 4 * sizeof(float), sizeof camera[axis]);
    }
}

/// Compares the address.
bool wsmod_outdoor_light_is(const void* light) {
    const uint8_t* scene = wsmod_world_scene();
    return scene && scene + SCENE_LIGHT_BLOCK == light;
}

/// At its fixed place.
const float* wsmod_outdoor_light_of(const uint8_t* scene) {
    return (const float*)(scene + SCENE_LIGHT_BLOCK);
}

/// Keeps a copy, for this world.
void wsmod_outdoor_light_say(const float* block) {
    const uint8_t* scene = wsmod_world_scene();
    if (!block || !scene) {
        g_said_of = nullptr;
        return;
    }
    memcpy(g_said.block, block, sizeof g_said.block);
    read_camera(scene, g_said.camera);
    g_said_of = scene;
}

/// What was said in this world, or the scene's own.
bool wsmod_outdoor_light_get(WSModOutdoorLight* light) {
    const uint8_t* scene = wsmod_world_scene();
    if (!scene) {
        return false;
    }
    if (g_said_of == scene) {
        *light = g_said;
        return true;
    }
    memcpy(light->block, wsmod_outdoor_light_of(scene), sizeof light->block);
    read_camera(scene, light->camera);
    return true;
}
