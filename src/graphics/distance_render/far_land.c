// far_land.c - see far_land.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_land.h"

#include "distance_render_shaders.h"
#include "haze.h"
#include "land_ground.h"
#include "land_patches.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/predication.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/game/outdoor_light.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../utils/dxbc.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/// The variants' DXBC checksums.
static const uint8_t CHECKSUMS[][WSMOD_DXBC_CHECKSUM_SIZE] = {
        {0xd3, 0x22, 0xe1, 0xbd, 0x56, 0xdc, 0xcb, 0x30, 0xdd, 0x70, 0xfb, 0xab, 0x90, 0xc1, 0x3f, 0x52},
        {0x6a, 0x25, 0x3f, 0x85, 0xe0, 0x2c, 0xfd, 0xc5, 0x96, 0x53, 0x8f, 0x8d, 0x13, 0x8c, 0xf8, 0xc7},
        {0xb6, 0xbe, 0x55, 0x4a, 0x39, 0xeb, 0x1b, 0x50, 0x79, 0xe4, 0x60, 0x70, 0xfe, 0xc1, 0x66, 0x80},
        {0x9f, 0x0b, 0x99, 0xda, 0x79, 0x33, 0x84, 0x4d, 0xcf, 0xb8, 0xca, 0x6d, 0x0b, 0xe4, 0x2d, 0x9f},
        {0x92, 0x50, 0x4a, 0xc4, 0xa4, 0x50, 0xfa, 0x6c, 0x3e, 0xd5, 0xab, 0xf2, 0x71, 0xb4, 0xd7, 0x10},
        {0x83, 0x7c, 0x93, 0xc6, 0x52, 0x1f, 0x4d, 0x2b, 0x85, 0xab, 0x8b, 0xf5, 0xc4, 0x85, 0x3b, 0xff},
    };

/// distance_render.hlsl's cbuffer Land.
typedef struct {
    float sky[9][4];
    float sun[4];
    float to_sun[4];
    float light_axes[3][4];
    float middle[4];
    float haze[4];
    float to_clip[4][4];
    float eye[4];
    float axes[3][4];
    float view[4];
    float screen[4];
} FarLandConstants;
static_assert(sizeof(FarLandConstants) % 16 == 0, "a constant buffer is whole rows of four floats");
static_assert(sizeof(WSModPatches) % 16 == 0 && offsetof(WSModPatches, patches) % 16 == 0);

// The shaders' registers: ones none of the game's shaders use, so nothing has to be put back there.
static constexpr UINT PATCHES_SLOT = 10;
static constexpr UINT CONSTANTS_SLOT = 11;
static constexpr UINT GROUND_SLOT = 20;
static constexpr UINT DEPTH_SLOT = 25;
static constexpr UINT SEEN_SLOT = 26;
static constexpr UINT SEEN_DEPTH_SLOT = 27;
static constexpr UINT SAMPLERS_SLOT = 14;

/// Where a scene has the point its distances are measured from (three floats).
static constexpr size_t SCENE_MIDDLE = 0x360;

/// The pixel shaders, in the order they are used in.
typedef enum { SHADER_NEARER, SHADER_LAND, SHADER_BLEND, SHADER_SHAPE, SHADERS } Shader;

static ID3D11DeviceContext* g_context; ///< The game's immediate context, which it keeps for as long as it runs.
static ID3D11DeviceContext1* g_context1;
static WSModD3D11Fullscreen g_fullscreen;
static ID3D11VertexShader* g_land_vertex;
static ID3D11PixelShader* g_shaders[SHADERS];
static ID3D11Buffer* g_constants;
static ID3D11Buffer* g_patches;
static ID3D11SamplerState* g_samplers[2];
static ID3D11DepthStencilState* g_always; ///< Writes the depth whatever there is.
static ID3D11DepthStencilState* g_nearest; ///< Draws what is nearer, and writes its depth.
static ID3D11BlendState* g_blending; ///< Over what is there; the alpha is 1 where the land is whole.

// The land's picture and its depth, as large as the game's, and a view of the game's depth.
static ID3D11RenderTargetView* g_picture_target;
static ID3D11ShaderResourceView* g_picture;
static ID3D11DepthStencilView* g_picture_depth;
static ID3D11ShaderResourceView* g_picture_depth_view;
static ID3D11ShaderResourceView* g_world_depth;
static UINT g_width;
static UINT g_height;
static bool g_failed; ///< They cannot be made for that size.

