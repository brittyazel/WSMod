// context_state.c - reading a context's bound state and binding it on another (see context_state.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "context_state.h"

#include <stdlib.h>
#include <string.h>

/// Shader resource slots read per stage: the game binds far fewer than D3D11's 128.
static constexpr UINT RESOURCE_SLOTS = 32;
static constexpr UINT SAMPLER_SLOTS = D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT;
static constexpr UINT CONSTANT_SLOTS = D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
static constexpr UINT VERTEX_SLOTS = D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT;
static constexpr UINT TARGET_SLOTS = D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;
static constexpr UINT VIEWPORT_SLOTS = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;

/// The stages with shaders, in the order their state is kept.
typedef enum { VS, HS, DS, GS, PS, STAGES } StageIndex;

/// What one shader stage has bound.
typedef struct {
    ID3D11DeviceChild* shader; ///< The stage's shader, as its own interface type.
    ID3D11ClassInstance* instances[256]; ///< Unused by the game; read so the counts match.
    UINT instance_count;
    ID3D11Buffer* constants[CONSTANT_SLOTS];
    UINT first[CONSTANT_SLOTS]; ///< Each constant buffer's offset, in constants.
    UINT count[CONSTANT_SLOTS];
    ID3D11ShaderResourceView* resources[RESOURCE_SLOTS];
    ID3D11SamplerState* samplers[SAMPLER_SLOTS];
} StageState;

struct WSModContextState {
    StageState stages[STAGES];
    ID3D11InputLayout* layout;
    ID3D11Buffer* vertices[VERTEX_SLOTS];
    UINT strides[VERTEX_SLOTS];
    UINT offsets[VERTEX_SLOTS];
    ID3D11Buffer* indices;
    DXGI_FORMAT index_format;
    UINT index_offset;
    D3D11_PRIMITIVE_TOPOLOGY topology;
    ID3D11RasterizerState* rasterizer;
    D3D11_VIEWPORT viewports[VIEWPORT_SLOTS];
    UINT viewport_count;
    D3D11_RECT scissors[VIEWPORT_SLOTS];
    UINT scissor_count;
    ID3D11BlendState* blend;
    FLOAT blend_factor[4];
    UINT sample_mask;
    ID3D11DepthStencilState* depth;
    UINT stencil_ref;
    ID3D11RenderTargetView* targets[TARGET_SLOTS];
    ID3D11DepthStencilView* depth_target;
    ID3D11Predicate* predicate;
    BOOL predicate_value;
};

#define RELEASE(object) \
    do { \
        if (object) { \
            IUnknown_Release((IUnknown*)(object)); \
            (object) = nullptr; \
        } \
    } while (0)

WSModContextState* wsmod_context_state_create() {
    return calloc(1, sizeof(WSModContextState));
}

/// Drops the references one stage holds.
static void clear_stage(StageState* stage) {
    RELEASE(stage->shader);
    for (UINT i = 0; i < stage->instance_count; i++) {
        RELEASE(stage->instances[i]);
    }
    stage->instance_count = 0;
    for (UINT i = 0; i < CONSTANT_SLOTS; i++) {
        RELEASE(stage->constants[i]);
    }
    for (UINT i = 0; i < RESOURCE_SLOTS; i++) {
        RELEASE(stage->resources[i]);
    }
    for (UINT i = 0; i < SAMPLER_SLOTS; i++) {
        RELEASE(stage->samplers[i]);
    }
}

void wsmod_context_state_clear(WSModContextState* state) {
    for (int i = 0; i < STAGES; i++) {
        clear_stage(&state->stages[i]);
    }
    RELEASE(state->layout);
    for (UINT i = 0; i < VERTEX_SLOTS; i++) {
        RELEASE(state->vertices[i]);
    }
    RELEASE(state->indices);
    RELEASE(state->rasterizer);
    RELEASE(state->blend);
    RELEASE(state->depth);
    for (UINT i = 0; i < TARGET_SLOTS; i++) {
        RELEASE(state->targets[i]);
    }
    RELEASE(state->depth_target);
    RELEASE(state->predicate);
}

