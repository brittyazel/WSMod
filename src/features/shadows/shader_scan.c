// shader_scan - what a compiled shader declares, read from its DXBC bytecode (see shader_scan.h)
//
// DXBC: "DXBC", a 16-byte checksum, a version, the total size (at 24), the chunk count (at 28), then an offset per
// chunk. A chunk is a four-character name, its size, then its data. The SHDR/SHEX data is a version token, a length
// in tokens, then the instructions: each starts with an opcode token (opcode in bits 0-10, length in tokens in bits
// 24-30), except customdata (opcode 0x35), whose length is the token after it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shader_scan.h"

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

bool wsmod_shader_scan_compares(const void* bytecode, const size_t size) {
    const unsigned char* b = bytecode;
    if (!b || size < 32 || memcmp(b, "DXBC", 4) != 0) {
        return false;
    }
    const uint32_t total = word(b + 24);
    const uint32_t chunks = word(b + 28);
    if (total > size || chunks > 64 || 32 + (size_t)chunks * 4 > total) {
        return false;
    }
    for (uint32_t c = 0; c < chunks; c++) {
        const uint32_t offset = word(b + 32 + c * 4);
        if ((size_t)offset + 8 > total) {
            return false;
        }
        const uint32_t chunk_size = word(b + offset + 4);
        if ((size_t)offset + 8 + chunk_size > total) {
            return false;
        }
        if (memcmp(b + offset, "SHDR", 4) == 0 || memcmp(b + offset, "SHEX", 4) == 0) {
            return program_compares(b + offset + 8, chunk_size);
        }
    }
    return false;
}
