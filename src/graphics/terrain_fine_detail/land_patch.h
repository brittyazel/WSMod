// land_patch - adds close-range detail to the game's terrain shader, by rewriting its bytecode
//
// The terrain's pixel shader, LandPS (1537 variants in Shaders/LandPS.ps_4_0.sho), blends up to four layers. Layer n
// reads its colour from t[n] and its normal map from t[n+4] (y and w hold the normal; x is a height the shader blends
// the layers by), at world position x the layer's scale, so one 1024x1024 texture covers 1 to 128 m of ground and up
// close a texel spans several pixels. Every variant has no flow control and reads textures only with `sample`.
//
// For each read of t0-t7 this inserts, before the read, from its coordinates: how many texels one pixel spans (the
// coordinates' screen derivatives times the texture's size), a fade from it, and the coordinates of a second read of
// the same texture at about `scale` times the frequency, turned so its grid does not line up with the first (by an
// integer matrix, so the detail still meets at the terrain chunks' edges, as the layer's texture does). After the
// read, only where the fade is above 0 (a branch: distant ground, most of the screen, reads nothing more), it reads
// the texture there and again blurred by log2(scale) mips, and adds the difference, times the fade and `strength`,
// to the colour's rgb (layers 0-3) or the normal's y and w (layers 4-7, if `normals`; turned back by the angle the
// coordinates are turned by, so its bumps lean the way its colours show them). A normal map read for its height
// alone, as the variants that move the ground's coordinates by it do first, is left as it is. That difference is the
// detail finer than one of the layer's own texels, with the large shapes and the average colour taken out. The two
// reads are made with explicit gradients of the same length in both directions, so the hardware filters them
// trilinearly instead of with the sampler's 16x anisotropy (one lookup instead of up to sixteen); the game's own
// read is untouched. The fade is 0 where a texel spans 1 / `reach` pixels or fewer and reaches 1 where it spans
// `scale` / `reach` pixels. A layer's colour and normal reads share their coordinates, so the second of such a pair
// reuses the first's setup. The reads' own coordinates and the height are left alone, so where each layer shows does
// not change.
//
// Pure: no Windows or D3D headers, tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LAND_PATCH_H
#define WSMOD_LAND_PATCH_H

#include <stddef.h>
#include <stdint.h>

/// How the detail is added.
typedef struct {
    float scale; ///< How many times finer the detail read is than the layer, 2 or more.
    float strength; ///< How much of the detail is added: 1 adds it as it is.
    float reach; ///< Where the fade starts: where a texel spans 1 / reach pixels. 1 or more.
    bool normals; ///< Add detail to the normal maps too, not only the colours.
    bool show; ///< For debugging: tint the colours green where the shader is patched, and red by the detail added.
} WSModLandDetail;

/// Call to tell the terrain shader from the game's others, by its signatures: inputs that start SV_Position,
/// TEXCOORD0.xyz, TEXCOORD1.xy, TEXCOORD2.xyzw in registers 0-3, and four outputs. No other shader in the game's
/// Shaders folder has them.
///
/// @param bytecode  DXBC bytecode. May be nullptr.
/// @param size      Its size in bytes.
/// @return False for anything else, or anything that is not well-formed DXBC.
[[nodiscard]] bool wsmod_land_patch_is_land(const void* bytecode, size_t size);

/// Call to know how big a buffer wsmod_land_patch may need.
///
/// @param size  The size of the bytecode to patch.
/// @return An upper bound on the patched size.
[[nodiscard]] size_t wsmod_land_patch_max_size(size_t size);

/// Call to make the terrain shader with detail.
///
/// @param bytecode  A shader wsmod_land_patch_is_land accepted.
/// @param size      Its size in bytes.
/// @param detail    How the detail is added.
/// @param out       Receives the patched shader, checksum included.
/// @param out_size  Size of `out`: wsmod_land_patch_max_size(size) is always enough.
/// @param reads     Receives how many layer reads got detail. May be nullptr.
/// @return The patched shader's size, or 0 if there was nothing to patch (a variant with no layers), the code is not
///         as expected (an instruction it cannot step over, a read that is not the plain form every variant uses) or
///         `out` is too small. Nothing should be changed then.
[[nodiscard]] size_t wsmod_land_patch(const void* bytecode, size_t size, const WSModLandDetail* detail, uint8_t* out,
                                      size_t out_size, uint32_t* reads);

#endif
