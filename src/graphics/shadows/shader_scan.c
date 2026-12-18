// shader_scan - what a compiled shader declares, read from its DXBC bytecode (see shader_scan.h)
//
// The container's chunks are found with utils/dxbc. The SHDR/SHEX data is a version token, a length in tokens, then
// the instructions: each starts with an opcode token (opcode in bits 0-10, length in tokens in bits 24-30), except
// customdata (opcode 0x35), whose length is the token after it. The ISGN data is an element count, a word, then 24
// bytes an element: the offset of its semantic name (from the data's start), its semantic index, ...
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shader_scan.h"

#include "../../utils/dxbc.h"

#include <stdint.h>
#include <string.h>

#define OPCODE_CUSTOMDATA 0x35
#define OPCODE_DCL_SAMPLER 0x5a
#define SAMPLER_MODE_COMPARISON 1

static uint32_t word(const unsigned char* at) {
    uint32_t value;
    memcpy(&value, at, sizeof value);
    return value;
}

static bool program_compares(const unsigned char* code, const size_t size) {
    const size_t tokens = size / 4;
    if (tokens < 2) {
        return false;
    }
    size_t end = word(code + 4); // the program's length in tokens
    if (end > tokens) {
        end = tokens;
    }
    size_t i = 2;
    while (i < end) {
        const uint32_t token = word(code + i * 4);
        const uint32_t opcode = token & 0x7ff;
        size_t length;
        if (opcode == OPCODE_CUSTOMDATA) {
            if (i + 1 >= end) {
                return false;
            }
            length = word(code + (i + 1) * 4);
        }
        else {
            length = (token >> 24) & 0x7f;
        }
        if (opcode == OPCODE_DCL_SAMPLER && ((token >> 11) & 0xf) == SAMPLER_MODE_COMPARISON) {
            return true;
        }
        if (length == 0) {
            return false; // malformed: it would never advance
        }
        i += length;
    }
    return false;
}

/// The first chunk named `name` or `other` (nullptr: only `name`); false if there is none or the blob is not
/// well-formed DXBC.
static bool find_chunk(const void* bytecode, const size_t size, const char* name, const char* other,
                       WSModDxbcChunk* out) {
    return wsmod_dxbc_valid(bytecode, size) &&
        (wsmod_dxbc_find(bytecode, size, name, out) || (other && wsmod_dxbc_find(bytecode, size, other, out)));
}

bool wsmod_shader_scan_compares(const void* bytecode, const size_t size) {
    WSModDxbcChunk program;
    return find_chunk(bytecode, size, "SHDR", "SHEX", &program) && program_compares(program.data, program.size);
}

/// Whether the signature element's semantic name, at `offset` in the chunk, is `name`.
static bool named(const unsigned char* chunk, const size_t chunk_size, const uint32_t offset, const char* name) {
    const size_t length = strlen(name) + 1; // with its terminator
    return offset <= chunk_size && chunk_size - offset >= length && memcmp(chunk + offset, name, length) == 0;
}

bool wsmod_shader_scan_character_vertex(const void* bytecode, const size_t size) {
    WSModDxbcChunk signature;
    if (!find_chunk(bytecode, size, "ISGN", nullptr, &signature) || signature.size < 8) {
        return false;
    }
    const unsigned char* chunk = signature.data;
    const size_t chunk_size = signature.size;
    const uint32_t elements = word(chunk);
    if (elements > 64 || 8 + (size_t)elements * 24 > chunk_size) {
        return false;
    }
    bool bones = false;
    for (uint32_t e = 0; e < elements; e++) {
        const unsigned char* element = chunk + 8 + e * 24;
        const uint32_t name = word(element);
        const uint32_t index = word(element + 4);
        if (named(chunk, chunk_size, name, "TEXCOORD") && index == 1) {
            return false; // the environment's models
        }
        bones = bones || named(chunk, chunk_size, name, "BLENDINDICES");
    }
    return bones;
}
