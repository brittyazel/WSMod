// shader_rewrite.c - see shader_rewrite.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shader_rewrite.h"

#include "dxbc.h"

#include <string.h>

/// Copies the container chunk by chunk, with the code's written anew, fixes the sizes and offsets that changed, and
/// seals the checksum again: Windows refuses a shader whose checksum does not match.
size_t wsmod_shader_rewrite(const void* bytecode, const size_t size, WSModShaderRewrite* rewrite, void* context,
                            uint8_t* out, const size_t out_size) {
    if (!wsmod_dxbc_valid(bytecode, size) || out_size < size) {
        return 0;
    }
    const uint8_t* in = bytecode;
    const uint32_t total = wsmod_shader_word(in + 24);
    const uint32_t chunk_count = wsmod_shader_word(in + 28);
    const size_t table_end = WSMOD_DXBC_HEADER_SIZE + 4 * (size_t)chunk_count;

    // the header and chunk table first (offsets fixed below), then each chunk
    memcpy(out, in, table_end);
    size_t at = table_end;
    bool rewritten = false;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const uint32_t offset = wsmod_shader_word(in + WSMOD_DXBC_HEADER_SIZE + 4 * i);
        const uint32_t chunk_size = wsmod_shader_word(in + offset + 4);
        if (offset + 8 + (size_t)chunk_size > total || at + 8 > out_size) {
            return 0;
        }
        const uint32_t new_offset = (uint32_t)at;
        memcpy(out + WSMOD_DXBC_HEADER_SIZE + 4 * i, &new_offset, 4);
        memcpy(out + at, in + offset, 8);
        if (memcmp(in + offset, "SHDR", 4) == 0 && !rewritten) {
            if (chunk_size % 4 != 0 || (at + 8) % 4 != 0) {
                return 0;
            }
            WSModShaderWriter writer = {
                    .tokens = (uint32_t*)(void*)(out + at + 8),
                    .capacity = (out_size - at - 8) / 4
                };
            if (!rewrite(context, in + offset + 8, chunk_size / 4, &writer) || writer.full ||
                writer.count < WSMOD_SHADER_FIRST_INSTRUCTION) {
                return 0;
            }
            writer.tokens[1] = (uint32_t)writer.count;
            const uint32_t new_size = (uint32_t)(writer.count * 4);
            memcpy(out + at + 4, &new_size, 4);
            at += 8 + new_size;
            rewritten = true;
            continue;
        }
        if (at + 8 + chunk_size > out_size) {
            return 0;
        }
        memcpy(out + at + 8, in + offset + 8, chunk_size);
        at += 8 + chunk_size;
    }
    if (!rewritten) {
        return 0;
    }
    const uint32_t new_total = (uint32_t)at;
    memcpy(out + 24, &new_total, 4);
    wsmod_dxbc_seal(out, at);
    return at;
}
