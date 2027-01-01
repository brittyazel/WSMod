// model_shape - the shape of a model, read from the game's model file
//
// Of an .m3 file what its pictures are drawn from: the points with their colors, the triangles, and which textures
// each part's material mixes. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_MODEL_SHAPE_H
#define WSMOD_LOD_MODEL_SHAPE_H

#include "lod_sizes.h"

#include <stddef.h>
#include <stdint.h>

/// How many parts a model has at most, and how long a file's name is at most, with its end.
#define WSMOD_MODEL_PARTS 16
#define WSMOD_MODEL_NAME_MAX 260

/// A point, as model_pictures.hlsl reads it.
typedef struct {
    float place[3]; ///< In meters; the second is up.
    float picture[2]; ///< Its place on the textures.
    float color[3]; ///< Red, green, and blue; 0.5 leaves the texture as it is.
    float shares[WSMOD_MODEL_LAYERS]; ///< How much there is of each layer; together 1.
} WSModModelPoint;

static_assert(sizeof(WSModModelPoint) == WSMOD_MODEL_POINT_ROWS * 4 * sizeof(float));

/// What says how much of a layer glows by itself, as the game's model and building shaders take it (build 16042): the
/// numbers are those in the files.
typedef enum {
    WSMOD_GLOW_EVEN, ///< Nothing: it is the same all over.
    WSMOD_GLOW_ALPHA, ///< The texture's last channel,
    WSMOD_GLOW_NOT_ALPHA, ///< or what that leaves.
    WSMOD_GLOW_BLUE, ///< A channel of a second texture, which has the way the surface faces in others, ...
    WSMOD_GLOW_NOT_BLUE,
    WSMOD_GLOW_RED,
    WSMOD_GLOW_NOT_RED,
} WSModGlowFrom;

/// A layer of a material.
typedef struct {
    uint16_t file[WSMOD_MODEL_NAME_MAX]; ///< Its texture's; empty: there is no such layer.
    bool holes; ///< It has holes where its last channel is low. Else that says something else.
    WSModGlowFrom glow_from; ///< What says how much of it is its own glow,
    float glow; ///< times this; 0: none of it is.
    float glow_color[3]; ///< What that much of its color is multiplied by.
    uint16_t glow_file[WSMOD_MODEL_NAME_MAX]; ///< The texture that says it, if another does.
} WSModModelLayer;

/// A part: some of the triangles, of one material.
typedef struct {
    uint32_t first; ///< Of its indices.
    uint32_t count;
    WSModModelLayer layers[WSMOD_MODEL_LAYERS];
} WSModModelPart;

/// A model's shape.
typedef struct {
    WSModModelPoint* points;
    uint16_t* indices; ///< Three for each triangle.
    uint32_t point_count;
    uint32_t index_count;
    uint32_t part_count;
    WSModModelPart parts[WSMOD_MODEL_PARTS];
    float min[3]; ///< Its box.
    float max[3];
    float low; ///< How low and how high it reaches...
    float high;
    float wide; ///< ...and how far from its middle to the side, any way it is turned.
} WSModModelShape;

/// Call to read a model's file.
///
/// @param file  The file.
/// @param size  Its size in bytes.
/// @param out   Receives the shape, without the parts the game does not draw; give it to wsmod_model_shape_free.
/// @return False if it is not such a file, or broken, or not understood: it is far larger than it says. There is
///         nothing to free then.
[[nodiscard]] bool wsmod_model_shape_read(const void* file, size_t size, WSModModelShape* out);

/// Call to give a shape's memory back.
///
/// @param shape  It.
void wsmod_model_shape_free(WSModModelShape* shape);

#endif