void wsmod_context_state_read(WSModContextState* state, ID3D11DeviceContext1* from) {
    wsmod_context_state_clear(state);
    StageState* s = state->stages;

    s[VS].instance_count = 256;
    ID3D11DeviceContext1_VSGetShader(from, (ID3D11VertexShader**)&s[VS].shader, s[VS].instances,
                                     &s[VS].instance_count);
    ID3D11DeviceContext1_VSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, s[VS].constants, s[VS].first, s[VS].count);
    ID3D11DeviceContext1_VSGetShaderResources(from, 0, RESOURCE_SLOTS, s[VS].resources);
    ID3D11DeviceContext1_VSGetSamplers(from, 0, SAMPLER_SLOTS, s[VS].samplers);

    s[HS].instance_count = 256;
    ID3D11DeviceContext1_HSGetShader(from, (ID3D11HullShader**)&s[HS].shader, s[HS].instances,
                                     &s[HS].instance_count);
    ID3D11DeviceContext1_HSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, s[HS].constants, s[HS].first, s[HS].count);
    ID3D11DeviceContext1_HSGetShaderResources(from, 0, RESOURCE_SLOTS, s[HS].resources);
    ID3D11DeviceContext1_HSGetSamplers(from, 0, SAMPLER_SLOTS, s[HS].samplers);

    s[DS].instance_count = 256;
    ID3D11DeviceContext1_DSGetShader(from, (ID3D11DomainShader**)&s[DS].shader, s[DS].instances,
                                     &s[DS].instance_count);
    ID3D11DeviceContext1_DSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, s[DS].constants, s[DS].first, s[DS].count);
    ID3D11DeviceContext1_DSGetShaderResources(from, 0, RESOURCE_SLOTS, s[DS].resources);
    ID3D11DeviceContext1_DSGetSamplers(from, 0, SAMPLER_SLOTS, s[DS].samplers);

    s[GS].instance_count = 256;
    ID3D11DeviceContext1_GSGetShader(from, (ID3D11GeometryShader**)&s[GS].shader, s[GS].instances,
                                     &s[GS].instance_count);
    ID3D11DeviceContext1_GSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, s[GS].constants, s[GS].first, s[GS].count);
    ID3D11DeviceContext1_GSGetShaderResources(from, 0, RESOURCE_SLOTS, s[GS].resources);
    ID3D11DeviceContext1_GSGetSamplers(from, 0, SAMPLER_SLOTS, s[GS].samplers);

    s[PS].instance_count = 256;
    ID3D11DeviceContext1_PSGetShader(from, (ID3D11PixelShader**)&s[PS].shader, s[PS].instances,
                                     &s[PS].instance_count);
    ID3D11DeviceContext1_PSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, s[PS].constants, s[PS].first, s[PS].count);
    ID3D11DeviceContext1_PSGetShaderResources(from, 0, RESOURCE_SLOTS, s[PS].resources);
    ID3D11DeviceContext1_PSGetSamplers(from, 0, SAMPLER_SLOTS, s[PS].samplers);

    ID3D11DeviceContext1_IAGetInputLayout(from, &state->layout);
    ID3D11DeviceContext1_IAGetVertexBuffers(from, 0, VERTEX_SLOTS, state->vertices, state->strides, state->offsets);
    ID3D11DeviceContext1_IAGetIndexBuffer(from, &state->indices, &state->index_format, &state->index_offset);
    ID3D11DeviceContext1_IAGetPrimitiveTopology(from, &state->topology);

    ID3D11DeviceContext1_RSGetState(from, &state->rasterizer);
    state->viewport_count = VIEWPORT_SLOTS;
    ID3D11DeviceContext1_RSGetViewports(from, &state->viewport_count, state->viewports);
    state->scissor_count = VIEWPORT_SLOTS;
    ID3D11DeviceContext1_RSGetScissorRects(from, &state->scissor_count, state->scissors);

    ID3D11DeviceContext1_OMGetBlendState(from, &state->blend, state->blend_factor, &state->sample_mask);
    ID3D11DeviceContext1_OMGetDepthStencilState(from, &state->depth, &state->stencil_ref);
    ID3D11DeviceContext1_OMGetRenderTargets(from, TARGET_SLOTS, state->targets, &state->depth_target);

    ID3D11DeviceContext1_GetPredication(from, &state->predicate, &state->predicate_value);
}

