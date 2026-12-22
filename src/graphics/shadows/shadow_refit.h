// shadow_refit - the shadow map fitted to the ground the shadows reach, and the lighting's lookup changed to match
//
// The game spreads its map over about 218 m of ground while its shadows fade out by 45 m, so most texels are never
// read. While the game renders the map, its viewport is made `scale` times larger and placed so that the ground within
// reach of the camera fills the texture (shadow_map_pass, with the zoom from here); at each lighting draw that reads
// the map, a compute pass (refit_cs, shadows.hlsl) copies the lighting's cb1 with its two map rows changed to match,
// and that draw gets the copy. The game's shaders, draws and constants are otherwise its own.
//
// Where the camera is in the map, and how many uv a metre is, come from the lighting's cb1 rows 11, 12 and 14 of a
// few frames before, read back each frame, with how far the camera is from what it looks at (probe_cs, from the
// lighting's depth); the zoom is fixed ("latched") when the game binds the map to render it, and the lighting after
// that uses the same zoom, so the map and its lookup always agree. The filter's draws get a second copy, whose fade
// leaves the game's own lookup out. Every call is on the thread that renders, with the game's immediate context, but
// wsmod_shadow_refit_zoom, which the draws recorded on other threads (parallel_draws) read too: the zoom it points to
// is fixed on the thread that renders before the pass's recordings begin, and read there without a lock.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_REFIT_H
#define WSMOD_SHADOW_REFIT_H

#include "shadow_zoom.h"

#include "../../platform/d3d11/constants.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// What the refit knows of where the map is.
typedef struct {
    const float (*rows)[4]; ///< The lighting's cb1 rows 11-14 read back last; nullptr until some are.
    float camera_m; ///< How far the camera is from what it looks at, from the last probe read back; 0: unknown.
    const WSModShadowZoom* zoom; ///< The zoom fixed for this pass; nullptr: not zoomed.
} WSModShadowRefitView;

/// Call when the game makes its device.
///
/// @param device     The game's device.
/// @param context1   Its immediate context's ID3D11DeviceContext1, for constant buffers bound with an offset. May be
///                   nullptr.
/// @param constants  Reads the game's constants (d3d11/constants). May be nullptr: copied directly.
void wsmod_shadow_refit_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                    WSModD3D11Constants* constants);

/// When the game binds the map to render it, the first time since its lighting last read it: fixes the zoom for this
/// rendering of the map and the lighting that reads it, from the rows read back. Makes the refit's objects the first
/// time.
///
/// @param c              The immediate context (the readback is mapped and the Zoom buffer updated on it).
/// @param map_size       The map's width and height, in texels.
/// @param game_map_size  The width the game asked for (the map may have been made larger), for the log.
void wsmod_shadow_refit_map_bound(ID3D11DeviceContext* c, UINT map_size, UINT game_map_size);

/// Call after wsmod_shadow_refit_map_bound to get how far from the camera shadows have faded out with the zoom it
/// fixed.
///
/// @return The distance, in metres, or 0 when it is not known (no refit: the game's own applies).
[[nodiscard]] float wsmod_shadow_refit_distance();

/// The zoom fixed for this pass, for the draws into the map.
///
/// @return The zoom, or nullptr when the map is not zoomed.
[[nodiscard]] const WSModShadowZoom* wsmod_shadow_refit_zoom();

/// Where the map is, as the refit knows it.
///
/// @return The rows read back, the camera's distance and the zoom.
[[nodiscard]] WSModShadowRefitView wsmod_shadow_refit_view();

/// At a lighting draw that reads the map: the first since the zoom was fixed copies its rows for the CPU; then the
/// copies of its cb1 are made with the map rows changed to match the zoom (none changed when the zoom is off).
///
/// @param c  The immediate context, at the lighting draw.
/// @return True if the copies were made: wsmod_shadow_refit_bind gives the draw one. False if the refit is off or the
///         draw has no cb1.
[[nodiscard]] bool wsmod_shadow_refit_lighting(ID3D11DeviceContext* c);

/// The copy of the lighting's cb1 with the zoom's rows, as the filter's passes read it.
///
/// @return The constant buffer.
[[nodiscard]] ID3D11Buffer* wsmod_shadow_refit_rows();

/// After wsmod_shadow_refit_lighting: gives the draw a copy as its cb1, keeping the game's for
/// wsmod_shadow_refit_after_draw: the one without the game's lookup if the filter's shadow is given instead, else
/// the zoomed one if the map is zoomed.
///
/// @param c         The immediate context, at the lighting draw.
/// @param filtered  Whether the draw reads the filter's shadow (wsmod_shadow_filter_draw).
void wsmod_shadow_refit_bind(ID3D11DeviceContext* c, bool filtered);

/// After each of the game's draws: puts the game's cb1 back, if wsmod_shadow_refit_bind changed it.
///
/// @param c  The immediate context.
void wsmod_shadow_refit_after_draw(ID3D11DeviceContext* c);

/// The lighting draw's t3, if it is the hardware depth (the variants that read it there): a single-sample texture made
/// to be a depth target.
///
/// @param c  The immediate context.
/// @return Its view, with a reference; nullptr if t3 is empty or something else.
[[nodiscard]] ID3D11ShaderResourceView* wsmod_shadow_refit_hardware_depth(ID3D11DeviceContext* c);

#endif
