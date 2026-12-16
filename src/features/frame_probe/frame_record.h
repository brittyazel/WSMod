// frame_record - one draw of a captured frame, and how it is written to the log
//
// frame_probe fills a WSModFrameDraw from the pipeline state at each draw. Consecutive draws that only differ in
// their vertex counts are one pass of the frame (the game drawing many meshes into the same targets with the same
// shaders), so they are merged into one line: wsmod_frame_draw_same_pass tells when, and the line says how many draws
// it stands for. Objects are named by the numbers object_ids gave them, so the line can be matched with the lines
// that logged each texture and shader when it was made.
//
// No Windows or D3D headers: host-tested. DXGI formats are plain numbers here.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FRAME_PROBE_FRAME_RECORD_H
#define WSMOD_FRAME_PROBE_FRAME_RECORD_H

#include <stddef.h>
#include <stdint.h>

/// Render target and shader resource slots looked at (D3D11 has 8 render targets; the game's passes use few inputs).
constexpr size_t WSMOD_FRAME_SLOTS = 8;

/// A texture id meaning "something is bound, but not a texture the probe numbered" (an ordinary material texture).
constexpr uint32_t WSMOD_FRAME_UNTRACKED = UINT32_MAX;

/// The state of one draw. Ids are object_ids numbers; 0 means nothing bound.
typedef struct {
    const char* call;                  // "Draw", "DrawIndexed", "DrawInstanced" or "DrawIndexedInstanced"
    uint32_t count;                    // vertices or indices
    uint32_t instances;                // 1 for the non-instanced calls
    uint32_t vs;                       // vertex shader
    uint32_t ps;                       // pixel shader
    uint32_t rt[WSMOD_FRAME_SLOTS];    // render targets' textures
    uint32_t ds;                       // depth-stencil texture
    uint32_t srv[WSMOD_FRAME_SLOTS];   // pixel shader resources' textures, t0 up
    uint32_t viewport_width;
    uint32_t viewport_height;
    bool blend;                        // blending on for render target 0
    bool depth_test;
    bool depth_write;
} WSModFrameDraw;

/// Call to learn whether two draws belong on one line: everything but the call's counts is the same.
///
/// @param a  A draw.
/// @param b  The draw after it.
/// @return True if they are the same pass.
[[nodiscard]] bool wsmod_frame_draw_same_pass(const WSModFrameDraw* a, const WSModFrameDraw* b);

/// Call to write a pass as one line, without the "frame_probe: " prefix, e.g.
///   "draw x12 DrawIndexed 4320 | vs 3 ps 45 | rt 7 ds 2 | t 7 x - 12 | vp 3440x1440 | depth test+write"
/// The counts are the totals of the merged draws. Render target and resource lists stop at the last slot in use;
/// "x" is a texture the probe did not number, "-" an empty slot.
///
/// @param draw         The first draw of the pass (its call and objects).
/// @param draws        How many draws the line stands for.
/// @param total_count  Their vertices or indices, added up.
/// @param out          Receives the line.
/// @param size         Size of `out`.
void wsmod_frame_draw_format(const WSModFrameDraw* draw, uint32_t draws, uint64_t total_count, char* out, size_t size);

/// Call to name a DXGI format for the log.
///
/// @param format  A DXGI_FORMAT value.
/// @return Its name without the DXGI_FORMAT_ prefix, or NULL for one this table does not know (log the number).
[[nodiscard]] const char* wsmod_dxgi_format_name(unsigned format);

#endif
