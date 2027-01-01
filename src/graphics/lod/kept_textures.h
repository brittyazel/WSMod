// kept_textures - reads the textures of models, and keeps the last ones
//
// Most models of a kind of tree or building share theirs, and so do some that are far apart. Can be called on several
// threads at once: one that wants what another is reading waits for that.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_KEPT_TEXTURES_H
#define WSMOD_LOD_KEPT_TEXTURES_H

#include <stdint.h>

/// Call to read a texture, once wsmod_picture_file_known has returned true.
///
/// @param name  Its file's name.
/// @param read  Receives whether it could be read. If not, it is plain gray, and its last channel says nothing.
/// @return Its pixels, WSMOD_MODEL_TEXTURE_SIDE each way and four bytes each; free
///         them. nullptr if there is no memory for them.
[[nodiscard]] uint8_t* wsmod_kept_texture(const uint16_t* name, bool* read);

/// Call when no more are wanted for now, to give the memory of those kept back.
void wsmod_kept_textures_forget();

#endif
