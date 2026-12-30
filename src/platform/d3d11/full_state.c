// full_state.c - reading a context's bound state and binding it on another (see full_state.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "full_state.h"

#include "../com.h"

#include <stdlib.h>
#include <string.h>

/// Shader resource slots read per stage: WildStar binds far fewer than D3D11's 128.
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
    UINT constants_used; ///< The slots up to the last one bound, of each array (onto an empty context, written).
    UINT resources_used;
    UINT samplers_used;
} StageState;

struct WSModD3D11FullState {
    StageState stages[STAGES];
    ID3D11InputLayout* layout;
    ID3D11Buffer* vertices[VERTEX_SLOTS];
    UINT vertices_used;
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
    UINT targets_used;
    ID3D11DepthStencilView* depth_target;
    ID3D11Predicate* predicate;
    BOOL predicate_value;
};

/// Counts the slots of an array up to the last one bound.
///
/// @param objects  The array.
/// @param count    Its length.
/// @return The last non-null entry's index + 1, or 0 if all are nullptr.
static UINT used_slots(void* const* objects, const UINT count) {
    UINT used = count;
    while (used > 0 && !objects[used - 1]) {
        used--;
    }
    return used;
}

/// Notes how many of one stage's constant buffer, resource, and sampler slots are used.
///
/// @param stage  The stage.
static void count_stage(StageState* stage) {
    stage->constants_used = used_slots((void* const*)stage->constants, CONSTANT_SLOTS);
    stage->resources_used = used_slots((void* const*)stage->resources, RESOURCE_SLOTS);
    stage->samplers_used = used_slots((void* const*)stage->samplers, SAMPLER_SLOTS);
}

/// Allocates a zeroed state: nothing bound, no references held.
WSModD3D11FullState* wsmod_d3d11_full_state_create() {
    return calloc(1, sizeof(WSModD3D11FullState));
}

/// Drops the references one stage holds and sets each pointer to nullptr.
///
/// @param stage  The stage.
static void clear_stage(StageState* stage) {
    WSMOD_RELEASE_CLEAR(stage->shader);
    for (UINT i = 0; i < stage->instance_count; i++) {
        WSMOD_RELEASE_CLEAR(stage->instances[i]);
    }
    stage->instance_count = 0;
    for (UINT i = 0; i < CONSTANT_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(stage->constants[i]);
    }
    for (UINT i = 0; i < RESOURCE_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(stage->resources[i]);
    }
    for (UINT i = 0; i < SAMPLER_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(stage->samplers[i]);
    }
}

/// Releases each stage's objects, then the input assembler's, rasterizer's, and output merger's, and the predicate,
/// setting each pointer to nullptr.
void wsmod_d3d11_full_state_clear(WSModD3D11FullState* state) {
    for (int i = 0; i < STAGES; i++) {
        clear_stage(&state->stages[i]);
    }
    WSMOD_RELEASE_CLEAR(state->layout);
    for (UINT i = 0; i < VERTEX_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(state->vertices[i]);
    }
    WSMOD_RELEASE_CLEAR(state->indices);
    WSMOD_RELEASE_CLEAR(state->rasterizer);
    WSMOD_RELEASE_CLEAR(state->blend);
    WSMOD_RELEASE_CLEAR(state->depth);
    for (UINT i = 0; i < TARGET_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(state->targets[i]);
    }
    WSMOD_RELEASE_CLEAR(state->depth_target);
    WSMOD_RELEASE_CLEAR(state->predicate);
}

