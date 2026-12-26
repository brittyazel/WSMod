// tree_view.c - see tree_view.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "tree_view.h"

#include <math.h>
#include <string.h>

/// Turns a direction as a tree is turned.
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

/// The room is that of its kind's upright cylinder, turned. A leaning tree's picture stands upright in its middle.
WSModTree wsmod_tree_at(const WSModTreePlace* place, const WSModTreeReach* reach, const uint32_t kind) {
    constexpr float axes[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    float turned[3][3];
    for (size_t i = 0; i < 3; i++) {
        turn(place->turn, axes[i], turned[i]);
    }
    WSModTree tree = {.kind = kind};
    const float half[3] = {reach->wide, (reach->high - reach->low) / 2.0f, reach->wide};
    const float up = (reach->high + reach->low) / 2.0f;
    for (size_t c = 0; c < 3; c++) {
        tree.body.centre[c] = place->at[c] + place->scale * up * turned[1][c];
        const float reaches = place->scale * (half[1] * fabsf(turned[1][c]) +
            half[0] * sqrtf(fmaxf(1.0f - turned[1][c] * turned[1][c], 0.0f)));
        tree.body.min[c] = tree.body.centre[c] - reaches;
        tree.body.max[c] = tree.body.centre[c] + reaches;
    }
    tree.body.radius = place->scale * hypotf(half[0], half[1]);
    tree.height = place->scale * 2.0f * half[1];
    tree.half = place->scale * reach->wide;
    tree.foot[0] = tree.body.centre[0];
    tree.foot[1] = tree.body.centre[1] - tree.height / 2.0f;
    tree.foot[2] = tree.body.centre[2];
    tree.east[0] = turned[0][0];
    tree.east[1] = turned[2][0];
    tree.south[0] = turned[0][2];
    tree.south[1] = turned[2][2];
    memcpy(tree.tint, place->tint, sizeof tree.tint);
    return tree;
}

/// Whether a sphere is outside the picture.
///
/// @param view    How it is seen.
/// @param centre  Its centre, relative to the middle.
/// @param radius  Its radius.
/// @return True if all of it is.
static bool out_of_picture(const WSModTreeView* view, const float centre[3], const float radius) {
    float at[4];
    float stretch[4];
    for (size_t row = 0; row < 4; row++) {
        const float* r = view->to_clip[row];
        at[row] = r[0] * centre[0] + r[1] * centre[1] + r[2] * centre[2] + r[3];
        stretch[row] = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    }
    const float along = at[3] + radius * stretch[3];
    return fabsf(at[0]) > along + radius * stretch[0] || fabsf(at[1]) > along + radius * stretch[1];
}

/// Which side of its model a tree shows.
///
/// @param tree    The tree.
/// @param toward  From it to the camera, east and south.
/// @return The side's number.
static uint32_t side_of(const WSModTree* tree, const float toward[2]) {
    const float along_first = toward[0] * tree->east[0] + toward[1] * tree->south[0];
    const float along_third = toward[0] * tree->east[1] + toward[1] * tree->south[1];
    constexpr float circle = 6.2831853f;
    const float sides = atan2f(along_third, along_first) / circle * WSMOD_TREE_SIDES;
    return (uint32_t)(lroundf(sides) + WSMOD_TREE_SIDES) % WSMOD_TREE_SIDES;
}

/// Those near enough, in the picture, and not all there in the game's own way.
size_t wsmod_choose_trees(const WSModTreeView* view, const WSModTree* trees, const size_t count, WSModTreeDrawn* drawn,
                          const size_t room) {
    size_t written = 0;
    for (size_t i = 0; i < count && written < room; i++) {
        const WSModTree* tree = &trees[i];
        const float centre[3] = {
                tree->body.centre[0] - view->middle[0], tree->body.centre[1] - view->middle[1],
                tree->body.centre[2] - view->middle[2],
            };
        if (!view->ready[tree->kind] || centre[0] * centre[0] + centre[2] * centre[2] > view->far_m * view->far_m ||
            out_of_picture(view, centre, tree->body.radius)) {
            continue;
        }
        // whole until the game's own is half there: two halves over each other would let some of the land through
        const float opacity = fminf(2.0f - 2.0f * view->solid(&tree->body), 1.0f);
        if (!(opacity > 0.0f)) {
            continue;
        }
        const float toward[2] = {view->eye[0] - centre[0], view->eye[2] - centre[2]};
        const WSModTreeDrawn one = {
                .foot = {centre[0], tree->foot[1] - view->middle[1], centre[2]}, .height = tree->height,
                .half = tree->half, .picture = (float)(tree->kind * WSMOD_TREE_SIDES + side_of(tree, toward)),
                .opacity = opacity, .tint = {tree->tint[0], tree->tint[1], tree->tint[2]},
            };
        drawn[written] = one;
        written++;
    }
    return written;
}
