// cmaa2_passes.c - see cmaa2_passes.h
//
// The buffers' sizes and the order of the dispatches are those of CMAA2's own Direct3D 11 sample (vaCMAA2DX11.cpp).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmaa2_passes.h"

#include "cmaa2_shaders.h"
#include "fold.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/log.h"

#include <stdint.h>

/// CMAA2.hlsl's slots: t0 for the picture, u0 to u7 as below; and t10 for the result in the game's draw.
static constexpr UINT UAV_COUNT = 8;
static constexpr UINT RESULT_SLOT = 10;
static constexpr UINT FOLD_SLOT = 11; ///< fold.hlsl's, of constants.
static constexpr WSModD3D11PassSlots TAKE_SLOTS = {.textures = {0, 1}};
/// Pixels to a side one group of its first shader works out: 14 by 14 blocks of 2 by 2.
static constexpr UINT EDGES_GROUP_PIXELS = 28;

/// What CMAA2 writes, by its slot.
typedef enum {
    UAV_COLOR,
    UAV_EDGES,
    UAV_CANDIDATES,
    UAV_BLEND_LOCATIONS,
    UAV_BLEND_ITEMS,
    UAV_BLEND_HEADS,
    UAV_CONTROL,
    UAV_ARGUMENTS,
} Uav;

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1;

/// What the passes run with.
static struct {
    bool tried;
    bool made; ///< All of it.
    WSModD3D11Fullscreen fullscreen;
    ID3D11PixelShader* take[2]; ///< This and the next two: for a picture up to white, and one that goes past it.
    ID3D11PixelShader* give[2];
    ID3D11PixelShader* give_soft[2];
    ID3D11Buffer* fold; ///< A WSModFold.
    ID3D11ComputeShader* edges;
    ID3D11ComputeShader* arguments;
    ID3D11ComputeShader* candidates;
    ID3D11ComputeShader* apply;
} g_objects;

/// What depends on the picture's size.
static struct {
    UINT width; ///< 0: there is none.
    UINT height;
    bool failed; ///< At this size.
    ID3D11RenderTargetView* target; ///< The three views of the picture's copy: to draw it,
    ID3D11ShaderResourceView* as_light; ///< for CMAA2,
    ID3D11ShaderResourceView* as_stored; ///< and for the game's draw.
    ID3D11UnorderedAccessView* uavs[UAV_COUNT];
    ID3D11Buffer* arguments; ///< Behind uavs[UAV_ARGUMENTS].
} g_sized;

static bool g_past_white; ///< The picture worked on goes past it,
static float g_brightest; ///< and this is what g_objects.fold is for.
static ID3D11ShaderResourceView* g_was_bound; ///< At RESULT_SLOT, with a reference, during the game's draw.

/// Makes one of the pixel shaders.
///
/// @param bytecode  Its bytecode.
/// @param size      Its size in bytes.
/// @param shader    Receives it.
/// @return False if it could not be made.
static bool make_pixel_shader(const void* bytecode, const SIZE_T size, ID3D11PixelShader** shader) {
    return SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, bytecode, size, shader));
}

/// Makes the buffer of how the picture is folded.
///
/// @return False if it could not be made.
static bool make_fold() {
    static_assert(sizeof(WSModFold) == 16);
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = sizeof(WSModFold), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    return SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &desc, nullptr, &g_objects.fold));
}

/// Makes the shaders, the first time.
///
/// @return False if one could not be made, now or then (logged once).
static bool make_objects() {
    if (g_objects.tried) {
        return g_objects.made;
    }
    g_objects.tried = true;
    g_objects.made = wsmod_d3d11_fullscreen_make(g_device, &g_objects.fullscreen) &&
        make_fold() &&
        make_pixel_shader(cmaa2_take_ps, sizeof cmaa2_take_ps, &g_objects.take[0]) &&
        make_pixel_shader(cmaa2_take_wide_ps, sizeof cmaa2_take_wide_ps, &g_objects.take[1]) &&
        make_pixel_shader(cmaa2_give_ps, sizeof cmaa2_give_ps, &g_objects.give[0]) &&
        make_pixel_shader(cmaa2_give_wide_ps, sizeof cmaa2_give_wide_ps, &g_objects.give[1]) &&
        make_pixel_shader(cmaa2_give_soft_ps, sizeof cmaa2_give_soft_ps, &g_objects.give_soft[0]) &&
        make_pixel_shader(cmaa2_give_soft_wide_ps, sizeof cmaa2_give_soft_wide_ps, &g_objects.give_soft[1]) &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, cmaa2_edges_cs, sizeof cmaa2_edges_cs, nullptr,
            &g_objects.edges)) &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, cmaa2_arguments_cs, sizeof cmaa2_arguments_cs, nullptr,
            &g_objects.arguments)) &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, cmaa2_candidates_cs, sizeof cmaa2_candidates_cs,
            nullptr, &g_objects.candidates)) &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, cmaa2_apply_cs, sizeof cmaa2_apply_cs, nullptr,
            &g_objects.apply));
    if (!g_objects.made) {
        wsmod_log("cmaa2: could not make the shaders: the game's FXAA stays");
    }
    return g_objects.made;
}

