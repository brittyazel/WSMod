// shader_run - runs a compiled shader of ours on the processor, for tests
//
// What tools/build_shaders.py makes is run as it is, one pixel or corner at a time, by the instructions Direct3D's compiler
// writes (shader model 4 and 5). So a shader is tested where there is no graphics card, as on GitHub. What a card does to get
// there is not: pictures are functions of the test, values are not rounded as they are stored, and a place between pixels
// comes as the test gives it. It knows the instructions our shaders use, without those that compare pixels side by side; any
// other ends the run.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEST_SHADER_RUN_H
#define WSMOD_TEST_SHADER_RUN_H

#include <stddef.h>
#include <stdint.h>

/// How many of each there can be.
#define SHADER_RUN_BUFFERS 14
#define SHADER_RUN_TEXTURES 32
#define SHADER_RUN_VALUES 16

/// What a picture has at a place.
///
/// @param at     Where: of a pixel the whole numbers of it, else from 0 to 1, or a way into a cube.
/// @param pixel  It is a pixel.
/// @param out    Receives red, green, blue, and alpha.
typedef void ShaderRunTexture(const float at[3], bool pixel, float out[4]);

/// What a shader is run with.
typedef struct {
    const float* buffers[SHADER_RUN_BUFFERS]; ///< Constants, by slot.
    size_t buffer_rows[SHADER_RUN_BUFFERS]; ///< How many rows of four they have; what is read past them is 0.
    ShaderRunTexture* textures[SHADER_RUN_TEXTURES]; ///< By slot; nullptr: nothing is bound, and it is 0.
    float sizes[SHADER_RUN_TEXTURES][2]; ///< Their width and height in pixels.
    float in[SHADER_RUN_VALUES][4]; ///< What comes from the shader before, by register: see shader_run_input.
} ShaderRunSetup;

/// What came out.
typedef struct {
    float out[SHADER_RUN_VALUES][4]; ///< By register.
    bool discarded; ///< The pixel is left out.
} ShaderRunResult;

/// Call to find where an input goes.
///
/// @param bytecode  The shader.
/// @param size      Its size in bytes.
/// @param name      The input's name, as TEXCOORD.
/// @param number    And its number.
/// @param first     Receives which of the register's four numbers is its first. Can be nullptr.
/// @return The register; -1 if the shader does not have it.
[[nodiscard]] int shader_run_input(const void* bytecode, size_t size, const char* name, uint32_t number, int* first);

/// Call to run a shader.
///
/// @param bytecode  The shader.
/// @param size      Its size in bytes.
/// @param setup     With what.
/// @param result    Receives what came out.
/// @return False if it has something this does not know (printed).
[[nodiscard]] bool shader_run(const void* bytecode, size_t size, const ShaderRunSetup* setup, ShaderRunResult* result);

#endif
