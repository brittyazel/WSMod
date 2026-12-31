// zoom_steps - how far each turn of the wheel zooms the zone map, and how it gets there
//
// A zoom is the size the map is drawn at: 1 is a screen pixel for each of its picture's.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ZOOM_STEPS_H
#define WSMOD_ZOOM_STEPS_H

/// The closest zoom. The game's own is 2; much further the picture is only blurred.
#define WSMOD_MAP_ZOOM_CLOSEST 3.0f

/// Call to learn the zoom at which the whole map fits into its window, as the game shows it when zoomed out: never
/// above 1.
///
/// @param window_width   The window's size.
/// @param window_height  Likewise.
/// @param map_width      The map's size at a zoom of 1.
/// @param map_height     Likewise.
/// @return The zoom; 1 if a size is not above 0.
[[nodiscard]] float wsmod_zoom_whole(float window_width, float window_height, float map_width, float map_height);

/// Call for a turn of the wheel.
///
/// @param zoom     The zoom that the last turn asked for.
/// @param notches  How far it was turned: above 0 to go closer, below to go further away. A touchpad, or a wheel that
///                 turns freely, sends small parts of one.
/// @param whole    The zoom that shows the whole map (wsmod_zoom_whole), where it ends the other way.
/// @return The zoom to go to.
[[nodiscard]] float wsmod_zoom_step(float zoom, float notches, float whole);

/// Call in each frame to move the zoom toward where it is to go: fast at first, then slower, and the same at any frame
/// rate.
///
/// @param zoom    The zoom now.
/// @param target  Where it goes.
/// @param ms      How long the last frame took, in milliseconds.
/// @return The new zoom: `target` itself once it is as good as there.
[[nodiscard]] float wsmod_zoom_glide(float zoom, float target, float ms);

#endif
