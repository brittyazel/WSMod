// view_sides - the sides of what a camera sees, to tell what is outside of it
//
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_UTILS_VIEW_SIDES_H
#define WSMOD_UTILS_VIEW_SIDES_H

#include "numbers.h"

#include <stddef.h>

/// Left, right, below, above, and behind.
#define WSMOD_VIEW_SIDES 5

/// So many meters is a place inside of each side: its place times the first three, all added to the last. Side after
/// side for each, so that all sides are worked out at once.
typedef struct {
    float x[WSMOD_VIEW_SIDES];
    float y[WSMOD_VIEW_SIDES];
    float z[WSMOD_VIEW_SIDES];
    float start[WSMOD_VIEW_SIDES];
} WSModViewSides;

/// Call for each view.
///
/// @param to_clip  From a place to the screen, row by row.
/// @param out      Receives its sides.
void wsmod_view_sides(const float to_clip[4][4], WSModViewSides* out);

/// Call to learn whether a sphere is outside the picture.
///
/// @param view    The view's sides.
/// @param center  Its center.
/// @param radius  Its radius.
/// @return True if all of it is past one side.
[[nodiscard]] static inline bool wsmod_view_sphere_outside(const WSModViewSides* view, const float center[3],
                                                           const float radius) {
    bool outside = false;
    for (size_t i = 0; i < WSMOD_VIEW_SIDES; i++) {
        const float inside = view->x[i] * center[0] + view->y[i] * center[1] + view->z[i] * center[2] + view->start[i];
        outside |= inside < -radius;
    }
    return outside;
}

/// Call to learn whether a box is outside the picture.
///
/// @param view  The view's sides.
/// @param min   Its smallest corner.
/// @param max   Its largest.
/// @return True if all of it is past one side: the corner that is furthest inside is.
[[nodiscard]] static inline bool wsmod_view_box_outside(const WSModViewSides* view, const float min[3],
                                                        const float max[3]) {
    bool outside = false;
    for (size_t i = 0; i < WSMOD_VIEW_SIDES; i++) {
        const float x = wsmod_larger(view->x[i] * min[0], view->x[i] * max[0]);
        const float y = wsmod_larger(view->y[i] * min[1], view->y[i] * max[1]);
        const float z = wsmod_larger(view->z[i] * min[2], view->z[i] * max[2]);
        outside |= view->start[i] + x + y + z < 0.0f;
    }
    return outside;
}

#endif
