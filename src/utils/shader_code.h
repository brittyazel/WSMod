// shader_code - reading and writing the instructions of compiled shaders
//
// A shader's program, the SHDR or SHEX chunk of its DXBC container (utils/dxbc), is a list of 32-bit tokens: a version,
// the length in tokens, then the instructions. An instruction's first token holds its opcode (bits 0-10), a saturate
// flag (bit 13), and its length in tokens (bits 24-30); customdata has its length in the token after it. The operands
// follow, each a token that says what it is (a temporary register with a write mask or a swizzle, an immediate, a
// texture, a sampler) and an index or the immediate's values.
//
// Only what the project needs is here: stepping over instructions, following a temporary register, and writing the
// forms of operands that terrain_detail adds. Lives in src/utils/, so it depends on nothing else in the project
// and is unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADER_CODE_H
#define WSMOD_SHADER_CODE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// The opcodes used (D3D10_SB_OPCODE_*).
enum {
    WSMOD_SHADER_ADD = 0,
    WSMOD_SHADER_DERIV_RTX = 11,
    WSMOD_SHADER_DERIV_RTY = 12,
    WSMOD_SHADER_DIV = 14,
    WSMOD_SHADER_DP2 = 15,
    WSMOD_SHADER_DP3 = 16,
    WSMOD_SHADER_ENDIF = 21,
    WSMOD_SHADER_IF = 31,
    WSMOD_SHADER_LOG = 47,
    WSMOD_SHADER_LT = 49,
    WSMOD_SHADER_MAD = 50,
    WSMOD_SHADER_MAX = 52,
    WSMOD_SHADER_CUSTOMDATA = 53,
    WSMOD_SHADER_MOV = 54,
    WSMOD_SHADER_MUL = 56,
    WSMOD_SHADER_RESINFO = 61,
    WSMOD_SHADER_RET = 62,
    WSMOD_SHADER_SQRT = 75,
    WSMOD_SHADER_RSQ = 68,
    WSMOD_SHADER_SAMPLE = 69,
    WSMOD_SHADER_SAMPLE_D = 73,
    WSMOD_SHADER_DCL_SAMPLER = 90,
    WSMOD_SHADER_DCL_TEMPS = 104,
};

/// Flags of an instruction's first token: its result is cut to 0-1; and an `if` tests for a value that is not zero.
constexpr uint32_t WSMOD_SHADER_SATURATE = 1u << 13;
constexpr uint32_t WSMOD_SHADER_IF_NONZERO = 1u << 18;

/// The first tokens of a temporary register's operand: with a write mask (bits 4-7), or a swizzle (bits 4-11).
constexpr uint32_t WSMOD_SHADER_TEMP_MASK = 0x00100002;
constexpr uint32_t WSMOD_SHADER_TEMP_SWIZZLE = 0x00100006;

/// Where a program's instructions start, in tokens.
constexpr size_t WSMOD_SHADER_FIRST_INSTRUCTION = 2;

/// An instruction.
typedef struct {
    uint32_t token; ///< Its first token.
    uint32_t opcode;
    size_t length; ///< In tokens, the first included.
} WSModShaderInstruction;

/// Call to read a 32-bit little-endian word, which need not be aligned.
///
/// @param at  Where it starts.
/// @return The word.
[[nodiscard]] static inline uint32_t wsmod_shader_word(const uint8_t* at) {
    uint32_t word;
    memcpy(&word, at, sizeof word);
    return word;
}

