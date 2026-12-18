// d3d11_pass_state.c - saving and putting back what a pass of ours changes (see d3d11_pass_state.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "d3d11_pass_state.h"

#include "com.h"

#include <string.h>

/// A range cut to what the state has room for.
static WSModD3D11SlotRange fitted(const WSModD3D11SlotRange range) {
    const WSModD3D11SlotRange fit = {
            .first = range.first,
            .count = range.count < WSMOD_D3D11_PASS_SLOTS ? range.count : WSMOD_D3D11_PASS_SLOTS,
        };
    return fit;
}

void wsmod_d3d11_pass_state_save(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                 const WSModD3D11PassSlots* slots, WSModD3D11PassState* state) {
    memset(state, 0, sizeof *state);
    state->slots.constants = fitted(slots->constants);
    state->slots.textures = fitted(slots->textures);
    state->slots.samplers = fitted(slots->samplers);
    const WSModD3D11PassSlots* s = &state->slots;

    ID3D11DeviceContext_IAGetInputLayout(context, &state->layout);
    ID3D11DeviceContext_IAGetPrimitiveTopology(context, &state->topology);
    ID3D11DeviceContext_VSGetShader(context, &state->vertex, nullptr, nullptr);
    ID3D11DeviceContext_HSGetShader(context, &state->hull, nullptr, nullptr);
    ID3D11DeviceContext_DSGetShader(context, &state->domain, nullptr, nullptr);
    ID3D11DeviceContext_GSGetShader(context, &state->geometry, nullptr, nullptr);
    ID3D11DeviceContext_PSGetShader(context, &state->pixel, nullptr, nullptr);
    if (s->constants.count > 0) {
        if (context1) {
            ID3D11DeviceContext1_PSGetConstantBuffers1(context1, s->constants.first, s->constants.count,
                                                       state->constants, state->constants_first,
                                                       state->constants_count);
        }
        else {
            ID3D11DeviceContext_PSGetConstantBuffers(context, s->constants.first, s->constants.count,
                                                     state->constants);
        }
    }
    if (s->textures.count > 0) {
        ID3D11DeviceContext_PSGetShaderResources(context, s->textures.first, s->textures.count, state->textures);
    }
    if (s->samplers.count > 0) {
        ID3D11DeviceContext_PSGetSamplers(context, s->samplers.first, s->samplers.count, state->samplers);
    }
    ID3D11DeviceContext_OMGetRenderTargets(context, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, state->targets,
                                           &state->depth_target);
    ID3D11DeviceContext_OMGetBlendState(context, &state->blend, state->blend_factor, &state->sample_mask);
    ID3D11DeviceContext_OMGetDepthStencilState(context, &state->depth_state, &state->stencil_ref);
    ID3D11DeviceContext_RSGetState(context, &state->raster);
    state->viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(context, &state->viewport_count, state->viewports);
}

/// Whether any of the saved constant buffers read back with a size. If none did, they are bound again whole, with
/// PSSetConstantBuffers: PSSetConstantBuffers1 with 0 constants is not a whole buffer.
static bool with_offsets(const WSModD3D11PassState* state) {
    for (UINT i = 0; i < state->slots.constants.count; i++) {
        if (state->constants_count[i] != 0) {
            return true;
        }
    }
    return false;
}

void wsmod_d3d11_pass_state_restore(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1,
                                    WSModD3D11PassState* state) {
    const WSModD3D11PassSlots* s = &state->slots;
    ID3D11DeviceContext_IASetInputLayout(context, state->layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, state->topology);
    ID3D11DeviceContext_VSSetShader(context, state->vertex, nullptr, 0);
    ID3D11DeviceContext_HSSetShader(context, state->hull, nullptr, 0);
    ID3D11DeviceContext_DSSetShader(context, state->domain, nullptr, 0);
    ID3D11DeviceContext_GSSetShader(context, state->geometry, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(context, state->pixel, nullptr, 0);
    // the targets before the textures (see the header)
    ID3D11DeviceContext_OMSetRenderTargets(context, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, state->targets,
                                           state->depth_target);
    if (s->textures.count > 0) {
        ID3D11DeviceContext_PSSetShaderResources(context, s->textures.first, s->textures.count, state->textures);
    }
    if (s->samplers.count > 0) {
        ID3D11DeviceContext_PSSetSamplers(context, s->samplers.first, s->samplers.count, state->samplers);
    }
    if (s->constants.count > 0) {
        if (context1 && with_offsets(state)) {
            ID3D11DeviceContext1_PSSetConstantBuffers1(context1, s->constants.first, s->constants.count,
                                                       state->constants, state->constants_first,
                                                       state->constants_count);
        }
        else {
            ID3D11DeviceContext_PSSetConstantBuffers(context, s->constants.first, s->constants.count,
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
