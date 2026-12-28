// object_reach.c - see object_reach.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_reach.h"

#include <math.h>
#include <string.h>

/// How large what a thing is part of can be: larger ones are the landscape's own pieces.
static constexpr float LARGEST_RADIUS_M = 100.0f;

/// But for the largest.
bool wsmod_reach_is_part(const WSModBody* body, const WSModBody* whole) {
    return whole->radius <= LARGEST_RADIUS_M && wsmod_body_is_part(body, whole);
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

/// The edge of what it is part of can be further away than its own, its size is its own.
bool wsmod_reach_is_near(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body) {
    return wsmod_edge_distance(&views->now, body) + edge_behind(body) + views->moved < reach->view_m &&
        wsmod_centre_distance(&views->now, body) + views->moved < body->radius * reach->per_radius;
}

/// By where it is now: before, it was nearer by as much as that has moved at most.
bool wsmod_reach_is_too_small(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body) {
    return wsmod_centre_distance(&views->now, body) - views->moved >= body->radius * reach->per_radius;
}

/// By a view distance that is shorter by as much as the other's edge can be further away. What is too large to be part
/// of anything goes by its own.
float wsmod_reach_surely(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body) {
    const float behind = body->radius >= LARGEST_RADIUS_M ? 0.0f : edge_behind(body);
    return wsmod_arrival(views, body, reach->view_m - behind, body->radius * reach->per_radius);
}

/// By the edges of the one and the size of the other.
float wsmod_reach_solid(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body,
                        const WSModBody* whole) {
    WSModBody both = *whole;
    memcpy(both.centre, body->centre, sizeof both.centre);
    both.radius = body->radius;
    return wsmod_arrival(views, &both, reach->view_m, both.radius * reach->per_radius);
}
