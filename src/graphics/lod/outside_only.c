// outside_only.c - see outside_only.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "outside_only.h"

#include "../../utils/numbers.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// It is drawn from so many sides, in rings; right above is one more. Each ring looks between those of the last.
#define SIDES 8
static constexpr float QUARTER = 1.57079633f; ///< Of a circle.
/// How steeply each ring looks down.
static constexpr float RINGS[] = {-0.25f, 0.3f, 0.85f};
#define RING_COUNT (sizeof RINGS / sizeof RINGS[0])
/// How many pixels the pictures have each way.
#define PIXELS 160
/// A triangle that is smaller than so many pixels can have been missed.
static constexpr float LEAST_PIXELS = 2.0f;
/// No triangle.
static constexpr uint32_t NONE = UINT32_MAX;

/// A picture: which triangle is nearest in each pixel, and how near that is.
typedef struct {
    uint32_t nearest[PIXELS][PIXELS];
    float near[PIXELS][PIXELS];
} Picture;

/// From where a shape is looked at: its middle, how many pixels a meter is, and the axes to the right, up, and to whoever
/// looks.
typedef struct {
    float middle[3];
    float scale;
    float axes[3][3];
} Look;

/// Looks from a side.
///
/// @param look   Its middle and scale are there; receives the axes.
/// @param turn   How far around.
/// @param steep  How steeply down.
static void look_from(Look* look, const float turn, const float steep) {
    const float right[3] = {cosf(turn), 0.0f, sinf(turn)};
    const float up[3] = {sinf(turn) * sinf(steep), cosf(steep), -cosf(turn) * sinf(steep)};
    const float back[3] = {-sinf(turn) * cosf(steep), sinf(steep), cosf(turn) * cosf(steep)};
    memcpy(look->axes[0], right, sizeof right);
    memcpy(look->axes[1], up, sizeof up);
    memcpy(look->axes[2], back, sizeof back);
}

/// Draws a triangle, if it faces whoever looks.
///
/// @param picture  Into this.
/// @param look     From where.
/// @param shape    The shape.
/// @param number   The triangle's.
static void draw(Picture* picture, const Look* look, const WSModModelShape* shape, const uint32_t number) {
    float at[3][3]; // each corner's x, y, and nearness
    for (size_t corner = 0; corner < 3; corner++) {
        const float* place = shape->points[shape->indices[number * 3 + corner]].place;
        for (size_t axis = 0; axis < 3; axis++) {
            const float* way = look->axes[axis];
            const float along = (place[0] - look->middle[0]) * way[0] + (place[1] - look->middle[1]) * way[1] +
                (place[2] - look->middle[2]) * way[2];
            at[corner][axis] = axis < 2 ? along * look->scale + PIXELS / 2.0f : along;
        }
    }
    const float right[2] = {at[1][0] - at[0][0], at[1][1] - at[0][1]};
    const float left[2] = {at[2][0] - at[0][0], at[2][1] - at[0][1]};
    const float twice = right[0] * left[1] - left[0] * right[1];
    if (!(twice > 0.0f)) {
        return;
    }
    int32_t first[2];
    int32_t last[2];
    for (size_t axis = 0; axis < 2; axis++) {
        const float low = wsmod_smaller(at[0][axis], wsmod_smaller(at[1][axis], at[2][axis]));
        const float high = wsmod_larger(at[0][axis], wsmod_larger(at[1][axis], at[2][axis]));
        first[axis] = (int32_t)wsmod_larger(low, 0.0f);
        last[axis] = (int32_t)wsmod_smaller(high, PIXELS - 1.0f);
    }
    for (int32_t y = first[1]; y <= last[1]; y++) {
        const float up = (float)y + 0.5f - at[0][1];
        for (int32_t x = first[0]; x <= last[0]; x++) {
            const float across = (float)x + 0.5f - at[0][0];
            const float second = (across * left[1] - left[0] * up) / twice;
            const float third = (right[0] * up - across * right[1]) / twice;
            if (second < 0.0f || third < 0.0f || second + third > 1.0f) {
                continue;
            }
            const float near = at[0][2] + second * (at[1][2] - at[0][2]) + third * (at[2][2] - at[0][2]);
            if (picture->nearest[y][x] == NONE || near > picture->near[y][x]) {
                picture->nearest[y][x] = number;
                picture->near[y][x] = near;
            }
        }
    }
}

