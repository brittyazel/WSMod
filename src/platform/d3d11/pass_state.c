// pass_state.c - saving and putting back what a pass of ours changes (see pass_state.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pass_state.h"

#include "hooks.h"

#include "../com.h"

#include <string.h>

/// Cuts a range to what the state has room for.
///
/// @param range  The range the pass asked for.
/// @return The same first slot, with at most WSMOD_D3D11_PASS_SLOTS slots.
static WSModD3D11SlotRange fitted(const WSModD3D11SlotRange range) {
    const WSModD3D11SlotRange fit = {
            .first = range.first,
            .count = range.count < WSMOD_D3D11_PASS_SLOTS ? range.count : WSMOD_D3D11_PASS_SLOTS,
        };
    return fit;
}

/// Zeroes `state`, keeps the slot ranges cut to WSMOD_D3D11_PASS_SLOTS, then reads each piece with the context's Get
/// calls (the constant buffers through `context1` when there is one, for their offsets).
void wsmod_d3d11_pass_state_save(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                 const WSModD3D11PassSlots* slots, WSModD3D11PassState* state) {
    memset(state, 0, sizeof *state);
    state->slots.constants = fitted(slots->constants);
    state->slots.textures = fitted(slots->textures);
    state->slots.samplers = fitted(slots->samplers);
    const WSModD3D11PassSlots* fitted_slots = &state->slots;

    ID3D11DeviceContext_IAGetInputLayout(context, &state->layout);
    ID3D11DeviceContext_IAGetPrimitiveTopology(context, &state->topology);
    ID3D11DeviceContext_VSGetShader(context, &state->vertex, nullptr, nullptr);
    ID3D11DeviceContext_HSGetShader(context, &state->hull, nullptr, nullptr);
    ID3D11DeviceContext_DSGetShader(context, &state->domain, nullptr, nullptr);
    ID3D11DeviceContext_GSGetShader(context, &state->geometry, nullptr, nullptr);
    ID3D11DeviceContext_PSGetShader(context, &state->pixel, nullptr, nullptr);
    if (fitted_slots->constants.count > 0) {
        if (context1) {
            ID3D11DeviceContext1_PSGetConstantBuffers1(context1, fitted_slots->constants.first,
                                                       fitted_slots->constants.count,
                                                       state->constants, state->constants_first,
                                                       state->constants_count);
        }
        else {
            ID3D11DeviceContext_PSGetConstantBuffers(context, fitted_slots->constants.first,
                                                     fitted_slots->constants.count, state->constants);
        }
    }
    if (fitted_slots->textures.count > 0) {
        ID3D11DeviceContext_PSGetShaderResources(context, fitted_slots->textures.first, fitted_slots->textures.count,
                                                 state->textures);
    }
    if (fitted_slots->samplers.count > 0) {
        ID3D11DeviceContext_PSGetSamplers(context, fitted_slots->samplers.first, fitted_slots->samplers.count,
                                          state->samplers);
    }
    ID3D11DeviceContext_OMGetRenderTargets(context, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, state->targets,
                                           &state->depth_target);
    ID3D11DeviceContext_OMGetBlendState(context, &state->blend, state->blend_factor, &state->sample_mask);
    ID3D11DeviceContext_OMGetDepthStencilState(context, &state->depth_state, &state->stencil_ref);
    ID3D11DeviceContext_RSGetState(context, &state->raster);
    state->viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(context, &state->viewport_count, state->viewports);
}

/// Tells whether any of the saved constant buffers read back with a size. If none did, they are bound again whole,
/// with PSSetConstantBuffers: PSSetConstantBuffers1 with 0 constants is not a whole buffer.
///
/// @param state  What save filled.
/// @return True if at least one has a non-zero count.
static bool with_offsets(const WSModD3D11PassState* state) {
    for (UINT i = 0; i < state->slots.constants.count; i++) {
        if (state->constants_count[i] != 0) {
            return true;
        }
    }
    return false;
}

/// Binds everything back, the targets before the textures and the constant buffers with their offsets only if one
/// was read with a size, then releases every reference and sets it to nullptr.
void wsmod_d3d11_pass_state_restore(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                    WSModD3D11PassState* state) {
    const WSModD3D11PassSlots* slots = &state->slots;
    ID3D11DeviceContext_IASetInputLayout(context, state->layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, state->topology);
    ID3D11DeviceContext_VSSetShader(context, state->vertex, nullptr, 0);
    ID3D11DeviceContext_HSSetShader(context, state->hull, nullptr, 0);
    ID3D11DeviceContext_DSSetShader(context, state->domain, nullptr, 0);
    ID3D11DeviceContext_GSSetShader(context, state->geometry, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(context, state->pixel, nullptr, 0);
    // the targets before the textures (see the header)
    wsmod_d3d11_set_targets(context, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, state->targets, state->depth_target);
    if (slots->textures.count > 0) {
        ID3D11DeviceContext_PSSetShaderResources(context, slots->textures.first, slots->textures.count,
                                                 state->textures);
    }
    if (slots->samplers.count > 0) {
        ID3D11DeviceContext_PSSetSamplers(context, slots->samplers.first, slots->samplers.count, state->samplers);
    }
    if (slots->constants.count > 0) {
        if (context1 && with_offsets(state)) {
            ID3D11DeviceContext1_PSSetConstantBuffers1(context1, slots->constants.first, slots->constants.count,
                                                       state->constants, state->constants_first,
                                                       state->constants_count);
        }
        else {
            ID3D11DeviceContext_PSSetConstantBuffers(context, slots->constants.first, slots->constants.count,
                                                     state->constants);
        }
    }
    ID3D11DeviceContext_OMSetBlendState(context, state->blend, state->blend_factor, state->sample_mask);
    ID3D11DeviceContext_OMSetDepthStencilState(context, state->depth_state, state->stencil_ref);
    ID3D11DeviceContext_RSSetState(context, state->raster);
    ID3D11DeviceContext_RSSetViewports(context, state->viewport_count, state->viewports);

    WSMOD_RELEASE_CLEAR(state->layout);
    WSMOD_RELEASE_CLEAR(state->vertex);
    WSMOD_RELEASE_CLEAR(state->hull);
    WSMOD_RELEASE_CLEAR(state->domain);
    WSMOD_RELEASE_CLEAR(state->geometry);
    WSMOD_RELEASE_CLEAR(state->pixel);
    for (UINT i = 0; i < WSMOD_D3D11_PASS_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(state->constants[i]);
        WSMOD_RELEASE_CLEAR(state->textures[i]);
        WSMOD_RELEASE_CLEAR(state->samplers[i]);
    }
    for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        WSMOD_RELEASE_CLEAR(state->targets[i]);
    }
    WSMOD_RELEASE_CLEAR(state->depth_target);
    WSMOD_RELEASE_CLEAR(state->blend);
    WSMOD_RELEASE_CLEAR(state->depth_state);
    WSMOD_RELEASE_CLEAR(state->raster);
}
