// test_object_reach.c - host unit tests of `distance_render`'s `object_reach`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/object_reach.h"

#include <math.h>

/// Makes a thing as wide and high as its sphere.
///
/// @param x       Where its center is, along x.
/// @param y       And up.
/// @param radius  Its radius.
/// @return It.
static WSModBody body_at(const float x, const float y, const float radius) {
    const WSModBody body = {
            .min = {x - radius, y - radius, -radius}, .max = {x + radius, y + radius, radius},
            .center = {x, y, 0.0f}, .radius = radius
        };
    return body;
}

/// Someone who has stood in the middle for long.
///
/// @return Their viewpoints.
static WSModViewpoints standing() {
    WSModViewpoints views = {};
    for (double at_ms = 0.0; at_ms < 1000.0; at_ms += 10.0) {
        const WSModViewpoint now = {.at_ms = at_ms};
        wsmod_viewpoints_note(&views, &now);
    }
    return views;
}

/// The tower of a windmill and its sails, and what is not part of it.
static void test_parts() {
    const WSModBody sails = body_at(0.0f, 40.0f, 25.0f);
    const WSModBody tower = body_at(5.0f, 20.0f, 20.0f);
    CHECK(wsmod_reach_is_part(&tower, &sails) && !wsmod_reach_is_part(&sails, &tower));
    CHECK(!wsmod_reach_is_part(&tower, &tower));
    const WSModBody crate = body_at(5.0f, 20.0f, 8.0f);
    CHECK(!wsmod_reach_is_part(&crate, &sails));
    const WSModBody beside = body_at(46.0f, 20.0f, 20.0f);
    const WSModBody above = body_at(0.0f, 86.0f, 20.0f);
    CHECK(!wsmod_reach_is_part(&beside, &sails) && !wsmod_reach_is_part(&above, &sails));
    const WSModBody hill = body_at(0.0f, 0.0f, 101.0f);
    const WSModBody rock = body_at(0.0f, 0.0f, 90.0f);
    CHECK(!wsmod_reach_is_part(&rock, &hill));
}

/// What is in reach where, for whoever stands still.
static void test_reach() {
    const WSModViewpoints views = standing();
    const WSModReach reach = {.view_m = 600.0f, .per_radius = 100.0f};
    const struct {
        float x;
        float radius;
        float solid;
    } things[] = {
            {500.0f, 5.1f, 1.0f}, {500.0f, 4.9f, 0.0f}, // by size
            {605.0f, 6.5f, 1.0f}, {615.0f, 7.0f, 0.0f}, {700.0f, 50.0f, 0.0f}, // by the view distance
        };
    for (size_t i = 0; i < sizeof things / sizeof things[0]; i++) {
        const WSModBody body = body_at(things[i].x, 0.0f, things[i].radius);
        CHECK(wsmod_reach_solid(&reach, &views, &body, &body) == things[i].solid);
        CHECK(!wsmod_reach_is_too_small(&reach, &views, &body) || things[i].solid == 0.0f);
    }
    // a part goes by the edge of what it is part of...
    const WSModBody sails = body_at(620.0f, 0.0f, 25.0f);
    const WSModBody tower = body_at(625.0f, 0.0f, 20.0f);
    CHECK(wsmod_reach_is_part(&tower, &sails));
    CHECK(wsmod_reach_solid(&reach, &views, &tower, &tower) == 0.0f);
    CHECK(wsmod_reach_solid(&reach, &views, &tower, &sails) == 1.0f);
    CHECK(!wsmod_reach_is_too_small(&reach, &views, &tower));
    // ...and by its own size
    const WSModBody table = body_at(200.0f, 0.0f, 2.5f);
    const WSModBody plate = body_at(201.0f, 0.0f, 1.0f);
    CHECK(wsmod_reach_is_part(&plate, &table) && wsmod_reach_solid(&reach, &views, &table, &table) == 1.0f);
    CHECK(wsmod_reach_solid(&reach, &views, &plate, &table) == 0.0f);
    CHECK(wsmod_reach_is_too_small(&reach, &views, &plate));
}

