// close_up - the sun's view of the ground around the player, close up. Pure C (host-testable).
//
// The game's shadow map sees about 218 m of ground through one matrix, from the world (or the camera's view space) to
// clip space: across the ground in x and y, along the sun's rays in z, with no perspective. A close-up of it is the
// same view with x, y and z scaled and moved, so this works out that scale and move for a square window around the
// player, applies it to a matrix, and says how a lookup into the game's map becomes one into the close-up. The window
// moves in whole texels, measured from where the world's origin lies on the map, so a still shadow does not shimmer as
// the player moves.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CLOSE_UP_H
#define WSMOD_CLOSE_UP_H

/// How far the player may get above or below the height a close-up is held at, in metres: more than a double jump.
#define WSMOD_CLOSE_UP_HOLD_M 8.0f
/// The heights it is held at are this far apart: always the same ones, so a place looks the same each time.
#define WSMOD_CLOSE_UP_HOLD_STEP_M 8.0f

/// A close-up: clip x and y become (value - centre) * scale, and depth becomes depth * depth_scale + depth_move.
typedef struct {
    double centre[2];
    double scale;
    double depth_scale;
    double depth_move;
} WSModCloseUp;

/// How a box lies to a close-up's window, seen along the sun's rays.
typedef enum {
    WSMOD_CLOSE_UP_OUTSIDE, ///< None of its shadow falls in the window.
    WSMOD_CLOSE_UP_OVERLAPS, ///< Some of it may.
    WSMOD_CLOSE_UP_INSIDE, ///< All of it does, wherever it lands, and clear of the window's edge.
} WSModCloseUpFit;

/// Call once for each shadow map to place the window.
///
/// @param to_clip   From the world to the game's map's clip space: a point's x is x * [0][0] + y * [1][0] +
///                  z * [2][0] + [3][0], and so on.
/// @param at        The point in its middle, in the world.
/// @param size_m    How much ground it spans, in metres.
/// @param above_m   How far above the point the depths begin.
/// @param below_m   How far below it they end.
/// @param texels    How many texels the close-up's map has across.
/// @param close_up  Receives it.
/// @return False if the matrix is not such a view (it has perspective, or a value is not usable).
[[nodiscard]] bool wsmod_close_up_place(const float to_clip[4][4], const float at[3], float size_m, float above_m,
                                        float below_m, unsigned texels, WSModCloseUp* close_up);

/// Call to learn at what height to place a close-up whose top cuts through the scenery: one of a few set heights, kept
/// until the player is far from it, so that the cut stays where it is while the player jumps or walks over a hump.
///
/// @param height  The player's height, in the world.
/// @param held    What this returned the last time; INFINITY the first.
/// @return The height, at most WSMOD_CLOSE_UP_HOLD_M from the player's.
[[nodiscard]] float wsmod_close_up_hold(float height, float held);

/// Call to learn how a box lies to the window.
///
/// @param close_up  The close-up.
/// @param to_clip   The matrix it was placed with.
/// @param min       The box's smallest corner, in the world.
/// @param max       Its largest.
/// @param edge      How much of the window along each side is its edge, as a part of its width (0: none).
/// @return How; outside too for a box that is not one.
[[nodiscard]] WSModCloseUpFit wsmod_close_up_fit(const WSModCloseUp* close_up, const float to_clip[4][4],
                                                 const float min[3], const float max[3],
                                                 float edge);

/// Call to learn which part of the window a box can shade or be drawn in.
///
/// @param close_up  The close-up.
/// @param to_clip   The matrix it was placed with.
/// @param min       The box's smallest corner, in the world.
/// @param max       Its largest.
/// @param margin_m  How much wider to take the box on every side.
/// @param used      Grown to hold it: the smallest u and v and the largest, of the close-up's map. Start it with
///                  {1, 1, 0, 0}: nothing. A box that is not one leaves it alone.
void wsmod_close_up_use(const WSModCloseUp* close_up, const float to_clip[4][4], const float min[3],
                        const float max[3], float margin_m, float used[4]);

/// Call to turn a matrix to the game's map's clip space (from any space) into one to the close-up's.
///
/// @param close_up  The close-up.
/// @param matrix    The matrix, laid out as wsmod_close_up_place's; changed.
void wsmod_close_up_apply(const WSModCloseUp* close_up, float matrix[4][4]);

/// Call when the close-up was placed with the matrix of one frame, but the game's map was drawn with another's: works
/// out the same close-up for that map's clip space. The two matrices see along the same rays at the same scale, moved;
/// or nearly: when the light has turned a little between them the close-up is right at one point, and next to right
/// near it. (Right at the world's origin, a kilometre from the player, shadows jumped by metres as the light turned.)
///
/// @param close_up  The close-up, as placed with `from`; changed.
/// @param from      The matrix it was placed with.
/// @param to        The one the map was drawn with.
/// @param at        The point, in the world: where the player stands.
/// @return False if they do not see along the same rays at the same scale: the close-up is left as it was.
[[nodiscard]] bool wsmod_close_up_rebase(WSModCloseUp* close_up, const float from[4][4], const float to[4][4],
                                         const float at[3]);

/// Call to learn how a lookup into the game's map becomes one into the close-up:
/// uv * window[0] + (window[1], window[2]), and depth * depth[0] + depth[1].
///
/// @param close_up  The close-up.
/// @param drawn_at  Where the game draws its map: its viewport's top-left as a part of its size (half a texel). The
///                  game's lookup allows for it; the close-up is drawn without one.
/// @param window    Receives the three numbers for the uv, and 0.
/// @param depth     Receives the two for the depth.
void wsmod_close_up_lookup(const WSModCloseUp* close_up, const float drawn_at[2], float window[4], float depth[2]);

#endif
