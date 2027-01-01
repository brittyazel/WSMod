// test_last_frame.c - test of `cmaa2`'s `last_frame`: which frame is read, which is drawn, and when the last is of use
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods the pass calls,
// on objects that are only told apart. What the shader makes of it is not tested here.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "graphics/cmaa2/last_frame.h"
#include "platform/d3d11/fullscreen.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/pass_state.h"
#include "platform/d3d11/textures.h"

#include <string.h>

/// A stand-in object: its methods first, as Direct3D's.
typedef struct Thing {
    const void* methods;
    int references;
    int texture; ///< Which one a view is of.
} Thing;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11ShaderResourceViewVtbl g_thing_methods; ///< AddRef and Release are where every object has them.
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_things[64];
static size_t g_thing_count;
static int g_textures;
static bool g_no_room; ///< Textures cannot be made.

// what the pass had bound as it drew
static const Thing* g_read[4];
static const Thing* g_target;
static float g_constants[20]; ///< Three rows of four, the size, the depth's two, whether the last is of use, ...
static int g_drawn;
static int g_saved; ///< Saves without a restore.

/// A new stand-in.
///
/// @param out  Receives it, with a reference.
static void make(void* out) {
    Thing* thing = &g_things[g_thing_count];
    g_thing_count++;
    *thing = (Thing){.methods = &g_thing_methods, .references = 1};
    memcpy(out, &thing, sizeof thing);
}

/// Gives a reference back.
static ULONG STDMETHODCALLTYPE release(ID3D11ShaderResourceView* object) {
    Thing* thing = (Thing*)object;
    CHECK(thing->references > 0);
    thing->references--;
    return (ULONG)thing->references;
}

/// The sampler.
static HRESULT STDMETHODCALLTYPE create_sampler([[maybe_unused]] ID3D11Device* device,
                                                [[maybe_unused]] const D3D11_SAMPLER_DESC* desc,
                                                ID3D11SamplerState** sampler) {
    make(sampler);
    return S_OK;
}

/// The constants' buffer.
static HRESULT STDMETHODCALLTYPE create_buffer([[maybe_unused]] ID3D11Device* device, const D3D11_BUFFER_DESC* desc,
                                               [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* initial,
                                               ID3D11Buffer** buffer) {
    CHECK(desc->ByteWidth == sizeof g_constants);
    make(buffer);
    return S_OK;
}

/// Keeps the constants.
static void STDMETHODCALLTYPE update([[maybe_unused]] ID3D11DeviceContext* context,
                                     [[maybe_unused]] ID3D11Resource* resource,
                                     [[maybe_unused]] UINT part, [[maybe_unused]] const D3D11_BOX* box,
                                     const void* data, [[maybe_unused]] UINT row, [[maybe_unused]] UINT slice) {
    CHECK(g_saved == 1);
    memcpy(g_constants, data, sizeof g_constants);
}

/// Notes the textures.
static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView* const* views) {
    CHECK(first == 0 && count == 4);
    memcpy(g_read, views, sizeof g_read);
}

/// Not looked at.
static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                            [[maybe_unused]] UINT count,
                                            [[maybe_unused]] ID3D11Buffer* const* buffers) {}

/// Not looked at.
static void STDMETHODCALLTYPE set_samplers([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                           [[maybe_unused]] UINT count,
                                           [[maybe_unused]] ID3D11SamplerState* const* samplers) {}

/// Not looked at.
static void STDMETHODCALLTYPE set_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                         [[maybe_unused]] ID3D11PixelShader* shader,
                                         [[maybe_unused]] ID3D11ClassInstance* const* classes,
                                         [[maybe_unused]] UINT count) {}

/// The light is written whole, not over what is there.
static void STDMETHODCALLTYPE set_blend([[maybe_unused]] ID3D11DeviceContext* context, ID3D11BlendState* state,
                                        [[maybe_unused]] const FLOAT factor[4], [[maybe_unused]] UINT mask) {
    CHECK(state == nullptr);
}

// what the pass has of WSMod's own

bool wsmod_d3d11_fullscreen_make([[maybe_unused]] ID3D11Device* device,
                                 [[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {
    return true;
}

void wsmod_d3d11_fullscreen_bind([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] const WSModD3D11Fullscreen* fullscreen, [[maybe_unused]] UINT width,
                                 [[maybe_unused]] UINT height) {}

void wsmod_d3d11_fullscreen_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    CHECK(g_saved == 1);
    g_drawn++;
}

HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const void* bytecode,
                                        [[maybe_unused]] SIZE_T size, ID3D11PixelShader** shader) {
    make(shader);
    return S_OK;
}

void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                             ID3D11RenderTargetView* const* targets, ID3D11DepthStencilView* depth) {
    CHECK(count == 1 && !depth);
    g_target = (Thing*)targets[0];
}