static bool g_ready; ///< All of the above it was made.
static bool g_begun; ///< This frame's first draw of the far land was.
static bool g_drawn; ///< And our land with it.
static bool g_empty; ///< But nothing of it shows: there is no picture of it in this frame.
static bool g_blended;
static bool g_land; ///< Our land was drawn, or hidden, when the game last drew its own.
static ID3D11ShaderResourceView* const* g_ground; ///< The ground's textures.
static ID3D11RenderTargetView* g_light; ///< What it goes into; held until the frame ends.

/// Compares the checksum with the known ones.
bool wsmod_is_far_land_shader(const void* bytecode, const size_t size) {
    return wsmod_dxbc_which(bytecode, size, CHECKSUMS, sizeof CHECKSUMS / sizeof CHECKSUMS[0]) >= 0;
}

/// Makes a buffer of constants that is written anew each frame.
///
/// @param device  The device.
/// @param size    Its size in bytes.
/// @param buffer  Receives it.
/// @return What Direct3D returned.
static HRESULT make_buffer(ID3D11Device* device, const size_t size, ID3D11Buffer** buffer) {
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = (UINT)size, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
            .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
        };
    return ID3D11Device_CreateBuffer(device, &desc, nullptr, buffer);
}

/// Makes the states.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_states(ID3D11Device* device) {
    D3D11_SAMPLER_DESC sampler = {
            .Filter = D3D11_FILTER_ANISOTROPIC, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
            .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 4,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    HRESULT hr = ID3D11Device_CreateSamplerState(device, &sampler, &g_samplers[0]);
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateSamplerState(device, &sampler, &g_samplers[1]);
    }
    D3D11_DEPTH_STENCIL_DESC depth = {
            .DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS,
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilState(device, &depth, &g_always);
    }
    depth.DepthFunc = D3D11_COMPARISON_LESS;
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilState(device, &depth, &g_nearest);
    }
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0].BlendEnable = TRUE;
    blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateBlendState(device, &blend, &g_blending);
    }
    return hr;
}

/// A pixel shader's bytecode.
typedef struct {
    const void* bytecode;
    size_t size;
} ShaderCode;

/// Shaders, buffers and states.
bool wsmod_far_land_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    const ShaderCode codes[SHADERS] = {
            [SHADER_NEARER] = {distance_render_nearer_ps, sizeof distance_render_nearer_ps},
            [SHADER_LAND] = {distance_render_land_ps, sizeof distance_render_land_ps},
            [SHADER_BLEND] = {distance_render_blend_ps, sizeof distance_render_blend_ps},
            [SHADER_SHAPE] = {distance_render_shape_ps, sizeof distance_render_shape_ps},
        };
    g_context = immediate;
    g_context1 = wsmod_d3d11_context1(immediate);
    HRESULT hr = wsmod_d3d11_fullscreen_make(device, &g_fullscreen) ? S_OK : E_FAIL;
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_vertex_shader(device, distance_render_land_vs, sizeof distance_render_land_vs,
                                              &g_land_vertex);
    }
    for (size_t i = 0; i < SHADERS && SUCCEEDED(hr); i++) {
        hr = wsmod_d3d11_create_pixel_shader(device, codes[i].bytecode, codes[i].size, &g_shaders[i]);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffer(device, sizeof(FarLandConstants), &g_constants);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffer(device, sizeof(WSModPatches), &g_patches);
    }
    if (SUCCEEDED(hr)) {
        hr = make_states(device);
    }
    g_ready = SUCCEEDED(hr);
    if (!g_ready) {
        wsmod_log("distance_render: could not make what the far land is drawn with (0x%08lx): it stays the game's",
                  (unsigned long)hr);
    }
    return g_ready;
}

/// Has the land read around where the world's scene is seen from. Before that is known it is the middle of the world.
static void read_ahead() {
    const uint8_t* scene = wsmod_world_scene();
    float middle[3];
    if (scene && wsmod_memory_read((uintptr_t)scene + SCENE_MIDDLE, middle, sizeof middle) &&
        (middle[0] != 0.0f || middle[2] != 0.0f) && fabsf(middle[0]) < 32768.0f && fabsf(middle[2]) < 32768.0f) {
        (void)wsmod_land_ground_views(g_context, scene, middle);
    }
}

