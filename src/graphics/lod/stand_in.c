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

/// An object further away than so many times its radius is too small to be missed. On a screen of 1440 it is about 10
/// pixels high then.
static constexpr float SEEN_RADII = 275.0f;
/// What is smaller than this is never seen as far away as the end of all is: it goes by its size, not with others.
static constexpr float LEAST_PART_RADIUS_M = 6.0f;

/// What is so high, in meters, and so much higher than wide is a landmark: a tower or a spire. Cliffs, the walls of
/// craters, and mountains of ice are wider: they are to look as the land they stand in.
static constexpr float LANDMARK_HIGH_M = 300.0f;
static constexpr float LANDMARK_HIGHER = 1.5f;
/// The haze hides so much of a landmark at most: all of it hidden it was a flat patch, darker than the sky, as the
/// haze's color is not quite that of the sky that is seen behind it.
static constexpr float LANDMARK_HAZE = 0.8f;

/// How far a simple shape's surface can be from its model's, as a share of its radius.
static constexpr float OFF_RADII = 0.1f;

/// Turns a direction as an object is turned.
///
/// @param quaternion  How: a quaternion.
/// @param vector      The direction.
/// @param out         Receives it.
static void turn(const float quaternion[4], const float vector[3], float out[3]) {
    const float crossed[3] = {
            2.0f * (quaternion[1] * vector[2] - quaternion[2] * vector[1]),
            2.0f * (quaternion[2] * vector[0] - quaternion[0] * vector[2]),
            2.0f * (quaternion[0] * vector[1] - quaternion[1] * vector[0]),
        };
    out[0] = vector[0] + quaternion[3] * crossed[0] + quaternion[1] * crossed[2] - quaternion[2] * crossed[1];
    out[1] = vector[1] + quaternion[3] * crossed[1] + quaternion[2] * crossed[0] - quaternion[0] * crossed[2];
    out[2] = vector[2] + quaternion[3] * crossed[2] + quaternion[0] * crossed[1] - quaternion[1] * crossed[0];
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
    for (size_t axis = 0; axis < 3; axis++) {
        middle[axis] = place->at[axis] + place->scale * up * turned[1][axis];
        float center = place->at[axis];
        float reaches = 0.0f;
        for (size_t i = 0; i < 3; i++) {
            center += place->scale * (reach->max[i] + reach->min[i]) / 2.0f * turned[i][axis];
            reaches += place->scale * (reach->max[i] - reach->min[i]) / 2.0f * fabsf(turned[i][axis]);
        }
        object.body.center[axis] = center;
        object.body.min[axis] = center - reaches;
        object.body.max[axis] = center + reaches;
    }
    memcpy(object.whole, object.body.center, sizeof object.whole);
    object.body.radius = wsmod_stand_in_radius(reach, place->scale);
    object.height = place->scale * 2.0f * half_height;
    object.half = place->scale * reach->wide;
    object.landmark = object.solid && object.height >= LANDMARK_HIGH_M &&
        object.height >= 2.0f * object.half * LANDMARK_HIGHER;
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
    for (size_t axis = 0; axis < 3; axis++) {
        min[axis] = object->foot[axis] - reaches[axis];
        max[axis] = object->foot[axis] + reaches[axis];
    }
    max[1] += object->height;
}

/// How much of a thing there is by how far it is from something: all of it in reach, none of it out of reach, and in
/// between only for as long as it takes to come or go. Most are far from the limit: where they were is not looked at.
///
/// @param at      Where it is.
/// @param from    What it is seen from.
/// @param before  Where that was ARRIVAL_MS ago.
/// @param moved   How far at most that has moved since.
/// @param reach   Up to where it is in reach.
/// @return From 0 to 1.
static float share_by(const float at[3], const float from[3], const float before[3], const float moved,
                      const float reach) {
    float now = 0.0f;
    float then = 0.0f;
    for (size_t axis = 0; axis < 3; axis++) {
        now += (at[axis] - from[axis]) * (at[axis] - from[axis]);
        then += (at[axis] - before[axis]) * (at[axis] - before[axis]);
    }
    if (reach > moved && now <= (reach - moved) * (reach - moved)) {
        return 1.0f;
    }
    if (now >= (reach + moved) * (reach + moved)) {
        return 0.0f;
    }
    return wsmod_share_in_reach(sqrtf(now), sqrtf(then), reach);
}

