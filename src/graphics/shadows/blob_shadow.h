// blob_shadow - recognises the game's blob shadow texture by its pixels
//
// Before shadow maps, games drew a soft dark disc under each character. WildStar still does, from
// Art\Dev\Default_Shadow_Blob.tex (128x128, 4 bytes a texel, 8 mip levels; its full-size level is a grey disc whose
// alpha is 0 at the edges), loaded when a model is set up (0x14034e28b). With the shadows feature's sharp shadow under
// a character, the disc shows as a smudge around its feet. The texture is recognised as the game makes it, by an
// FNV-1a hash of its full-size level, so the feature can make it from clear texels instead. Pure, so it is tested on
// the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BLOB_SHADOW_H
#define WSMOD_BLOB_SHADOW_H

#include <stddef.h>
#include <stdint.h>

#define WSMOD_BLOB_SHADOW_SIZE 128 // texels across and down
#define WSMOD_BLOB_SHADOW_MIPS 8
#define WSMOD_BLOB_SHADOW_HASH 0x3ef5d362u // FNV-1a of its full-size level, row after row

/// FNV-1a (32 bits) of `rows` rows of `row_bytes` bytes, `pitch` bytes apart, as if they followed each other.
///
/// @param data       The first row.
/// @param row_bytes  The bytes hashed from each row.
/// @param rows       How many rows.
/// @param pitch      The bytes from one row's start to the next's.
/// @return The hash.
[[nodiscard]] uint32_t wsmod_blob_shadow_hash(const void* data, size_t row_bytes, size_t rows, size_t pitch);

/// Whether a texture of `width` x `height` texels of 4 bytes, whose full-size level is `data` with rows `pitch`
/// bytes apart, is the game's blob shadow.
///
/// @param width   The texture's width, in texels.
/// @param height  Its height, in texels.
/// @param data    Its full-size level. May be nullptr.
/// @param pitch   The bytes from one row's start to the next's.
/// @return False for any other size, a pitch shorter than a row, or nullptr data.
[[nodiscard]] bool wsmod_blob_shadow_is(unsigned width, unsigned height, const void* data, size_t pitch);

#endif