/// Call to get the bits of a float, for an immediate operand.
///
/// @param value  The float.
/// @return Its 32 bits.
[[nodiscard]] static inline uint32_t wsmod_shader_float_bits(const float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

/// Call to make a swizzle as an operand token holds it: two bits a component (0 x to 3 w), the one read into x
/// first.
///
/// @param into_x  The component read into x.
/// @param into_y  The one read into y.
/// @param into_z  The one read into z.
/// @param into_w  The one read into w.
/// @return The 8 bits.
[[nodiscard]] static inline uint32_t wsmod_shader_swizzle(const uint32_t into_x, const uint32_t into_y,
                                                          const uint32_t into_z, const uint32_t into_w) {
    return into_x | into_y << 2 | into_z << 4 | into_w << 6;
}

/// Call to look at an instruction.
///
/// @param code   The program, which need not be aligned.
/// @param count  How many tokens it has.
/// @param at     Where the instruction starts, in tokens: less than `count`. The next one is its length further.
/// @param out    Receives it.
/// @return False if its length is 0 or runs past the program's end.
[[nodiscard]] bool wsmod_shader_instruction(const uint8_t* code, size_t count, size_t at, WSModShaderInstruction* out);

/// Call to find out whether components of a temporary register are read before all of them are written again or the
/// shader ends.
///
/// @param code   The program, which need not be aligned.
/// @param count  How many tokens it has.
/// @param at     The instruction to start from, in tokens.
/// @param reg    The register's number.
/// @param mask   The components, a bit each (bit 0 x to bit 3 w).
/// @return True if one is, or may be (flow control, or a form this does not know).
[[nodiscard]] bool wsmod_shader_used_later(const uint8_t* code, size_t count, size_t at, uint32_t reg, uint32_t mask);

/// Where instructions are written.
typedef struct {
    uint32_t* tokens;
    size_t count;
    size_t capacity;
    bool full; ///< A token did not fit.
} WSModShaderWriter;

/// Call to append one token; past the capacity it is dropped, and the writer marked full.
///
/// @param writer  The writer.
/// @param token   The token.
void wsmod_shader_put(WSModShaderWriter* writer, uint32_t token);

/// Call to append tokens unchanged.
///
/// @param writer  The writer.
/// @param tokens  The tokens.
/// @param count   How many.
void wsmod_shader_put_all(WSModShaderWriter* writer, const uint32_t* tokens, size_t count);

/// Call to write an instruction's first token.
///
/// @param writer  The writer.
/// @param opcode  One of the WSMOD_SHADER_ values.
/// @param length  How many tokens the instruction has, this one included.
/// @param flags   WSMOD_SHADER_SATURATE, WSMOD_SHADER_IF_NONZERO, or 0.
void wsmod_shader_op(WSModShaderWriter* writer, uint32_t opcode, uint32_t length, uint32_t flags);

/// Call to write a destination operand: temporary register `reg` with write mask `mask`.
///
/// @param writer  The writer.
/// @param reg     The temporary's number.
/// @param mask    The write mask: bit 0 x to bit 3 w.
void wsmod_shader_dst(WSModShaderWriter* writer, uint32_t reg, uint32_t mask);

/// Call to write a source operand: temporary register `reg` with the swizzle `swz`.
///
/// @param writer  The writer.
/// @param reg     The temporary's number.
/// @param swz     The swizzle, from wsmod_shader_swizzle.
void wsmod_shader_src(WSModShaderWriter* writer, uint32_t reg, uint32_t swz);

/// Call to write a source operand negated: temporary register `reg` with the swizzle `swz`.
///
/// @param writer  The writer.
/// @param reg     The temporary's number.
/// @param swz     The swizzle, from wsmod_shader_swizzle.
void wsmod_shader_src_negated(WSModShaderWriter* writer, uint32_t reg, uint32_t swz);

/// Call to write a one-component immediate operand (32 bits).
///
/// @param writer  The writer.
/// @param bits    The value's bits (a float's from wsmod_shader_float_bits).
void wsmod_shader_imm1(WSModShaderWriter* writer, uint32_t bits);

/// Call to write a four-component immediate operand of floats.
///
/// @param writer  The writer.
/// @param x       The first component.
/// @param y       The second.
/// @param z       The third.
/// @param w       The fourth.
void wsmod_shader_imm4(WSModShaderWriter* writer, float x, float y, float z, float w);

/// Call to write a source operand selecting one component of temporary register `reg`.
///
/// @param writer     The writer.
/// @param reg        The temporary's number.
/// @param component  The component, 0 (x) to 3 (w).
void wsmod_shader_src_scalar(WSModShaderWriter* writer, uint32_t reg, uint32_t component);

#endif
