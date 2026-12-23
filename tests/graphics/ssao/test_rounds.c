// test_rounds.c - host unit tests of `ssao`'s `rounds`, with the draw sequences seen in the game
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/ssao/rounds.h"
#include <stdint.h>
#include <string.h>

// The draws the rounds tests replay, as the game makes them (from frame_probe captures and ssao's logs), at 3440x1440.
enum { SCENE_A = 0x1000, SCENE_B = 0x2000, PORTRAIT_TARGET = 0x3000 };

/// A lighting shader's role and variant, as the game's checksum table gives them.
///
/// @param role     The shader's role.
/// @param variant  Its variant, or -1.
/// @return The shader.
static WSModLightingShader shader_of(const WSModLightingRole role, const int variant) {
    const WSModLightingShader shader = {.role = role, .variant = variant};
    return shader;
}

/// A draw whose shader is none of the lighting shaders.
///
/// @return The draw; every other field is zero.
static WSModRoundDraw not_lighting() {
    constexpr WSModRoundDraw draw = {.shader = {.role = WSMOD_LIGHTING_NONE, .variant = -1}};
    return draw;
}

/// A lighting draw on a full-size target, through the game's half-pixel-offset viewport, reading the depth buffer.
///
/// @param role     The shader's role.
/// @param variant  Its variant, or -1.
/// @param target   The render target it draws to.
/// @return The draw.
static WSModRoundDraw lighting(const WSModLightingRole role, const int variant, const uintptr_t target) {
    const WSModRoundDraw draw = {
            .shader = {.role = role, .variant = variant}, .target = target, .target_width = 3440,
            .target_height = 1440, .viewport_x = 0.5f, .viewport_y = 0.5f, .viewport_width = 3440,
            .viewport_height = 1440, .depth_bound = true, .depth_is_buffer = true,
        };
    return draw;
}

/// wsmod_round_step on a draw made here.
///
/// @param round  The round so far.
/// @param draw   The draw.
/// @return What wsmod_round_step says to do.
static WSModRoundSteps step(WSModRound* round, const WSModRoundDraw draw) {
    return wsmod_round_step(round, &draw);
}

/// The FillPS draw a round opens with: no depth bound.
///
/// @param target  The render target it draws to.
/// @return The draw.
static WSModRoundDraw empty_fill(const uintptr_t target) {
    WSModRoundDraw draw = lighting(WSMOD_LIGHTING_FILL, -1, target);
    draw.depth_bound = false;
    draw.depth_is_buffer = false;
    return draw;
}

/// The character portrait: LightSunSkyPS#49 on the scene's own target through a small viewport.
///
/// @param target  The render target it draws to.
/// @param size    The viewport's width and height.
/// @return The draw.
static WSModRoundDraw portrait(const uintptr_t target, const float size) {
    WSModRoundDraw draw = lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, target);
    draw.viewport_width = size;
    draw.viewport_height = size;
    return draw;
}

/// A scene round opens with FillPS and LightPS draws (undecided), is decided at its first LightSunSkyPS, takes the
/// camera at its first hardware-depth LightSunSkyPS only, and ends at the first other draw.
static void test_rounds_scene() {
    WSModRound round = {};
    WSModRoundSteps steps = step(&round, empty_fill(SCENE_A));
    CHECK(round.open && !round.decided && !steps.decide && !steps.end && !steps.take_camera);
    steps = step(&round, lighting(WSMOD_LIGHTING_FILL, -1, SCENE_A));
    CHECK(!round.decided && !steps.decide);
    steps = step(&round, lighting(WSMOD_LIGHTING_POINT, -1, SCENE_A));
    CHECK(!round.decided && !steps.decide);

    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_A));
    CHECK(steps.decide && steps.scene && round.decided && round.scene && steps.take_camera && !steps.end);
    wsmod_round_applied(&round);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 54, SCENE_A));
    CHECK(!steps.decide && !steps.take_camera);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A));
    CHECK(!steps.take_camera); // once per round
    steps = step(&round, lighting(WSMOD_LIGHTING_POINT, -1, SCENE_A));
    CHECK(!steps.end && round.open);

    steps = step(&round, not_lighting());
    CHECK(steps.end && steps.ended.applied && steps.ended.scene && steps.ended.target == SCENE_A && !round.open);
    steps = step(&round, not_lighting());
    CHECK(!steps.end); // no round to end
}

