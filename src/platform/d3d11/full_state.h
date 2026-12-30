// full_state - the Direct3D 11 state a context has bound, read from one context and bound on another
//
// What a draw can use: the input assembler, the shaders of every stage with their constant buffers (at their offsets),
// shader resources (the first 32 of each stage: WildStar binds far fewer than D3D11's 128) and samplers, the
// rasterizer, the output merger, and the predicate. With a reference to each object, until cleared. For a deferred
// context, which starts every command list with nothing bound (parallel_draws gives each the immediate context's
// state before it records), or to put back what a pass of WSMod's own changed.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_FULL_STATE_H
#define WSMOD_D3D11_FULL_STATE_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// Everything a context has bound that a draw can use, with a reference to each object.
typedef struct WSModD3D11FullState WSModD3D11FullState;

/// What the context a state is bound on has bound before.
typedef enum {
    /// Nothing: a deferred context at the start of a command list (FinishCommandList leaves it so). Only the slots
    /// up to the last one in use in each array are set.
    WSMOD_D3D11_FULL_STATE_ONTO_EMPTY,
    /// Anything: every slot that is read is set, so none keeps what was bound there.
    WSMOD_D3D11_FULL_STATE_ONTO_ANY,
} WSModD3D11FullStateOnto;

/// Call to make an empty state, to fill with wsmod_d3d11_full_state_read.
///
/// @return The state, or nullptr if there is no memory.
[[nodiscard]] WSModD3D11FullState* wsmod_d3d11_full_state_create();

/// Call to read what `from` has bound into `state`, dropping what it held before. `from` must not be in use on
/// another thread meanwhile.
///
/// @param state  The state.
/// @param from   The context to read.
void wsmod_d3d11_full_state_read(WSModD3D11FullState* state, ID3D11DeviceContext1* from);

/// Call to bind `state` on `to`.
///
/// @param state  The state.
/// @param to     The context to bind it on.
/// @param onto   What `to` has bound before.
void wsmod_d3d11_full_state_write(const WSModD3D11FullState* state, ID3D11DeviceContext1* to,
                                  WSModD3D11FullStateOnto onto);

/// Call to drop the references `state` holds (it stays usable).
///
/// @param state  The state.
void wsmod_d3d11_full_state_clear(WSModD3D11FullState* state);

#endif
