// blob_draws - leaves out the draws of the blob shadows while the characters have real ones
//
// Before shadow maps, games drew a soft dark disc under each character. WildStar still does (FUN_140364970, build
// 16042, twice a frame at most: it walks the scene's characters, and each blob takes a stencil volume, an occlusion
// query, and a draw). Next to the shadows feature's sharp shadow the disc shows as a smudge around the feet, and all of
// them cost about 0.8 ms of the main thread a frame in a crowd. So while the game renders its sun shadow map the whole
// walk is left out, as the game does with no character in view. With the game's shadows turned off there is no such
// map, and the blobs, then the only shadow a character has, are drawn. The file wsmod\skip_blobs_off has them drawn
// too while it is there, to compare.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BLOB_DRAWS_H
#define WSMOD_BLOB_DRAWS_H

#include <stdint.h>

/// Call once, from the feature's apply, to check the game's code and hook it. Logs what happened; if it cannot, the
/// blobs are drawn as before. Nothing is left out until wsmod_blob_draws_map_bound.
void wsmod_blob_draws_install();

/// Call on the main thread whenever the game binds its shadow map to render it: for the next second the blobs are left
/// out. (Never called again once the game has replaced its device, so they come back then.)
///
/// @param now_ms  GetTickCount64 now.
void wsmod_blob_draws_map_bound(uint64_t now_ms);

#endif
