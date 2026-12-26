// lod_sizes - how large the pictures of models are, and how many there are
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_SIZES_H
#define WSMOD_LOD_SIZES_H

/// From how many sides each kind of model has a picture.
#define WSMOD_PICTURE_SIDES 8
/// How large one is, in pixels: a model 30 m high is about 80 pixels high on a screen of 1440 from 600 m away, and most
/// are narrower than they are high.
#define WSMOD_PICTURE_WIDTH 96
#define WSMOD_PICTURE_HEIGHT 192
/// How many layers of texture a model's material mixes at most.
#define WSMOD_MODEL_LAYERS 4
/// How many rows of four floats a point of a model's shape has, and a model that is drawn.
#define WSMOD_MODEL_POINT_ROWS 3
#define WSMOD_STAND_IN_ROWS 3

/// How many triangles a simple shape has, and how many rows of four floats each of their corners, and one that is
/// drawn.
#define WSMOD_SIMPLE_TRIANGLES 96
#define WSMOD_SIMPLE_ROWS 3
#define WSMOD_SIMPLE_DRAWN_ROWS 4
/// How many kinds of model there is room for as pictures, and as simple shapes, whose numbers come after those: of the
/// 208 kinds of trees on the open maps at most 112 are within reach of one place, of rocks some 230.
#define WSMOD_PICTURE_KINDS 128
#define WSMOD_SIMPLE_KINDS 512

#endif
