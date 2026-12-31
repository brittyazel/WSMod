// test_zoom_steps.c - the wheel's steps and the glide between them (src/gameplay/map_zoom/zoom_steps.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "gameplay/map_zoom/zoom_steps.h"

/// The whole map fits both ways, is never drawn larger than its picture, and a window of no size does no harm.
static void test_whole() {
    CHECK(near(wsmod_zoom_whole(3440, 1024, 2048, 2048), 0.5f, 1e-5f));
    CHECK(near(wsmod_zoom_whole(512, 1024, 2048, 1024), 0.25f, 1e-5f));
    CHECK(wsmod_zoom_whole(3840, 2102, 2048, 2048) == 1.0f);
    CHECK(wsmod_zoom_whole(0, 1000, 2048, 2048) == 1.0f);
    CHECK(wsmod_zoom_whole(1000, 1000, 2048, 0) == 1.0f);
}

/// The steps end exactly at both ends, from anywhere, in a few turns, and each one shows.
static void test_steps() {
    static const float WHOLES[] = {0.3f, 0.5f, 0.6748f, 1.0f};
    for (size_t i = 0; i < sizeof WHOLES / sizeof WHOLES[0]; i++) {
        const float whole = WHOLES[i];
        float zoom = whole;
        int turns = 0;
        while (zoom < WSMOD_MAP_ZOOM_CLOSEST && turns < 100) {
            const float next = wsmod_zoom_step(zoom, 1.0f, whole);
            CHECK(next > zoom);
            zoom = next;
            turns++;
        }
        CHECK(zoom == WSMOD_MAP_ZOOM_CLOSEST);
        CHECK(turns >= 5 && turns <= 12);
        CHECK(wsmod_zoom_step(zoom, 1.0f, whole) == WSMOD_MAP_ZOOM_CLOSEST);
        turns = 0;
        while (zoom > whole && turns < 100) {
            const float next = wsmod_zoom_step(zoom, -1.0f, whole);
            CHECK(next < zoom * 0.95f);
            zoom = next;
            turns++;
        }
        CHECK(zoom == whole);
        CHECK(turns >= 5 && turns <= 12);
    }
}

/// Small parts of a notch come to the same as a whole one, either way.
static void test_parts() {
    float closer = 1.0f;
    float further = 2.0f;
    for (int i = 0; i < 8; i++) {
        closer = wsmod_zoom_step(closer, 0.125f, 0.5f);
        further = wsmod_zoom_step(further, -0.125f, 0.5f);
    }
    CHECK(near(closer, wsmod_zoom_step(1.0f, 1.0f, 0.5f), 1e-4f));
    CHECK(near(further, wsmod_zoom_step(2.0f, -1.0f, 0.5f), 1e-4f));
    CHECK(near(wsmod_zoom_step(1.0f, 2.0f, 0.5f), 1.5625f, 1e-4f));
}

/// The glide gets there from both sides without going past, and takes as long at any frame rate.
static void test_glide() {
    static const float FRAMES_MS[] = {2.0f, 7.0f, 16.7f, 33.3f, 100.0f};
    for (size_t i = 0; i < sizeof FRAMES_MS / sizeof FRAMES_MS[0]; i++) {
        float closer = 1.0f;
        float further = 2.0f;
        float ms = 0.0f;
        while ((closer != 1.25f || further != 1.0f) && ms < 2000.0f) {
            closer = wsmod_zoom_glide(closer, 1.25f, FRAMES_MS[i]);
            further = wsmod_zoom_glide(further, 1.0f, FRAMES_MS[i]);
            CHECK(closer <= 1.25f && further >= 1.0f);
            ms += FRAMES_MS[i];
        }
        CHECK(ms >= 200.0f && ms <= 520.0f);
    }
    const float once = wsmod_zoom_glide(1.0f, 2.0f, 40.0f);
    const float twice = wsmod_zoom_glide(wsmod_zoom_glide(1.0f, 2.0f, 20.0f), 2.0f, 20.0f);
    CHECK(near(once, twice, 1e-4f));
    CHECK(wsmod_zoom_glide(1.5f, 2.0f, 0.0f) == 1.5f);
    CHECK(wsmod_zoom_glide(1.5f, 2.0f, -5.0f) == 1.5f);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_whole();
    test_steps();
    test_parts();
    test_glide();
    return check_report();
}
