// test_shader_code.c - host unit tests of `shader_code`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/shader_code.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static constexpr uint32_t XYZW = 0xe4;
static constexpr uint32_t XXXX = 0;
static constexpr uint32_t YYYY = 0x55;

/// Asks whether components of register 5 are used, of a program in a block of just its size.
///
/// @param writer  The program, from its first instruction on.
/// @param mask    The components.
/// @return What wsmod_shader_used_later says.
static bool used(const WSModShaderWriter* writer, const uint32_t mask) {
    uint8_t* code = malloc(writer->count * 4);
    memcpy(code, writer->tokens, writer->count * 4);
    const bool result = wsmod_shader_used_later(code, writer->count, 0, 5, mask);
    free(code);
    return result;
}

/// Instructions are stepped over by their length, customdata by the token after its first; what is cut short is none.
static void test_instruction() {
    const uint32_t code[] = {
            0x07000000, 1, 2, 3, 4, 5, 6, WSMOD_SHADER_CUSTOMDATA, 3, 9, 0x0100003e, 0x05000036, 7, 0,
        };
    const uint8_t* bytes = (const uint8_t*)code;
    WSModShaderInstruction next;
    CHECK(wsmod_shader_instruction(bytes, 14, 0, &next) && next.opcode == WSMOD_SHADER_ADD && next.length == 7);
    CHECK(wsmod_shader_instruction(bytes, 14, 7, &next) && next.opcode == WSMOD_SHADER_CUSTOMDATA && next.length == 3);
    CHECK(wsmod_shader_instruction(bytes, 14, 10, &next) && next.opcode == WSMOD_SHADER_RET && next.length == 1);
    CHECK(!wsmod_shader_instruction(bytes, 14, 11, &next)); // 5 long, and 3 are there
    CHECK(!wsmod_shader_instruction(bytes, 14, 13, &next)); // 0 long
    CHECK(!wsmod_shader_instruction(bytes, 8, 7, &next)); // customdata without its length
}

/// Whether a register's components are read before they are written again.
static void test_used_later() {
    uint32_t tokens[64];
    WSModShaderWriter writer = {.tokens = tokens, .capacity = 64};
    wsmod_shader_op(&writer, WSMOD_SHADER_MOV, 5, 0); // mov r1.x, r5.y
    wsmod_shader_dst(&writer, 1, 0x1);
    wsmod_shader_src(&writer, 5, YYYY);
    wsmod_shader_op(&writer, WSMOD_SHADER_MOV, 5, 0); // mov r5.xy, r2.x
    wsmod_shader_dst(&writer, 5, 0x3);
    wsmod_shader_src(&writer, 2, XXXX);
    wsmod_shader_op(&writer, WSMOD_SHADER_MUL, 11, WSMOD_SHADER_SATURATE); // mul_sat r3, -r5, l(1, 2, 3, 4)
    wsmod_shader_dst(&writer, 3, 0xf);
    wsmod_shader_src_negated(&writer, 5, XYZW);
    wsmod_shader_imm4(&writer, 1, 2, 3, 4);
    wsmod_shader_op(&writer, WSMOD_SHADER_RET, 1, 0);
    CHECK(!writer.full && writer.count == 5 + 5 + 11 + 1);
    CHECK(!used(&writer, 0x1)); // written again before it is read
    CHECK(used(&writer, 0x2)); // read first
    CHECK(used(&writer, 0x4) && used(&writer, 0x9)); // read by the last
    CHECK(!used(&writer, 0));

    writer.count = 0;
    wsmod_shader_op(&writer, WSMOD_SHADER_MOV, 5, 0); // mov r1.x, l(5): a number that is no register
    wsmod_shader_dst(&writer, 1, 0x1);
    wsmod_shader_imm1(&writer, 5);
    CHECK(!used(&writer, 0xf)); // the program ends
    wsmod_shader_op(&writer, WSMOD_SHADER_IF, 3, WSMOD_SHADER_IF_NONZERO);
    wsmod_shader_src_scalar(&writer, 1, 0);
    CHECK(used(&writer, 0xf)); // flow control: it may be
}

/// A full writer drops what does not fit, and says so.
static void test_writer() {
    uint32_t tokens[3] = {7, 7, 7};
    WSModShaderWriter writer = {.tokens = tokens, .capacity = 2};
    const uint32_t two[] = {1, 2};
    wsmod_shader_put_all(&writer, two, 2);
    CHECK(!writer.full && writer.count == 2);
    wsmod_shader_put(&writer, 3);
    CHECK(writer.full && writer.count == 2 && tokens[1] == 2 && tokens[2] == 7);
    CHECK(wsmod_shader_float_bits(1.0f) == 0x3f800000 && wsmod_shader_swizzle(0, 1, 2, 3) == XYZW);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_instruction();
    test_used_later();
    test_writer();
    return check_report();
}
