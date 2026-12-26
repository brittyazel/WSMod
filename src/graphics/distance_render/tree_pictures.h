// tree_pictures - the pictures of the trees that are drawn far away, on the graphics card
//
// Drawn once for each kind of tree, from WSMOD_TREE_SIDES sides, of the shape and the textures of the player's own game
// files (tree_file, picture_file): nothing of them is shipped, and none is written anywhere. Only on the thread that
// renders, but for wsmod_tree_kind_free.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_TREE_PICTURES_H
#define WSMOD_DISTANCE_RENDER_TREE_PICTURES_H

#include "tree_file.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// How many kinds of tree there is room for: of the 208 on the open maps at most 112 are within reach of one place.
#define WSMOD_TREE_KINDS 128
/// How many pixels a texture has in each direction that a tree's pictures are drawn with.
#define WSMOD_TREE_TEXTURE_SIDE 256

/// A kind of tree, read and not yet drawn.
typedef struct {
    WSModTreeShape shape;
    /// The textures of its parts' layers, WSMOD_TREE_TEXTURE_SIDE pixels each way and four bytes a pixel; nullptr where
    /// there is none.
    uint8_t* textures[WSMOD_TREE_PARTS][WSMOD_TREE_LAYERS];
} WSModTreeKind;

/// Call to give a kind's memory back.
///
/// @param kind  It, or nullptr.
void wsmod_tree_kind_free(WSModTreeKind* kind);

/// Call once to make what the pictures are drawn with, and room for them.
///
/// @param context  The game's immediate context, which is kept.
/// @return False if something cannot be made (logged).
[[nodiscard]] bool wsmod_tree_pictures_make(ID3D11DeviceContext* context);

/// Call to draw a kind's pictures, between the game's passes. The game's state is put back.
///
/// @param number  The kind's number, below WSMOD_TREE_KINDS.
/// @param kind    It.
/// @return False if they cannot be drawn.
[[nodiscard]] bool wsmod_tree_pictures_draw(size_t number, const WSModTreeKind* kind);

/// Call to get at them, once they are made.
///
/// @return A view of the array: kind after kind, side after side.
[[nodiscard]] ID3D11ShaderResourceView* wsmod_tree_pictures_view();

#endif