/// The next draw of the far land is of another frame. Behind the walls of a city the game may draw nothing of its own
/// (occlusion_cull): the land is still there then, and the haze must not change with each turn of the camera.
bool wsmod_far_land_frame_end(const bool on) {
    if (g_begun) {
        g_land = g_drawn;
    }
    const bool land = on && g_land && wsmod_land_ground_here();
    if (g_ready && on && !g_begun) {
        read_ahead();
    }
    g_begun = false;
    g_drawn = false;
    g_empty = false;
    g_blended = false;
    WSMOD_RELEASE_CLEAR(g_light);
    return land;
}

/// Makes a view a shader reads the game's depth through.
///
/// @param device   The device.
/// @param texture  The depth.
/// @param format   Its format.
/// @return What Direct3D returned, or a failure for a format that is not known.
static HRESULT view_depth(ID3D11Device* device, ID3D11Texture2D* texture, const DXGI_FORMAT format) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {
            .Format = wsmod_d3d11_depth_view_format(format), .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipLevels = 1},
        };
    if (desc.Format == DXGI_FORMAT_UNKNOWN) {
        return E_NOTIMPL;
    }
    return ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, &desc, &g_world_depth);
}

/// Makes the land's picture and its depth.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_picture(ID3D11Device* device) {
    WSMOD_RELEASE_CLEAR(g_picture_target);
    WSMOD_RELEASE_CLEAR(g_picture);
    WSMOD_RELEASE_CLEAR(g_picture_depth);
    WSMOD_RELEASE_CLEAR(g_picture_depth_view);
    if (!wsmod_d3d11_make_drawn(device, DXGI_FORMAT_R16G16B16A16_FLOAT, g_width, g_height, &g_picture_target,
                                &g_picture)) {
        return E_FAIL;
    }
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = g_width, .Height = g_height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE,
        };
    const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {
            .Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
        };
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
            .Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipLevels = 1},
        };
    ID3D11Texture2D* depth = nullptr;
    HRESULT hr = wsmod_d3d11_create_texture_2d(device, &desc, nullptr, &depth);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource*)depth, &target_desc, &g_picture_depth);
    }
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)depth, &view_desc, &g_picture_depth_view);
    }
    WSMOD_RELEASE(depth);
    return hr;
}

/// Has the picture as large as the game's, and a view of the game's depth, unless they are there already.
///
/// @param context  The game's immediate context.
/// @param depth    The game's depth.
/// @param desc     What it is like.
/// @return False if they cannot be made (logged once a size).
static bool fit_picture(ID3D11DeviceContext* context, ID3D11Texture2D* depth, const D3D11_TEXTURE2D_DESC* desc) {
    const bool fits = desc->Width == g_width && desc->Height == g_height;
    if (fits && (g_failed || wsmod_d3d11_view_is_of((ID3D11View*)g_world_depth, depth))) {
        return !g_failed;
    }
    WSMOD_RELEASE_CLEAR(g_world_depth);
    g_width = desc->Width;
    g_height = desc->Height;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext_GetDevice(context, &device);
    HRESULT hr = view_depth(device, depth, desc->Format);
    if (SUCCEEDED(hr) && !fits) {
        hr = make_picture(device);
    }
    WSMOD_RELEASE(device);
    g_failed = FAILED(hr);
    if (g_failed) {
        wsmod_log("distance_render: could not make the far land's picture (%ux%u, 0x%08lx): it stays the game's",
                  g_width, g_height, (unsigned long)hr);
    }
    return !g_failed;
}

