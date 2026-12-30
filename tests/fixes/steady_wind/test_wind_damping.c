// test_wind_damping.c - host unit tests of `steady_wind`'s `wind_damping`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "fixes/steady_wind/wind_damping.h"

#include <math.h>

/// What the game loses in a frame, and how strongly grass is pulled upright, by its own settings.
static constexpr float LOST = 0.08f;
static constexpr float PULL = 30.0f;

/// How far two losses may be apart.
static constexpr float CLOSE = 1e-5f;

/// How far grass leans after a wind of 1 has blown for five seconds, simulated as the game does.
///
/// @param fps     The frame rate.
/// @param steady  Lose by the frame's time, as at 30 FPS; false: the same in each frame, as the game does.
/// @return How far.
static float lean(const float fps, const bool steady) {
    const float frame_s = 1.0f / fps;
    const float kept = 1.0f - (steady ? wsmod_wind_damping(LOST, 30.0f, frame_s) : LOST);
    float speed = 0.0f;
    float offset = 0.0f;
    const int frames = (int)(5.0f * fps);
    for (int i = 0; i < frames; i++) {
        const float force = 1.0f - PULL * offset;
        speed = speed * kept + frame_s * force;
        offset = offset * kept + frame_s * speed;
    }
    return offset;
}

/// The loss itself: the game's at the frame rate it is right for, and as much in a second at others.
static void test_loss() {
    CHECK(near(wsmod_wind_damping(LOST, 30.0f, 1.0f / 30.0f), LOST, CLOSE));
    CHECK(near(wsmod_wind_damping(LOST, 60.0f, 1.0f / 60.0f), LOST, CLOSE));
    const float half = 1.0f - wsmod_wind_damping(LOST, 30.0f, 1.0f / 60.0f);
    CHECK(near(half * half, 1.0f - LOST, CLOSE)); // two frames of half the time lose what one of the whole does
    CHECK(wsmod_wind_damping(LOST, 30.0f, 0.0f) == 0.0f);
}

/// Numbers that make no sense leave the game's own.
static void test_senseless() {
    CHECK(wsmod_wind_damping(LOST, 0.0f, 0.01f) == LOST);
    CHECK(wsmod_wind_damping(LOST, 30.0f, -1.0f) == LOST);
    CHECK(wsmod_wind_damping(LOST, 30.0f, NAN) == LOST);
    CHECK(wsmod_wind_damping(1.0f, 30.0f, 0.01f) == 1.0f);
    CHECK(wsmod_wind_damping(-0.5f, 30.0f, 0.01f) == -0.5f);
}

/// Grass leans as far at any frame rate, which it does not with the game's loss.
static void test_lean() {
    const float right = lean(30.0f, false);
    static const float rates[] = {20.0f, 45.0f, 60.0f, 90.0f, 120.0f, 165.0f, 240.0f};
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++) {
        CHECK(fabsf(lean(rates[i], true) - right) < 0.02f * right);
    }
    CHECK(lean(165.0f, false) < 0.2f * right);
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_loss();
    test_senseless();
    test_lean();
    return check_report();
}
