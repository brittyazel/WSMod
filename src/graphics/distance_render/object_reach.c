// object_reach.c - see object_reach.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_reach.h"

#include <math.h>
#include <stddef.h>

/// How much larger than its part a thing can be: the crates in a tower's yard come up by themselves.
static constexpr float MOST_TIMES_LARGER = 3.0f;
/// And how large at most: larger ones are the landscape's own pieces.
static constexpr float LARGEST_RADIUS_M = 100.0f;

/// By their sizes, and whether their boxes touch.
bool wsmod_reach_is_part(const WSModBody* body, const WSModBody* whole) {
    if (whole->radius <= body->radius || whole->radius > LARGEST_RADIUS_M ||
        whole->radius > body->radius * MOST_TIMES_LARGER) {
        return false;
    }
    for (size_t i = 0; i < 3; i++) {
        if (body->min[i] > whole->max[i] || whole->min[i] > body->max[i]) {
            return false;
        }
    }
    return true;
}

/// How far the edge of what a thing is part of can be behind its own at most: that touches it, so its edge is no
/// further than the thing's far corner.
///
/// @param body  The thing.
/// @return So many metres.
static float edge_behind(const WSModBody* body) {
    const float x = body->max[0] - body->min[0];
    const float z = body->max[2] - body->min[2];
    return sqrtf(x * x + z * z); // hypotf is a call into the C library
}

/// The centre of what it is part of can be further away than its own, by both their radii. But that is larger and so in
/// reach from further, which leaves the thing's radius twice.
bool wsmod_reach_is_near(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body) {
    if (wsmod_edge_distance(&views->now, body) + edge_behind(body) + views->moved >= reach->view_m) {
        return false;
    }
    const float furthest_centre = wsmod_centre_distance(&views->now, body) + body->radius * 2.0f;
    return furthest_centre + views->moved < body->radius * reach->per_radius;
}

/// By a reach that is shorter by as much as that can be further away (see wsmod_reach_is_near). What is too large to be
/// part of anything goes by its own.
float wsmod_reach_surely(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body) {
    if (body->radius >= LARGEST_RADIUS_M) {
        return wsmod_reach_solid(reach, views, body);
    }
    return wsmod_arrival(views, body, reach->view_m - edge_behind(body),
                         body->radius * reach->per_radius - body->radius * 2.0f);
}

/// By the view distance, and by its size.
float wsmod_reach_solid(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* whole) {
    return wsmod_arrival(views, whole, reach->view_m, whole->radius * reach->per_radius);
}