/// Makes a buffer CMAA2 writes.
///
/// @param stride   The bytes of one element.
/// @param count    How many.
/// @param raw      Read and written as bytes, not elements.
/// @param more     More D3D11_RESOURCE_MISC_FLAGs.
/// @param uav      Receives its view.
/// @param buffer   Receives the buffer, with a reference; may be nullptr.
/// @return False if it could not be made.
static bool make_buffer(const UINT stride, const UINT count, const bool raw, const UINT more,
                        ID3D11UnorderedAccessView** uav, ID3D11Buffer** buffer) {
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = stride * count, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
            .MiscFlags = more | (raw
                                     ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS
                                     : D3D11_RESOURCE_MISC_BUFFER_STRUCTURED),
            .StructureByteStride = raw ? 0 : stride,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {
            .Format = raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN,
            .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {.NumElements = count, .Flags = raw ? D3D11_BUFFER_UAV_FLAG_RAW : 0},
        };
    static constexpr uint32_t NOTHING[16] = {}; // the counters start at 0
    const D3D11_SUBRESOURCE_DATA zeros = {.pSysMem = NOTHING};
    ID3D11Buffer* made = nullptr;
    const bool ok = SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &desc, raw ? &zeros : nullptr, &made)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)made, &view, uav));
    if (ok && buffer) {
        *buffer = made;
    }
    else {
        WSMOD_RELEASE(made);
    }
    return ok;
}

/// Makes a texture CMAA2 writes.
///
/// @param format  Its format.
/// @param width   Its width, in texels.
/// @param height  Its height.
/// @param uav     Receives its view.
/// @return False if it could not be made.
static bool make_written(const DXGI_FORMAT format, const UINT width, const UINT height,
                         ID3D11UnorderedAccessView** uav) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc.Count = 1,
            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        };
    ID3D11Texture2D* texture = nullptr;
    const bool made = SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &texture)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)texture, nullptr, uav));
    WSMOD_RELEASE(texture);
    return made;
}

/// The format CMAA2 keeps its edges in: a byte for two pixels, if shaders can read such a texture they also write.
/// Every device can with 32 bits, at most four times the memory; not all with 8.
///
/// @return The format.
static DXGI_FORMAT edges_format() {
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 bytes = {.InFormat = DXGI_FORMAT_R8_UINT};
    const HRESULT asked = ID3D11Device_CheckFeatureSupport(g_device, D3D11_FEATURE_FORMAT_SUPPORT2, &bytes,
                                                           sizeof bytes);
    const bool readable = SUCCEEDED(asked) &&
        (bytes.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD) != 0;
    return readable ? DXGI_FORMAT_R8_UINT : DXGI_FORMAT_R32_UINT;
}

/// Makes the texture the game's picture is copied into, and its four views.
///
/// @param width   Its width, in pixels.
/// @param height  Its height.
/// @return False if something could not be made.
static bool make_copy(const UINT width, const UINT height) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_TYPELESS,
            .SampleDesc.Count = 1, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
        };
    const D3D11_RENDER_TARGET_VIEW_DESC target = {
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
    const D3D11_SHADER_RESOURCE_VIEW_DESC light = {
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D.MipLevels = 1,
        };
    const D3D11_SHADER_RESOURCE_VIEW_DESC stored = {
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D.MipLevels = 1,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC written = {
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D,
        };
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &texture))) {
        return false;
    }
    ID3D11Resource* resource = (ID3D11Resource*)texture;
    const bool made =
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, resource, &target, &g_sized.target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, resource, &light, &g_sized.as_light)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, resource, &stored, &g_sized.as_stored)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, resource, &written, &g_sized.uavs[UAV_COLOR]));
    WSMOD_RELEASE(texture);
    return made;
}

