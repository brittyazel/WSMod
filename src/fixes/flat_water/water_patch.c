// water_patch.c - see water_patch.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "water_patch.h"

#include "../../utils/dxbc.h"
#include "../../utils/shader_code.h"
#include "../../utils/shader_rewrite.h"

/// The shaders that have it, by their checksums.
static constexpr uint8_t SHADERS[][WSMOD_DXBC_CHECKSUM_SIZE] = {
        {
            // OceanPS, version 1
            0x16, 0x6d, 0x6f, 0x6d, 0x4d, 0x4f, 0xfc, 0xb9,
            0x5b, 0xd9, 0x63, 0xd1, 0x34, 0x57, 0xa2, 0xda,
        },
        {
            // OceanPS, version 3
            0xbb, 0xf1, 0xe6, 0xdf, 0xb4, 0xc7, 0xe2, 0x87,
            0x2e, 0x55, 0x5d, 0x8c, 0x81, 0x88, 0xee, 0x77,
        },
        {
            // OceanPS, version 5
            0x89, 0x29, 0x62, 0xd4, 0x74, 0x69, 0x60, 0xcf,
            0x8e, 0xad, 0x36, 0xd9, 0x84, 0x0d, 0x62, 0xc6,
        },
        {
            // OceanPS, version 7
            0x99, 0x1b, 0x2d, 0x4e, 0x77, 0xac, 0x51, 0xfe,
            0x13, 0x9c, 0xae, 0xc1, 0x06, 0x1a, 0x17, 0x51,
        },
        {
            // LandWaterPS, version 1
            0x06, 0x69, 0x27, 0x7d, 0xde, 0xa1, 0x6f, 0xf5,
            0x9f, 0xf1, 0x64, 0x65, 0xb8, 0x7c, 0xb7, 0x23,
        },
        {
            // LandWaterPS, version 3
            0x0e, 0x11, 0x73, 0x51, 0xad, 0x90, 0xb0, 0x23,
            0x19, 0x27, 0xf8, 0xab, 0x0a, 0x02, 0xd6, 0x22,
        },
        {
            // LandWaterPS, version 5
            0x17, 0x2e, 0x45, 0x7d, 0x9e, 0xd6, 0x06, 0x85,
            0x25, 0x22, 0xe6, 0x61, 0x37, 0x3d, 0x8a, 0x49,
        },
        {
            // LandWaterPS, version 7
            0xa9, 0xae, 0x7f, 0x33, 0xed, 0xdb, 0xbc, 0xad,
            0xf6, 0x4d, 0x0f, 0x52, 0xb2, 0x3a, 0x41, 0xbf,
        },
    };

/// Far less than the square of any slope that can be seen.
static constexpr float LEAST_SQUARE = 1e-12f;

static constexpr size_t DP3_TOKENS = 7;
static constexpr size_t RSQ_TOKENS = 5;
static constexpr uint32_t MAX_TOKENS = 7;

/// Whether an instruction and the next are the square of a direction's length and one over its root.
///
/// @param tokens  Their tokens: a dot product into a component of a register, and one over a root into one.
/// @return True if so.
static bool is_the_place(const uint32_t tokens[DP3_TOKENS + RSQ_TOKENS]) {
    const uint32_t* rsq = tokens + DP3_TOKENS;
    const bool with_itself = tokens[3] == tokens[5] && tokens[4] == tokens[6];
    // the root is of that, and takes its place
    const bool same = rsq[1] == tokens[1] && rsq[2] == tokens[2] && rsq[4] == tokens[2];
    return with_itself && same;
}

/// Copies the code, with such squares kept above 0 (see WSModShaderRewrite).
///
/// @param context  A size_t: receives how many places there were.
/// @param code     The code.
/// @param count    Its length in tokens.
/// @param writer   Receives the new one.
/// @return False if it is broken, or there is no place.
static bool keep_above_zero(void* context, const uint8_t* code, const size_t count, WSModShaderWriter* writer) {
    size_t* places = context;
    if (count < WSMOD_SHADER_FIRST_INSTRUCTION) {
        return false;
    }
    for (size_t i = 0; i < WSMOD_SHADER_FIRST_INSTRUCTION; i++) {
        wsmod_shader_put(writer, wsmod_shader_word(code + 4 * i));
    }
    size_t at = WSMOD_SHADER_FIRST_INSTRUCTION;
    while (at < count) {
        WSModShaderInstruction next;
        if (!wsmod_shader_instruction(code, count, at, &next)) {
            return false;
        }
        for (size_t i = 0; i < next.length; i++) {
            wsmod_shader_put(writer, wsmod_shader_word(code + 4 * (at + i)));
        }
        WSModShaderInstruction after;
        const size_t end = at + next.length;
        const bool is_product = next.opcode == WSMOD_SHADER_DP3 && next.length == DP3_TOKENS;
        const bool has_after = is_product && end < count && wsmod_shader_instruction(code, count, end, &after);
        if (has_after && after.opcode == WSMOD_SHADER_RSQ && after.length == RSQ_TOKENS) {
            uint32_t tokens[DP3_TOKENS + RSQ_TOKENS];
            for (size_t i = 0; i < DP3_TOKENS + RSQ_TOKENS; i++) {
                tokens[i] = wsmod_shader_word(code + 4 * (at + i));
            }
            if (is_the_place(tokens)) {
                wsmod_shader_op(writer, WSMOD_SHADER_MAX, MAX_TOKENS, 0);
                wsmod_shader_put_all(writer, &tokens[1], 2); // into the square itself...
                wsmod_shader_put_all(writer, &tokens[DP3_TOKENS + 3], 2); // ...the larger of it...
                wsmod_shader_imm1(writer, wsmod_shader_float_bits(LEAST_SQUARE)); // ...and this
                (*places)++;
            }
        }
        at = end;
    }
    return *places > 0;
}

/// By the checksum.
bool wsmod_water_patch_needed(const void* bytecode, const size_t size) {
    return wsmod_dxbc_which(bytecode, size, SHADERS, sizeof SHADERS / sizeof SHADERS[0]) >= 0;
}

/// One instruction more for each.
size_t wsmod_water_patch(const void* bytecode, const size_t size, uint8_t* out, const size_t out_size) {
    size_t places = 0;
    return wsmod_shader_rewrite(bytecode, size, keep_above_zero, &places, out, out_size);
}
