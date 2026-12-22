// blob_texture - makes the game's blob shadow texture clear, so the discs under the characters do not show
//
// As the game makes its blob shadow texture (blob_shadow recognises it), it is made from clear texels instead: all 0,
// as the corners of the game's own disc are, which never show. (White with alpha 0 drew the whole square black: the
// game darkens more where the texture is brighter.) From then on the blobs' draws show nothing, and blob_draws leaves
// them out.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BLOB_TEXTURE_H
#define WSMOD_BLOB_TEXTURE_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call as the game makes a 2D texture, on whichever thread does.
///
/// @param desc     What it is made as.
/// @param initial  The data it is made from. May be nullptr.
/// @return For the blob shadow, clear texels for each of its levels, valid as long as the process runs; for any other
///         texture nullptr: the game's own data.
[[nodiscard]] const D3D11_SUBRESOURCE_DATA* wsmod_blob_texture_making(const D3D11_TEXTURE2D_DESC* desc,
                                                                      const D3D11_SUBRESOURCE_DATA* initial);

#endif
