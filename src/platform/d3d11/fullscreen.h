// fullscreen - what a pass of WSMod's own over the whole screen draws with: one triangle, no depth, no culling
//
// ssao's passes and the shadows filter draw a pixel shader over every pixel of a target. They share the vertex shader
// (fullscreen.hlsl: one triangle from the vertex number alone, no vertex buffer), a rasterizer state without culling,
// a depth-stencil state that neither tests nor writes depth, and the binds that set them up. The pass's own pixel
// shader, targets, blend state and inputs are its own. Save the game's state around it first (d3d11/pass_state).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_FULLSCREEN_H
#define WSMOD_D3D11_FULLSCREEN_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// The objects a full-screen pass draws with. Zero-initialised, it holds none.
typedef struct {
    ID3D11VertexShader* vertex; ///< fullscreen_vs.
    ID3D11RasterizerState* raster; ///< Solid, no culling, depth clip on.
    ID3D11DepthStencilState* no_depth; ///< No depth test or write, no stencil.
} WSModD3D11Fullscreen;

/// Call once the device exists, to make the objects.
///
/// @param device      The game's device.
/// @param fullscreen  Receives them.
/// @return False if one could not be made (none is kept then).
[[nodiscard]] bool wsmod_d3d11_fullscreen_make(ID3D11Device* device, WSModD3D11Fullscreen* fullscreen);

/// Call to give the objects back.
///
/// @param fullscreen  What make filled; its pointers are nullptr afterwards.
void wsmod_d3d11_fullscreen_release(WSModD3D11Fullscreen* fullscreen);

/// Call at the start of a pass: no input layout, a triangle list, the vertex shader with no hull, domain or geometry
/// shader, the rasterizer state and `viewport`, and the depth-stencil state.
///
/// @param context     The context the pass draws on.
/// @param fullscreen  The objects.
/// @param viewport    The viewport: the target's size.
void wsmod_d3d11_fullscreen_bind(ID3D11DeviceContext* context, const WSModD3D11Fullscreen* fullscreen,
                                 const D3D11_VIEWPORT* viewport);

/// Call to draw the triangle with the pixel shader and targets bound now, without the hooks (no listener sees it).
/// Through wsmod_d3d11_draw: the immediate context only.
///
/// @param context  The game's immediate context.
void wsmod_d3d11_fullscreen_draw(ID3D11DeviceContext* context);

#endif
