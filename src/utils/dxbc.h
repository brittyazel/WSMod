// dxbc - reading and sealing compiled Direct3D shaders (DXBC containers)
//
// A compiled shader is a DXBC container: "DXBC", a 16-byte checksum, a version, the total size, and a table of
// chunks (ISGN the inputs, OSGN the outputs, SHDR or SHEX the code, ...). A feature that changes a shader's code has to
// find its chunks and write the checksum again: Windows' Direct3D runtime refuses a shader whose checksum does not
// match (DXVK does not check it). The checksum is MD5 over the container from byte 20 on, with the length padded in a
// way of its own (see dxbc.c).
//
// Lives in src/utils/, so it depends on nothing else in the project and is unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DXBC_H
#define WSMOD_DXBC_H

#include <stddef.h>
#include <stdint.h>

/// Bytes before the chunk table: magic, checksum, version, total size, chunk count.
constexpr size_t WSMOD_DXBC_HEADER_SIZE = 32;

/// A chunk found in a container: where its data starts (after its 8-byte header) and how long it is.
typedef struct {
    const uint8_t* data;
    size_t size;
} WSModDxbcChunk;

/// Call to check a container's framing before reading it: magic, total size, and that every chunk lies inside it.
///
/// @param bytecode  The container. May be nullptr.
/// @param size      Its size in bytes, as the caller knows it (the container's own size field must not be larger).
/// @return True if it is well formed.
[[nodiscard]] bool wsmod_dxbc_valid(const void* bytecode, size_t size);

/// Call to find a chunk by its four-letter name, such as "SHDR".
///
/// @param bytecode  A container wsmod_dxbc_valid accepted.
/// @param size      Its size in bytes.
/// @param name      The chunk's name (four characters).
/// @param out       Receives the chunk if found.
/// @return False if the container has no such chunk.
[[nodiscard]] bool wsmod_dxbc_find(const void* bytecode, size_t size, const char name[4], WSModDxbcChunk* out);

/// Call to compute the checksum of a container (of its bytes from 20 on).
///
/// @param bytecode  The container. Its size field is not read: `size` is used.
/// @param size      Its size in bytes, at least WSMOD_DXBC_HEADER_SIZE.
/// @param out       Receives the 16 bytes that belong at offset 4.
void wsmod_dxbc_checksum(const void* bytecode, size_t size, uint8_t out[16]);

/// Call after changing a container: writes its checksum at offset 4.
///
/// @param bytecode  The container.
/// @param size      Its size in bytes, at least WSMOD_DXBC_HEADER_SIZE.
void wsmod_dxbc_seal(void* bytecode, size_t size);

/// The size of a container's checksum, in bytes.
#define WSMOD_DXBC_CHECKSUM_SIZE 16

/// Call to tell a shader by its checksum, which no two shaders share.
///
/// @param bytecode  The container. May be nullptr.
/// @param size      Its size in bytes.
/// @param known     The checksums of the shaders known.
/// @param count     How many.
/// @return Which of them it is; -1 for none.
[[nodiscard]] int wsmod_dxbc_which(const void* bytecode, size_t size, const uint8_t known[][WSMOD_DXBC_CHECKSUM_SIZE],
                                   size_t count);

#endif