/// What is near is whole, whatever it is part of.
static void test_near() {
    const WSModViewpoints views = standing();
    const WSModReach reach = {.view_m = 600.0f, .per_radius = 100.0f};
    unsigned near = 0;
    for (float x = 100.0f; x < 700.0f; x += 7.0f) {
        for (float radius = 1.0f; radius < 60.0f; radius *= 1.3f) {
            const WSModBody body = body_at(x, 0.0f, radius);
            if (!wsmod_reach_is_near(&reach, &views, &body)) {
                continue;
            }
            near++;
            CHECK(wsmod_reach_solid(&reach, &views, &body, &body) == 1.0f);
            for (float larger = 1.01f; larger < 3.0f; larger += 0.2f) {
                const WSModBody whole = body_at(x + radius * (0.99f + larger), 0.0f, radius * larger);
                CHECK(!wsmod_reach_is_part(&body, &whole) || wsmod_reach_solid(&reach, &views, &body, &whole) == 1.0f);
            }
        }
    }
    CHECK(near > 100);
    // in reach by itself, but part of what begins behind the view distance
    const WSModBody body = body_at(596.0f, 0.0f, 10.0f);
    const WSModBody whole = body_at(614.0f, 0.0f, 12.0f);
    CHECK(wsmod_reach_solid(&reach, &views, &body, &body) == 1.0f);
    CHECK(wsmod_reach_is_part(&body, &whole) && wsmod_reach_solid(&reach, &views, &body, &whole) == 0.0f);
    CHECK(!wsmod_reach_is_near(&reach, &views, &body));
}

/// It is never said to be there more than anything it can be part of is, near the limits too, and is there in the end.
static void test_surely() {
    const WSModReach reach = {.view_m = 600.0f, .per_radius = 100.0f};
    WSModViewpoints views = {};
    for (double at_ms = 0.0; at_ms < 1000.0; at_ms += 10.0) {
        const float x = (float)at_ms * 0.04f;
        const WSModViewpoint now = {.at_ms = at_ms, .middle = {x, 0.0f, 0.0f}, .eye = {x, 0.0f, 0.0f}};
        wsmod_viewpoints_note(&views, &now);
    }
    unsigned partly = 0;
    unsigned later = 0;
    for (float x = 100.0f; x < 760.0f; x += 3.0f) {
        for (float radius = 1.0f; radius < 60.0f; radius *= 1.3f) {
            const WSModBody body = body_at(x, 0.0f, radius);
            const float surely = wsmod_reach_surely(&reach, &views, &body);
            if (surely > 0.0f && surely < 1.0f) {
                partly++;
            }
            const float alone = wsmod_reach_solid(&reach, &views, &body, &body);
            CHECK(surely <= alone);
            CHECK(!wsmod_reach_is_too_small(&reach, &views, &body) || alone == 0.0f);
            for (float larger = 1.01f; larger < 3.0f; larger += 0.2f) {
                const WSModBody whole = body_at(x + radius * (0.99f + larger), 0.0f, radius * larger);
                const float solid = wsmod_reach_solid(&reach, &views, &body, &whole);
                CHECK(!wsmod_reach_is_part(&body, &whole) || surely <= solid);
                if (solid < alone) {
                    later++;
                }
            }
        }
    }
    CHECK(partly > 20 && later > 100);
    const WSModBody close = body_at(200.0f, 0.0f, 10.0f);
    CHECK(wsmod_reach_surely(&reach, &views, &close) == 1.0f);
    const WSModBody giant = body_at(650.0f, 0.0f, 101.0f); // part of nothing
    CHECK(wsmod_reach_surely(&reach, &views, &giant) == 1.0f);
}

/// What comes into reach by its size within the view distance fades in.
static void test_coming() {
    WSModViewpoints views = {};
    for (double at_ms = 0.0; at_ms < 1000.0; at_ms += 10.0) {
        const float x = (float)at_ms * 0.04f;
        const WSModViewpoint now = {.at_ms = at_ms, .middle = {x, 0.0f, 0.0f}, .eye = {x, 0.0f, 0.0f}};
        wsmod_viewpoints_note(&views, &now);
    }
    const WSModReach reach = {.view_m = 600.0f, .per_radius = 100.0f};
    const WSModBody body = body_at(views.now.eye[0] + 490.0f, 0.0f, 5.0f); // 20 m in that time, 10 of them in reach
    CHECK(fabsf(wsmod_reach_solid(&reach, &views, &body, &body) - 0.5f) < 0.01f);
    CHECK(!wsmod_reach_is_too_small(&reach, &views, &body));
}

int main() {
    test_parts();
    test_reach();
    test_near();
    test_surely();
    test_coming();
    return check_report();
}