/// A draw in the middle splits the scene's round in two, and each half is decided again; a draw on the clutter round's
/// target ends a round straight into the next.
static void test_rounds_split() {
    WSModRound round = {};
    WSModRoundSteps steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);
    wsmod_round_applied(&round);
    steps = step(&round, not_lighting());
    CHECK(steps.end && steps.ended.applied);
    steps = step(&round, empty_fill(SCENE_A));
    CHECK(round.open && !round.decided && !round.applied);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 54, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);

    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_B));
    CHECK(steps.end && steps.ended.target == SCENE_A && steps.decide && steps.scene && round.target == SCENE_B);
}

/// The portrait is lit through a 52x52 viewport on the scene's own target straight before the scene, with no other draw
/// between: it is a round of its own that is not the scene and gives no camera, and the change of viewport starts the
/// scene's round. The 64x64 portrait through an unoffset viewport is not the scene either.
static void test_rounds_portrait() {
    WSModRound round = {};
    WSModRoundSteps steps = step(&round, portrait(SCENE_A, 52));
    CHECK(steps.decide && !steps.scene && !steps.take_camera);
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 48)));

    steps = step(&round, empty_fill(SCENE_A));
    CHECK(steps.end && !steps.ended.scene && round.open && !round.decided);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);

    memset(&round, 0, sizeof round);
    WSModRoundDraw draw = portrait(SCENE_A, 64);
    draw.viewport_x = 0;
    draw.viewport_y = 0;
    steps = wsmod_round_step(&round, &draw);
    CHECK(steps.decide && !steps.scene && !steps.take_camera);

    // a 64x64 target of its own is never the scene, even through a viewport that covers it
    memset(&round, 0, sizeof round);
    draw = portrait(PORTRAIT_TARGET, 64);
    draw.target_width = 64;
    draw.target_height = 64;
    steps = wsmod_round_step(&round, &draw);
    CHECK(steps.decide && !steps.scene);
}

/// The game's viewports are offset by half a pixel; within a pixel is still the whole target, more than a pixel off is
/// not.
static void test_rounds_viewport() {
    const struct {
        float x;
        float y;
        float width;
        float height;
        bool scene;
    } cases[] = {
            {0, 0, 3440, 1440, true},
            {0.5f, 0.5f, 3440, 1440, true},
            {1, 1, 3439, 1439, true},
            {2, 0.5f, 3440, 1440, false},
            {0.5f, 0.5f, 3438, 1440, false},
            {0.5f, 0.5f, 1720, 720, false},
        };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        WSModRound round = {};
        WSModRoundDraw draw = lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A);
        draw.viewport_x = cases[i].x;
        draw.viewport_y = cases[i].y;
        draw.viewport_width = cases[i].width;
        draw.viewport_height = cases[i].height;
        const WSModRoundSteps steps = wsmod_round_step(&round, &draw);
        CHECK(steps.decide && steps.scene == cases[i].scene);
    }
}

