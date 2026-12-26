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

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// How many kinds of model there is room for: of the 208 on the open maps at most 112 are within reach of one place.
#define WSMOD_MODEL_KINDS 128
/// How many pixels a texture has in each direction that a model's pictures are drawn with.
#define WSMOD_MODEL_TEXTURE_SIDE 256

/// A kind of model, read and not yet drawn.
typedef struct {
    WSModModelShape shape;
    /// The textures of its parts' layers, WSMOD_MODEL_TEXTURE_SIDE pixels each way and four bytes a pixel; nullptr
    /// where there is none.
    uint8_t* textures[WSMOD_MODEL_PARTS][WSMOD_MODEL_LAYERS];
} WSModModelKind;

/// Call to give a kind's memory back.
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
/// @param number  The kind's number, below WSMOD_MODEL_KINDS.
/// @param kind    It.
/// @return False if they cannot be drawn.
[[nodiscard]] bool wsmod_model_pictures_draw(size_t number, const WSModModelKind* kind);

/// Call to get at them, once they are made.
///
/// @return A view of the array: kind after kind, side after side.
[[nodiscard]] ID3D11ShaderResourceView* wsmod_model_pictures_view();

#endif