/// Gives back what depends on the size.
static void drop_sized() {
    WSMOD_RELEASE_CLEAR(g_sized.target);
    WSMOD_RELEASE_CLEAR(g_sized.as_light);
    WSMOD_RELEASE_CLEAR(g_sized.as_stored);
    WSMOD_RELEASE_CLEAR(g_sized.arguments);
    for (UINT i = 0; i < UAV_COUNT; i++) {
        WSMOD_RELEASE_CLEAR(g_sized.uavs[i]);
    }
}

/// Makes what depends on the size, if there is none of this one.
///
/// @param width   The picture's width, in pixels.
/// @param height  Its height.
/// @return False if something could not be made (logged once for each size).
static bool make_sized(const UINT width, const UINT height) {
    if (g_sized.width == width && g_sized.height == height) {
        return !g_sized.failed;
    }
    drop_sized();
    g_sized.width = width;
    g_sized.height = height;
    const UINT pixels = width * height;
    ID3D11UnorderedAccessView** uavs = g_sized.uavs;
    g_sized.failed = !make_copy(width, height) ||
        !make_written(edges_format(), (width + 1) / 2, height, &uavs[UAV_EDGES]) ||
        !make_written(DXGI_FORMAT_R32_UINT, (width + 1) / 2, (height + 1) / 2, &uavs[UAV_BLEND_HEADS]) ||
        !make_buffer(4, pixels / 4, false, 0, &uavs[UAV_CANDIDATES], nullptr) ||
        !make_buffer(4, (pixels + 3) / 6, false, 0, &uavs[UAV_BLEND_LOCATIONS], nullptr) ||
        !make_buffer(8, pixels / 2, false, 0, &uavs[UAV_BLEND_ITEMS], nullptr) ||
        !make_buffer(4, 16, true, 0, &uavs[UAV_CONTROL], nullptr) ||
        !make_buffer(4, 4, true, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, &uavs[UAV_ARGUMENTS], &g_sized.arguments);
    if (g_sized.failed) {
        drop_sized();
        wsmod_log("cmaa2: could not make the buffers for %ux%u: the game's FXAA stays", width, height);
        return false;
    }
    wsmod_log("cmaa2: runs in place of the game's FXAA, %ux%u", width, height);
    return true;
}

/// Keeps both; what they are for is made at the first picture.
void wsmod_cmaa2_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1) {
    g_device = device;
    g_context1 = context1;
}

/// Runs a compute shader.
///
/// @param context  The immediate context.
/// @param shader   The shader.
/// @param x        Groups across; 0: as many as the arguments buffer says.
/// @param y        Groups down.
static void run(ID3D11DeviceContext* context, ID3D11ComputeShader* shader, const UINT x, const UINT y) {
    ID3D11DeviceContext_CSSetShader(context, shader, nullptr, 0);
    if (x == 0) {
        ID3D11DeviceContext_DispatchIndirect(context, g_sized.arguments, 0);
    }
    else {
        ID3D11DeviceContext_Dispatch(context, x, y, 1);
    }
}

