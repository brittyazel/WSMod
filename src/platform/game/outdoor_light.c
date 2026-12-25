// outdoor_light.c - see outdoor_light.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "outdoor_light.h"

#include "scene_view.h"

#include <stdint.h>
#include <string.h>

/// Where a scene has its camera's axes in the world: four floats each.
static constexpr size_t SCENE_CAMERA_AXES = 0x4c0;

static WSModOutdoorLight g_said;
static const uint8_t* g_said_of; ///< The world it was said in; nullptr: none was.

/// Copies the axes.
///
/// @param scene   The scene.
/// @param camera  Receives them.
static void read_camera(const uint8_t* scene, float camera[3][3]) {
    for (size_t axis = 0; axis < 3; axis++) {
        memcpy(camera[axis], scene + SCENE_CAMERA_AXES + axis * 4 * sizeof(float), sizeof camera[axis]);
    }
}

/// Keeps a copy, for this world.
void wsmod_outdoor_light_say(const float* block) {
    const uint8_t* scene = wsmod_scene_view_world();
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
    const uint8_t* scene = wsmod_scene_view_world();
    if (!scene) {
        return false;
    }
    if (g_said_of == scene) {
        *light = g_said;
        return true;
    }
    memcpy(light->block, wsmod_scene_view_outdoor_light(scene), sizeof light->block);
    read_camera(scene, light->camera);
    return true;
}
