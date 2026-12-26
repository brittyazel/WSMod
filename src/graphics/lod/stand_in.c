// stand_in.c - see stand_in.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_in.h"

#include "forms.h"

#include "../../utils/numbers.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// An object further away than so many times its radius is too small to be missed; up to the first it is whole. On a
/// screen of 1440 it is about 10 pixels high then.
static constexpr float WHOLE_RADII = 250.0f;
static constexpr float GONE_RADII = 300.0f;

/// How far a simple shape's surface can be from its model's, as a share of its radius.
static constexpr float OFF_RADII = 0.1f;

/// Turns a direction as an object is turned.
///
/// @param q    How: a quaternion.
/// @param v    The direction.
/// @param out  Receives it.
static void turn(const float q[4], const float v[3], float out[3]) {
    const float t[3] = {
            2.0f * (q[1] * v[2] - q[2] * v[1]),
            2.0f * (q[2] * v[0] - q[0] * v[2]),
            2.0f * (q[0] * v[1] - q[1] * v[0]),
        };
    out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
    out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
    out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}

/// As the game has it.
float wsmod_stand_in_radius(const WSModModelReach* reach, const float scale) {
    return scale * hypotf(reach->wide, (reach->high - reach->low) / 2.0f);
}

/// The room is that of its kind's box, turned. A leaning one's picture stands upright in the middle of the cylinder
/// around it.
WSModStandIn wsmod_stand_in_at(const WSModModelPlace* place, const WSModModelReach* reach, const uint32_t kind) {
    constexpr float axes[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    float turned[3][3];
    for (size_t i = 0; i < 3; i++) {
        turn(place->turn, axes[i], turned[i]);
    }
    const WSModFormRoom* room = &WSMOD_FORM_ROOMS[wsmod_form_of_kind(kind)];
    WSModStandIn object = {
            .kind = kind, .slot = wsmod_first_slot(kind), .slots = (uint16_t)room->slots, .solid = room->solid,
            .scale = place->scale,
        };
    memcpy(object.at, place->at, sizeof object.at);
    memcpy(object.turn, place->turn, sizeof object.turn);
    const float half_height = (reach->high - reach->low) / 2.0f;
    const float up = (reach->high + reach->low) / 2.0f;
    float middle[3]; // of the upright cylinder around the model
    for (size_t c = 0; c < 3; c++) {
        middle[c] = place->at[c] + place->scale * up * turned[1][c];
        float centre = place->at[c];
        float reaches = 0.0f;
        for (size_t i = 0; i < 3; i++) {
            centre += place->scale * (reach->max[i] + reach->min[i]) / 2.0f * turned[i][c];
            reaches += place->scale * (reach->max[i] - reach->min[i]) / 2.0f * fabsf(turned[i][c]);
        }
        object.body.centre[c] = centre;
        object.body.min[c] = centre - reaches;
        object.body.max[c] = centre + reaches;
    }
    object.body.radius = wsmod_stand_in_radius(reach, place->scale);
    object.height = place->scale * 2.0f * half_height;
    object.half = place->scale * reach->wide;
    object.foot[0] = middle[0];
    object.foot[1] = middle[1] - object.height / 2.0f;
    object.foot[2] = middle[2];
    object.east[0] = turned[0][0];
    object.east[1] = turned[2][0];
    object.south[0] = turned[0][2];
    object.south[1] = turned[2][2];
    memcpy(object.tint, place->tint, sizeof object.tint);
    return object;
}

/// Which side of its model an object shows: the pictures are from the first axis on, each an eighth of a circle further
/// toward the third.
///
/// @param object  The object.
/// @param toward  From it to the camera, east and south.
/// @return The side's number.
static uint32_t side_of(const WSModStandIn* object, const float toward[2]) {
    static_assert(WSMOD_PICTURE_SIDES == 8);
    constexpr float half_a_side = 0.41421356f; // the tangent of a sixteenth of a circle
    const float first = toward[0] * object->east[0] + toward[1] * object->south[0];
    const float third = toward[0] * object->east[1] + toward[1] * object->south[1];
    if (fabsf(third) <= half_a_side * fabsf(first)) {
        return first >= 0.0f ? 0 : 4;
    }
    if (fabsf(first) <= half_a_side * fabsf(third)) {
        return third >= 0.0f ? 2 : 6;
    }
    if (first >= 0.0f) {
        return third >= 0.0f ? 1 : 7;
    }
    return third >= 0.0f ? 3 : 5;
}

/// Works out the room an object's picture takes, whichever way it is seen.
///
/// @param object  The object.
/// @param min     Receives its smallest corner, in the world.
/// @param max     And its largest.
static void picture_room(const WSModStandIn* object, float min[3], float max[3]) {
    const float reaches[3] = {object->half, 0.0f, object->half};
    for (size_t c = 0; c < 3; c++) {
        min[c] = object->foot[c] - reaches[c];
        max[c] = object->foot[c] + reaches[c];
    }
    max[1] += object->height;
}

/// How much of a stand-in there is.
///
/// @param view    How it is seen.
/// @param object  The object.
/// @param centre  Its centre, relative to the middle.
/// @return From 0, none, to 1.
static float opacity_of(const WSModStandInView* view, const WSModStandIn* object, const float centre[3]) {
    float apart = 0.0f;
    for (size_t c = 0; c < 3; c++) {
        apart += (centre[c] - view->eye[c]) * (centre[c] - view->eye[c]);
    }
    const float radii = sqrtf(apart) / object->body.radius;
    if (radii >= GONE_RADII) {
        return 0.0f;
    }
    // whole until the game's own is half there: two halves over each other would let some of the land through
    const float left = 2.0f - 2.0f * view->solid(&object->body);
    const float by_size = (GONE_RADII - radii) / (GONE_RADII - WHOLE_RADII);
    const float least = left < by_size ? left : by_size;
    return least < 1.0f ? least : 1.0f;
}

/// Adds a picture, or all parts of a large one.
///
/// @param view     How it is seen.
/// @param object   The object.
/// @param opacity  How much of it there is.
/// @param drawn    To these, if there is room.
static void add_picture(const WSModStandInView* view, const WSModStandIn* object, const float opacity,
                        WSModStandInsDrawn* drawn) {
    if (drawn->picture_count + object->slots > WSMOD_MOST_PICTURES) {
        drawn->left_out++;
        return;
    }
    const float* middle = view->middle;
    const float foot[3] = {object->foot[0] - middle[0], object->foot[1] - middle[1], object->foot[2] - middle[2]};
    const float toward[2] = {view->eye[0] - foot[0], view->eye[2] - foot[2]};
    const uint32_t side = side_of(object, toward);
    for (uint32_t i = 0; i < object->slots; i++) {
        const WSModStandInDrawn one = {
                .foot = {foot[0], foot[1], foot[2]}, .height = object->height, .half = object->half,
                .picture = (float)((object->slot + i) * WSMOD_PICTURE_SIDES + side), .opacity = opacity,
                .tint = {object->tint[0], object->tint[1], object->tint[2]},
                .part = object->slots > 1 ? (float)(i + 1) : 0.0f,
            };
        drawn->pictures[drawn->picture_count + i] = one;
    }
    drawn->picture_count += object->slots;
}

/// Adds a simple shape, or all those a fine one is made of.
///
/// @param view     How it is seen.
/// @param object   The object.
/// @param opacity  How much of it there is.
/// @param drawn    To these, if there is room.
static void add_simple(const WSModStandInView* view, const WSModStandIn* object, const float opacity,
                       WSModStandInsDrawn* drawn) {
    if (drawn->simple_count + object->slots > WSMOD_MOST_SHAPES) {
        drawn->left_out++;
        return;
    }
    WSModSimpleDrawn* one = &drawn->simple[drawn->simple_count];
    memset(one, 0, sizeof *one);
    for (size_t c = 0; c < 3; c++) {
        one->at[c] = object->at[c] - view->middle[c];
    }
    one->scale = object->scale;
    memcpy(one->turn, object->turn, sizeof one->turn);
    memcpy(one->tint, object->tint, sizeof one->tint);
    one->opacity = opacity;
    one->shape = (float)object->slot;
    one->off = object->body.radius * OFF_RADII;
    for (uint32_t i = 1; i < object->slots; i++) {
        one[i] = *one;
        one[i].shape = (float)(object->slot + i);
    }
    drawn->simple_count += object->slots;
}

/// Those near enough, large enough, in the picture, and not all there in the game's own way. Whether something hides
/// them is only asked for a whole block: to ask for each took ten times as long as to draw those that are hidden.
void wsmod_choose_stand_ins(const WSModStandInView* view, const WSModStandIn* objects, const size_t count,
                            WSModStandInsDrawn* drawn) {
    for (size_t i = 0; i < count; i++) {
        const WSModStandIn* object = &objects[i];
        const float centre[3] = {
                object->body.centre[0] - view->middle[0], object->body.centre[1] - view->middle[1],
                object->body.centre[2] - view->middle[2],
            };
        if (!view->ready[object->kind] || centre[0] * centre[0] + centre[2] * centre[2] > view->far_m * view->far_m ||
            wsmod_view_sphere_outside(&view->sides, centre, object->body.radius)) {
            continue;
        }
        const float opacity = opacity_of(view, object, centre);
        if (!(opacity > 0.0f)) {
            continue;
        }
        if (object->solid) {
            add_simple(view, object, opacity, drawn);
        }
        else {
            add_picture(view, object, opacity, drawn);
        }
    }
}

/// Which block of its square an object is in, by its place.
///
/// @param object  The object.
/// @return The block's number.
static size_t block_of(const WSModStandIn* object) {
    constexpr float side = (float)WSMOD_SQUARE_M / WSMOD_BLOCKS_ACROSS;
    const int32_t column = (int32_t)floorf(object->at[0] / side);
    const int32_t row = (int32_t)floorf(object->at[2] / side);
    // the world's middle is a corner of a square, so these count on from there
    return (size_t)((row & (WSMOD_BLOCKS_ACROSS - 1)) * WSMOD_BLOCKS_ACROSS + (column & (WSMOD_BLOCKS_ACROSS - 1)));
}
static_assert((WSMOD_BLOCKS_ACROSS & (WSMOD_BLOCKS_ACROSS - 1)) == 0, "the numbers above wrap round by bits");

/// Compares two objects for qsort by their blocks.
///
/// @param a  A WSModStandIn.
/// @param b  Another.
/// @return Below 0 if the first comes first.
static int compare_blocks(const void* a, const void* b) {
    return (int)block_of(a) - (int)block_of(b);
}

/// Sorts them, then goes through each block's.
void wsmod_stand_ins_sort(WSModStandIn* objects, const size_t count,
                          WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS]) {
    memset(blocks, 0, WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS * sizeof *blocks);
    if (count == 0) {
        return;
    }
    qsort(objects, count, sizeof *objects, compare_blocks);
    for (size_t i = 0; i < count; i++) {
        const WSModStandIn* object = &objects[i];
        WSModStandInBlock* block = &blocks[block_of(object)];
        float min[3];
        float max[3];
        picture_room(object, min, max);
        for (size_t c = 0; c < 3; c++) {
            min[c] = fminf(min[c], object->body.min[c]);
            max[c] = fmaxf(max[c], object->body.max[c]);
            block->min[c] = block->count == 0 ? min[c] : fminf(block->min[c], min[c]);
            block->max[c] = block->count == 0 ? max[c] : fmaxf(block->max[c], max[c]);
        }
        block->first = block->count == 0 ? i : block->first;
        block->count++;
    }
}

/// The cheap questions first.
bool wsmod_stand_in_block_shows(const WSModStandInView* view, const WSModStandInBlock* block) {
    float min[3]; // relative to the middle
    float max[3];
    for (size_t c = 0; c < 3; c++) {
        min[c] = block->min[c] - view->middle[c];
        max[c] = block->max[c] - view->middle[c];
    }
    const float x = wsmod_larger(wsmod_larger(min[0], -max[0]), 0.0f);
    const float z = wsmod_larger(wsmod_larger(min[2], -max[2]), 0.0f);
    return block->count > 0 && x * x + z * z <= view->far_m * view->far_m &&
        !wsmod_view_box_outside(&view->sides, min, max) && !view->hidden(view->scene, block->min, block->max);
}
