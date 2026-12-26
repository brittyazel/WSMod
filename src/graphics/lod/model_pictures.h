// model_pictures - the pictures of the models that are drawn far away, on the graphics card
//
// Drawn once for each kind of model, from WSMOD_PICTURE_SIDES sides, of the shape and the textures of the player's own
// game files (model_shape, picture_file): nothing of them is shipped, and none is written anywhere. Only on the thread
// that renders, but for wsmod_model_kind_free.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_MODEL_PICTURES_H
#define WSMOD_LOD_MODEL_PICTURES_H

#include "model_shape.h"
#include "simple_shape.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// How many pixels a texture has in each direction that a model's pictures are drawn with.
#define WSMOD_MODEL_TEXTURE_SIDE 256

/// How many arrays the pictures are in.
#define WSMOD_PICTURE_ARRAYS 2

/// A kind of model, read and not yet drawn.
typedef struct {
    WSModModelShape shape;
    /// The textures of its parts' layers, WSMOD_MODEL_TEXTURE_SIDE pixels each way and four bytes a pixel; nullptr
    /// where there is none.
    uint8_t* textures[WSMOD_MODEL_PARTS][WSMOD_MODEL_LAYERS];
    WSModSimpleShape* simple; ///< Instead of pictures: one, or all of a fine shape; nullptr: it gets pictures.
} WSModModelKind;

/// Call on any thread to give a kind's memory back.
///
/// @param kind  It, or nullptr.
void wsmod_model_kind_free(WSModModelKind* kind);

/// Call once to make what the pictures are drawn with, and room for them.
///
/// @param context  The game's immediate context, which is kept.
/// @return False if something cannot be made (logged).
[[nodiscard]] bool wsmod_model_pictures_make(ID3D11DeviceContext* context);

/// Call to draw a kind's pictures, between the game's passes. The game's state is put back.
///
/// @param first   Where they go: below WSMOD_PICTURES, or for small ones that and so many more.
/// @param across  How many parts each has each way, 1: it is one. They go one after the other, row by row from above.
/// @param kind    The kind.
/// @return False if they cannot be drawn.
[[nodiscard]] bool wsmod_model_pictures_draw(size_t first, size_t across, const WSModModelKind* kind);

/// Call to get at them, once they are made.
///
/// @return Views of the WSMOD_PICTURE_ARRAYS arrays, the ordinary pictures and the small ones: picture after picture,
///         side after side.
[[nodiscard]] ID3D11ShaderResourceView* const* wsmod_model_pictures_views();

#endif
