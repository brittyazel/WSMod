// model_file - what the files of models and of buildings have in common
//
// Both are lists after a head, and have the same records for textures and for the layers of a material. Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_MODEL_FILE_H
#define WSMOD_LOD_MODEL_FILE_H

#include "model_shape.h"

#include <stddef.h>
#include <stdint.h>

/// How many bytes a texture's record has.
#define WSMOD_FILE_TEXTURE_BYTES 0x20
/// The highest way of drawing (a material's) that covers what is behind it: solid, with holes, and one that a few whole
/// rocks have. The others are lights, webs, and the like, which are laid over what is there.
#define WSMOD_MOST_WAY 2

/// A file: its bytes, and how many.
typedef struct {
    const uint8_t* bytes;
    size_t size;
} WSModModelFile;

/// A list in it.
typedef struct {
    uint64_t count;
    uint64_t at; ///< Where its first record is.
} WSModFileList;

/// Call to copy some of a file.
///
/// @param file  The file.
/// @param at    Where from.
/// @param out   Receives it; zeros if it is not all there.
/// @param size  How much.
/// @return False if it is not.
bool wsmod_file_copy(const WSModModelFile* file, uint64_t at, void* out, size_t size);

/// Call to find a list: its count and its place, both 64 bits.
///
/// @param file   The file.
/// @param at     Where these are.
/// @param base   What the place is counted from.
/// @param bytes  How many bytes one of its records has.
/// @param list   Receives it.
/// @return False if it is not all in the file.
[[nodiscard]] bool wsmod_file_list(const WSModModelFile* file, uint64_t at, uint64_t base, size_t bytes,
                                   WSModFileList* list);

/// Call to learn where what comes after a list's records begins: at the next multiple of 16.
///
/// @param list   The list.
/// @param bytes  How many bytes one of its records has.
/// @return The place.
[[nodiscard]] uint64_t wsmod_file_after(const WSModFileList* list, size_t bytes);

/// Call to turn a float of 16 bits into one of 32.
///
/// @param half  It.
/// @return The same number.
[[nodiscard]] float wsmod_whole_float(uint16_t half);

/// Call to read the layers of a material.
///
/// @param file      The file.
/// @param records   Theirs.
/// @param textures  The textures' records; the names come after them.
/// @param layers    Receives them; those that are not there stay as they are.
void wsmod_file_layers(const WSModModelFile* file, const WSModFileList* records, const WSModFileList* textures,
                       WSModModelLayer layers[WSMOD_MODEL_LAYERS]);

/// Call to give the shares of layers that a part does not have to those it has. A material of one layer pays no heed to
/// them.
///
/// @param part   The part.
/// @param shape  The shape it is of.
void wsmod_part_share_out(const WSModModelPart* part, const WSModModelShape* shape);

/// Call to work out how far a shape reaches, by the points its triangles have.
///
/// @param shape  The shape.
/// @return False if it has no size.
[[nodiscard]] bool wsmod_shape_measure(WSModModelShape* shape);

#endif