/// Whether a part has a texture with holes.
///
/// @param part  The part.
/// @return True if so.
static bool has_holes(const WSModModelPart* part) {
    for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
        if (part->layers[i].holes) {
            return true;
        }
    }
    return false;
}

/// Draws all that hides something, and notes what is seen of it.
///
/// @param picture  To draw in.
/// @param look     From where.
/// @param shape    The shape.
/// @param seen     For each triangle whether it was seen; receives more.
static void note_seen(Picture* picture, const Look* look, const WSModModelShape* shape, bool* seen) {
    memset(picture->nearest, 0xff, sizeof picture->nearest);
    for (uint32_t i = 0; i < shape->part_count; i++) {
        const WSModModelPart* part = &shape->parts[i];
        for (uint32_t at = part->first; !has_holes(part) && at + 3 <= part->first + part->count; at += 3) {
            draw(picture, look, shape, at / 3);
        }
    }
    for (size_t i = 0; i < PIXELS * PIXELS; i++) {
        const uint32_t nearest = picture->nearest[i / PIXELS][i % PIXELS];
        if (nearest != NONE) {
            seen[nearest] = true;
        }
    }
}

/// The surface of a triangle.
///
/// @param shape    The shape.
/// @param corners  The triangle's.
/// @return It, in square meters.
static float surface_of(const WSModModelShape* shape, const uint16_t corners[3]) {
    const float* corner_one = shape->points[corners[0]].place;
    const float* corner_two = shape->points[corners[1]].place;
    const float* corner_three = shape->points[corners[2]].place;
    const float first[3] = {
            corner_two[0] - corner_one[0],
            corner_two[1] - corner_one[1],
            corner_two[2] - corner_one[2],
        };
    const float second[3] = {
            corner_three[0] - corner_one[0],
            corner_three[1] - corner_one[1],
            corner_three[2] - corner_one[2],
        };
    const float x = first[1] * second[2] - first[2] * second[1];
    const float y = first[2] * second[0] - first[0] * second[2];
    const float z = first[0] * second[1] - first[1] * second[0];
    return sqrtf(x * x + y * y + z * z) / 2.0f;
}

/// Moves what stays together, part by part: they lie one after another.
///
/// @param shape  The shape.
/// @param seen   For each triangle whether it was seen.
/// @param least  A smaller triangle stays all the same, in square meters.
static void take_out(WSModModelShape* shape, const bool* seen, const float least) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < shape->part_count; i++) {
        WSModModelPart* part = &shape->parts[i];
        const bool all = has_holes(part);
        const uint32_t first = count;
        for (uint32_t at = part->first; at + 3 <= part->first + part->count; at += 3) {
            const uint16_t* corners = &shape->indices[at];
            if (all || seen[at / 3] || surface_of(shape, corners) < least) {
                memmove(&shape->indices[count], corners, 3 * sizeof *corners);
                count += 3;
            }
        }
        part->first = first;
        part->count = count - first;
    }
    shape->index_count = count;
}

/// Draws it from all around and takes out what was in no picture.
void wsmod_outside_only(WSModModelShape* shape) {
    Look look;
    float radius = 0.0f;
    for (size_t axis = 0; axis < 3; axis++) {
        look.middle[axis] = (shape->min[axis] + shape->max[axis]) / 2.0f;
    }
    for (uint32_t i = 0; i < shape->point_count; i++) {
        const float* place = shape->points[i].place;
        const float away[3] = {place[0] - look.middle[0], place[1] - look.middle[1], place[2] - look.middle[2]};
        radius = wsmod_larger(radius, sqrtf(away[0] * away[0] + away[1] * away[1] + away[2] * away[2]));
    }
    Picture* picture = malloc(sizeof *picture);
    bool* seen = calloc(shape->index_count / 3 + 1, sizeof *seen);
    if (picture && seen && radius > 0.0f && isfinite(radius)) {
        look.scale = (PIXELS / 2.0f - 1.0f) / radius;
        for (size_t i = 0; i < RING_COUNT * SIDES; i++) {
            const size_t ring = i / SIDES;
            const float between = (float)ring / RING_COUNT;
            look_from(&look, ((float)(i % SIDES) + between) * 4.0f * QUARTER / SIDES, RINGS[ring]);
            note_seen(picture, &look, shape, seen);
        }
        look_from(&look, 0.0f, QUARTER);
        note_seen(picture, &look, shape, seen);
        take_out(shape, seen, LEAST_PIXELS / (look.scale * look.scale));
    }
    free(seen);
    free(picture);
}
