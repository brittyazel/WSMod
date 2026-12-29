// shader_code.c - see shader_code.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shader_code.h"

// first tokens of operands: one component of a temporary register (bits 4-5), as fxc writes an `if`'s condition; one
// 32-bit immediate, and four
static constexpr uint32_t TEMP_SCALAR = 0x0010000a;
static constexpr uint32_t IMMEDIATE_1 = 0x00004001;
static constexpr uint32_t IMMEDIATE_4 = 0x00004002;
static constexpr uint32_t NEGATE = 0x80000000; ///< The operand has an extended token...
static constexpr uint32_t NEGATE_TOKEN = 0x00000041; ///< ...that negates it.

/// Its length is in its first token, or for customdata in the next.
bool wsmod_shader_instruction(const uint8_t* code, const size_t count, const size_t at, WSModShaderInstruction* out) {
    out->token = wsmod_shader_word(code + 4 * at);
    out->opcode = out->token & 0x7ff;
    out->length = out->token >> 24 & 0x7f;
    if (out->opcode == WSMOD_SHADER_CUSTOMDATA) {
        out->length = count - at > 1 ? wsmod_shader_word(code + 4 * (at + 1)) : 0;
    }
    return out->length > 0 && out->length <= count - at;
}

/// What one operand does to a temporary register's components, a bit each (bit 0 x to bit 3 w).
typedef struct {
    bool temp; // it is the register asked about
    bool written; // as a destination; else as a source
    uint32_t components;
    size_t length; // in tokens
} Use;

/// Reads one operand.
///
/// @param code   Its first token, which need not be aligned.
/// @param count  How many tokens there are from there to the instruction's end.
/// @param reg    The temporary register asked about.
/// @param use    Receives what it does.
/// @return false if it is a form this does not know, or runs past the end.
static bool read_operand(const uint8_t* code, const size_t count, const uint32_t reg, Use* use) {
    const uint32_t token = wsmod_shader_word(code);
    const uint32_t components = token & 3; // how many: 0, 1, or 2 for four
    const uint32_t mode = token >> 2 & 3; // of four: 0 a mask, 1 a swizzle, 2 one of them
    const uint32_t type = token >> 12 & 0xff; // 0: a temporary, 4: an immediate
    const uint32_t indices = token >> 20 & 3;
    size_t length = 1;
    for (uint32_t extended = token; extended >> 31; length++) {
        if (length >= count) {
            return false;
        }
        extended = wsmod_shader_word(code + 4 * length);
    }
    const size_t index_at = length;
    if (type == 4) {
        length += components == 2 ? 4 : components;
    }
    else {
        for (uint32_t i = 0; i < indices; i++) {
            if (i > 1 || (token >> (22 + 3 * i) & 7) != 0) {
                return false; // not a plain number
            }
            length++;
        }
    }
    if (length > count) {
        return false;
    }
    use->length = length;
    use->temp = type == 0 && indices == 1 && components == 2 && wsmod_shader_word(code + 4 * index_at) == reg;
    use->written = mode == 0;
    use->components = 0;
    if (mode == 0) {
        use->components = token >> 4 & 0xf;
    }
    else if (mode == 1) {
        for (uint32_t i = 0; i < 4; i++) {
            use->components |= 1u << (token >> (4 + 2 * i) & 3); // the ones the instruction ignores repeat others
        }
    }
    else {
        use->components = 1u << (token >> 4 & 3);
    }
    return true;
}

/// Goes through the instructions, and takes off the mask what each writes.
bool wsmod_shader_used_later(const uint8_t* code, const size_t count, size_t at, const uint32_t reg, uint32_t mask) {
    while (at < count && mask) {
        WSModShaderInstruction next;
        const bool whole = wsmod_shader_instruction(code, count, at, &next);
        if (next.opcode == WSMOD_SHADER_RET) {
            return false;
        }
        if (!whole || next.opcode == WSMOD_SHADER_IF || next.opcode == WSMOD_SHADER_CUSTOMDATA || next.token >> 31) {
            return true;
        }
        uint32_t written = 0;
        for (size_t i = 1; i < next.length;) {
            Use use;
            if (!read_operand(code + 4 * (at + i), next.length - i, reg, &use)) {
                return true;
            }
            if (use.temp && !use.written && (use.components & mask)) {
                return true;
            }
            written |= use.temp && use.written ? use.components : 0;
            i += use.length;
        }
        mask &= ~written;
        at += next.length;
    }
    return false;
}

/// Past the capacity nothing is written.
void wsmod_shader_put(WSModShaderWriter* writer, const uint32_t token) {
    if (writer->count >= writer->capacity) {
        writer->full = true;
        return;
    }
    writer->tokens[writer->count] = token;
    writer->count++;
}

/// One after the other.
void wsmod_shader_put_all(WSModShaderWriter* writer, const uint32_t* tokens, const size_t count) {
    for (size_t i = 0; i < count; i++) {
        wsmod_shader_put(writer, tokens[i]);
    }
}

/// The length goes into bits 24-30.
void wsmod_shader_op(WSModShaderWriter* writer, const uint32_t opcode, const uint32_t length, const uint32_t flags) {
    wsmod_shader_put(writer, opcode | flags | length << 24);
}

/// Two tokens.
void wsmod_shader_dst(WSModShaderWriter* writer, const uint32_t reg, const uint32_t mask) {
    wsmod_shader_put(writer, WSMOD_SHADER_TEMP_MASK | mask << 4);
    wsmod_shader_put(writer, reg);
}

/// Two tokens.
void wsmod_shader_src(WSModShaderWriter* writer, const uint32_t reg, const uint32_t swz) {
    wsmod_shader_put(writer, WSMOD_SHADER_TEMP_SWIZZLE | swz << 4);
    wsmod_shader_put(writer, reg);
}

/// Three tokens: the second negates it.
void wsmod_shader_src_negated(WSModShaderWriter* writer, const uint32_t reg, const uint32_t swz) {
    wsmod_shader_put(writer, WSMOD_SHADER_TEMP_SWIZZLE | swz << 4 | NEGATE);
    wsmod_shader_put(writer, NEGATE_TOKEN);
    wsmod_shader_put(writer, reg);
}

/// Two tokens.
void wsmod_shader_imm1(WSModShaderWriter* writer, const uint32_t bits) {
    wsmod_shader_put(writer, IMMEDIATE_1);
    wsmod_shader_put(writer, bits);
}

/// Five tokens.
void wsmod_shader_imm4(WSModShaderWriter* writer, const float x, const float y, const float z, const float w) {
    wsmod_shader_put(writer, IMMEDIATE_4);
    wsmod_shader_put(writer, wsmod_shader_float_bits(x));
    wsmod_shader_put(writer, wsmod_shader_float_bits(y));
    wsmod_shader_put(writer, wsmod_shader_float_bits(z));
    wsmod_shader_put(writer, wsmod_shader_float_bits(w));
}

/// Two tokens.
void wsmod_shader_src_scalar(WSModShaderWriter* writer, const uint32_t reg, const uint32_t component) {
    wsmod_shader_put(writer, TEMP_SCALAR | component << 4);
    wsmod_shader_put(writer, reg);
}