/// Clears the state, then reads each stage with its Get calls (constant buffers with Get...ConstantBuffers1, for their
/// offsets), the input assembler, rasterizer, output merger, and predicate, and notes each array's used slots.
void wsmod_d3d11_full_state_read(WSModD3D11FullState* state, ID3D11DeviceContext1* from) {
    wsmod_d3d11_full_state_clear(state);
    StageState* stages = state->stages;

    stages[VS].instance_count = 256;
    ID3D11DeviceContext1_VSGetShader(from, (ID3D11VertexShader**)&stages[VS].shader, stages[VS].instances,
                                     &stages[VS].instance_count);
    ID3D11DeviceContext1_VSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, stages[VS].constants, stages[VS].first,
                                               stages[VS].count);
    ID3D11DeviceContext1_VSGetShaderResources(from, 0, RESOURCE_SLOTS, stages[VS].resources);
    ID3D11DeviceContext1_VSGetSamplers(from, 0, SAMPLER_SLOTS, stages[VS].samplers);

    stages[HS].instance_count = 256;
    ID3D11DeviceContext1_HSGetShader(from, (ID3D11HullShader**)&stages[HS].shader, stages[HS].instances,
                                     &stages[HS].instance_count);
    ID3D11DeviceContext1_HSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, stages[HS].constants, stages[HS].first,
                                               stages[HS].count);
    ID3D11DeviceContext1_HSGetShaderResources(from, 0, RESOURCE_SLOTS, stages[HS].resources);
    ID3D11DeviceContext1_HSGetSamplers(from, 0, SAMPLER_SLOTS, stages[HS].samplers);

    stages[DS].instance_count = 256;
    ID3D11DeviceContext1_DSGetShader(from, (ID3D11DomainShader**)&stages[DS].shader, stages[DS].instances,
                                     &stages[DS].instance_count);
    ID3D11DeviceContext1_DSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, stages[DS].constants, stages[DS].first,
                                               stages[DS].count);
    ID3D11DeviceContext1_DSGetShaderResources(from, 0, RESOURCE_SLOTS, stages[DS].resources);
    ID3D11DeviceContext1_DSGetSamplers(from, 0, SAMPLER_SLOTS, stages[DS].samplers);

    stages[GS].instance_count = 256;
    ID3D11DeviceContext1_GSGetShader(from, (ID3D11GeometryShader**)&stages[GS].shader, stages[GS].instances,
                                     &stages[GS].instance_count);
    ID3D11DeviceContext1_GSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, stages[GS].constants, stages[GS].first,
                                               stages[GS].count);
    ID3D11DeviceContext1_GSGetShaderResources(from, 0, RESOURCE_SLOTS, stages[GS].resources);
    ID3D11DeviceContext1_GSGetSamplers(from, 0, SAMPLER_SLOTS, stages[GS].samplers);

    stages[PS].instance_count = 256;
    ID3D11DeviceContext1_PSGetShader(from, (ID3D11PixelShader**)&stages[PS].shader, stages[PS].instances,
                                     &stages[PS].instance_count);
    ID3D11DeviceContext1_PSGetConstantBuffers1(from, 0, CONSTANT_SLOTS, stages[PS].constants, stages[PS].first,
                                               stages[PS].count);
    ID3D11DeviceContext1_PSGetShaderResources(from, 0, RESOURCE_SLOTS, stages[PS].resources);
    ID3D11DeviceContext1_PSGetSamplers(from, 0, SAMPLER_SLOTS, stages[PS].samplers);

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

    for (int i = 0; i < STAGES; i++) {
        count_stage(&stages[i]);
    }
    state->vertices_used = used_slots((void* const*)state->vertices, VERTEX_SLOTS);
    state->targets_used = used_slots((void* const*)state->targets, TARGET_SLOTS);
}

