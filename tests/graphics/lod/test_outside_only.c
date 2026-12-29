// test_outside_only.c - host unit tests of `lod`'s `outside_only`, on boxes made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/outside_only.h"

#define BOXES 3
#define BOX_INDICES 36

static WSModModelPoint g_points[BOXES * 8];
static uint16_t g_indices[BOXES * BOX_INDICES];

/// Adds a box as a part of a shape, its sides facing out.
///
/// @param shape  To this.
/// @param half   Half its size.
/// @param east   How far east of the middle its own is.
static void add_box(WSModModelShape* shape, const float half, const float east) {
    static constexpr uint16_t SIDES[6][4] = {
            {0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5},
        };
    const uint16_t first = (uint16_t)shape->point_count;
    for (size_t i = 0; i < 8; i++) {
        const WSModModelPoint point = {
                .place = {east + (i & 1 ? half : -half), i & 2 ? half : -half, i & 4 ? half : -half},
            };
        g_points[first + i] = point;
    }
    WSModModelPart* part = &shape->parts[shape->part_count];
    part->first = shape->index_count;
    part->count = BOX_INDICES;
    for (size_t side = 0; side < 6; side++) {
        for (size_t i = 0; i < 6; i++) {
            static constexpr size_t CORNERS[6] = {0, 1, 2, 0, 2, 3};
            g_indices[shape->index_count] = (uint16_t)(first + SIDES[side][CORNERS[i]]);
            shape->index_count++;
        }
    }
    shape->point_count += 8;
    shape->part_count++;
}

/// Makes a box of 20 m around one of 10 m, with one of 4 m beside them.
///
/// @return The shape.
static WSModModelShape make_house() {
    WSModModelShape shape = {
            .points = g_points, .indices = g_indices, .min = {-10.0f, -10.0f, -10.0f}, .max = {20.0f, 10.0f, 10.0f},
        };
    add_box(&shape, 5.0f, 0.0f);
    add_box(&shape, 10.0f, 0.0f);
    add_box(&shape, 2.0f, 18.0f);
    return shape;
}

/// What is inside goes, and the parts after it are still their own.
static void test_inside_goes() {
    WSModModelShape shape = make_house();
    wsmod_outside_only(&shape);
    CHECK(shape.parts[0].count == 0);
    CHECK(shape.parts[1].first == 0 && shape.parts[2].first == shape.parts[1].count);
    CHECK(shape.index_count == shape.parts[1].count + shape.parts[2].count);
    CHECK(shape.parts[1].count >= 30 && shape.parts[2].count >= 30); // nobody has to look from right below
    for (uint32_t i = 0; i < shape.index_count; i++) {
        CHECK(shape.indices[i] / 8 == (i < shape.parts[2].first ? 1 : 2));
    }
    CHECK(shape.max[0] == 20.0f);
}

/// What has holes stays, and hides nothing.
static void test_holes() {
    WSModModelShape shape = make_house();
    shape.parts[1].layers[2].holes = true;
    wsmod_outside_only(&shape);
    CHECK(shape.parts[1].count == BOX_INDICES);
    CHECK(shape.parts[0].count >= 30);
}

/// What is too small for the pictures stays, though it is hidden.
static void test_small_stays() {
    WSModModelShape shape = make_house();
    for (size_t i = 0; i < 8; i++) {
        for (size_t axis = 0; axis < 3; axis++) {
            g_points[i].place[axis] *= 0.02f;
        }
    }
    wsmod_outside_only(&shape);
    CHECK(shape.parts[0].count == BOX_INDICES);
}

/// Nothing at all is no trouble.
static void test_empty() {
    WSModModelShape shape = {.points = g_points, .indices = g_indices};
    wsmod_outside_only(&shape);
    CHECK(shape.index_count == 0);
}

int main() {
    test_inside_goes();
    test_holes();
    test_small_stays();
    test_empty();
    return check_report();
}
