// depth_readback - the scene's depth buffer, shrunk on the GPU to a grid of cells and read back by the CPU a few
// frames later, without waiting for the GPU
//
// Each capture copies the game's depth buffer into a texture of ours (the game's is still bound as its depth target,
// so the shader could not read it), runs reduce_cs (occlusion_cull.hlsl) on the copy into a grid of at most
// WSMOD_OCCLUSION_MAX_WIDTH by _HEIGHT cells, and copies the grid into the next of a few staging textures with a fence
// after it. Collecting maps each staging texture whose fence was reached, oldest first, and keeps the newest. Every
// call is on the thread that renders, with the game's immediate context; the compute stage's bindings are put back
// after the pass.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DEPTH_READBACK_H
#define WSMOD_DEPTH_READBACK_H

#include "occlusion_map.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// What a capture is tagged with: the camera that drew the depth, and when.
typedef struct {
    WSModOcclusionMatrix view_projection;
    WSModOcclusionDepthScale scale;
    uint64_t frame; ///< The caller's frame count.
    const void* scene; ///< The scene it was rendered for.
    uint64_t ms; ///< When it was captured (GetTickCount64).
} WSModDepthReadbackTag;

/// Why wsmod_depth_readback_capture did not capture.
typedef enum {
    WSMOD_DEPTH_READBACK_CAPTURED,
    WSMOD_DEPTH_READBACK_BUSY, ///< Every staging texture is still on its way: the GPU is several frames behind.
    WSMOD_DEPTH_READBACK_UNSUPPORTED, ///< The depth buffer cannot be read by a shader (its format, samples or slices).
    WSMOD_DEPTH_READBACK_FAILED, ///< Making one of our objects failed (logged once).
} WSModDepthReadbackOutcome;

/// Call once the game has made its device, on the thread that renders: makes the shader.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
/// @param timing     Time the copy and the shrinking on the GPU, for wsmod_depth_readback_describe (debug_log_counts).
/// @return False if the shader cannot be made (logged): nothing is captured then.
[[nodiscard]] bool wsmod_depth_readback_init(ID3D11Device* device, ID3D11DeviceContext* immediate, bool timing);

/// Call on the thread that renders, once the game has finished drawing into its depth buffer for the frame: shrinks
/// it into the next staging texture, tagged with `tag`. Objects are (re)made to the depth buffer's size and format.
///
/// @param depth  The game's depth buffer.
/// @param tag    The camera that drew it, and the frame.
/// @return What happened.
WSModDepthReadbackOutcome wsmod_depth_readback_capture(ID3D11Texture2D* depth, const WSModDepthReadbackTag* tag);

/// Call on the thread that renders: takes every grid the GPU has finished since the last call, keeping the newest.
///
/// @param grid  Receives the newest grid taken so far (now or before): its cells (valid until the next call), size,
///              and camera.
/// @param tag   Receives its tag.
/// @return False if no grid has ever arrived.
[[nodiscard]] bool wsmod_depth_readback_latest(WSModOcclusionGrid* grid, WSModDepthReadbackTag* tag);

/// Call for the log: the depth buffer captured last, as "3440x1440 format 44, cells of 11 px: 313x131", and with
/// timing the GPU's time for a capture since the last call (whose sums it starts again).
///
/// @param out   Receives the text.
/// @param size  Its size, in bytes.
void wsmod_depth_readback_describe(char* out, size_t size);

#endif
