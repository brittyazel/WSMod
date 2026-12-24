// sky_disc.c - reading a sky's models (see sky_disc.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_disc.h"

#include "../../platform/memory.h"

#include <math.h>
#include <string.h>

static constexpr float RADIANS = 3.14159265f / 180.0f;
/// Lower than this, in the sine of its height, a sun is down: 1.7 degrees.
static constexpr float DOWN = 0.03f;
/// A disc whose brightest colour is less than this does not show: the usual sun stops 5 degrees above the horizon at
/// night, painted black.
static constexpr float DARK = 0.02f;

// the scene: its sky, and the camera's axes in the world (three rows of four floats)
static constexpr uint64_t SCENE_SKY = 0x120;
static constexpr uint64_t SCENE_CAMERA = 0x4c0;
// the sky: the first of those it shows (two while one turns into another), each with the next, how much of it shows,
// its file, and its models: where the array is and how many there are
static constexpr uint64_t SKY_FIRST = 0x530;
static constexpr uint64_t SHOWN_NEXT = 0x88;
static constexpr uint64_t SHOWN_FILE = 0x8;
static constexpr uint64_t SHOWN_SHARE = 0x100;
static constexpr uint64_t SHOWN_MODELS = 0x118;
static constexpr uint64_t SHOWN_MODEL_COUNT = 0x120;
static constexpr unsigned MOST_SHOWN = 4;
static constexpr uint64_t MOST_MODELS = 256;
// the file: whether it has a sun (bit 0), then which model it is
static constexpr uint64_t FILE_FLAGS = 0x8;
// the array: the model, its height and way round in degrees, and its colour
static constexpr uint64_t PLACE_BYTES = 0x20;
static constexpr uint64_t PLACE_ANGLES = 0x8;
static constexpr uint64_t PLACE_COLOR = 0x10;
// a model: its data, and its bones' matrices to the camera's space (FUN_1402fb310)
static constexpr uint64_t MODEL_DATA = 0x40;
static constexpr uint64_t MODEL_BONES = 0x338;
static constexpr uint64_t MODEL_RESOURCE = 0x38;
static constexpr uint64_t RESOURCE_NAME = 0x18;
// its data: what the game's numbers for places on a model stand for
static constexpr uint64_t DATA_PLACE_COUNT = 0x260;
static constexpr uint64_t DATA_PLACES = 0x268;
static constexpr uint64_t DATA_NUMBER_COUNT = 0x270;
static constexpr uint64_t DATA_NUMBERS = 0x278;
static constexpr uint32_t DISC_NUMBER = 9;

/// Reads a pointer.
///
/// @param at  Where it is.
/// @return It, or 0 if it cannot be read.
static uint64_t pointer_at(const uint64_t at) {
    uint64_t pointer = 0;
    return wsmod_memory_read(at, &pointer, sizeof pointer) ? pointer : 0;
}

/// Whether a model has any colour now.
///
/// @param place  Its place in the array.
/// @return False if it is black, or cannot be read.
static bool shines(const uint64_t place) {
    float color[3];
    return wsmod_memory_read(place + PLACE_COLOR, color, sizeof color) &&
        fmaxf(color[0], fmaxf(color[1], color[2])) > DARK;
}

/// Where a model that its angles alone turn stands.
///
/// @param place    Its place in the array.
/// @param to_disc  Receives the direction.
/// @return False if they cannot be read.
static bool by_angles(const uint64_t place, float to_disc[3]) {
    float angles[2];
    if (!wsmod_memory_read(place + PLACE_ANGLES, angles, sizeof angles)) {
        return false;
    }
    const float level = cosf(angles[0] * RADIANS);
    to_disc[0] = -sinf(angles[1] * RADIANS) * level;
    to_disc[1] = sinf(angles[0] * RADIANS);
    to_disc[2] = -cosf(angles[1] * RADIANS) * level;
    return true;
}

/// Where a sun's disc is by its bone.
///
/// @param scene    The scene.
/// @param model    The sun.
/// @param to_disc  Receives the direction.
/// @return False if it has no such bone, or it cannot be read.
static bool by_bone(const uint64_t scene, const uint64_t model, float to_disc[3]) {
    const uint64_t data = pointer_at(model + MODEL_DATA);
    uint32_t number_count = 0;
    uint32_t place_count = 0;
    uint16_t place = 0;
    uint16_t bone = 0;
    if (!data || !wsmod_memory_read(data + DATA_NUMBER_COUNT, &number_count, sizeof number_count) ||
        !wsmod_memory_read(data + DATA_PLACE_COUNT, &place_count, sizeof place_count) ||
        number_count <= DISC_NUMBER ||
        !wsmod_memory_read(pointer_at(data + DATA_NUMBERS) + DISC_NUMBER * sizeof place, &place, sizeof place) ||
        place >= place_count ||
        !wsmod_memory_read(pointer_at(data + DATA_PLACES) + place * 4u + sizeof bone, &bone, sizeof bone)) {
        return false;
    }
    float matrix[4][4];
    float camera[4][4];
    if (!wsmod_memory_read(pointer_at(model + MODEL_BONES) + bone * sizeof matrix, matrix, sizeof matrix) ||
        !wsmod_memory_read(scene + SCENE_CAMERA, camera, sizeof camera)) {
        return false;
    }
    float squared = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        // the disc is ahead: down the bone's third axis, in the camera's space
        to_disc[axis] = -(matrix[2][0] * camera[0][axis] + matrix[2][1] * camera[1][axis] +
            matrix[2][2] * camera[2][axis]);
        squared += to_disc[axis] * to_disc[axis];
    }
    if (!(squared > 0.25f) || !(squared < 4.0f)) {
        return false;
    }
    for (int axis = 0; axis < 3; axis++) {
        to_disc[axis] /= sqrtf(squared);
    }
    return true;
}

