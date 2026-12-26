// object_arrival.c - see object_arrival.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_arrival.h"

#include <math.h>

/// Viewpoints nearer to the last one than this are not kept: so many reach back far enough at any frame rate.
static constexpr double LEAST_APART_MS = 2.5;
static_assert(LEAST_APART_MS * (WSMOD_VIEWPOINTS - 2) > WSMOD_ARRIVAL_MS);
/// Nobody travels so far in ARRIVAL_MS, in metres: that is a jump to another place, where everything is new.
static constexpr float JUMP_M = 150.0f;

/// How far two places are apart.
///
/// @param a  One.
/// @param b  The other.
/// @return The distance.
static float apart(const float a[3], const float b[3]) {
    const float x = a[0] - b[0];
    const float y = a[1] - b[1];
    const float z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}

/// The place between two.
///
/// @param a      One.
/// @param b      The other.
/// @param share  How far towards the other, 0 to 1.
/// @param out    Receives it.
static void between(const float a[3], const float b[3], const float share, float out[3]) {
    for (size_t i = 0; i < 3; i++) {
        out[i] = a[i] + (b[i] - a[i]) * share;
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
        views->count += views->count < WSMOD_VIEWPOINTS;
    }
}

/// How far a box's nearest edge is from a place, along the ground, as FUN_1403640d0 (build 16042) has it.
///
/// @param thing  The thing.
/// @param from   The place.
/// @return The distance.
static float edge_distance(const WSModThing* thing, const float from[3]) {
    const float west = thing->min[0] - from[0];
    const float east = from[0] - thing->max[0];
    const float north = thing->min[2] - from[2];
    const float south = from[2] - thing->max[2];
    const float x = west > 0.0f ? west : east > 0.0f ? east : 0.0f;
    const float z = north > 0.0f ? north : south > 0.0f ? south : 0.0f;
    return sqrtf(x * x + z * z);
}

/// How far a thing has come up that is drawn from a distance on.
///
/// @param now     How far it is.
/// @param before  How far it was ARRIVAL_MS ago.
/// @param limit   The distance.
/// @return 1 if it was in reach already; else how much of that time it has been.
static float come(const float now, const float before, const float limit) {
    if (before <= limit || before <= now) {
        return 1.0f;
    }
    const float share = (limit - now) / (before - now);
    return share > 0.0f ? share : 0.0f;
}

/// The less of both. Most things are far from either limit: they are whole.
float wsmod_arrival(const WSModViewpoints* views, const WSModThing* thing) {
    float solid = 1.0f;
    if (views->moved <= 0.0f) {
        return solid;
    }
    if (thing->view_distance > 0.0f) {
        const float now = edge_distance(thing, views->now.middle);
        if (now + views->moved > thing->view_distance) {
            solid = come(now, edge_distance(thing, views->before.middle), thing->view_distance);
        }
    }
    if (thing->size_distance > 0.0f) {
        const float now = apart(thing->centre, views->now.eye);
        if (now + views->moved > thing->size_distance) {
            const float by_size = come(now, apart(thing->centre, views->before.eye), thing->size_distance);
            solid = by_size < solid ? by_size : solid;
        }
    }
    return solid;
}
