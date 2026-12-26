// tree_file - the shape of a tree, read from the game's model file
//
// Of an .m3 file what its pictures are drawn from: the points with their colours, the triangles, and which textures
// each part's material mixes. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_TREE_FILE_H
#define WSMOD_DISTANCE_RENDER_TREE_FILE_H

#include "tree_sizes.h"

#include <stddef.h>
#include <stdint.h>

/// How many parts a tree has at most, and how long a file's name is at most, with its end.
#define WSMOD_TREE_PARTS 16
#define WSMOD_TREE_NAME_MAX 260

/// A point, as tree_pictures.hlsl reads it.
typedef struct {
    float place[3]; ///< In metres; the second is up.
    float picture[2]; ///< Its place on the textures.
    float color[3]; ///< Red, green and blue; 0.5 leaves the texture as it is.
    float shares[WSMOD_TREE_LAYERS]; ///< How much there is of each layer; together 1.
} WSModTreePoint;
static_assert(sizeof(WSModTreePoint) == WSMOD_TREE_POINT_ROWS * 4 * sizeof(float));

/// A layer of a material.
typedef struct {
    uint16_t file[WSMOD_TREE_NAME_MAX]; ///< Its texture's; empty: there is no such layer.
    bool holes; ///< It has holes where its last channel is low. Else that says something else.
} WSModTreeLayer;

/// A part: some of the triangles, of one material.
typedef struct {
    uint32_t first; ///< Of its indices.
    uint32_t count;
    WSModTreeLayer layers[WSMOD_TREE_LAYERS];
} WSModTreePart;

/// A tree's shape.
typedef struct {
    WSModTreePoint* points;
    uint16_t* indices; ///< Three for each triangle.
    uint32_t point_count;
    uint32_t index_count;
    uint32_t part_count;
    WSModTreePart parts[WSMOD_TREE_PARTS];
    float low; ///< How low and how high it reaches...
    float high;
    float wide; ///< ...and how far from its middle to the side, any way it is turned.
} WSModTreeShape;

/// Call to read a model's file.
///
/// @param file  The file.
/// @param size  Its size in bytes.
/// @param out   Receives the shape, without the parts the game does not draw; give it to wsmod_tree_shape_free.
/// @return False if it is not such a file, or broken; there is nothing to free then.
[[nodiscard]] bool wsmod_tree_file_read(const void* file, size_t size, WSModTreeShape* out);

/// Call to give a shape's memory back.
///
/// @param shape  It.
void wsmod_tree_shape_free(WSModTreeShape* shape);

#endif
