// test_shadow_zoom.c - host unit tests of `shadows`' `shadow_zoom`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/game_rows.h"
#include "graphics/shadows/shadow_zoom.h"
#include <math.h>
#include <string.h>

/// The zoom fits the shadows' reach (and never reaches further than the game), stops at 4 times, gives up on rows that
/// say nothing; and the zoomed viewport puts every point of the map where the changed lookup looks for it.
static void test_shadow_zoom() {
    WSModShadowZoom zoom;
    float reach = 0;
    float game_reach = 0;
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 0, 4, &zoom, &reach, &game_reach));
    CHECK(near(game_reach, 45.25f, 0.05f) && near(reach, game_reach, 0.001f));
    CHECK(near(zoom.scale, 1.69f, 0.01f) && zoom.fade == 0);
    CHECK(near(zoom.offset_u, 0.5f - zoom.scale * GAME_ROWS[0][3], 1e-6f));

    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 30, 4, &zoom, &reach, nullptr));
    CHECK(reach == 30 && near(zoom.scale, 2.48f, 0.01f) && near(zoom.fade, 1.0f / 900, 1e-7f));

    // further than the game: as far as its map's area goes, 90% of the way to its nearest edge (the camera at v
    // 0.6155: 0.3845 x 178.5 m = 68.6 m; at u 0.663: 0.337 x 178.5 = 60.2 m), in 2 m steps
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 100, 4, &zoom, &reach, nullptr));
    CHECK(reach == 54 && near(zoom.fade, 1.0f / (54 * 54), 1e-8f) && zoom.scale > 1.05f && zoom.scale < 1.69f);
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 50, 4, &zoom, &reach, nullptr));
    CHECK(reach == 50 && near(zoom.fade, 1.0f / 2500, 1e-8f));
    // a camera near an edge of the map's area: the game's own reach, never less
    float edge_rows[4][4];
    memcpy(edge_rows, GAME_ROWS, sizeof edge_rows);
    edge_rows[0][3] = 0.95f;
    CHECK(wsmod_shadow_zoom_make(edge_rows, 100, 4, &zoom, &reach, nullptr));
    CHECK(near(reach, 45.25f, 0.05f) && zoom.fade == 0);

    // close: no more than 4 times
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 5, 4, &zoom, nullptr, nullptr));
    CHECK(zoom.scale == 4.0f);
    // an 8192 map: a viewport of at most 16384 zooms it twice at most; the game's reach still fits it (1.69 < 2)
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 5, WSMOD_SHADOW_MAX_VIEWPORT / 8192, &zoom, nullptr, nullptr));
    CHECK(zoom.scale == 2.0f);
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 0, WSMOD_SHADOW_MAX_VIEWPORT / 8192, &zoom, nullptr, nullptr));
    CHECK(near(zoom.scale, 1.69f, 0.01f));
    // a 16384 map: no zoom at all, only the fade, and the game's placement kept (no offset)
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 30, WSMOD_SHADOW_MAX_VIEWPORT / 16384, &zoom, nullptr, nullptr));
    CHECK(zoom.scale == 1.0f && zoom.fade > 0 && zoom.offset_u == 0 && zoom.offset_v == 0);
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 100, WSMOD_SHADOW_MAX_VIEWPORT / 16384, &zoom, &reach, nullptr));
    CHECK(zoom.scale == 1.0f && reach == 54 && zoom.offset_u == 0);
    CHECK(!wsmod_shadow_zoom_make(GAME_ROWS, 0, WSMOD_SHADOW_MAX_VIEWPORT / 16384, &zoom, nullptr, nullptr));

    // nothing usable read back
    constexpr float none[4][4] = {{0}};
    CHECK(!wsmod_shadow_zoom_make(none, 0, 4, &zoom, nullptr, nullptr));
    float no_reach[4][4];
    memcpy(no_reach, GAME_ROWS, sizeof no_reach);
    no_reach[3][3] = 0;
    CHECK(!wsmod_shadow_zoom_make(no_reach, 30, 4, &zoom, nullptr, nullptr));

    // the map and its lookup agree: a point the game would draw at pixel p (clip x through its viewport) is drawn
    // through the zoomed viewport where the changed lookup reads it, uv' * size + the game's half-texel offset
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 30, 4, &zoom, nullptr, nullptr));
    constexpr float size = 4096;
    constexpr WSModShadowViewport game = {.x = 0.5f, .y = 0.5f, .width = 4096, .height = 4096};
    const WSModShadowViewport zoomed = wsmod_shadow_zoom_viewport(&zoom, size, game);
    CHECK(zoomed.width == 4096 * zoom.scale && zoomed.width <= 16384);
    constexpr float points[][2] = {{0.66312f, 0.615502f}, {0.5f, 0.5f}, {0.9f, 0.2f}, {0.61f, 0.7f}};
    for (size_t i = 0; i < sizeof points / sizeof points[0]; i++) {
        const float u = points[i][0];
        const float v = points[i][1];
        // the game: pixel = uv * size + its top-left; clip from that pixel through its viewport
        const float clip_x = (u * size) / game.width * 2 - 1;
        const float clip_y = (v * size) / game.height * 2 - 1; // the same mapping down the map
        const float drawn_x = zoomed.x + (clip_x + 1) / 2 * zoomed.width;
        const float drawn_y = zoomed.y + (clip_y + 1) / 2 * zoomed.height;
        const float looked_x = (zoom.scale * u + zoom.offset_u) * size + game.x;
        const float looked_y = (zoom.scale * v + zoom.offset_v) * size + game.y;
        CHECK(near(drawn_x, looked_x, 0.01f) && near(drawn_y, looked_y, 0.01f));
    }
    // the camera lands in the middle of the zoomed map
    CHECK(near((zoom.scale * GAME_ROWS[0][3] + zoom.offset_u), 0.5f, 1e-6f));

    // the ground span: the depth row points up, so the ground is wider than the rows' own length says (218.6 m in game)
    const float span_u = wsmod_shadow_zoom_ground_span(GAME_ROWS[0], GAME_ROWS[2]);
    const float span_v = wsmod_shadow_zoom_ground_span(GAME_ROWS[1], GAME_ROWS[2]);
    CHECK(near(span_u, 218.6f, 1.5f) && near(span_v, 218.6f, 1.5f));
    constexpr float no_up[4] = {};
    CHECK(near(wsmod_shadow_zoom_ground_span(GAME_ROWS[0], no_up), 1.0f / sqrtf(0.0022472f * 0.0022472f +
        0.000689629f * 0.000689629f + 0.0050865f * 0.0050865f), 0.01f));
    // the camera's distance: the nearest of the probe's points, sky (-1) left out
    constexpr float probe[] = {-1, 41.5f, 33.2f, -1, 35.0f};
    CHECK(wsmod_shadow_zoom_nearest(probe, 5) == 33.2f);
    constexpr float sky[] = {-1, -1};
    CHECK(wsmod_shadow_zoom_nearest(sky, 2) == 0);
    // the reach: the setting close up, further when zoomed out (in 2 m steps); the game's own (0) stays the game's
    CHECK(wsmod_shadow_zoom_reach(30, 8, 0) == 30);
    CHECK(wsmod_shadow_zoom_reach(30, 0, 0) == 30);
    CHECK(wsmod_shadow_zoom_reach(30, 32, 0) == 46); // 1.4 x 32 = 44.8, stepped up
    CHECK(wsmod_shadow_zoom_reach(0, 32, 46) == 0);
    CHECK(wsmod_shadow_zoom_reach(30, 31.5f, 46) == 46); // 44.1 is within a step: kept
    CHECK(wsmod_shadow_zoom_reach(30, 33, 46) == 48); // 46.2: grows at once
    CHECK(wsmod_shadow_zoom_reach(30, 30, 46) == 42); // 42 is a step less: shrinks
    CHECK(wsmod_shadow_zoom_reach(30, 30, 42) == 42); // and holds there
    CHECK(wsmod_shadow_zoom_reach(30, 8, 32) == 30); // back to the setting
    // zoomed far out, the reach for the camera may pass the game's while its map's area allows: 1.4 x 40 = 56 m
    // asked, 54 m where the area ends
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, wsmod_shadow_zoom_reach(30, 40, 0), 4, &zoom, &reach, nullptr));
    CHECK(reach == 54 && near(zoom.fade, 1.0f / (54 * 54), 1e-8f));
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, wsmod_shadow_zoom_reach(30, 32, 0), 4, &zoom, &reach, nullptr));
    CHECK(reach == 46 && near(zoom.fade, 1.0f / (46 * 46), 1e-8f));
    // depth bias: smaller with the texels, never below 2
    CHECK(wsmod_shadow_zoom_depth_bias(8, 2.48f) == 3);
    CHECK(wsmod_shadow_zoom_depth_bias(8, 1.69f) == 5);
    CHECK(wsmod_shadow_zoom_depth_bias(8, 4) == 2);
    CHECK(wsmod_shadow_zoom_depth_bias(8, 1) == 8);
    CHECK(wsmod_shadow_zoom_depth_bias(2, 3) == 2);
    CHECK(wsmod_shadow_zoom_depth_bias(-1, 2) == -1);
}

/// Runs test_shadow_zoom.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_shadow_zoom();
    return check_report();
}
