// shader_rewrite - a compiled shader with other code in it
//
// A container's chunks lie one after the other, with a table of where each starts, and it has a checksum over all of it
// (utils/dxbc): code that got longer moves what is behind it. This does that part for whoever changes the code itself.
// Lives in src/utils/, so it depends on nothing else in the project but its neighbors, and is unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADER_REWRITE_H
#define WSMOD_SHADER_REWRITE_H

#include "shader_code.h"

#include <stddef.h>
#include <stdint.h>

/// Writes a shader's code anew.
///
/// @param context  What came with the function.
/// @param code     The code as it is, from its version token on; it need not be aligned.
/// @param count    How many tokens it has.
/// @param writer   Receives the new code, all of it; the length in its second token is filled in afterward.
/// @return False to leave the shader as it is.
typedef bool WSModShaderRewrite(void* context, const uint8_t* code, size_t count, WSModShaderWriter* writer);

/// Call to make a shader like another with its code (the SHDR chunk) written anew.
///
/// @param bytecode  The shader's container.
/// @param size      Its size in bytes.
/// @param rewrite   What writes the code.
/// @param context   Handed to it.
/// @param out       Receives the new container, checksum included.
/// @param out_size  How many bytes that has room for.
/// @return How large it is; 0 if the container is broken, has no such chunk, does not fit, or is to stay as it is.
[[nodiscard]] size_t wsmod_shader_rewrite(const void* bytecode, size_t size, WSModShaderRewrite* rewrite, void* context,
                                          uint8_t* out, size_t out_size);

#endif
