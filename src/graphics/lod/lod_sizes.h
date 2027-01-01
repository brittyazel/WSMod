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
/// Small objects get smaller ones: the game leaves those out where they are less than 30 pixels high there, and what
/// is 36 m high is about 96.
#define WSMOD_SMALL_WIDTH (WSMOD_PICTURE_WIDTH / 2)
#define WSMOD_SMALL_HEIGHT (WSMOD_PICTURE_HEIGHT / 2)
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
/// A corner's own glow is three numbers of 8 bits in a float: the root of each color's share of this, the brightest.
#define WSMOD_CORNER_GLOW_MOST 4.0f
#define WSMOD_CORNER_GLOW_STEPS 255.0f
/// Large objects have a finer stand-in: so many simple shapes, which together are the model, or so many pictures each
/// way, each a part of a larger one. Large buildings have the finest, of more shapes.
#define WSMOD_FINE_PARTS 8
#define WSMOD_FINEST_PARTS 24
#define WSMOD_FINE_ACROSS 2
/// How many kinds of model there is room for as pictures, as large pictures, as small ones, as simple shapes, as fine
/// ones, and as the finest. Of the trees and plants on the open maps at most 136 kinds, 37 and 252 are within reach of
/// one place, of rocks, pieces of buildings, and what else was built some 700 that are small and 310 that are large or
/// thin, of large buildings 65. Those there is no room for get the next coarser form. With a shorter view distance more
/// are to be large than there is room for, and with the shortest, 256 m, a few kinds of plants find none in the most
/// crowded places: Direct3D 11 allows no more small pictures.
#define WSMOD_PICTURE_KINDS 128
#define WSMOD_LARGE_KINDS 32
#define WSMOD_SMALL_KINDS 256
#define WSMOD_SIMPLE_KINDS 1024
#define WSMOD_FINE_KINDS 512
#define WSMOD_FINEST_KINDS 80
/// How many there are in all. Which numbers each form has is in forms.c.
#define WSMOD_ALL_KINDS \
    (WSMOD_PICTURE_KINDS + WSMOD_LARGE_KINDS + WSMOD_SMALL_KINDS + WSMOD_SIMPLE_KINDS + WSMOD_FINE_KINDS + \
     WSMOD_FINEST_KINDS)
/// How many pictures there is room for from each side, and how many simple shapes: all of each kind. Times the sides,
/// the pictures are the 2048 that Direct3D 11 allows in one array: there is no room for more. So are the small ones,
/// which have an array of their own and are counted after all others.
#define WSMOD_PICTURES (WSMOD_PICTURE_KINDS + WSMOD_LARGE_KINDS * WSMOD_FINE_ACROSS * WSMOD_FINE_ACROSS)
#define WSMOD_SIMPLE_SHAPES \
    (WSMOD_SIMPLE_KINDS + WSMOD_FINE_KINDS * WSMOD_FINE_PARTS + WSMOD_FINEST_KINDS * WSMOD_FINEST_PARTS)

#endif
