// box_edges - the pictures of a painted sky's box, right out to their edges. Pure C (host-testable).
//
// The sky is a box round the viewer with a picture on each side, each pixel several of the screen's wide: 512 by 512 in
// Everstar Grove, 1024 by 1024 in the Cryo-Plex. Two things show where two sides meet. The points of a box may use a
// picture only to within some pixels of its edge (1.0 to 1.8 in the grove, 4.5 to 6 in the Cryo-Plex): a strip of the
// painting is missing, and a cloud's outline steps aside there. And the outermost pixels of Everstar Grove's pictures
// are a little off in colour, some by much: a thin line. So the points are given the middle of the outermost pixels (of
// 512), and those pixels the colours that the ones inside them lead to.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_SEAMS_BOX_EDGES_H
#define WSMOD_SKY_SEAMS_BOX_EDGES_H

#include <stddef.h>
#include <stdint.h>

/// How wide and high a picture that is mended is, in pixels of four bytes.
constexpr size_t WSMOD_BOX_SIDE = 512;
/// How many bytes one of the box's points has.
constexpr size_t WSMOD_BOX_POINT_BYTES = 16;

/// Call to have the box's points at a picture's edge use it out to the middle of its outermost pixels.
///
/// @param points  They: the place in the picture is at 12 (two 16-bit floats, 0 to 1).
/// @param count   How many.
/// @return How many points changed.
size_t wsmod_box_edges_points(uint8_t* points, size_t count);

/// Call to mend a picture's outermost pixels on all four sides, in its place. The last byte of each is left alone.
///
/// @param pixels  WSMOD_BOX_SIDE rows of as many, with nothing between.
void wsmod_box_edges_picture(uint8_t* pixels);

#endif
