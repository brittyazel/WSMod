// compute_state - the compute stage's bindings around a compute pass of WSMod's own, saved before it and put back after
//
// A feature that dispatches a compute shader on the game's immediate context in the middle of its frame changes the
// compute stage the game's next Dispatch expects. This saves what such a pass binds: the shader, and the first few
// constant buffers (with their offsets), shader resources and unordered-access views, from slot 0. Only those, so it
// costs a handful of calls. pass_state does the same for a pixel-shader pass.
//
// The unordered-access views are unbound before anything is put back: a resource the pass wrote through one, bound
// again as a shader resource while it is still bound as a UAV, would be unbound by D3D11 without a word.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_COMPUTE_STATE_H
#define WSMOD_D3D11_COMPUTE_STATE_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// The most slots of each kind a pass can have saved.
constexpr UINT WSMOD_D3D11_COMPUTE_SLOTS = 2;

/// How many slots of each kind, from slot 0, a compute pass binds its own objects in. At most
/// WSMOD_D3D11_COMPUTE_SLOTS each; more are left out.
typedef struct {
    UINT constants;
    UINT textures;
    UINT views;
} WSModD3D11ComputeSlots;

/// What a compute pass changes, with a reference to each object, from save to restore. Fill it with save only.
typedef struct {
    WSModD3D11ComputeSlots slots;
    ID3D11ComputeShader* shader;
    ID3D11Buffer* constants[WSMOD_D3D11_COMPUTE_SLOTS];
    UINT constants_first[WSMOD_D3D11_COMPUTE_SLOTS]; ///< Each constant buffer's offset, in constants (with context1).
    UINT constants_count[WSMOD_D3D11_COMPUTE_SLOTS];
    ID3D11ShaderResourceView* textures[WSMOD_D3D11_COMPUTE_SLOTS];
    ID3D11UnorderedAccessView* views[WSMOD_D3D11_COMPUTE_SLOTS];
} WSModD3D11ComputeState;

/// Call before the pass: saves what it changes.
///
/// @param context   The context the pass dispatches on.
/// @param context1  The same context's ID3D11DeviceContext1 (wsmod_d3d11_context1), for the constant buffers'
///                  offsets; nullptr if there is none.
/// @param slots     The slots the pass binds its own objects in.
/// @param state     Receives the state, with references that restore gives back.
void wsmod_d3d11_compute_state_save(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                    const WSModD3D11ComputeSlots* slots, WSModD3D11ComputeState* state);

/// Call after the pass: unbinds the pass's unordered-access views, binds what save took again, and gives back its
/// references.
///
/// @param context   The same context.
/// @param context1  The same as given to save.
/// @param state     What save filled; its object pointers are nullptr afterwards.
void wsmod_d3d11_compute_state_restore(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                       WSModD3D11ComputeState* state);

#endif
