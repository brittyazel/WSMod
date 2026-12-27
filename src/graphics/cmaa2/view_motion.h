// view_motion - where on the screen what is seen now was in the last frame
//
// By how the camera moved and turned, for each pixel and how far away what it shows is. What moves by itself is
// somewhere else. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_VIEW_MOTION_H
#define WSMOD_CMAA2_VIEW_MOTION_H

#include <stdint.h>

/// How a frame was seen.
typedef struct {
    float to_clip[3][3]; ///< From a direction in the world to the screen: across, up, and how far along the view.
    float eye[3]; ///< Where the camera was, in the world.
    float depth[2]; ///< A depth is the first plus the second over the metres along the view.
} WSModSeen;

/// Call to learn how the world is seen, once the frame's view is set.
///
/// @param scene  The world's scene.
/// @return It.
[[nodiscard]] WSModSeen wsmod_seen_from(const uint8_t* scene);

/// Call to work out the way from a frame to the one before.
///
/// @param now     How this one is seen.
/// @param before  How the last one was.
/// @param rows    Receives three rows. For a place x, y on the screen (-1 to 1, up) that shows something so many metres
///                along the view, each row times { x, y, 1, 1 / metres } gives the place across, up, and by what both
///                are to be divided.
/// @return False if the camera leapt, or a view makes no sense: nothing of the last frame is of use.
[[nodiscard]] bool wsmod_view_motion(const WSModSeen* now, const WSModSeen* before, float rows[3][4]);

#endif
