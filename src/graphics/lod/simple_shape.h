// simple_shape - a model's shape with only a few triangles, for models that are solid
//
// Pairs of points are drawn together, those first that change the surface least, until as few are left as wanted (the
// "quadric error" way: each point knows the planes it was on). The textures become a color of each point. Seen from
// where the game draws no model any more it can hardly be told from the whole one. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_SIMPLE_SHAPE_H
#define WSMOD_LOD_SIMPLE_SHAPE_H

#include "model_shape.h"

/// A corner of a triangle, as lod.hlsl reads it.
typedef struct {
    float place[3]; ///< In meters; the second is up.
    float two_sided; ///< 1: the model shows both sides of the surface; 0: only that which faces out.
    float normal[3]; ///< Which way the surface faces there; 1 long.
    float glow; ///< What it glows by itself, packed (WSMOD_CORNER_GLOW_MOST); 0: nothing.
    float color[3]; ///< Red, green, and blue of what the light falls on.
    float unused_too;
} WSModSimpleCorner;

static_assert(sizeof(WSModSimpleCorner) == WSMOD_SIMPLE_ROWS * 4 * sizeof(float));

/// The shape. From where a triangle faces its corners go around against the clock. Those that are left over have all
/// their corners in one place.
typedef struct {
    WSModSimpleCorner corners[WSMOD_SIMPLE_TRIANGLES * 3];
} WSModSimpleShape;

/// The textures of a model's parts: for each part and layer `side` * `side` pixels of four bytes, or nullptr.
typedef uint8_t* const WSModPartTextures[WSMOD_MODEL_LAYERS];

/// Call to make a model's, of one simple shape or of several that are it together.
///
/// @param shape     The model's shape.
/// @param textures  Its textures: one of these for each part.
/// @param glows     Those that say how much of its layers glows, in the same way.
/// @param side      How many pixels they have in each direction, a power of 2.
/// @param parts     Of how many: it has WSMOD_SIMPLE_TRIANGLES for each.
/// @param out       Receives them.
/// @return False if there is no memory for it, or it cannot be made that simple without losing much of its size.
[[nodiscard]] bool wsmod_simple_shape_make(const WSModModelShape* shape, WSModPartTextures* textures,
                                           WSModPartTextures* glows, uint32_t side, size_t parts,
                                           WSModSimpleShape* out);

/// Call to learn, without its textures, of how few simple shapes a model can be made. One that is sheets with holes
/// cannot, and one of many thin pieces only of several, if at all.
///
/// @param shape  The model's shape.
/// @param few    So many are tried.
/// @param many   And so many more.
/// @return The fewer of both that will do, or 0 if neither does. The fewer do not if the model would lose most of its
///         surface, as a walkway of boards does.
[[nodiscard]] size_t wsmod_simple_shape_fewest(const WSModModelShape* shape, size_t few, size_t many);

#endif