/// The length of three floats.
///
/// @param v  The three.
/// @return Their length.
static float length_of(const float v[3]) {
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/// Fills in how the scene is seen.
///
/// @param scene  The scene.
/// @param out    Receives it.
/// @return False if the scene has no view distance.
static bool fill_view(const uint8_t* scene, FarLandConstants* out) {
    float columns[4][4]; // the game's: column by column
    float middle[3];
    float eye[3];
    float fade[2];
    memcpy(columns, scene + WSMOD_SCENE_TO_CLIP, sizeof columns);
    memcpy(middle, scene + SCENE_MIDDLE, sizeof middle);
    memcpy(eye, scene + WSMOD_SCENE_VIEW_AXES + 3 * sizeof columns[0], sizeof eye);
    memcpy(fade, &wsmod_outdoor_light_of(scene)[WSMOD_SUN_BLOCK_EDGE_START], sizeof fade);
    for (size_t row = 0; row < 4; row++) {
        double moved = columns[3][row]; // a place relative to the middle needs less exact numbers than one in the world
        for (size_t c = 0; c < 3; c++) {
            out->to_clip[row][c] = columns[c][row];
            moved += (double)columns[c][row] * (double)middle[c];
        }
        out->to_clip[row][3] = (float)moved;
    }
    memcpy(out->middle, middle, sizeof middle);
    for (size_t c = 0; c < 3; c++) {
        out->eye[c] = eye[c] - middle[c];
    }
    // the first two rows are the view's axes, stretched; the last is where it looks
    for (size_t axis = 0; axis < 2; axis++) {
        const float stretched = length_of(out->to_clip[axis]);
        out->view[axis] = 1.0f / stretched;
        for (size_t c = 0; c < 3; c++) {
            out->axes[axis][c] = out->to_clip[axis][c] / stretched;
        }
    }
    memcpy(out->axes[2], out->to_clip[3], 3 * sizeof(float));
    float projection[4][4];
    memcpy(projection, scene + WSMOD_SCENE_PROJECTION, sizeof projection);
    wsmod_land_depth_scale(projection, &out->view[2]);
    out->screen[0] = 1.0f / (float)g_width;
    out->screen[1] = 1.0f / (float)g_height;
    out->screen[2] = fade[0];
    out->screen[3] = fade[1];
    return fade[0] > 0.0f && fade[1] > fade[0];
}

/// Fills in the light and the haze.
///
/// @param light  The outdoors' light.
/// @param out    Receives them.
static void fill_light(const WSModOutdoorLight* light, FarLandConstants* out) {
    const float share = wsmod_sky_light_ground_share(); // the near land goes dark while the sun hands over to the moon
    for (size_t colour = 0; colour < 3; colour++) {
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_SKY_NUMBERS; i++) {
            out->sky[i][colour] = light->block[colour * WSMOD_SUN_BLOCK_SKY_STRIDE + i];
        }
        out->sun[colour] = light->block[WSMOD_SUN_BLOCK_SUN + colour] * share;
        out->to_sun[colour] = light->block[WSMOD_SUN_BLOCK_TO_SUN + colour];
    }
    for (size_t axis = 0; axis < 3; axis++) {
        memcpy(out->light_axes[axis], light->camera[axis], sizeof light->camera[axis]);
    }
    float left[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(left, light->block, sizeof left);
    wsmod_haze_thin(left, true);
    const WSModHazeThickness thickness = wsmod_haze_thickness(left);
    out->haze[0] = thickness.per_m2;
    out->haze[1] = thickness.full;
}

/// Writes a buffer anew.
///
/// @param context  The game's immediate context.
/// @param buffer   The buffer.
/// @param data     What to write.
/// @param size     How many bytes.
/// @return False if it cannot be written.
static bool write_buffer(ID3D11DeviceContext* context, ID3D11Buffer* buffer, const void* data, const size_t size) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(context, (ID3D11Resource*)buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    memcpy(mapped.pData, data, size);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource*)buffer, 0);
    return true;
}

/// Binds what the land's shaders read, and SHADER_SHAPE, which the game's own draws use. It stays bound: no other
/// shader has those registers.
///
/// @param context  The game's immediate context.
/// @param views    The ground's textures.
static void bind_ground(ID3D11DeviceContext* context, ID3D11ShaderResourceView* const* views) {
    ID3D11DeviceContext_PSSetConstantBuffers(context, CONSTANTS_SLOT, 1, &g_constants);
    ID3D11DeviceContext_PSSetShaderResources(context, GROUND_SLOT, WSMOD_GROUND_TEXTURES, views);
    ID3D11DeviceContext_PSSetSamplers(context, SAMPLERS_SLOT, 2, g_samplers);
}