/// CMAA2's four steps on the copy. The game's compute bindings are taken and put back.
///
/// @param context  The immediate context.
static void run_all(ID3D11DeviceContext* context) {
    ID3D11ComputeShader* shader = nullptr;
    ID3D11ShaderResourceView* texture = nullptr;
    ID3D11UnorderedAccessView* uavs[UAV_COUNT] = {};
    ID3D11DeviceContext_CSGetShader(context, &shader, nullptr, nullptr);
    ID3D11DeviceContext_CSGetShaderResources(context, 0, 1, &texture);
    ID3D11DeviceContext_CSGetUnorderedAccessViews(context, 0, UAV_COUNT, uavs);

    // the copy is read by the first steps and written by the last: never both at once
    ID3D11UnorderedAccessView* ours[UAV_COUNT];
    for (UINT i = 0; i < UAV_COUNT; i++) {
        ours[i] = i == UAV_COLOR ? nullptr : g_sized.uavs[i];
    }
    ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, UAV_COUNT, ours, nullptr);
    ID3D11DeviceContext_CSSetShaderResources(context, 0, 1, &g_sized.as_light);
    run(context, g_objects.edges, (g_sized.width + EDGES_GROUP_PIXELS - 1) / EDGES_GROUP_PIXELS,
        (g_sized.height + EDGES_GROUP_PIXELS - 1) / EDGES_GROUP_PIXELS);
    run(context, g_objects.arguments, 2, 1); // 2 by 1 is for the candidates, 1 by 2 for the pixels to write
    run(context, g_objects.candidates, 0, 0);
    run(context, g_objects.arguments, 1, 2);
    ID3D11ShaderResourceView* const none = nullptr;
    ID3D11DeviceContext_CSSetShaderResources(context, 0, 1, &none);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(context, UAV_COLOR, 1, &g_sized.uavs[UAV_COLOR], nullptr);
    run(context, g_objects.apply, 0, 0);

    ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, UAV_COUNT, uavs, nullptr);
    ID3D11DeviceContext_CSSetShaderResources(context, 0, 1, &texture);
    ID3D11DeviceContext_CSSetShader(context, shader, nullptr, 0);
    WSMOD_RELEASE(shader);
    WSMOD_RELEASE(texture);
    for (UINT i = 0; i < UAV_COUNT; i++) {
        WSMOD_RELEASE(uavs[i]);
    }
}

/// Has the shaders fold the picture for the monitor. It stays bound: no shader of the game's reads that slot.
///
/// @param context    The immediate context.
/// @param brightest  How bright the monitor is; 1: nothing is folded.
static void bind_fold(ID3D11DeviceContext* context, const float brightest) {
    if (brightest <= 1.0f) {
        return;
    }
    if (brightest != g_brightest) {
        const WSModFold fold = wsmod_fold_for(brightest);
        ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_objects.fold, 0, nullptr, &fold, 0, 0);
        g_brightest = brightest;
    }
    ID3D11DeviceContext_PSSetConstantBuffers(context, FOLD_SLOT, 1, &g_objects.fold);
}

/// The picture into the copy, then CMAA2 on that.
bool wsmod_cmaa2_passes_work_out(ID3D11DeviceContext* context, ID3D11ShaderResourceView* picture, const UINT width,
                                 const UINT height, const float brightest) {
    g_past_white = brightest > 1.0f;
    if (!g_device || !make_objects() || !make_sized(width, height)) {
        return false;
    }
    bind_fold(context, brightest);
    WSModD3D11PassState state;
    wsmod_d3d11_pass_state_save(context, g_context1, &TAKE_SLOTS, &state);
    wsmod_d3d11_fullscreen_bind(context, &g_objects.fullscreen, width, height);
    ID3D11DeviceContext_OMSetBlendState(context, nullptr, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
    wsmod_d3d11_set_targets(context, 1, &g_sized.target, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(context, 0, 1, &picture);
    ID3D11DeviceContext_PSSetShader(context, g_objects.take[g_past_white], nullptr, 0);
    wsmod_d3d11_fullscreen_draw(context);
    wsmod_d3d11_pass_state_restore(context, g_context1, &state);
    run_all(context);
    return true;
}

/// The copy, as stored.
ID3D11ShaderResourceView* wsmod_cmaa2_passes_result() {
    return g_sized.as_stored;
}

/// The result at RESULT_SLOT; the game's own at t0.
ID3D11PixelShader* wsmod_cmaa2_passes_bind(ID3D11DeviceContext* context, ID3D11ShaderResourceView* result,
                                           const bool soft) {
    ID3D11DeviceContext_PSGetShaderResources(context, RESULT_SLOT, 1, &g_was_bound);
    ID3D11DeviceContext_PSSetShaderResources(context, RESULT_SLOT, 1, &result);
    return soft ? g_objects.give_soft[g_past_white] : g_objects.give[g_past_white];
}

/// What bind took. The copy is bound nowhere then, as the next frame draws into it.
void wsmod_cmaa2_passes_unbind(ID3D11DeviceContext* context) {
    ID3D11DeviceContext_PSSetShaderResources(context, RESULT_SLOT, 1, &g_was_bound);
    WSMOD_RELEASE_CLEAR(g_was_bound);
}