/// How much of a stand-in there is.
///
/// @param view    How it is seen.
/// @param object  The object.
/// @return From 0, none, to 1.
static float opacity_of(const WSModStandInView* view, const WSModStandIn* object) {
    const WSModViewpoints* views = view->views;
    const float along_ground[3] = {object->whole[0], 0.0f, object->whole[2]};
    const float middle[3] = {view->middle[0], 0.0f, view->middle[2]};
    const float middle_before[3] = {views->before.middle[0], 0.0f, views->before.middle[2]};
    const float by_end = share_by(along_ground, middle, middle_before, views->moved,
                                  object->landmark ? view->landmark_m : view->far_m);
    if (by_end <= 0.0f) {
        return 0.0f;
    }
    const float eye[3] = {
            view->eye[0] + view->middle[0], view->eye[1] + view->middle[1], view->eye[2] + view->middle[2],
        };
    const float by_size = share_by(object->body.center, eye, views->before.eye, views->moved,
                                   object->body.radius * SEEN_RADII);
    if (by_size <= 0.0f) {
        return 0.0f;
    }
    // whole until the game's own is half there: two halves over each other would let some of the land through
    const float left = 2.0f - 2.0f * view->solid(&object->body);
    const float in_reach = by_end < by_size ? by_end : by_size;
    const float least = left < in_reach ? left : in_reach;
    return least < 1.0f ? least : 1.0f;
}

/// Finds a place for one that is drawn, or for all its parts: the whole ones from the first on, the others from the
/// end.
///
/// @param opacity  How much of it there is.
/// @param slots    How many places it needs.
/// @param room     How many there are.
/// @param whole    How many are taken from the first on; added to.
/// @param fading   And from the end.
/// @param first    Receives the first of its places.
/// @return False if there is no room.
static bool take_places(const float opacity, const size_t slots, const size_t room, size_t* whole, size_t* fading,
                        size_t* first) {
    if (*whole + *fading + slots > room) {
        return false;
    }
    if (opacity < 1.0f) {
        *fading += slots;
        *first = room - *fading;
    }
    else {
        *first = *whole;
        *whole += slots;
    }
    return true;
}

/// Adds a picture, or all parts of a large one.
///
/// @param view     How it is seen.
/// @param object   The object.
/// @param opacity  How much of it there is.
/// @param drawn    To these, if there is room.
static void add_picture(const WSModStandInView* view, const WSModStandIn* object, const float opacity,
                        WSModStandInsDrawn* drawn) {
    size_t first;
    if (!take_places(opacity, object->slots, WSMOD_MOST_PICTURES, &drawn->picture_count, &drawn->fading_pictures,
                     &first)) {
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
        drawn->pictures[first + i] = one;
    }
}

/// Adds a simple shape, or all those a fine one is made of.
///
/// @param view     How it is seen.
/// @param object   The object.
/// @param opacity  How much of it there is.
/// @param drawn    To these, if there is room.
static void add_simple(const WSModStandInView* view, const WSModStandIn* object, const float opacity,
                       WSModStandInsDrawn* drawn) {
    size_t first;
    if (!take_places(opacity, object->slots, WSMOD_MOST_SHAPES, &drawn->simple_count, &drawn->fading_simple,
                     &first)) {
        drawn->left_out++;
        return;
    }
    WSModSimpleDrawn* one = &drawn->simple[first];
    memset(one, 0, sizeof *one);
    for (size_t axis = 0; axis < 3; axis++) {
        one->at[axis] = object->at[axis] - view->middle[axis];
    }
    one->scale = object->scale;
    memcpy(one->turn, object->turn, sizeof one->turn);
    memcpy(one->tint, object->tint, sizeof one->tint);
    one->opacity = opacity;
    one->shape = (float)object->slot;
    one->off = object->body.radius * OFF_RADII;
    one->most_haze = object->landmark ? LANDMARK_HAZE : 1.0f;
    for (uint32_t i = 1; i < object->slots; i++) {
        one[i] = *one;
        one[i].shape = (float)(object->slot + i);
    }
}