/// Whether a model is a moon, by its file's name.
///
/// @param model  The model.
/// @return True if it is.
static bool is_moon(const uint64_t model) {
    const uint64_t text = pointer_at(pointer_at(model + MODEL_RESOURCE) + RESOURCE_NAME);
    uint16_t last[4] = {};
    for (unsigned at = 0; at < 260; at++) {
        uint16_t letter = 0;
        if (!wsmod_memory_read(text + at * sizeof letter, &letter, sizeof letter) || letter == 0) {
            return false;
        }
        last[0] = last[1];
        last[1] = last[2];
        last[2] = last[3];
        last[3] = letter | 0x20;
        if (last[0] == 'm' && last[1] == 'o' && last[2] == 'o' && last[3] == 'n') {
            return true;
        }
    }
    return false;
}

/// The moon of a sky, looked for again only now and then: names take a while to read.
///
/// @param models  The array.
/// @param count   How many.
/// @return Its place in it, or 0.
static uint64_t find_moon(const uint64_t models, const uint64_t count) {
    static uint64_t known_models;
    static uint64_t known_place;
    static unsigned asked;
    asked++;
    if (models != known_models || asked % 600 == 0) {
        known_models = models;
        known_place = 0;
        for (uint64_t i = 0; i < count && !known_place; i++) {
            const uint64_t place = models + i * PLACE_BYTES;
            const uint64_t model = pointer_at(place);
            known_place = model && is_moon(model) ? place : 0;
        }
    }
    return known_place;
}

/// The sky that shows most of those the scene has now.
///
/// @param scene  The scene.
/// @return It, or 0.
static uint64_t shown_most(const uint64_t scene) {
    uint64_t most = 0;
    float share_most = 0.0f;
    uint64_t shown = pointer_at(pointer_at(scene + SCENE_SKY) + SKY_FIRST);
    for (unsigned i = 0; shown && i < MOST_SHOWN; i++) {
        float share = 0.0f;
        if (wsmod_memory_read(shown + SHOWN_SHARE, &share, sizeof share) && share > share_most) {
            share_most = share;
            most = shown;
        }
        shown = pointer_at(shown + SHOWN_NEXT);
    }
    return most;
}

/// By its bone.
bool wsmod_sky_disc_on_model(const uint8_t* scene, const uint64_t model, float to_disc[3]) {
    return by_bone((uint64_t)(uintptr_t)scene, model, to_disc);
}

/// The sun, the moon or neither, by how high they stand.
WSModSkyLight wsmod_sky_disc(const uint8_t* scene, const float low_sun, const float low_moon, float to_disc[3]) {
    const uint64_t at = (uint64_t)(uintptr_t)scene;
    const uint64_t sky = shown_most(at);
    struct {
        uint32_t flags;
        uint32_t sun;
    } file = {};
    uint64_t count = 0;
    const uint64_t models = sky ? pointer_at(sky + SHOWN_MODELS) : 0;
    if (!models || !wsmod_memory_read(sky + SHOWN_MODEL_COUNT, &count, sizeof count) || count > MOST_MODELS ||
        !wsmod_memory_read(pointer_at(sky + SHOWN_FILE) + FILE_FLAGS, &file, sizeof file)) {
        return WSMOD_SKY_UNKNOWN;
    }
    float to_sun[3];
    bool sun = false;
    if ((file.flags & 1) != 0 && file.sun < count) {
        const uint64_t place = models + file.sun * PLACE_BYTES;
        const uint64_t model = pointer_at(place);
        sun = model && shines(place) && (by_bone(at, model, to_sun) || by_angles(place, to_sun)) && to_sun[1] > DOWN;
    }
    float to_moon[3];
    const uint64_t moon_place = find_moon(models, count);
    const bool moon = moon_place && shines(moon_place) && by_angles(moon_place, to_moon);
    if (sun && (!moon || to_sun[1] >= sinf(low_sun * RADIANS) || to_sun[1] >= to_moon[1])) {
        memcpy(to_disc, to_sun, sizeof to_sun);
        return WSMOD_SKY_SUN;
    }
    if (moon && to_moon[1] >= sinf(low_moon * RADIANS)) {
        memcpy(to_disc, to_moon, sizeof to_moon);
        return WSMOD_SKY_MOON;
    }
    return WSMOD_SKY_NEITHER;
}