/// Binds one stage's constant buffers, resources, and samplers: with `all`, every slot read; otherwise those up to the
/// last one in use in each.
#define WRITE_STAGE(to, stages, Stage, all) \
    do { \
        const UINT constants = (all) ? CONSTANT_SLOTS : (stages).constants_used; \
        const UINT resources = (all) ? RESOURCE_SLOTS : (stages).resources_used; \
        const UINT samplers = (all) ? SAMPLER_SLOTS : (stages).samplers_used; \
        if (constants > 0) { \
            ID3D11DeviceContext1_##Stage##SetConstantBuffers1(to, 0, constants, (stages).constants, (stages).first, \
                                                              (stages).count); \
        } \
        if (resources > 0) { \
            ID3D11DeviceContext1_##Stage##SetShaderResources(to, 0, resources, (stages).resources); \
        } \
        if (samplers > 0) { \
            ID3D11DeviceContext1_##Stage##SetSamplers(to, 0, samplers, (stages).samplers); \
        } \
    } while (0)

/// Onto a context with nothing bound, each array's slots up to the last one in use; onto any other, all the slots
/// read, so none keeps what `to` had bound there.
void wsmod_d3d11_full_state_write(const WSModD3D11FullState* state, ID3D11DeviceContext1* to,
                                  const WSModD3D11FullStateOnto onto) {
    // the cast drops const for D3D11's arrays, which it only reads
    WSModD3D11FullState* kept = (WSModD3D11FullState*)state;
    StageState* stages = kept->stages;
    const bool all = onto != WSMOD_D3D11_FULL_STATE_ONTO_EMPTY;

    // the targets before the textures: D3D11 unbinds a texture that is bound as a target (a pass of ours may have
    // drawn into one the state has as a texture), so a texture bound first could be undone by the targets
    ID3D11DeviceContext1_OMSetRenderTargets(to, all ? TARGET_SLOTS : kept->targets_used, kept->targets,
                                            kept->depth_target);

    ID3D11DeviceContext1_VSSetShader(to, (ID3D11VertexShader*)stages[VS].shader, stages[VS].instances,
                                     stages[VS].instance_count);
    WRITE_STAGE(to, stages[VS], VS, all);
    ID3D11DeviceContext1_HSSetShader(to, (ID3D11HullShader*)stages[HS].shader, stages[HS].instances,
                                     stages[HS].instance_count);
    WRITE_STAGE(to, stages[HS], HS, all);
    ID3D11DeviceContext1_DSSetShader(to, (ID3D11DomainShader*)stages[DS].shader, stages[DS].instances,
                                     stages[DS].instance_count);
    WRITE_STAGE(to, stages[DS], DS, all);
    ID3D11DeviceContext1_GSSetShader(to, (ID3D11GeometryShader*)stages[GS].shader, stages[GS].instances,
                                     stages[GS].instance_count);
    WRITE_STAGE(to, stages[GS], GS, all);
    ID3D11DeviceContext1_PSSetShader(to, (ID3D11PixelShader*)stages[PS].shader, stages[PS].instances,
                                     stages[PS].instance_count);
    WRITE_STAGE(to, stages[PS], PS, all);

    const UINT vertices = all ? VERTEX_SLOTS : kept->vertices_used;
    ID3D11DeviceContext1_IASetInputLayout(to, kept->layout);
    if (vertices > 0) {
        ID3D11DeviceContext1_IASetVertexBuffers(to, 0, vertices, kept->vertices, kept->strides, kept->offsets);
    }
    ID3D11DeviceContext1_IASetIndexBuffer(to, kept->indices, kept->index_format, kept->index_offset);
    ID3D11DeviceContext1_IASetPrimitiveTopology(to, kept->topology);

    ID3D11DeviceContext1_RSSetState(to, kept->rasterizer);
    ID3D11DeviceContext1_RSSetViewports(to, kept->viewport_count, kept->viewports);
    ID3D11DeviceContext1_RSSetScissorRects(to, kept->scissor_count, kept->scissors);

    ID3D11DeviceContext1_OMSetBlendState(to, kept->blend, kept->blend_factor, kept->sample_mask);
    ID3D11DeviceContext1_OMSetDepthStencilState(to, kept->depth, kept->stencil_ref);

    ID3D11DeviceContext1_SetPredication(to, kept->predicate, kept->predicate_value);
}
