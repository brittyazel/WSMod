// shadow_lighting.c - the copy of the lighting's cb1 (see shadow_lighting.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_lighting.h"

#include "shadow_lighting_shaders.h"
#include "shadow_sizes.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/compute_state.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/log.h"

/// cb1[0..14]; a constant buffer's size must be a multiple of 16 bytes, as it is.
static constexpr UINT ROWS = WSMOD_LIGHT_ROWS;
/// The pixel shader's slot of the lighting's constants.
static constexpr UINT SLOT = 1;

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none

static struct {
    bool made;
    bool broken; // making something failed: the game's shadow stays from then on
    ID3D11ComputeShader* shader;
    ID3D11Buffer* raw; // what the compute pass writes
    ID3D11UnorderedAccessView* raw_view;
    ID3D11Buffer* unshadowed; // the constant buffer the draws get: the copy of raw
} g_res;

static bool g_swapped;
static WSModD3D11ConstantBinding g_saved; // the game's cb1, its buffer with a reference

/// Makes the shader and the buffers, once.
///
/// @return False if they could not be made, now or before.
static bool make_objects() {
    if (g_res.made) {
        return !g_res.broken;
    }
    g_res.made = true;
    const D3D11_BUFFER_DESC raw = {
            .ByteWidth = ROWS * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC raw_view = {
            .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {.FirstElement = 0, .NumElements = ROWS * 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
        };
    const D3D11_BUFFER_DESC rows = {
            .ByteWidth = ROWS * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const bool made = ID3D11Device_GetFeatureLevel(g_device) >= D3D_FEATURE_LEVEL_11_0 && // for compute shaders
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, shadows_unshadowed_cs, sizeof shadows_unshadowed_cs,
            nullptr, &g_res.shader)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &raw, nullptr, &g_res.raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_res.raw, &raw_view,
            &g_res.raw_view)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &rows, nullptr, &g_res.unshadowed));
    if (!made) {
        wsmod_log("shadows: could not make what leaves the game's lookup out; the game's shadows stay");
        g_res.broken = true;
        WSMOD_RELEASE_CLEAR(g_res.shader);
        WSMOD_RELEASE_CLEAR(g_res.raw_view);
        WSMOD_RELEASE_CLEAR(g_res.raw);
        WSMOD_RELEASE_CLEAR(g_res.unshadowed);
    }
    return made;
}

/// Keeps both.
void wsmod_shadow_lighting_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1) {
    g_device = device;
    g_context1 = context1;
}

/// The compute pass, with the compute stage's state put back after it, then the copy.
bool wsmod_shadow_lighting_make(ID3D11DeviceContext* context) {
    if (!make_objects()) {
        return false;
    }
    WSModD3D11ConstantBinding game;
    wsmod_d3d11_constants_get(context, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, SLOT, &game);
    if (!game.buffer) {
        return false;
    }
    constexpr WSModD3D11ComputeSlots slots = {.constants = 1, .views = 1};
    WSModD3D11ComputeState saved;
    wsmod_d3d11_compute_state_save(context, g_context1, &slots, &saved);
    ID3D11DeviceContext_CSSetShader(context, g_res.shader, nullptr, 0);
    wsmod_d3d11_constants_set(context, g_context1, WSMOD_D3D11_CONSTANTS_COMPUTE, 0, &game);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, 1, &g_res.raw_view, nullptr);
    ID3D11DeviceContext_Dispatch(context, 1, 1, 1);
    wsmod_d3d11_compute_state_restore(context, g_context1, &saved);
    ID3D11Buffer_Release(game.buffer);
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource*)g_res.unshadowed, (ID3D11Resource*)g_res.raw);
    return true;
}

/// Swaps the slot's binding.
void wsmod_shadow_lighting_bind(ID3D11DeviceContext* context) {
    wsmod_d3d11_constants_get(context, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, SLOT, &g_saved);
    ID3D11DeviceContext_PSSetConstantBuffers(context, SLOT, 1, &g_res.unshadowed);
    g_swapped = true;
}

/// Swaps it back.
void wsmod_shadow_lighting_after_draw(ID3D11DeviceContext* context) {
    if (g_swapped) {
        wsmod_d3d11_constants_set(context, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, SLOT, &g_saved);
        WSMOD_RELEASE_CLEAR(g_saved.buffer);
        g_swapped = false;
    }
}