void wsmod_context_state_write(const WSModContextState* state, ID3D11DeviceContext1* to) {
    // the cast drops const for D3D11's arrays, which it only reads
    WSModContextState* s = (WSModContextState*)state;
    StageState* st = s->stages;

    ID3D11DeviceContext1_VSSetShader(to, (ID3D11VertexShader*)st[VS].shader, st[VS].instances,
                                     st[VS].instance_count);
    ID3D11DeviceContext1_VSSetConstantBuffers1(to, 0, CONSTANT_SLOTS, st[VS].constants, st[VS].first, st[VS].count);
    ID3D11DeviceContext1_VSSetShaderResources(to, 0, RESOURCE_SLOTS, st[VS].resources);
    ID3D11DeviceContext1_VSSetSamplers(to, 0, SAMPLER_SLOTS, st[VS].samplers);

    ID3D11DeviceContext1_HSSetShader(to, (ID3D11HullShader*)st[HS].shader, st[HS].instances, st[HS].instance_count);
    ID3D11DeviceContext1_HSSetConstantBuffers1(to, 0, CONSTANT_SLOTS, st[HS].constants, st[HS].first, st[HS].count);
    ID3D11DeviceContext1_HSSetShaderResources(to, 0, RESOURCE_SLOTS, st[HS].resources);
    ID3D11DeviceContext1_HSSetSamplers(to, 0, SAMPLER_SLOTS, st[HS].samplers);

    ID3D11DeviceContext1_DSSetShader(to, (ID3D11DomainShader*)st[DS].shader, st[DS].instances,
                                     st[DS].instance_count);
    ID3D11DeviceContext1_DSSetConstantBuffers1(to, 0, CONSTANT_SLOTS, st[DS].constants, st[DS].first, st[DS].count);
    ID3D11DeviceContext1_DSSetShaderResources(to, 0, RESOURCE_SLOTS, st[DS].resources);
    ID3D11DeviceContext1_DSSetSamplers(to, 0, SAMPLER_SLOTS, st[DS].samplers);

    ID3D11DeviceContext1_GSSetShader(to, (ID3D11GeometryShader*)st[GS].shader, st[GS].instances,
                                     st[GS].instance_count);
    ID3D11DeviceContext1_GSSetConstantBuffers1(to, 0, CONSTANT_SLOTS, st[GS].constants, st[GS].first, st[GS].count);
    ID3D11DeviceContext1_GSSetShaderResources(to, 0, RESOURCE_SLOTS, st[GS].resources);
    ID3D11DeviceContext1_GSSetSamplers(to, 0, SAMPLER_SLOTS, st[GS].samplers);

    ID3D11DeviceContext1_PSSetShader(to, (ID3D11PixelShader*)st[PS].shader, st[PS].instances,
                                     st[PS].instance_count);
    ID3D11DeviceContext1_PSSetConstantBuffers1(to, 0, CONSTANT_SLOTS, st[PS].constants, st[PS].first, st[PS].count);
    ID3D11DeviceContext1_PSSetShaderResources(to, 0, RESOURCE_SLOTS, st[PS].resources);
    ID3D11DeviceContext1_PSSetSamplers(to, 0, SAMPLER_SLOTS, st[PS].samplers);

    ID3D11DeviceContext1_IASetInputLayout(to, s->layout);
    ID3D11DeviceContext1_IASetVertexBuffers(to, 0, VERTEX_SLOTS, s->vertices, s->strides, s->offsets);
    ID3D11DeviceContext1_IASetIndexBuffer(to, s->indices, s->index_format, s->index_offset);
    ID3D11DeviceContext1_IASetPrimitiveTopology(to, s->topology);

    ID3D11DeviceContext1_RSSetState(to, s->rasterizer);
    ID3D11DeviceContext1_RSSetViewports(to, s->viewport_count, s->viewports);
    ID3D11DeviceContext1_RSSetScissorRects(to, s->scissor_count, s->scissors);

    ID3D11DeviceContext1_OMSetBlendState(to, s->blend, s->blend_factor, s->sample_mask);
    ID3D11DeviceContext1_OMSetDepthStencilState(to, s->depth, s->stencil_ref);
    ID3D11DeviceContext1_OMSetRenderTargets(to, TARGET_SLOTS, s->targets, s->depth_target);

    ID3D11DeviceContext1_SetPredication(to, s->predicate, s->predicate_value);
}
