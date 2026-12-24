// grass_lean.c - the list of grass models and the tipping (see grass_lean.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "grass_lean.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/// The angle from upright that tufts get, and how far it may be off to either side, in radians: 45 and 5 degrees.
static constexpr float RAISED_LEAN = 0.78539816f;
static constexpr float RAISED_LEAN_SPREAD = 0.08726646f;

/// The grasses in use (build 16042) that lie 55 degrees or more from upright, by name. Measured over the
/// opaque parts of the sheets: the direction is the one in which the blades' lowest points spread least. Left out:
/// models of two clumps, which would lift off the ground on one side, straw that is meant to lie, and weeds.
static const WSModGrassLean LEANS[] = {
        {"clutter_algoroc_grass_000.m3", 1.074f, 0.447f, -0.894f, -0.032f, true},
        {"clutter_corrupted_grass_001.m3", 1.141f, 0.488f, -0.873f, -0.027f, true},
        {"clutter_corrupted_grass_002.m3", 1.125f, 0.463f, -0.886f, -0.024f, true},
        {"clutter_corrupted_grass_004.m3", 1.172f, 0.467f, -0.884f, 0.026f, true},
        {"clutter_corrupted_grass_005.m3", 1.186f, 0.460f, -0.888f, 0.018f, true},
        {"clutter_ellevar_grass_000.m3", 1.139f, 0.397f, -0.918f, 0.036f, false},
        {"clutter_ellevar_grass_001.m3", 1.053f, 0.368f, -0.930f, -0.130f, false},
        {"clutter_galeras_grass_000.m3", 1.110f, 0.695f, -0.719f, 0.201f, true},
        {"clutter_galeras_grass_001.m3", 1.183f, 0.375f, -0.927f, 0.114f, true},
        {"clutter_galeras_grass_002.m3", 1.210f, 0.358f, -0.934f, 0.198f, true},
        {"clutter_galeras_grass_003.m3", 1.182f, 0.070f, -0.998f, 0.076f, true},
        {"clutter_galeras_grass_crazy_000.m3", 1.100f, 0.760f, -0.650f, 0.206f, true},
        {"clutter_galeras_grass_crazy_001.m3", 1.189f, 0.338f, -0.941f, 0.108f, true},
        {"clutter_galeras_grass_crazy_002.m3", 1.214f, 0.312f, -0.950f, 0.188f, true},
        {"clutter_galeras_grass_crazy_003.m3", 1.187f, 0.122f, -0.992f, 0.088f, true},
        {"clutter_galeras_grass_withered_000.m3", 1.110f, 0.708f, -0.706f, 0.201f, true},
        {"clutter_galeras_grass_withered_001.m3", 1.182f, 0.338f, -0.941f, 0.108f, true},
        {"clutter_galeras_grass_withered_002.m3", 1.211f, 0.327f, -0.945f, 0.191f, true},
        {"clutter_galeras_grass_withered_003.m3", 1.175f, 0.041f, -0.999f, 0.072f, true},
        {"clutter_golden_grass_000.m3", 1.058f, 0.570f, -0.822f, -0.036f, true},
        {"clutter_golden_grass_001.m3", 1.169f, 0.410f, -0.912f, -0.037f, true},
        {"clutter_golden_grass_dead_001.m3", 1.139f, 0.431f, -0.903f, -0.038f, true},
        {"clutter_grass_crispsnowdirectional_greendarkdesaturated_000.m3",
                1.150f, 0.396f, -0.918f, 0.030f, true},
        {"clutter_grass_crispsnowdirectional_greendarkdesaturated_001.m3",
                1.077f, 0.373f, -0.928f, -0.151f, true},
        {"clutter_grass_nastymossy_greenolive_000.m3", 1.072f, 0.706f, -0.708f, -0.139f, true},
        {"clutter_grass_nastymossy_greenolive_001.m3", 1.137f, 0.301f, -0.954f, -0.277f, true},
        {"clutter_grass_nastymossy_greenolive_002.m3", 1.013f, 0.919f, -0.395f, -0.241f, true},
        {"clutter_grass_nastymossy_greenolive_003.m3", 1.082f, 0.879f, -0.477f, -0.225f, false},
        {"clutter_grass_nastymossy_greenolive_004.m3", 1.191f, 0.462f, -0.887f, -0.123f, false},
        {"clutter_grass_short_auroria_000.m3", 1.055f, 0.216f, -0.977f, -0.099f, true},
        {"clutter_grass_short_auroria_001.m3", 0.993f, 0.878f, -0.478f, -0.031f, true},
        {"clutter_grass_short_auroria_002.m3", 1.022f, 0.824f, -0.566f, -0.040f, true},
        {"clutter_grass_short_auroria_housing_000.m3", 1.055f, 0.216f, -0.977f, -0.099f, true},
        {"clutter_grass_short_auroria_housing_001.m3", 0.993f, 0.878f, -0.478f, -0.031f, true},
        {"clutter_grass_short_auroria_housing_002.m3", 1.022f, 0.824f, -0.566f, -0.040f, true},
        {"clutter_grass_short_crimsonisle_000.m3", 0.996f, 0.278f, -0.961f, 0.000f, true},
        {"clutter_grass_short_crimsonisle_001.m3", 0.959f, 0.947f, -0.322f, -0.070f, true},
        {"clutter_grass_short_deradune_000.m3", 1.003f, 0.325f, -0.946f, 0.008f, true},
        {"clutter_grass_short_deradune_001.m3", 1.030f, 0.597f, -0.802f, -0.053f, true},
        {"clutter_grass_short_deradune_002.m3", 0.997f, 0.862f, -0.507f, -0.055f, true},
        {"clutter_grass_softshortdirectional_frosty_nwilds_001.m3", 1.083f, -0.146f, -0.989f, -0.176f, true},
        {"clutter_grass_softshortdirectional_snowy_nwilds_001.m3", 1.032f, 0.180f, -0.984f, -0.108f, true},
        {"clutter_levianbaygrass_crisplongdirectional_greendarkdesaturated_000.m3",
                1.143f, 0.391f, -0.920f, 0.030f, true},
        {"clutter_levianbaygrass_crisplongdirectional_greendarkdesaturated_001.m3",
                1.069f, 0.382f, -0.924f, -0.147f, true},
        {"whitevale_grassyfield_grass_001.m3", 1.146f, 0.350f, -0.937f, -0.073f, true},
    };