bool wsmod_d3d11_make_drawn([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] DXGI_FORMAT format,
                            [[maybe_unused]] UINT width, [[maybe_unused]] UINT height, ID3D11RenderTargetView** target,
                            ID3D11ShaderResourceView** view) {
    if (g_no_room) {
        return false;
    }
    make(target);
    make(view);
    g_textures++;
    ((Thing*)*target)->texture = g_textures;
    ((Thing*)*view)->texture = g_textures;
    return true;
}

void wsmod_d3d11_pass_state_save([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] ID3D11DeviceContext1* c1,
                                 const WSModD3D11PassSlots* slots, [[maybe_unused]] WSModD3D11PassState* state) {
    CHECK(slots->textures.count == 4 && slots->constants.count == 1 && slots->samplers.count == 1);
    g_saved++;
}

void wsmod_d3d11_pass_state_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                    [[maybe_unused]] ID3D11DeviceContext1* c1,
                                    [[maybe_unused]] WSModD3D11PassState* state) {
    g_saved--;
}

static Thing g_picture = {.texture = -1};
static Thing g_depth = {.texture = -2};
static Thing g_drawn_picture = {.texture = -3};
static bool g_past_white; ///< The picture mixed goes past white.

/// Mixes a frame.
///
/// @param width    Its width.
/// @param follows  Whether the last one is of use.
/// @return Which texture came of it; 0 if none did.
static int mix(const UINT width, const bool follows) {
    const WSModFrameMix frame = {
            .picture = (ID3D11ShaderResourceView*)&g_picture, .depth = (ID3D11ShaderResourceView*)&g_depth,
            .drawn = (ID3D11ShaderResourceView*)&g_drawn_picture, .past_white = g_past_white,
            .depth_of = {1.5f, -0.25f}, .width = width, .height = 50, .follows = follows,
            .rows = {{1.0f, 2.0f, 3.0f, 4.0f}, {5.0f}, {9.0f, 0.0f, 0.0f, 12.0f}},
        };
    const int drawn = g_drawn;
    const Thing* result = (Thing*)wsmod_last_frame_mix((ID3D11DeviceContext*)&g_context, &frame);
    CHECK(g_saved == 0 && g_drawn == drawn + (result ? 1 : 0));
    if (!result) {
        return 0;
    }
    // it is what was drawn, from the picture and the other of the two
    CHECK(result->texture == g_target->texture && g_read[0] == &g_picture && g_read[2] == &g_depth);
    CHECK(g_read[1]->texture != g_target->texture && g_read[1]->texture > 0);
    CHECK(g_constants[0] == 1.0f && g_constants[3] == 4.0f && g_constants[4] == 5.0f && g_constants[11] == 12.0f);
    CHECK(g_constants[12] == (float)width && g_constants[13] == 50.0f);
    CHECK(g_read[3] == &g_drawn_picture && g_constants[18] == (g_past_white ? 1.0f : 0.0f));
    CHECK(g_constants[14] == 1.5f && g_constants[15] == -0.25f);
    return result->texture;
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_device_methods.CreateSamplerState = create_sampler;
    g_device_methods.CreateBuffer = create_buffer;
    g_context_methods.UpdateSubresource = update;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.PSSetConstantBuffers = set_constants;
    g_context_methods.PSSetSamplers = set_samplers;
    g_context_methods.PSSetShader = set_shader;
    g_context_methods.OMSetBlendState = set_blend;
    g_thing_methods.Release = release;

    CHECK(mix(100, true) == 0); // no device yet
    wsmod_last_frame_device_made((ID3D11Device*)&g_device, nullptr);
    const int first = mix(100, true);
    CHECK(first != 0 && g_constants[16] == 0.0f); // there is no last frame, whatever is said
    int last = first;
    for (int frame = 0; frame < 5; frame++) {
        const bool follows = frame != 2;
        const int next = mix(100, follows);
        CHECK(next != last && g_read[1]->texture == last && g_constants[16] == (follows ? 1.0f : 0.0f));
        last = next;
    }
    CHECK(g_textures == 2);

    // another size has frames of its own, the others are given back, and it starts anew
    const Thing* old = g_read[1];
    CHECK(mix(120, true) > 2 && g_constants[16] == 0.0f && g_textures == 4 && old->references == 0);
    CHECK(mix(120, true) > 2 && g_constants[16] == 1.0f);
    // one that goes past white is folded: what was kept of another is of no use to it, nor the other way around
    g_past_white = true;
    CHECK(mix(120, true) > 4 && g_constants[16] == 0.0f && g_textures == 6);
    CHECK(mix(120, true) > 4 && g_constants[16] == 1.0f && g_textures == 6);
    g_past_white = false;
    CHECK(mix(120, true) > 6 && g_constants[16] == 0.0f && g_textures == 8);

    // without room there is none, said once, until the size changes
    g_no_room = true;
    CHECK(mix(140, true) == 0 && mix(140, true) == 0 && stand_in_log_count() == 1);
    g_no_room = false;
    CHECK(mix(140, true) == 0 && mix(100, true) != 0 && g_constants[16] == 0.0f);
    return check_report();
}
