// blob_draws - leaves out the draws of the blob shadows once their texture is made clear
//
// The game draws a blob shadow under each character in view, twice a frame at most (FUN_140364970, build 16042: it
// walks the scene's characters, and each blob takes a stencil volume, an occlusion query and a draw). shadows makes the
// blob's texture clear, so none of it shows, but it still cost about 0.8 ms of the main thread a frame in a crowd.
// While the texture is known to be clear, the whole walk is left out, as the game does with no character in view. The
// file wsmod\skip_blobs_off has them drawn (clear) while it is there, to compare.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BLOB_DRAWS_H
#define WSMOD_BLOB_DRAWS_H

/// Call once, from the feature's apply, to check the game's code and hook it. Logs what happened; if it cannot, the
/// clear blobs are drawn as before. Nothing is left out until wsmod_blob_draws_set_clear(true).
void wsmod_blob_draws_install();

/// Call, on any thread, when the blob's texture has been made clear, and when it may no longer be (the game replaced
/// its device, and made the texture again from its own data).
///
/// @param clear  Whether every blob is drawn from a clear texture.
void wsmod_blob_draws_set_clear(bool clear);

#endif
