// compute_state.c - saving and putting back what a compute pass of ours changes (see compute_state.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "compute_state.h"

#include "../com.h"

#include <string.h>

/// Cuts a slot count to what the state has room for.
///
/// @param count  The count the pass asked for.
/// @return The count, at most WSMOD_D3D11_COMPUTE_SLOTS.
static UINT fitted(const UINT count) {
    return count < WSMOD_D3D11_COMPUTE_SLOTS ? count : WSMOD_D3D11_COMPUTE_SLOTS;
}

/// Zeroes `state`, keeps the slot counts cut to WSMOD_D3D11_COMPUTE_SLOTS, then reads each piece with the context's Get
/// calls (the constant buffers through `context1` when there is one, for their offsets).
void wsmod_d3d11_compute_state_save(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                    const WSModD3D11ComputeSlots* slots, WSModD3D11ComputeState* state) {
    memset(state, 0, sizeof *state);
    state->slots.constants = fitted(slots->constants);
    state->slots.textures = fitted(slots->textures);
    state->slots.views = fitted(slots->views);
    const WSModD3D11ComputeSlots* fitted_slots = &state->slots;

    ID3D11DeviceContext_CSGetShader(context, &state->shader, nullptr, nullptr);
    if (fitted_slots->constants > 0) {
        if (context1) {
            ID3D11DeviceContext1_CSGetConstantBuffers1(context1, 0, fitted_slots->constants, state->constants,
                                                       state->constants_first, state->constants_count);
        }
        else {
            ID3D11DeviceContext_CSGetConstantBuffers(context, 0, fitted_slots->constants, state->constants);
        }
    }
    if (fitted_slots->textures > 0) {
        ID3D11DeviceContext_CSGetShaderResources(context, 0, fitted_slots->textures, state->textures);
    }
    if (fitted_slots->views > 0) {
        ID3D11DeviceContext_CSGetUnorderedAccessViews(context, 0, fitted_slots->views, state->views);
    }
}

/// Tells whether any of the saved constant buffers read back with a size. If none did, they are bound again whole,
/// with CSSetConstantBuffers: CSSetConstantBuffers1 with 0 constants is not a whole buffer.
///
/// @param state  What save filled.
/// @return True if at least one has a non-zero count.
static bool with_offsets(const WSModD3D11ComputeState* state) {
    for (UINT i = 0; i < state->slots.constants; i++) {
        if (state->constants_count[i] != 0) {
            return true;
        }
    }
    return false;
}

/// Unbinds the pass's UAVs first (see the header), binds everything back, the constant buffers with their offsets only
/// if one was read with a size, then releases every reference and sets it to nullptr.
void wsmod_d3d11_compute_state_restore(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                       WSModD3D11ComputeState* state) {
    const WSModD3D11ComputeSlots* slots = &state->slots;
    if (slots->views > 0) {
        ID3D11UnorderedAccessView* const none[WSMOD_D3D11_COMPUTE_SLOTS] = {};
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, slots->views, none, nullptr);
    }
    ID3D11DeviceContext_CSSetShader(context, state->shader, nullptr, 0);
    if (slots->constants > 0) {
        if (context1 && with_offsets(state)) {
            ID3D11DeviceContext1_CSSetConstantBuffers1(context1, 0, slots->constants, state->constants,
                                                       state->constants_first, state->constants_count);
        }
        else {
            ID3D11DeviceContext_CSSetConstantBuffers(context, 0, slots->constants, state->constants);
        }
    }
    if (slots->textures > 0) {
        ID3D11DeviceContext_CSSetShaderResources(context, 0, slots->textures, state->textures);
    }
    if (slots->views > 0) {
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, slots->views, state->views, nullptr);
    }

    WSMOD_RELEASE_CLEAR(state->shader);
    for (UINT i = 0; i < WSMOD_D3D11_COMPUTE_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(state->constants[i]);
        WSMOD_RELEASE_CLEAR(state->textures[i]);
        WSMOD_RELEASE_CLEAR(state->views[i]);
    }
}