/// In some views (water on screen) the scene's round opens with FillPS draws that still have the water's linear depth
/// and normals bound from an earlier pass. Deciding there called the whole scene round the water's, and the occlusion
/// went missing; it is decided at its LightSunSkyPS, which binds the real ones.
static void test_rounds_leftovers() {
    WSModRound round = {};
    WSModRoundDraw leftover = lighting(WSMOD_LIGHTING_FILL, -1, SCENE_A);
    leftover.depth_is_buffer = false;
    leftover.normals = 0x9000;
    WSModRoundSteps steps = wsmod_round_step(&round, &leftover);
    CHECK(!steps.decide && !round.decided);
    leftover.shader = shader_of(WSMOD_LIGHTING_POINT, -1);
    steps = wsmod_round_step(&round, &leftover);
    CHECK(!steps.decide && !round.decided);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 48, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);
    wsmod_round_applied(&round);
    CHECK(wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 48)));

    // a round of FillPS and LightPS alone is never decided, and gets nothing
    memset(&round, 0, sizeof round);
    (void)step(&round, lighting(WSMOD_LIGHTING_FILL, -1, SCENE_A));
    (void)step(&round, lighting(WSMOD_LIGHTING_POINT, -1, SCENE_A));
    steps = step(&round, not_lighting());
    CHECK(steps.end && !steps.ended.decided && !steps.ended.applied);
}

/// The water is lit (LightSunSkyPS#14) from a linear depth of its own, not a depth buffer; a round whose deciding draw
/// binds no depth at all is not the scene either.
static void test_rounds_water() {
    WSModRound round = {};
    WSModRoundDraw water = lighting(WSMOD_LIGHTING_SUN, 14, SCENE_B);
    water.depth_is_buffer = false;
    WSModRoundSteps steps = wsmod_round_step(&round, &water);
    CHECK(steps.decide && !steps.scene && !steps.take_camera);

    memset(&round, 0, sizeof round);
    WSModRoundDraw bare = lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A);
    bare.depth_bound = false;
    bare.depth_is_buffer = false;
    steps = wsmod_round_step(&round, &bare);
    CHECK(steps.decide && !steps.scene);
}

/// Only even LightSunSkyPS variants are swapped for their partner, and only while the round's occlusion is in the
/// alpha.
static void test_rounds_swaps() {
    WSModRound round = {};
    (void)step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A));
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 48))); // not applied yet
    wsmod_round_applied(&round);
    CHECK(wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 48)));
    CHECK(wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 52)));
    CHECK(wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN, 14)));
    CHECK(wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN, 0)));
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 49)));
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 95)));
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 96))); // out of range
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_POINT, -1)));
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_FILL, -1)));
    (void)step(&round, not_lighting());
    CHECK(!wsmod_round_swaps(&round, shader_of(WSMOD_LIGHTING_SUN_DEPTH, 48))); // round over
}

/// A draw that is not lighting but cannot change its target's colour, as the game marks the stencil with.
///
/// @param target  The render target bound.
/// @return The draw.
static WSModRoundDraw stencil_only(const uintptr_t target) {
    WSModRoundDraw draw = not_lighting();
    draw.leaves_target = true;
    draw.target = target;
    return draw;
}

/// A draw that leaves the lit image alone does not end its round; one that may change it does, and so does one that
/// leaves another target alone.
static void test_stencil_draws() {
    WSModRound round = {};
    CHECK(step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_A)).decide);
    wsmod_round_applied(&round);
    CHECK(!step(&round, stencil_only(SCENE_A)).end);
    CHECK(round.open && round.applied);
    const WSModRoundSteps next = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A));
    CHECK(!next.end && !next.decide && round.draws == 2);
    const WSModRoundSteps other = step(&round, stencil_only(SCENE_B));
    CHECK(other.end && other.ended.applied && other.ended.draws == 2 && !round.open);
    CHECK(step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A)).decide);
    CHECK(step(&round, not_lighting()).end && !round.open);
    CHECK(!step(&round, stencil_only(SCENE_A)).end && !round.open);
}

/// Runs test_rounds_scene, test_rounds_split, test_rounds_portrait, test_rounds_viewport,
/// test_rounds_leftovers, test_rounds_water and test_rounds_swaps.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_stencil_draws();
    test_rounds_scene();
    test_rounds_split();
    test_rounds_portrait();
    test_rounds_viewport();
    test_rounds_leftovers();
    test_rounds_water();
    test_rounds_swaps();
    return check_report();
}
