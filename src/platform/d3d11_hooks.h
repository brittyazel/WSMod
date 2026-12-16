// d3d11_hooks - one set of hooks on the game's Direct3D 11 device, shared by the features that need them
//
// MinHook cannot hook a function twice, so features that change the game's rendering cannot each hook D3D11 for
// themselves. They register a listener here instead; the first listener hooks D3D11CreateDevice, and when the game
// makes its device, its CreatePixelShader and CreateTexture2D, the immediate context's four draw calls and its two
// OMSetRenderTargets calls are hooked once and each listener is told about them. (frame_probe still hooks the same
// functions for itself, so it cannot be on together with a feature that uses this.)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_HOOKS_H
#define WSMOD_D3D11_HOOKS_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdbool.h>

/// What a feature is told. Any callback may be NULL. All but pixel_shader_made run on the thread that renders.
typedef struct {
    /// The game made its device, and every hook is in place. `immediate` is the context the draws are watched on.
    void (*device_made)(ID3D11Device* device, ID3D11DeviceContext* immediate);
    /// The game made a pixel shader (`shader` is the game's; a listener that keeps it takes its own reference).
    /// Can be called on any thread.
    void (*pixel_shader_made)(ID3D11Device* device, const void* bytecode, SIZE_T size, ID3D11PixelShader* shader);
    /// The game is making a 2D texture as `desc` (a copy, which the listener may change) from the data `initial` (one
    /// entry per mip level and array slice; NULL if none). May return other data to make it from instead (the first
    /// listener that returns some wins; it must stay valid for as long as the process runs), or NULL. If the texture
    /// cannot be made as changed, it is made as the game asked. Can be called on any thread.
    const D3D11_SUBRESOURCE_DATA* (*texture_making)(D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* initial);
    /// Before each of the game's draws on the immediate context. May return a pixel shader to draw with in place of
    /// the game's for this one draw (the first listener that returns one wins), or NULL.
    ID3D11PixelShader* (*before_draw)(ID3D11DeviceContext* context);
    /// After each of the game's draws on the immediate context: to put back what before_draw changed.
    void (*after_draw)(ID3D11DeviceContext* context);
    /// Before the game sets render targets on the immediate context (both OMSetRenderTargets calls).
    /// `count` can be D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL.
    void (*before_set_targets)(ID3D11DeviceContext* context, UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth);
} WSModD3D11Listener;

/// Registers a listener (the struct must outlive the process: a static one). The first call hooks
/// D3D11CreateDevice. Call it from a feature's apply, before the game makes its device.
///
/// @param name      The feature's name, for the log.
/// @param listener  What to tell it.
/// @return False if D3D11CreateDevice cannot be hooked or there are too many listeners; the reason is logged.
[[nodiscard]] bool wsmod_d3d11_listen(const char* name, const WSModD3D11Listener* listener);

/// From now on, logs every 10 seconds the CPU time each listener's callbacks take on the thread that renders (for a
/// feature's debug_log_cost). Call it from apply, after wsmod_d3d11_listen.
void wsmod_d3d11_log_cost();

/// The game's Draw, without the hook: for a feature's own passes, which listeners must not see.
void wsmod_d3d11_draw(ID3D11DeviceContext* context, UINT count, UINT first);

/// The game's CreatePixelShader, without the hook: pixel_shader_made is not called for it.
HRESULT wsmod_d3d11_create_pixel_shader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                        ID3D11PixelShader** shader);

#endif
