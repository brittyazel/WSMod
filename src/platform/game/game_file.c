// game_file.c - see game_file.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_file.h"

#include "image.h"

/// FUN_1401b6d00: reads a whole file.
///
/// @param unused  Not read by the function.
/// @param name    The file's name.
/// @param buffer  Receives a buffer object with its bytes; release it.
/// @return An HRESULT.
typedef uint64_t ReadGameFile(void* unused, const uint16_t* name, void** buffer);
static constexpr uint32_t READ_FILE_RVA = 0x1b6d00;
#define READ_FILE_START \
    "48 89 4C 24 08 56 48 83 EC 30 49 8B F0 4D 85 C0 75 0B B8 57 00 07 80 48 83 C4 30 5E C3 48 8B 0D"

// a buffer object's functions, by place in its class's table
typedef void ReleaseBuffer(void* buffer);
typedef uint64_t BufferSize(void* buffer);
typedef const void* BufferBytes(void* buffer);
static constexpr size_t RELEASE = 1;
static constexpr size_t BUFFER_SIZE = 2;
static constexpr size_t BUFFER_BYTES = 4;

static ReadGameFile* g_read_file;

/// Checks the function's first bytes.
bool wsmod_game_file_known() {
    if (!wsmod_game_image_matches_pattern(READ_FILE_RVA, READ_FILE_START)) {
        return false;
    }
    g_read_file = wsmod_game_image_rva_to_ptr(READ_FILE_RVA, 1);
    return g_read_file != nullptr;
}

/// Finds a function of a buffer object.
///
/// @param object  The object.
/// @param place   Its place in the class's table.
/// @return The function.
static void* method(void* object, const size_t place) {
    void* const* const* table = object;
    return (*table)[place];
}

/// Asks the buffer for its bytes, which stay where they are until it is released.
WSModGameFile wsmod_game_file_open(const uint16_t* name) {
    WSModGameFile file = {};
    const int32_t status = (int32_t)g_read_file(nullptr, name, &file.buffer);
    if (status < 0 || !file.buffer) {
        file.buffer = nullptr;
        return file;
    }
    BufferSize* buffer_size = method(file.buffer, BUFFER_SIZE);
    BufferBytes* buffer_bytes = method(file.buffer, BUFFER_BYTES);
    file.bytes = buffer_bytes(file.buffer);
    file.size = file.bytes ? buffer_size(file.buffer) : 0;
    return file;
}

/// Releases the buffer.
void wsmod_game_file_close(const WSModGameFile* file) {
    if (file->buffer) {
        ReleaseBuffer* release = method(file->buffer, RELEASE);
        release(file->buffer);
    }
}
