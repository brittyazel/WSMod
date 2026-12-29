// plant_outline.c - picking the points (see plant_outline.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "plant_outline.h"

#include <float.h>
#include <math.h>
#include <string.h>

/// The part of a model's height, from below, whose points count as its bottom.
static constexpr float BOTTOM_PART = 0.25f;
/// The least height of a model, in meters.
static constexpr float LEAST_HEIGHT = 0.01f;
/// Points nearer than this to one that was picked, in parts of the model's height, add nothing.
static constexpr float APART = 0.3f;

/// A model's points.
typedef struct {
    const uint8_t* points;
    size_t stride;
    size_t count;
    float bottom; ///< The height up to which they count as the bottom.
} ModelPoints;

/// Reads a point.
///
/// @param model  The points.
/// @param i      Which.
/// @param point  Receives it.
static void read_point(const ModelPoints* model, const size_t i, float point[3]) {
    memcpy(point, model->points + i * model->stride, 3 * sizeof(float));
}

/// The distance between two points.
///
/// @param first   One.
/// @param second  The other.
/// @return It.
static float distance(const float first[3], const float second[3]) {
    const float x = first[0] - second[0];
    const float y = first[1] - second[1];
    const float z = first[2] - second[2];
    return sqrtf(x * x + y * y + z * z);
}

/// Finds the point over the bottom that is farthest from all tips picked so far, or from the middle if there is none.
///
/// @param model    The points.
/// @param outline  What was picked.
/// @param tip      Receives the point.
/// @return How far it is from the nearest of them: negative if no point is over the bottom.
static float next_tip(const ModelPoints* model, const WSModPlantOutline* outline, float tip[3]) {
    static const float MIDDLE[3] = {};
    float farthest = -1.0f;
    for (size_t i = 0; i < model->count; i++) {
        float point[3];
        read_point(model, i, point);
        if (point[1] <= model->bottom) {
            continue;
        }
        float nearest = outline->count == 0 ? distance(point, MIDDLE) : FLT_MAX;
        for (size_t k = 0; k < outline->count; k++) {
            nearest = fminf(nearest, distance(point, outline->tips[k]));
        }
        if (nearest > farthest) {
            farthest = nearest;
            memcpy(tip, point, sizeof point);
        }
    }
    return farthest;
}

/// Finds the bottom point nearest to a tip.
///
/// @param model  The points.
/// @param tip    The tip.
/// @param root   Receives it.
static void nearest_root(const ModelPoints* model, const float tip[3], float root[3]) {
    float nearest = FLT_MAX;
    for (size_t i = 0; i < model->count; i++) {
        float point[3];
        read_point(model, i, point);
        const float away = distance(point, tip);
        if (point[1] <= model->bottom && away < nearest) {
            nearest = away;
            memcpy(root, point, sizeof point);
        }
    }
}

/// Picks tips until there are enough or the next would be close to one there is.
WSModPlantOutline wsmod_plant_outline(const uint8_t* points, const size_t stride, const size_t count) {
    WSModPlantOutline outline = {};
    ModelPoints model = {.points = points, .stride = stride, .count = count};
    float low = FLT_MAX;
    float high = -FLT_MAX;
    for (size_t i = 0; i < count; i++) {
        float point[3];
        read_point(&model, i, point);
        low = fminf(low, point[1]);
        high = fmaxf(high, point[1]);
    }
    const float height = high - low;
    if (!(height >= LEAST_HEIGHT)) {
        return outline;
    }
    model.bottom = low + height * BOTTOM_PART;
    while (outline.count < WSMOD_PLANT_LINES) {
        float tip[3];
        const float apart = next_tip(&model, &outline, tip);
        if (apart < 0.0f || (outline.count > 0 && apart < height * APART)) {
            break;
        }
        memcpy(outline.tips[outline.count], tip, sizeof tip);
        nearest_root(&model, tip, outline.roots[outline.count]);
        outline.count++;
    }
    return outline;
}
