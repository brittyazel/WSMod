// d3d11_pass_state - the game's state around a pass of WSMod's own, saved before it and put back after
//
// A feature that draws on the game's immediate context in the middle of the game's frame (a fullscreen pass, say)
// changes the pipeline the game's next draw expects. This saves what such a pixel-shader pass changes: the input
// layout and topology, the five shaders, the render targets, blend, depth-stencil and rasterizer states, the
// viewports, and the pixel shader's constant buffers (with their offsets), textures and samplers in the slot ranges
// the pass binds its own in. Only those, so it costs a few dozen calls: it runs around every pass. (d3d11_state holds
// everything a draw can use, for a deferred context that starts with nothing bound.)
//
// The render targets are put back before the textures: a texture the pass drew into, or the depth buffer the game
// reads while it is bound read-only, can be bound as the game had it only once the pass's targets are gone (D3D11
// unbinds a texture that is bound as a target, without a word).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_PASS_STATE_H
#define WSMOD_D3D11_PASS_STATE_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// The most slots of each kind a pass can have saved.
constexpr UINT WSMOD_D3D11_PASS_SLOTS = 8;

/// A range of slots: `count` slots from `first`. At most WSMOD_D3D11_PASS_SLOTS; more are left out.
typedef struct {
    UINT first;
    UINT count;
} WSModD3D11SlotRange;

/// The pixel-shader slots a pass binds its own objects in.
typedef struct {
    WSModD3D11SlotRange constants;
    WSModD3D11SlotRange textures;
    WSModD3D11SlotRange samplers;
} WSModD3D11PassSlots;

/// What a pass changes, with a reference to each object, from save to restore. Fill it with save only.
typedef struct {
    WSModD3D11PassSlots slots;
    ID3D11InputLayout* layout;
    D3D11_PRIMITIVE_TOPOLOGY topology;
    ID3D11VertexShader* vertex;
    ID3D11HullShader* hull;
    ID3D11DomainShader* domain;
    ID3D11GeometryShader* geometry;
    ID3D11PixelShader* pixel;
    ID3D11Buffer* constants[WSMOD_D3D11_PASS_SLOTS];
    UINT constants_first[WSMOD_D3D11_PASS_SLOTS]; ///< Each constant buffer's offset, in constants (with context1).
    UINT constants_count[WSMOD_D3D11_PASS_SLOTS];
    ID3D11ShaderResourceView* textures[WSMOD_D3D11_PASS_SLOTS];
    ID3D11SamplerState* samplers[WSMOD_D3D11_PASS_SLOTS];
    ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
    ID3D11DepthStencilView* depth_target;
    ID3D11BlendState* blend;
    FLOAT blend_factor[4];
    UINT sample_mask;
    ID3D11DepthStencilState* depth_state;
    UINT stencil_ref;
    ID3D11RasterizerState* raster;
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT viewport_count;
} WSModD3D11PassState;

/// Call before the pass: saves what it changes.
///
/// @param context   The context the pass draws on.
/// @param context1  The same context's ID3D11DeviceContext1 (wsmod_d3d11_context1), for the constant buffers'
///                  offsets; nullptr if there is none.
/// @param slots     The pixel-shader slots the pass binds its own objects in.
/// @param state     Receives the state, with references that restore gives back.
void wsmod_d3d11_pass_state_save(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                 const WSModD3D11PassSlots* slots, WSModD3D11PassState* state);

/// Call after the pass: binds what save took again, and gives back its references.
///
/// @param context   The same context.
/// @param context1  The same as given to save.
/// @param state     What save filled; its object pointers are nullptr afterwards.
void wsmod_d3d11_pass_state_restore(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                    WSModD3D11PassState* state);

#endif