/// Those near enough, large enough, in the picture, and not all there in the game's own way. Whether something hides
/// them is only asked for a whole block: to ask for each took ten times as long as to draw those that are hidden.
void wsmod_choose_stand_ins(const WSModStandInView* view, const WSModStandIn* objects, const size_t count,
                            WSModStandInsDrawn* drawn) {
    for (size_t i = 0; i < count; i++) {
        const WSModStandIn* object = &objects[i];
        const float center[3] = {
                object->body.center[0] - view->middle[0], object->body.center[1] - view->middle[1],
                object->body.center[2] - view->middle[2],
            };
        if (!view->ready[object->kind] ||
            wsmod_view_sphere_outside(&view->sides, center, object->body.radius)) {
            continue;
        }
        const float opacity = opacity_of(view, object);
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

static_assert((WSMOD_BLOCKS_ACROSS & (WSMOD_BLOCKS_ACROSS - 1)) == 0, "the numbers above wrap around by bits");

/// Compares two objects for qsort by their blocks.
///
/// @param first   A WSModStandIn.
/// @param second  Another.
/// @return Below 0 if the first comes first.
static int compare_blocks(const void* first, const void* second) {
    return (int)block_of(first) - (int)block_of(second);
}

/// Finds what each object is part of: the largest it touches that is not too large for it, and what that is part of in
/// turn. Only solid ones, as trees that touch are no one thing, and only within a square.
///
/// @param objects  The objects.
/// @param count    How many.
static void find_wholes(WSModStandIn* objects, const size_t count) {
    size_t* large = malloc(2 * count * sizeof *large);
    if (!large) {
        return; // each goes by itself
    }
    size_t* part_of = large + count; // which of the large ones, or itself
    size_t found = 0;
    for (size_t i = 0; i < count; i++) {
        if (objects[i].solid && objects[i].body.radius >= LEAST_PART_RADIUS_M) {
            large[found] = i;
            found++;
        }
    }
    for (size_t i = 0; i < found; i++) {
        const WSModBody* body = &objects[large[i]].body;
        part_of[i] = i;
        for (size_t k = 0; k < found; k++) {
            const WSModBody* other = &objects[large[k]].body;
            if (other->radius > objects[large[part_of[i]]].body.radius && wsmod_body_is_part(body, other)) {
                part_of[i] = k;
            }
        }
    }
    for (size_t i = 0; i < found; i++) {
        size_t whole = i;
        while (part_of[whole] != whole) {
            // each is larger than the last
            whole = part_of[whole];
        }
        memcpy(objects[large[i]].whole, objects[large[whole]].body.center, sizeof objects[0].whole);
        objects[large[i]].landmark = objects[large[whole]].landmark;
    }
    free(large);
}

/// Sorts them, then goes through each block's.
void wsmod_stand_ins_sort(WSModStandIn* objects, const size_t count,
                          WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS]) {
    memset(blocks, 0, WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS * sizeof *blocks);
    if (count == 0) {
        return;
    }
    qsort(objects, count, sizeof *objects, compare_blocks);
    find_wholes(objects, count);
    for (size_t i = 0; i < count; i++) {
        const WSModStandIn* object = &objects[i];
        WSModStandInBlock* block = &blocks[block_of(object)];
        float min[3];
        float max[3];
        picture_room(object, min, max);
        for (size_t axis = 0; axis < 3; axis++) {
            min[axis] = fminf(min[axis], object->body.min[axis]);
            max[axis] = fmaxf(max[axis], object->body.max[axis]);
            block->min[axis] = block->count == 0 ? min[axis] : fminf(block->min[axis], min[axis]);
            block->max[axis] = block->count == 0 ? max[axis] : fmaxf(block->max[axis], max[axis]);
        }
        for (size_t axis = 0; axis < 2; axis++) {
            const float at = object->whole[axis * 2];
            block->whole_min[axis] = block->count == 0 ? at : fminf(block->whole_min[axis], at);
            block->whole_max[axis] = block->count == 0 ? at : fmaxf(block->whole_max[axis], at);
        }
        block->landmark = block->landmark || object->landmark;
        block->first = block->count == 0 ? i : block->first;
        block->count++;
    }
}

/// The cheap questions first.
bool wsmod_stand_in_block_shows(const WSModStandInView* view, const WSModStandInBlock* block) {
    float min[3]; // relative to the middle
    float max[3];
    for (size_t axis = 0; axis < 3; axis++) {
        min[axis] = block->min[axis] - view->middle[axis];
        max[axis] = block->max[axis] - view->middle[axis];
    }
    const float west = block->whole_min[0] - view->middle[0];
    const float east = view->middle[0] - block->whole_max[0];
    const float north = block->whole_min[1] - view->middle[2];
    const float south = view->middle[2] - block->whole_max[1];
    const float x = wsmod_larger(wsmod_larger(west, east), 0.0f);
    const float z = wsmod_larger(wsmod_larger(north, south), 0.0f);
    const float furthest = block->landmark ? view->landmark_m : view->far_m;
    const float reach = furthest + view->views->moved; // what has just left it is still going
    return block->count > 0 && x * x + z * z <= reach * reach &&
        !wsmod_view_box_outside(&view->sides, min, max) && !view->hidden(view->scene, block->min, block->max);
}
