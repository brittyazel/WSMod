// shadow_zoom - how the shadow map is zoomed onto the ground within the shadows' reach, and how its lookup follows
//
// The shadow map is rendered through a viewport `scale` times its size, placed so that the area around the camera
// fills it: texel t becomes scale * (t - centre) + size / 2. The lighting's lookup, uv = dot(cb1 row 11 or 12, the
// view-space position), gets the same change: each row times `scale`, plus `offset` (0.5 - scale * the centre's uv)
// on its constant. Pure, so it is tested on the host; shadow_refit reads the rows back and applies the result.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_ZOOM_H
#define WSMOD_SHADOW_ZOOM_H

#include <stddef.h>

#define WSMOD_SHADOW_MAX_VIEWPORT 16384.0f // texels a viewport may span, on the user's GPU (Vulkan's limit there)

/// The change to the lookup, as the compute pass takes it (its cbuffer Zoom, in this order).
typedef struct {
    float scale;
    float offset_u;
    float offset_v;
    float fade; // cb1[14].w to use, 0 to keep the game's
} WSModShadowZoom;

// a constant buffer's size must be a multiple of 16 bytes (Windows' D3D11 refuses others; DXVK does not)
static_assert(sizeof(WSModShadowZoom) % 16 == 0, "WSModShadowZoom is a constant buffer: a multiple of 16 bytes");

/// A viewport's place and size, in pixels.
typedef struct {
    float x;
    float y;
    float width;
    float height;
} WSModShadowViewport;

/// The zoom for the lighting's cb1 rows 11-14 (rows[0] = row 11, ... rows[3] = row 14).
///
/// The area kept is the shadows' reach around the camera (the camera is at uv rows[0].w, rows[1].w), plus a margin
/// for the frames between reading the rows back and using them. The reach is `distance_m`, or the game's
/// (1 / sqrt(rows[3].w)) for 0. Further than the game's, it ends at 90% of the way to the nearest edge of the game's
/// map (in 2 m steps), and never short of the game's: the game draws no shadow casters beyond its map. Without a zoom
/// (a scale of 1) the map keeps the game's placement, and only the reach changes.
///
/// @param rows         The lighting's cb1 rows 11-14.
/// @param distance_m   How far shadows should reach, in metres; 0 for the game's own reach.
/// @param max_scale    The largest zoom: a viewport is at most WSMOD_SHADOW_MAX_VIEWPORT texels wide, so this is
///                     that over the map's size (4 for a 4096 map, 2 for an 8192 one).
/// @param zoom         Receives the zoom.
/// @param reach_m      Receives the reach used, in metres. May be nullptr.
/// @param game_reach_m Receives the game's own reach, in metres. May be nullptr.
/// @return False when the rows say nothing usable (no reach, or a map row of length 0) or there is nothing to
///         change: then the game's map and lookup are left as they are.
[[nodiscard]] bool wsmod_shadow_zoom_make(const float rows[4][4], float distance_m, float max_scale,
                                          WSModShadowZoom* zoom, float* reach_m, float* game_reach_m);

/// How many metres of level ground one of the map's rows (cb1 row 11 or 12) spans: the game's light view is a shear
/// whose depth row (cb1 row 13) points straight up, so the ground is the plane across it. Without that row's
/// direction, it is the row's own length (the span along it in any direction).
///
/// @param row        cb1 row 11 or 12.
/// @param depth_row  cb1 row 13; all zero to measure the row's own length.
/// @return The metres of ground; 0 if the row is zero.
[[nodiscard]] float wsmod_shadow_zoom_ground_span(const float row[4], const float depth_row[4]);

/// The nearest of the distances a probe measured around the middle of the screen, in metres: what a third-person
/// camera looks at, usually the character. Distances of 0 or less (sky) are left out.
///
/// @param distances  The distances, in metres (probe_cs's -1 for the sky).
/// @param count      How many.
/// @return The nearest, in metres; 0 if there is none.
[[nodiscard]] float wsmod_shadow_zoom_nearest(const float* distances, size_t count);

/// How far shadows should reach this frame: `setting_m`, or further when the camera is far from what it looks at,
/// so that a character the camera is zoomed far out from keeps its shadow (it fades out by the reach, measured from
/// the camera). wsmod_shadow_zoom_make then keeps it within the game's own reach.
///
/// The further reach moves in steps of 2 m, growing at once (no shadow goes missing while the camera zooms out) and
/// shrinking only once it is a step more than needed, so the zoom, and with it the map's texels, holds still while
/// the character walks about: each change of reach moves every shadow edge.
///
/// @param setting_m  The reach wanted (SHADOW_DISTANCE_M); 0 for the game's own reach (returned as 0).
/// @param camera_m   wsmod_shadow_zoom_nearest's distance; 0 if unknown.
/// @param current_m  The reach used last frame; 0 at first.
/// @return The reach, in metres; 0 when `setting_m` is 0.
[[nodiscard]] float wsmod_shadow_zoom_reach(float setting_m, float camera_m, float current_m);

/// The depth bias to render the zoomed map with, from the game's: its texels are `scale` times smaller, so a bias
/// that many times smaller keeps the surfaces clear of their own shadow, and shadows meet what casts them closer.
/// Never below 2 (the steps of the 16-bit depth), and a game's bias of 2 or less is kept as it is.
///
/// @param game_bias  The game's rasterizer state's DepthBias.
/// @param scale      How many times smaller the map's texels are than the game's (1 or less: no change).
/// @return The depth bias to render with.
[[nodiscard]] int wsmod_shadow_zoom_depth_bias(int game_bias, float scale);

/// The viewport to render the map through, from the game's (whose top-left is its half-texel offset, kept as it is).
///
/// @param zoom      The zoom.
/// @param map_size  The map's width and height, in texels.
/// @param game      The game's viewport.
/// @return The zoomed viewport.
[[nodiscard]] WSModShadowViewport wsmod_shadow_zoom_viewport(const WSModShadowZoom* zoom, float map_size,
                                                             WSModShadowViewport game);

#endif