/// Three directions at right angles.
typedef struct {
    float x[3];
    float z[3];
} PlantAxes;

/// Tells whether a file name is a given one, whatever its case.
///
/// @param name  The file name, in UTF-16, ended by a 0.
/// @param file  The one to compare with, in lower case.
/// @return True if so.
static bool same_file(const uint16_t* name, const char* file) {
    size_t i = 0;
    for (; file[i] != '\0'; i++) {
        const uint16_t letter = name[i] >= 'A' && name[i] <= 'Z' ? (uint16_t)(name[i] - 'A' + 'a') : name[i];
        if (letter != (uint8_t)file[i]) {
            return false;
        }
    }
    return name[i] == 0;
}

/// Compares what is after the last slash.
const WSModGrassLean* wsmod_grass_lean_of(const uint16_t* path) {
    const uint16_t* name = path;
    for (const uint16_t* at = path; *at != 0; at++) {
        if (*at == '\\' || *at == '/') {
            name = at + 1;
        }
    }
    for (size_t i = 0; i < sizeof LEANS / sizeof LEANS[0]; i++) {
        if (same_file(name, LEANS[i].file)) {
            return &LEANS[i];
        }
    }
    return nullptr;
}

/// The cross product.
///
/// @param a       One direction.
/// @param b       The other.
/// @param result  Receives it.
static void cross(const float a[3], const float b[3], float result[3]) {
    result[0] = a[1] * b[2] - a[2] * b[1];
    result[1] = a[2] * b[0] - a[0] * b[2];
    result[2] = a[0] * b[1] - a[1] * b[0];
}

/// Makes a direction 1 long.
///
/// @param v  The direction.
static void normalize(float v[3]) {
    const float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (size_t i = 0; i < 3; i++) {
        v[i] /= length;
    }
}

/// Works out where a plant's x and z go, as the game's job does: turned about the world's up, then made square to the
/// plant's own up.
///
/// @param up    The plant's up.
/// @param turn  Its turn.
/// @return Them.
static PlantAxes plant_axes(const float up[3], const float turn) {
    const float turned_x[3] = {cosf(turn), 0.0f, -sinf(turn)};
    PlantAxes axes;
    cross(turned_x, up, axes.z);
    normalize(axes.z);
    cross(up, axes.z, axes.x);
    return axes;
}

/// Works out where a model's leaning direction goes.
///
/// @param lean    How the model lies.
/// @param axes    Where its x and z go.
/// @param result  Receives it.
static void leaning_direction(const WSModGrassLean* lean, const PlantAxes* axes, float result[3]) {
    for (size_t i = 0; i < 3; i++) {
        result[i] = lean->towards_x * axes->x[i] + lean->towards_z * axes->z[i];
    }
}

/// Makes a number from a place: the same for the same place, and without a pattern from one to the next.
///
/// @param position  The place.
/// @return A number from -1 to 1.
static float number_of_place(const float position[3]) {
    uint32_t x;
    uint32_t z;
    memcpy(&x, &position[0], sizeof x);
    memcpy(&z, &position[2], sizeof z);
    uint32_t mixed = x * 0x9e3779b1u ^ z * 0x85ebca77u;
    mixed ^= mixed >> 15;
    mixed *= 0x2c1b3c6du;
    mixed ^= mixed >> 12;
    mixed *= 0x297a2d39u;
    mixed ^= mixed >> 15;
    return (float)(mixed & 0xffff) / 32767.5f - 1.0f;
}

/// Tips the plant's up away from the way it leans, then moves it so that the edge its blades grow from is where it was.
void wsmod_grass_lean_raise(const WSModGrassLean* lean, WSModPlacedPlant* plant) {
    const float wanted = RAISED_LEAN + RAISED_LEAN_SPREAD * number_of_place(plant->position);
    const float tip = lean->lean - wanted;
    const PlantAxes before = plant_axes(plant->up, plant->turn);
    float leaning_before[3];
    leaning_direction(lean, &before, leaning_before);
    for (size_t i = 0; i < 3; i++) {
        plant->up[i] = plant->up[i] * cosf(tip) - leaning_before[i] * sinf(tip);
    }
    normalize(plant->up);

    const PlantAxes after = plant_axes(plant->up, plant->turn);
    float leaning_after[3];
    leaning_direction(lean, &after, leaning_after);
    for (size_t i = 0; i < 3; i++) {
        plant->position[i] += (leaning_before[i] - leaning_after[i]) * lean->root * plant->scale;
    }
}

/// As the game's job does.
void wsmod_grass_lean_place(const WSModPlacedPlant* plant, const float point[3], float world[3]) {
    const PlantAxes axes = plant_axes(plant->up, plant->turn);
    for (size_t i = 0; i < 3; i++) {
        const float offset = point[0] * axes.x[i] + point[1] * plant->up[i] + point[2] * axes.z[i];
        world[i] = plant->position[i] + plant->scale * offset;
    }
}