/// Draws the land into its picture.
///
/// @param context  The game's immediate context.
/// @param views    The ground's textures.
/// @param count    How many patches there are.
static void draw_land(ID3D11DeviceContext* context, ID3D11ShaderResourceView* const* views, const size_t count) {
    constexpr WSModD3D11PassSlots no_slots = {};
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(context, g_context1, &no_slots, &saved);
    constexpr FLOAT none[4] = {};
    ID3D11ShaderResourceView* const nothing = nullptr;
    ID3D11DeviceContext_PSSetShaderResources(context, SEEN_SLOT, 1, &nothing);
    wsmod_d3d11_fullscreen_bind(context, &g_fullscreen, g_width, g_height);
    ID3D11DeviceContext_OMSetBlendState(context, nullptr, none, 0xffffffff);
    wsmod_d3d11_set_targets(context, 0, nullptr, g_picture_depth); // the game's depth is no target any more
    ID3D11DeviceContext_PSSetShaderResources(context, DEPTH_SLOT, 1, &g_world_depth);
    ID3D11DeviceContext_ClearRenderTargetView(context, g_picture_target, none);

    ID3D11DeviceContext_OMSetDepthStencilState(context, g_always, 0);
    ID3D11DeviceContext_PSSetShader(context, g_shaders[SHADER_NEARER], nullptr, 0);
    wsmod_d3d11_fullscreen_draw(context);

    wsmod_d3d11_set_targets(context, 1, &g_picture_target, g_picture_depth);
    ID3D11DeviceContext_OMSetDepthStencilState(context, g_nearest, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(context, PATCHES_SLOT, 1, &g_patches);
    ID3D11DeviceContext_VSSetConstantBuffers(context, CONSTANTS_SLOT, 1, &g_constants);
    ID3D11DeviceContext_VSSetShaderResources(context, GROUND_SLOT, 1, views); // the heights
    ID3D11DeviceContext_VSSetShader(context, g_land_vertex, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(context, g_shaders[SHADER_LAND], nullptr, 0);
    wsmod_d3d11_draw(context, (UINT)count * WSMOD_PATCH_STEPS * WSMOD_PATCH_STEPS * 6, 0);

    ID3D11DeviceContext_PSSetShaderResources(context, DEPTH_SLOT, 1, &nothing);
    wsmod_d3d11_pass_state_restore(context, g_context1, &saved);
}

/// What patch_hidden goes by.
typedef struct {
    const uint8_t* scene;
    const FarLandConstants* constants;
} HiddenBy;

/// Where the ground is not known it can be as low or as high as a file can say, in metres.
static constexpr float LOWEST_M = -WSMOD_LAND_LOWEST_M;
static constexpr float HIGHEST_M = 65535.0f / WSMOD_HEIGHTS_A_METRE - WSMOD_LAND_LOWEST_M;

/// Whether nothing of a patch can be seen: it is outside the picture, or something stands before all of it (see
/// WSModPatchView).
///
/// @param context  A HiddenBy.
/// @param west     The patch's north-west corner, relative to the middle.
/// @param north    The same.
/// @param side     Its side.
/// @return True if so.
static bool patch_hidden(const void* context, const float west, const float north, const float side) {
    const HiddenBy* by = context;
    const float* middle = by->constants->middle;
    const float at_x = middle[0] + west;
    const float at_z = middle[2] + north;
    float low = LOWEST_M;
    float high = HIGHEST_M;
    (void)wsmod_land_ground_range(at_x, at_z, side, &low, &high); // else they stay as they are
    const float from_middle_min[3] = {west, low - middle[1], north};
    const float from_middle_max[3] = {west + side, high - middle[1], north + side};
    if (wsmod_box_out_of_view(by->constants->to_clip, from_middle_min, from_middle_max)) {
        return true;
    }
    const float min[3] = {at_x, low, at_z};
    const float max[3] = {at_x + side, high, at_z + side};
    return wsmod_scene_view_box_hidden(by->scene, min, max);
}

/// Everything for this frame's land, then the land.
///
/// @param context  The game's immediate context.
/// @param light    The game's light.
/// @param depth    Its depth.
/// @return False if the land stays the game's in this frame.
static bool draw_frame(ID3D11DeviceContext* context, ID3D11RenderTargetView* light, ID3D11DepthStencilView* depth) {
    const uint8_t* scene = wsmod_world_scene();
    WSModOutdoorLight outdoors;
    if (!scene || !light || !depth || !wsmod_outdoor_light_get(&outdoors)) {
        return false;
    }
    D3D11_TEXTURE2D_DESC depth_desc;
    ID3D11Texture2D* depth_texture = wsmod_d3d11_view_texture((ID3D11View*)depth, &depth_desc);
    const bool made = depth_texture && fit_picture(context, depth_texture, &depth_desc);
    WSMOD_RELEASE(depth_texture);
    if (!made) {
        return false;
    }
    FarLandConstants constants = {};
    if (!fill_view(scene, &constants)) {
        return false;
    }
    fill_light(&outdoors, &constants);
    ID3D11ShaderResourceView* const* views = wsmod_land_ground_views(context, scene, constants.middle);
    if (!views) {
        return false;
    }
    const HiddenBy hidden_by = {.scene = scene, .constants = &constants};
    WSModPatchView view = {.start = constants.screen[2], .hidden = patch_hidden, .context = &hidden_by};
    memcpy(view.middle, constants.middle, sizeof view.middle);
    memcpy(view.eye, constants.eye, sizeof view.eye);
    memcpy(view.forward, constants.axes[2], sizeof view.forward);
    static WSModPatches patches; // 32 KB, only the thread's that renders
    const size_t count = wsmod_choose_patches(&view, &patches);
    if (!write_buffer(context, g_constants, &constants, sizeof constants) ||
        !write_buffer(context, g_patches, &patches,
                      offsetof(WSModPatches, patches) + count * sizeof patches.patches[0])) {
        return false;
    }
    g_ground = views;
    bind_ground(context, views);
    g_empty = count == 0;
    if (!g_empty) {
        draw_land(context, views, count);
    }
    return true;
}

/// The land at the first draw, into what the game has bound for it.
ID3D11PixelShader* wsmod_far_land_draw(ID3D11DeviceContext* context) {
    if (!g_ready) {
        return nullptr;
    }
    if (!g_begun) {
        g_begun = true;
        ID3D11DepthStencilView* depth = nullptr;
        WSMOD_RELEASE_CLEAR(g_light);
        ID3D11DeviceContext_OMGetRenderTargets(context, 1, &g_light, &depth);
        g_drawn = draw_frame(context, g_light, depth);
        WSMOD_RELEASE(depth);
    }
    return g_drawn ? g_shaders[SHADER_SHAPE] : nullptr;
}

/// Over the light the game had bound at its first draw of the far land.
void wsmod_far_land_blend() {
    if (!g_drawn || g_empty || g_blended) {
        return;
    }
    g_blended = true;
    ID3D11DeviceContext* context = g_context;
    constexpr WSModD3D11PassSlots no_slots = {};
    WSModD3D11PassState saved;
    WSModD3D11Predication held; // a predicate of the game's would have the blend skipped
    wsmod_d3d11_predication_lift(context, &held);
    wsmod_d3d11_pass_state_save(context, g_context1, &no_slots, &saved);
    constexpr FLOAT none[4] = {};
    ID3D11ShaderResourceView* const nothing = nullptr;
    wsmod_d3d11_set_targets(context, 1, &g_light, nullptr);
    wsmod_d3d11_fullscreen_bind(context, &g_fullscreen, g_width, g_height);
    ID3D11DeviceContext_OMSetBlendState(context, g_blending, none, 0xffffffff);
    ID3D11DeviceContext_PSSetConstantBuffers(context, CONSTANTS_SLOT, 1, &g_constants);
    ID3D11DeviceContext_PSSetShaderResources(context, DEPTH_SLOT, 1, &g_world_depth);
    ID3D11DeviceContext_PSSetShaderResources(context, SEEN_SLOT, 1, &g_picture);
    ID3D11DeviceContext_PSSetShaderResources(context, SEEN_DEPTH_SLOT, 1, &g_picture_depth_view);
    ID3D11DeviceContext_PSSetShaderResources(context, GROUND_SLOT, 1, g_ground); // the heights
    ID3D11DeviceContext_PSSetSamplers(context, SAMPLERS_SLOT, 2, g_samplers);
    ID3D11DeviceContext_PSSetShader(context, g_shaders[SHADER_BLEND], nullptr, 0);
    wsmod_d3d11_fullscreen_draw(context);
    ID3D11DeviceContext_PSSetShaderResources(context, DEPTH_SLOT, 1, &nothing);
    ID3D11DeviceContext_PSSetShaderResources(context, SEEN_DEPTH_SLOT, 1, &nothing);
    wsmod_d3d11_pass_state_restore(context, g_context1, &saved);
    wsmod_d3d11_predication_restore(context, &held);
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("distance_render: the far land is laid behind the detailed world, after all its haze");
    }
}
