// tree_sizes - how large the pictures of trees are, and how many there are
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_TREE_SIZES_H
#define WSMOD_DISTANCE_RENDER_TREE_SIZES_H

/// From how many sides each kind of tree has a picture.
#define WSMOD_TREE_SIDES 8
/// How large one is, in pixels: a tree 30 m high is about 80 pixels high on a screen of 1440 from 600 m away, and most
/// are narrower than they are high.
#define WSMOD_TREE_WIDTH 96
#define WSMOD_TREE_HEIGHT 192
/// How many layers of texture a tree's material mixes at most.
#define WSMOD_TREE_LAYERS 4
/// How many rows of four floats a point of a tree's shape has, and a tree that is drawn.
#define WSMOD_TREE_POINT_ROWS 3
#define WSMOD_TREE_DRAWN_ROWS 3

#endif
