// character_list.c - taking characters off a view's list (see character_list.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "character_list.h"

#include "../../utils/body_box.h"

#include <math.h>
#include <string.h>

/// The scene's box of a character: the smallest corner, then (+0x10) the largest.
static constexpr size_t BOX_MIN = 0x100;
static constexpr size_t BOX_MAX = 0x110;
/// Where a model keeps its data (a pointer; nullptr until it is loaded) and its matrix to the world.
static constexpr size_t MODEL_DATA = 0x40;
static constexpr size_t MODEL_MATRIX = 0x50;
/// The box round its body in its own space, as it was last asked for, and whether that still holds (FUN_1402fced0 works
/// it out, FUN_1402f80c0 clears the mark as it starts an animation).
static constexpr size_t MODEL_BODY_MIN = 0x610;
static constexpr size_t MODEL_BODY_MAX = 0x620;
static constexpr size_t MODEL_BODY_HOLDS = 0x630;
/// What it is worked out from: an array of pointers to the model's animation channels, and how many there are; ...
static constexpr size_t MODEL_CHANNELS = 0x368;
static constexpr size_t MODEL_CHANNEL_COUNT = 0x370;
/// ... each channel's first playing animation, and the next one of each; ...
static constexpr size_t CHANNEL_PLAYING = 0x8;
static constexpr size_t PLAYING_NEXT = 0x60;
/// ... what is played (nullptr: nothing), with the box round the body in all of it; ...
static constexpr size_t PLAYING_ANIMATION = 0x20;
static constexpr size_t ANIMATION_MIN = 0x40;
static constexpr size_t ANIMATION_MAX = 0x50;
/// ... and the box in the model's data, for a model that plays nothing.
static constexpr size_t DATA_MIN = 0x410;
static constexpr size_t DATA_MAX = 0x420;
/// More channels than this, or animations in one, are not believed. (The game drops the least of more than four.)
static constexpr uint64_t MOST_CHANNELS = 256;
static constexpr size_t MOST_PLAYING = 64;
static constexpr size_t LINK = 0x440;
static constexpr size_t NEXT = 0x448;

