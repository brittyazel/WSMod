// water_patch - has the game's water face up where it has no waves
//
// The shaders that draw the surface of the sea and of lakes and rivers, OceanPS and LandWaterPS, add up the slopes of
// up to four kinds of wave, each as strong as the place has it. The versions that also draw waves along the shore (4 of
// the 8 of each, build 16042) then bring the sum to a length of 1, by one over the root of its square. Where a place
// has no waves the sum is 0, so that is 0 times infinity: not a number, which is seen as black, and as it spreads
// through the blur of bright light not only there. With the square kept a little above 0 the sum stays 0, and the
// shader itself then takes the water as flat: it adds what the waves tilt to the way that faces up. Two more directions
// in those shaders are brought to a length of 1 in the same way. They are never 0, and are given the same: so it does
// not matter which of the three is the one.
//
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FLAT_WATER_WATER_PATCH_H
#define WSMOD_FLAT_WATER_WATER_PATCH_H

#include <stddef.h>
#include <stdint.h>

/// How many bytes the patched shader is larger than the game's, at most.
#define WSMOD_WATER_PATCH_BYTES (3 * 28)

/// Call to tell the shaders that have the mistake.
///
/// @param bytecode  DXBC bytecode. May be nullptr.
/// @param size      Its size in bytes.
/// @return True for the eight of them.
[[nodiscard]] bool wsmod_water_patch_needed(const void* bytecode, size_t size);

/// Call to make such a shader without it.
///
/// @param bytecode  The shader.
/// @param size      Its size in bytes.
/// @param out       Receives the patched one, checksum included.
/// @param out_size  How many bytes that has room for: size + WSMOD_WATER_PATCH_BYTES is enough.
/// @return How large it is; 0 if it is broken, or there is nothing in it to patch.
[[nodiscard]] size_t wsmod_water_patch(const void* bytecode, size_t size, uint8_t* out, size_t out_size);

#endif
