// object_arrival.c - see object_arrival.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_arrival.h"

#include <math.h>

/// Viewpoints nearer to the last one than this are not kept: so many reach back far enough at any frame rate.
static constexpr double LEAST_APART_MS = 2.5;
static_assert(LEAST_APART_MS * (WSMOD_VIEWPOINTS - 2) > WSMOD_ARRIVAL_MS);
/// Nobody travels so far in ARRIVAL_MS, in meters: that is a jump to another place, where everything is new.
static constexpr float JUMP_M = 150.0f;

/// How far two places are apart.
///
/// @param first   One.
/// @param second  The other.
/// @return The distance.
static float apart(const float first[3], const float second[3]) {
    const float x = first[0] - second[0];
    const float y = first[1] - second[1];
    const float z = first[2] - second[2];
    return sqrtf(x * x + y * y + z * z);
}

/// The place between two.
///
/// @param first   One.
/// @param second  The other.
/// @param share   How far toward the other, 0 to 1.
/// @param out     Receives it.
static void between(const float first[3], const float second[3], const float share, float out[3]) {
    for (size_t i = 0; i < 3; i++) {
        out[i] = first[i] + (second[i] - first[i]) * share;
    }
}

/// Finds where the scene was seen from ARRIVAL_MS ago, between the two viewpoints around that time.
///
/// @param views  The viewpoints.
/// @param out    Receives it.
/// @return False if that is not known.
static bool find_before(const WSModViewpoints* views, WSModViewpoint* out) {
    const double wanted = views->now.at_ms - WSMOD_ARRIVAL_MS;
    const WSModViewpoint* later = &views->now;
    for (size_t i = 0; i < views->count; i++) {
        const WSModViewpoint* view = &views->last[(views->newest + WSMOD_VIEWPOINTS - i) % WSMOD_VIEWPOINTS];
        if (view->at_ms <= wanted) {
            const float share = (float)((wanted - view->at_ms) / (later->at_ms - view->at_ms));
            out->at_ms = wanted;
            between(view->middle, later->middle, share, out->middle);
            between(view->eye, later->eye, share, out->eye);
            return true;
        }
        later = view;
    }
    return false;
}

/// Keeps it, then looks back.
void wsmod_viewpoints_note(WSModViewpoints* views, const WSModViewpoint* now) {
    views->now = *now;
    if (!find_before(views, &views->before)) {
        views->before = *now;
    }
    const float middle_moved = apart(now->middle, views->before.middle);
    const float eye_moved = apart(now->eye, views->before.eye);
    views->moved = middle_moved > eye_moved ? middle_moved : eye_moved;
    if (!(views->moved < JUMP_M)) {
        views->before = *now;
        views->moved = 0.0f;
        views->count = 0;
    }
    if (views->count == 0 || now->at_ms - views->last[views->newest].at_ms >= LEAST_APART_MS) {
        views->newest = (views->newest + 1) % WSMOD_VIEWPOINTS;
        views->last[views->newest] = *now;
        if (views->count < WSMOD_VIEWPOINTS) {
            views->count++;
        }
    }
}

/// How far a place is outside of a stretch, by how far it is past each end.
///
/// @param before  How far before the first; below 0 if it is not.
/// @param behind  How far behind the last; the same.
/// @return It; 0 inside.
static float outside(const float before, const float behind) {
    if (before > 0.0f) {
        return before;
    }
    if (behind > 0.0f) {
        return behind;
    }
    return 0.0f;
}

/// As FUN_1403640d0 (build 16042) has it.
float wsmod_edge_distance(const WSModViewpoint* view, const WSModBody* body) {
    const float west = body->min[0] - view->middle[0];
    const float east = view->middle[0] - body->max[0];
    const float north = body->min[2] - view->middle[2];
    const float south = view->middle[2] - body->max[2];
    const float x = outside(west, east);
    const float z = outside(north, south);
    return sqrtf(x * x + z * z);
}

/// The same.
float wsmod_center_distance(const WSModViewpoint* view, const WSModBody* body) {
    return apart(body->center, view->eye);
}

/// How much larger than its part a thing can be: the crates in a tower's yard come up by themselves.
static constexpr float MOST_TIMES_LARGER = 3.0f;

/// By their sizes, and whether their boxes touch.
bool wsmod_body_is_part(const WSModBody* body, const WSModBody* whole) {
    if (whole->radius <= body->radius || whole->radius > body->radius * MOST_TIMES_LARGER) {
        return false;
    }
    for (size_t i = 0; i < 3; i++) {
        if (body->min[i] > whole->max[i] || whole->min[i] > body->max[i]) {
            return false;
        }
    }
    return true;
}

/// The part of the way between the two distances that is within reach.
float wsmod_share_in_reach(const float now, const float before, const float reach) {
    const float nearest = now < before ? now : before;
    const float farthest = now < before ? before : now;
    if (farthest <= reach) {
        return 1.0f;
    }
    return nearest >= reach ? 0.0f : (reach - nearest) / (farthest - nearest);
}

/// The less of both. Most things are far from either limit: only where they are now is looked at.
float wsmod_arrival(const WSModViewpoints* views, const WSModBody* body, const float edge_reach_m,
                    const float center_reach_m) {
    const float edge = wsmod_edge_distance(&views->now, body);
    const float center = wsmod_center_distance(&views->now, body);
    if (edge - views->moved >= edge_reach_m || center - views->moved >= center_reach_m) {
        return 0.0f;
    }
    float solid = 1.0f;
    if (edge + views->moved > edge_reach_m) {
        solid = wsmod_share_in_reach(edge, wsmod_edge_distance(&views->before, body), edge_reach_m);
    }
    if (center + views->moved > center_reach_m) {
        const float by_size = wsmod_share_in_reach(center, wsmod_center_distance(&views->before, body), center_reach_m);
        solid = by_size < solid ? by_size : solid;
    }
    return solid;
}
