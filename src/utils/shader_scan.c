// shader_scan - what a compiled shader declares, read from its DXBC bytecode (see shader_scan.h)
//
// The container's chunks are found with utils/dxbc, and the program's instructions gone through with utils/shader_code.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shader_scan.h"

#include "dxbc.h"
#include "shader_code.h"

#include <stdint.h>

static constexpr uint32_t SAMPLER_MODE_COMPARISON = 1;

/// Whether the program declares a comparison sampler: walks its declarations, token by token, up to its length.
///
/// @param code  The SHDR or SHEX chunk's data.
/// @param size  Its size in bytes.
/// @return True if a dcl_sampler with mode_comparison comes before the program's end; false for none or a malformed
///         program.
static bool program_compares(const uint8_t* code, const size_t size) {
    const size_t tokens = size / 4;
    if (tokens < WSMOD_SHADER_FIRST_INSTRUCTION) {
        return false;
    }
    const size_t length = wsmod_shader_word(code + 4); // the program's own, in tokens
    const size_t end = length < tokens ? length : tokens;
    WSModShaderInstruction next;
    for (size_t at = WSMOD_SHADER_FIRST_INSTRUCTION; at < end; at += next.length) {
        if (!wsmod_shader_instruction(code, end, at, &next)) {
            return false;
        }
        if (next.opcode == WSMOD_SHADER_DCL_SAMPLER && (next.token >> 11 & 0xf) == SAMPLER_MODE_COMPARISON) {
            return true;
        }
    }
    return false;
}

/// The program chunk (SHDR or SHEX) declares a comparison sampler.
bool wsmod_shader_scan_compares(const void* bytecode, const size_t size) {
    WSModDxbcChunk program;
    return wsmod_dxbc_valid(bytecode, size) &&
        (wsmod_dxbc_find(bytecode, size, "SHDR", &program) || wsmod_dxbc_find(bytecode, size, "SHEX", &program)) &&
        program_compares(program.data, program.size);
}