/// Reads a pointer field.
///
/// @param at  Where it is.
/// @return The pointer.
static uint8_t* read_pointer(const uint8_t* at) {
    uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Writes a pointer field.
///
/// @param at       Where it is.
/// @param pointer  The pointer.
static void write_pointer(uint8_t* at, const uint8_t* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Unlinks a character: the pointer to it now points at the next, which knows it, and its own links are cleared.
///
/// @param character  The character.
static void unlink_character(uint8_t* character) {
    uint8_t* link = read_pointer(character + LINK);
    uint8_t* next = read_pointer(character + NEXT);
    if (link) {
        write_pointer(link, next);
    }
    if (next) {
        write_pointer(next + LINK, link);
    }
    write_pointer(character + LINK, nullptr);
    write_pointer(character + NEXT, nullptr);
}

/// Reads the scene's box of a character.
///
/// @param character  The character.
/// @param min        Receives its smallest corner.
/// @param max        Receives its largest corner.
/// @return False if it is not a box (empty, or not numbers).
static bool scene_box(const uint8_t* character, float min[3], float max[3]) {
    memcpy(min, character + BOX_MIN, 3 * sizeof(float));
    memcpy(max, character + BOX_MAX, 3 * sizeof(float));
    for (int axis = 0; axis < 3; axis++) {
        const bool is_box = isfinite(min[axis]) && isfinite(max[axis]) && min[axis] < max[axis];
        if (!is_box) {
            return false;
        }
    }
    return true;
}

/// Makes a box larger where it has to be to hold what an animation needs.
///
/// @param animation  The animation.
/// @param min        The box's smallest corner.
/// @param max        Its largest.
static void add_animation(const uint8_t* animation, float min[3], float max[3]) {
    float animation_min[3];
    float animation_max[3];
    memcpy(animation_min, animation + ANIMATION_MIN, sizeof animation_min);
    memcpy(animation_max, animation + ANIMATION_MAX, sizeof animation_max);
    for (int axis = 0; axis < 3; axis++) {
        min[axis] = fminf(min[axis], animation_min[axis]);
        max[axis] = fmaxf(max[axis], animation_max[axis]);
    }
}

/// Works out the box round a model's body as FUN_1402fced0 does, but writes nothing to the model: what all the
/// animations now playing need, or the one in the model's data if that is no box.
///
/// @param model  The model.
/// @param min    Receives the smallest corner, in the model's space.
/// @param max    Receives the largest.
/// @return False if the model is not loaded, or its animations are not to be believed.
static bool work_out_body(const uint8_t* model, float min[3], float max[3]) {
    const uint8_t* data = read_pointer(model + MODEL_DATA);
    const uint8_t* channels = read_pointer(model + MODEL_CHANNELS);
    uint64_t channel_count;
    memcpy(&channel_count, model + MODEL_CHANNEL_COUNT, sizeof channel_count);
    if (!data || channel_count > MOST_CHANNELS || (channel_count > 0 && !channels)) {
        return false;
    }
    for (int axis = 0; axis < 3; axis++) {
        min[axis] = INFINITY;
        max[axis] = -INFINITY;
    }
    for (uint64_t i = 0; i < channel_count; i++) {
        const uint8_t* channel = read_pointer(channels + i * sizeof(void*));
        size_t playing_count = 0;
        for (const uint8_t* playing = read_pointer(channel + CHANNEL_PLAYING); playing;
             playing = read_pointer(playing + PLAYING_NEXT)) {
            playing_count++;
            if (playing_count > MOST_PLAYING) {
                return false;
            }
            const uint8_t* animation = read_pointer(playing + PLAYING_ANIMATION);
            if (animation) {
                add_animation(animation, min, max);
            }
        }
    }
    if (max[0] < min[0] || max[1] < min[1] || max[2] < min[2]) {
        memcpy(min, data + DATA_MIN, 3 * sizeof(float));
        memcpy(max, data + DATA_MAX, 3 * sizeof(float));
    }
    return true;
}

/// The box round a model's body, in its own space: the one the model keeps while that holds, else worked out here. The
/// game works it out again only when something asks it to, which for a character left out may be never.
///
/// @param model  The model.
/// @param min    Receives the smallest corner.
/// @param max    Receives the largest.
/// @return False if there is none.
static bool body_of(const uint8_t* model, float min[3], float max[3]) {
    uint32_t holds;
    memcpy(&holds, model + MODEL_BODY_HOLDS, sizeof holds);
    if (holds == 0) {
        return work_out_body(model, min, max);
    }
    memcpy(min, model + MODEL_BODY_MIN, 3 * sizeof(float));
    memcpy(max, model + MODEL_BODY_MAX, 3 * sizeof(float));
    return true;
}

/// The body's, cut to the scene's; the scene's if there is none, or nothing is left of it (one of the two is out of
/// date).
bool wsmod_character_box(const uint8_t* character, const float margin_m, float min[3], float max[3]) {
    const uint8_t* model = read_pointer(character + WSMOD_CHARACTER_MODEL);
    if (!model || !scene_box(character, min, max)) {
        return false;
    }
    float matrix[4][4];
    float body_min[3];
    float body_max[3];
    memcpy(matrix, model + MODEL_MATRIX, sizeof matrix);
    float world_min[3];
    float world_max[3];
    if (!body_of(model, body_min, body_max) ||
        !wsmod_body_box(body_min, body_max, matrix, margin_m, world_min, world_max)) {
        return true;
    }
    for (int axis = 0; axis < 3; axis++) {
        world_min[axis] = fmaxf(world_min[axis], min[axis]);
        world_max[axis] = fminf(world_max[axis], max[axis]);
        if (!(world_min[axis] < world_max[axis])) {
            return true;
        }
    }
    memcpy(min, world_min, sizeof world_min);
    memcpy(max, world_max, sizeof world_max);
    return true;
}

/// Walks the list, the next character read before one is unlinked.
WSModCharactersLeftOut wsmod_character_list_filter(uint8_t* scene, const float margin_m,
                                                   WSModCharacterLeaveOut* leave_out, void* context) {
    WSModCharactersLeftOut result = {};
    uint8_t* character = read_pointer(scene + WSMOD_CHARACTER_LIST);
    while (character) {
        uint8_t* next = read_pointer(character + NEXT);
        result.listed++;
        float min[3];
        float max[3];
        if (wsmod_character_box(character, margin_m, min, max) && leave_out(context, character, min, max)) {
            unlink_character(character);
            result.left_out++;
        }
        character = next;
    }
    return result;
}
