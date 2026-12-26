// far_trees - the trees on the far land
//
// The thread that reads the squares of land (land_ground) reads where the trees on them stand too, and the shape of
// each kind of tree the first time it comes up; their textures once it has no square to read, so that the land does not
// wait for them. A kind that no square around has any more makes room for another. The thread that renders draws the
// kinds' pictures, one a frame, and chooses each frame which trees are drawn (tree_view); land_drawing draws them with
// the land.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_FAR_TREES_H
#define WSMOD_DISTANCE_RENDER_FAR_TREES_H

#include "land_squares.h"
#include "tree_view.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// How many trees are drawn at most.
#define WSMOD_MOST_TREES_DRAWN 8192

/// The trees of a square.
typedef struct {
    size_t count;
    size_t room;
    WSModTree* trees;
} WSModTreeSquare;

/// Call once, before any square is read, to make room for the pictures. Without it there are no trees.
///
/// @param context  The game's immediate context.
void wsmod_far_trees_start(ID3D11DeviceContext* context);

/// Call, on the thread that reads, to read the trees of a square.
///
/// @param file    The square's file.
/// @param size    Its size in bytes.
/// @param square  Which it is.
/// @param out     Receives them; give them to wsmod_far_trees_put or wsmod_far_trees_free.
void wsmod_far_trees_read(const void* file, size_t size, WSModSquare square, WSModTreeSquare* out);

/// Call on that thread when there is no square to read: reads the textures of one kind of tree.
///
/// @return False if there was none to read.
bool wsmod_far_trees_read_textures();

/// Call on any thread to learn whether there are kinds of trees that were read and do not have their pictures yet.
///
/// @return True if so.
[[nodiscard]] bool wsmod_far_trees_loading();

/// Call to give a square's trees back, on either thread.
///
/// @param trees  Them.
void wsmod_far_trees_free(WSModTreeSquare* trees);

/// Call, on the thread that renders, to have a square's trees drawn.
///
/// @param place  Its place, below WSMOD_SQUARES.
/// @param trees  Them; they are taken over.
void wsmod_far_trees_put(size_t place, WSModTreeSquare* trees);

/// Call, on the same thread, when there is no square in a place any more.
///
/// @param place  The place.
void wsmod_far_trees_clear(size_t place);

/// Call on it once a frame, between the game's passes: draws the pictures of a kind that was read.
void wsmod_far_trees_frame();

/// Call on it to choose the trees that are drawn.
///
/// @param view   How they are seen; which kinds are ready is filled in.
/// @param drawn  Receives them: room for WSMOD_MOST_TREES_DRAWN.
/// @return How many there are.
[[nodiscard]] size_t wsmod_far_trees_choose(WSModTreeView* view, WSModTreeDrawn* drawn);

#endif
