// context_state - gives a deferred context the state another context has bound
//
// A deferred context starts every command list with nothing bound. Before a copy of the renderer records on one,
// it must have the immediate context's state, which the copied state cache describes: the input assembler, the
// shaders of every stage with their constant buffers (at their offsets), shader resources and samplers, the
// rasterizer, the output merger and the predicate.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_CONTEXT_STATE_H
#define WSMOD_PARALLEL_DRAWS_CONTEXT_STATE_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// Everything a context has bound that a draw can use, with a reference to each object.
typedef struct WSModContextState WSModContextState;

/// Call to make an empty state, to fill with wsmod_context_state_read.
///
/// @return The state, or nullptr if there is no memory.
[[nodiscard]] WSModContextState* wsmod_context_state_create();

/// Call to read what `from` has bound into `state`, dropping what it held before. `from` must not be in use on
/// another thread meanwhile.
///
/// @param state  The state.
/// @param from   The context to read.
void wsmod_context_state_read(WSModContextState * state, ID3D11DeviceContext1 * from);

/// Call to bind `state` on `to`, a context with nothing bound: a deferred context at the start of a command list
/// (FinishCommandList leaves it so). Only the slots up to the last one bound in each array are set.
///
/// @param state  The state.
/// @param to     The context to bind it on.
void wsmod_context_state_write(const WSModContextState* state, ID3D11DeviceContext1* to);

/// Call to drop the references `state` holds (it stays usable).
///
/// @param state  The state.
void wsmod_context_state_clear(WSModContextState* state);

#endif
