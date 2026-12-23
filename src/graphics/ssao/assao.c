// assao.c - ASSAO's textures, constants and passes (see assao.h)
//
// The order of the passes, the samples' turns and the settings' meaning are from Intel's ASSAODX11.cpp
// (https://github.com/GameTechDev/ASSAO, MIT, Copyright (c) 2016, Intel Corporation; see THIRD_PARTY_NOTICES.txt).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "assao.h"

#include "assao_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/textures.h"

#include <math.h>
#include <stdint.h>

/// The screen is dealt into this many pictures of half its size.
static constexpr UINT PICTURES = 4;
/// The sizes the distances are kept in, each half the one before.
static constexpr UINT SIZES = 4;
/// The samples' turns, which take turns over the pixels.
static constexpr int TURNS = 5;
/// The distances': with 16 bits their steps showed the triangles round bodies are made of.
static constexpr DXGI_FORMAT DISTANCES = DXGI_FORMAT_R32_FLOAT;
/// How often each picture is averaged with the texels beside.
static constexpr UINT BLURS = 2;

// Chosen on a scene of our own and in the game (2026-12-22), with a radius of 0.6 m. ASSAO's own are 1.2 m, 4.3, 1.5
// and 0.5 (detail): a wide radius stood a dark cloud round a character's feet, and left shrubs flat. The most that is
// taken keeps where one layer of a tree's leaves hangs over another from turning black.
static constexpr float STRENGTH = 5.5f;
static constexpr float POWER = 1.7f;
static constexpr float MOST = 0.6f; // the most of the light that is taken, before the power
// for grass and shrubs: light comes through leaves; and with the radius of the rest whole blades of grass, shorter than
// that, were as dark as their foot. (With 5.5, 1.1 and 0.45 a field of short grass looked flat.)
static constexpr float RADIUS_PLANTS_M = 0.35f;
static constexpr float STRENGTH_PLANTS = 11.0f;
static constexpr float POWER_PLANTS = 1.5f;
static constexpr float MOST_PLANTS = 0.42f; // with 0.55 the foot of a tuft was near black
static constexpr float HORIZON = 0.06f;
// Grass is sheets of blades with a fold across them, which stood out as a dark line. What rises less than this (20
// degrees) is taken for such a fold. More of it needs so much strength that a few samples decide, which looks grainy.
static constexpr float HORIZON_PLANTS = 0.35f;
// A step in distance is an edge, over which nothing is averaged, from this share of the distance: 40 cm at 10 m. Blades
// of grass are a few centimetres apart, and ran into each other.
static constexpr float EDGE = 0.04f;
static constexpr float EDGE_PLANTS = 0.007f;
static constexpr float DETAIL = 1.5f;
static constexpr float SHARPNESS = 0.98f;
static constexpr float FADE_FROM_M = WSMOD_ASSAO_FADE_TO_M * 0.5f;
// Leaves and blades too far away to be told apart are not darkened (assao.hlsl's loose_part): what is found between
// them is a dark blob that shifts with every step of the camera. It counts from the first distance, wholly from the
// second:
static constexpr float LOOSE_FROM_M = 12.0f;
static constexpr float LOOSE_TO_M = 35.0f;
// how rough the distances around a point may be, in metres, and how rough where nothing is taken
static constexpr float LOOSE_LEAST_M = 0.03f;
static constexpr float LOOSE_MOST_M = 0.12f;

/// assao.hlsl's Picture, in its order.
typedef struct {
    float pixel[2];
    float half_pixel[2];
    int32_t offset[2];
    float radius;
    float strength;
    float power;
    float most;
    float horizon;
    float detail;
    float fade_multiply;
    float fade_add;
    float blunt;
    float only_new;
    float loose_multiply;
    float loose_add;
    float loose_least;
    float loose_most;
    float edge;
    float unused[3];
    float turns[TURNS][4];
} PictureConstants;
static_assert(sizeof(PictureConstants) == 176, "assao.hlsl's Picture");

static struct {
    bool made_fixed; ///< The shaders and samplers are there.
    ID3D11PixelShader* split;
    ID3D11PixelShader* smaller;
    ID3D11PixelShader* look;
    ID3D11PixelShader* blur;
    ID3D11PixelShader* apply;
    ID3D11SamplerState* samplers[3]; ///< Point clamped, linear clamped, point mirrored.
    UINT width;
    UINT height;
    ID3D11Buffer* constants[2][PICTURES]; ///< [1] for grass and shrubs.
    // [1] with grass and shrubs: what is there and not in [0] is all of that round that shows
    ID3D11ShaderResourceView* distances[2][PICTURES]; ///< Each picture's, all sizes,
    ID3D11ShaderResourceView* distances_of[2][PICTURES][SIZES]; ///< and each size alone.
    ID3D11RenderTargetView* distances_target[2][PICTURES][SIZES];
    // each picture's occlusion, averaged from one into the other: all four are drawn before any is read, as a pass that
    // reads what the one before it drew waits for it
    ID3D11RenderTargetView* looked_target[BLURS][PICTURES];
    ID3D11ShaderResourceView* looked_view[BLURS][PICTURES];
    ID3D11RenderTargetView* finished_target[PICTURES]; ///< The four finished ones, slices of one texture.
    ID3D11ShaderResourceView* finished_view;
} g_assao;

/// The size of a picture, or of its distances' smaller sizes.
///
/// @param pixels  The screen's width or height.
/// @param size    Which size; 0: the picture's.
/// @return Its texels.
static UINT texels(const UINT pixels, const UINT size) {
    const UINT half = (pixels + 1) / 2;
    const UINT smaller = half >> size; // as Direct3D sizes mips
    return smaller ? smaller : 1;
}

/// Gives back what depends on the screen's size.
static void release_sized() {
    for (UINT i = 0; i < PICTURES; i++) {
        WSMOD_RELEASE_CLEAR(g_assao.constants[0][i]);
        WSMOD_RELEASE_CLEAR(g_assao.constants[1][i]);
        for (int plants = 0; plants < 2; plants++) {
            WSMOD_RELEASE_CLEAR(g_assao.distances[plants][i]);
            for (UINT size = 0; size < SIZES; size++) {
                WSMOD_RELEASE_CLEAR(g_assao.distances_of[plants][i][size]);
                WSMOD_RELEASE_CLEAR(g_assao.distances_target[plants][i][size]);
            }
        }
        WSMOD_RELEASE_CLEAR(g_assao.finished_target[i]);
    }
    for (UINT i = 0; i < BLURS * PICTURES; i++) {
        WSMOD_RELEASE_CLEAR(g_assao.looked_target[i / PICTURES][i % PICTURES]);
        WSMOD_RELEASE_CLEAR(g_assao.looked_view[i / PICTURES][i % PICTURES]);
    }
    WSMOD_RELEASE_CLEAR(g_assao.finished_view);
    g_assao.width = 0;
    g_assao.height = 0;
}

/// Makes a texture of half the screen's size.
///
/// @param device  The device.
/// @param format  Its format.
/// @param sizes   How many mips it has.
/// @param slices  How many slices.
/// @return It, or nullptr.
static ID3D11Texture2D* make_texture(ID3D11Device* device, const DXGI_FORMAT format, const UINT sizes,
                                     const UINT slices) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = texels(g_assao.width, 0), .Height = texels(g_assao.height, 0), .MipLevels = sizes,
            .ArraySize = slices, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
        };
    ID3D11Texture2D* texture = nullptr;
    return SUCCEEDED(wsmod_d3d11_create_texture_2d(device, &desc, nullptr, &texture)) ? texture : nullptr;
}

/// Makes one picture's distances: a view on all sizes, and a view and a target on each.
///
/// @param device   The device.
/// @param plants   Whether it is the one with grass and shrubs.
/// @param picture  Which.
/// @return False if something could not be made; what was is left for release_sized.
static bool make_distances(ID3D11Device* device, const bool plants, const UINT picture) {
    ID3D11Texture2D* texture = make_texture(device, DISTANCES, SIZES, 1);
    if (!texture) {
        return false;
    }
    ID3D11Resource* resource = (ID3D11Resource*)texture;
    bool made = SUCCEEDED(ID3D11Device_CreateShaderResourceView(device, resource, nullptr,
        &g_assao.distances[plants][picture]));
    for (UINT size = 0; size < SIZES && made; size++) {
        const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
                .Format = DISTANCES, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                .Texture2D = {.MostDetailedMip = size, .MipLevels = 1},
            };
        const D3D11_RENDER_TARGET_VIEW_DESC target = {
                .Format = DISTANCES, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
                .Texture2D = {.MipSlice = size},
            };
        made = SUCCEEDED(ID3D11Device_CreateShaderResourceView(device, resource, &view,
                &g_assao.distances_of[plants][picture][size])) &&
            SUCCEEDED(ID3D11Device_CreateRenderTargetView(device, resource, &target,
                &g_assao.distances_target[plants][picture][size]));
    }
    ID3D11Texture2D_Release(texture); // the views keep it
    return made;
}

/// Makes the textures the occlusion is worked out in.
///
/// @param device  The device.
/// @return False if something could not be made; what was is left for release_sized.
static bool make_results(ID3D11Device* device) {
    for (UINT i = 0; i < BLURS * PICTURES; i++) {
        if (!wsmod_d3d11_make_drawn(device, DXGI_FORMAT_R8G8_UNORM, texels(g_assao.width, 0),
                                    texels(g_assao.height, 0), &g_assao.looked_target[i / PICTURES][i % PICTURES],
                                    &g_assao.looked_view[i / PICTURES][i % PICTURES])) {
            return false;
        }
    }
    ID3D11Texture2D* finished = make_texture(device, DXGI_FORMAT_R8G8_UNORM, 1, PICTURES);
    if (!finished) {
        return false;
    }
    ID3D11Resource* resource = (ID3D11Resource*)finished;
    bool made = SUCCEEDED(ID3D11Device_CreateShaderResourceView(device, resource, nullptr, &g_assao.finished_view));
    for (UINT i = 0; i < PICTURES && made; i++) {
        const D3D11_RENDER_TARGET_VIEW_DESC target = {
                .Format = DXGI_FORMAT_R8G8_UNORM, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
                .Texture2DArray = {.FirstArraySlice = i, .ArraySize = 1},
            };
        made = SUCCEEDED(ID3D11Device_CreateRenderTargetView(device, resource, &target, &g_assao.finished_target[i]));
    }
    ID3D11Texture2D_Release(finished);
    return made;
}

/// Makes the constants of the four pictures, for the scene and for the plants.
///
/// @param device    The device.
/// @param strength  How much it darkens.
/// @return False if a buffer could not be made; what was is left for release_sized.
static bool make_constants(ID3D11Device* device, const float strength) {
    static constexpr int ORDER[TURNS] = {0, 1, 4, 3, 2};
    for (UINT i = 0; i < 2 * PICTURES; i++) {
        const UINT picture = i % PICTURES;
        const bool plants = i >= PICTURES;
        PictureConstants constants = {
                .pixel = {1.0f / (float)g_assao.width, 1.0f / (float)g_assao.height},
                .half_pixel = {1.0f / (float)texels(g_assao.width, 0), 1.0f / (float)texels(g_assao.height, 0)},
                .offset = {(int32_t)(picture % 2), (int32_t)(picture / 2)},
                .radius = plants ? RADIUS_PLANTS_M : WSMOD_ASSAO_RADIUS_M,
                .strength = (plants ? STRENGTH_PLANTS : STRENGTH) * strength,
                .power = plants ? POWER_PLANTS : POWER, .most = plants ? MOST_PLANTS : MOST,
                .horizon = plants ? HORIZON_PLANTS : HORIZON,
                .detail = DETAIL, .edge = plants ? EDGE_PLANTS : EDGE,
                .fade_multiply = -1.0f / (WSMOD_ASSAO_FADE_TO_M - FADE_FROM_M),
                .fade_add = FADE_FROM_M / (WSMOD_ASSAO_FADE_TO_M - FADE_FROM_M) + 1.0f, .blunt = 1.0f - SHARPNESS,
                .only_new = plants ? 1.0f : 0.0f,
                .loose_multiply = 1.0f / (LOOSE_TO_M - LOOSE_FROM_M),
                .loose_add = -LOOSE_FROM_M / (LOOSE_TO_M - LOOSE_FROM_M),
                .loose_least = LOOSE_LEAST_M, .loose_most = LOOSE_MOST_M,
            };
        for (int turn = 0; turn < TURNS; turn++) {
            const float part = (float)ORDER[turn];
            const float angle = ((float)picture + part / (float)TURNS) * 3.14159265f * 0.5f;
            const float scale = 1.0f + ((float)picture - 1.5f + (part - (TURNS - 1.0f) * 0.5f) / (float)TURNS) * 0.07f;
            constants.turns[turn][0] = scale * cosf(angle);
            constants.turns[turn][1] = -scale * sinf(angle);
            constants.turns[turn][2] = -scale * sinf(angle);
            constants.turns[turn][3] = -scale * cosf(angle);
        }
        const D3D11_BUFFER_DESC desc = {
                .ByteWidth = sizeof constants, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
            };
        const D3D11_SUBRESOURCE_DATA data = {.pSysMem = &constants};
        if (FAILED(ID3D11Device_CreateBuffer(device, &desc, &data, &g_assao.constants[plants][picture]))) {
            return false;
        }
    }
    return true;
}

/// Makes the shaders and samplers.
///
/// @param device  The device.
/// @return False if one could not be made.
static bool make_fixed(ID3D11Device* device) {
    static constexpr D3D11_FILTER FILTERS[3] = {
            D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_FILTER_MIN_MAG_MIP_POINT,
        };
    for (int i = 0; i < 3; i++) {
        const D3D11_TEXTURE_ADDRESS_MODE mode = i == 2 ? D3D11_TEXTURE_ADDRESS_MIRROR : D3D11_TEXTURE_ADDRESS_CLAMP;
        const D3D11_SAMPLER_DESC desc = {
                .Filter = FILTERS[i], .AddressU = mode, .AddressV = mode, .AddressW = mode,
                .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
            };
        if (FAILED(ID3D11Device_CreateSamplerState(device, &desc, &g_assao.samplers[i]))) {
            return false;
        }
    }
    return SUCCEEDED(wsmod_d3d11_create_pixel_shader(device, assao_split_ps, sizeof assao_split_ps,
            &g_assao.split)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(device, assao_smaller_ps, sizeof assao_smaller_ps,
            &g_assao.smaller)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(device, assao_look_ps, sizeof assao_look_ps, &g_assao.look)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(device, assao_blur_ps, sizeof assao_blur_ps, &g_assao.blur)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(device, assao_apply_ps, sizeof assao_apply_ps, &g_assao.apply));
}

/// The shaders and samplers the first time, the rest each time.
bool wsmod_assao_make(ID3D11Device* device, const UINT width, const UINT height, const float strength) {
    if (!g_assao.made_fixed && !make_fixed(device)) {
        return false;
    }
    g_assao.made_fixed = true;
    release_sized();
    g_assao.width = width;
    g_assao.height = height;
    bool made = make_results(device) && make_constants(device, strength);
    for (UINT i = 0; i < PICTURES && made; i++) {
        made = make_distances(device, false, i) && make_distances(device, true, i);
    }
    if (!made) {
        release_sized();
    }
    return made;
}

/// Sets the viewport to a target's size.
///
/// @param c       The context.
/// @param width   The target's width.
/// @param height  Its height.
static void set_viewport(ID3D11DeviceContext* c, const UINT width, const UINT height) {
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)width, .Height = (FLOAT)height, .MaxDepth = 1.0f};
    ID3D11DeviceContext_RSSetViewports(c, 1, &viewport);
}

static constexpr ID3D11ShaderResourceView* const NO_VIEWS[5] = {};

/// Draws the four pictures' distances, in all their sizes.
///
/// @param c       The context.
/// @param depth   The scene's depth.
/// @param plants  Whether it has the grass and shrubs.
static void draw_distances(ID3D11DeviceContext* c, ID3D11ShaderResourceView* depth, const bool plants) {
    for (UINT size = 0; size < SIZES; size++) {
        ID3D11RenderTargetView* targets[PICTURES];
        ID3D11ShaderResourceView* from[PICTURES] = {depth};
        for (UINT i = 0; i < PICTURES; i++) {
            targets[i] = g_assao.distances_target[plants][i][size];
            if (size > 0) {
                from[i] = g_assao.distances_of[plants][i][size - 1];
            }
        }
        ID3D11DeviceContext_PSSetShaderResources(c, 0, PICTURES, NO_VIEWS);
        ID3D11DeviceContext_OMSetRenderTargets(c, PICTURES, targets, nullptr);
        ID3D11DeviceContext_PSSetShaderResources(c, 0, size > 0 ? PICTURES : 1, from);
        ID3D11DeviceContext_PSSetShader(c, size > 0 ? g_assao.smaller : g_assao.split, nullptr, 0);
        set_viewport(c, texels(g_assao.width, size), texels(g_assao.height, size));
        wsmod_d3d11_fullscreen_draw(c);
    }
    ID3D11DeviceContext_PSSetShaderResources(c, 0, PICTURES, NO_VIEWS);
}

/// The distances, then each picture looked at and averaged, then the four laid together.
void wsmod_assao_run(ID3D11DeviceContext* c, const WSModD3D11Fullscreen* fullscreen, const WSModAssaoRun* run) {
    const D3D11_VIEWPORT viewport = {
            .Width = (FLOAT)texels(g_assao.width, 0), .Height = (FLOAT)texels(g_assao.height, 0), .MaxDepth = 1.0f,
        };
    wsmod_d3d11_fullscreen_bind(c, fullscreen, &viewport);
    ID3D11DeviceContext_PSSetSamplers(c, 0, 3, g_assao.samplers);
    ID3D11Buffer* const first[2] = {run->camera, g_assao.constants[run->plants][0]};
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 2, first);
    draw_distances(c, run->depth, run->plants);

    set_viewport(c, texels(g_assao.width, 0), texels(g_assao.height, 0));
    ID3D11DeviceContext_PSSetShader(c, g_assao.look, nullptr, 0);
    for (UINT picture = 0; picture < PICTURES; picture++) {
        ID3D11ShaderResourceView* const from[4] = {
                g_assao.distances[run->plants][picture], run->normals, nullptr,
                run->plants ? g_assao.distances_of[0][picture][0] : nullptr,
            };
        ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 1, &g_assao.constants[run->plants][picture]);
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_assao.looked_target[0][picture], nullptr);
        ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, from);
        wsmod_d3d11_fullscreen_draw(c);
    }
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, NO_VIEWS);

    ID3D11DeviceContext_PSSetShader(c, g_assao.blur, nullptr, 0);
    for (UINT blur = 0; blur < BLURS; blur++) {
        ID3D11RenderTargetView* const* targets = blur == BLURS - 1 ? g_assao.finished_target
                                                                   : g_assao.looked_target[blur + 1];
        for (UINT picture = 0; picture < PICTURES; picture++) {
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &targets[picture], nullptr);
            ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_assao.looked_view[blur][picture]);
            wsmod_d3d11_fullscreen_draw(c);
        }
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, NO_VIEWS);
    }

    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &run->out, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(c, 4, 1, &g_assao.finished_view);
    ID3D11DeviceContext_PSSetShader(c, g_assao.apply, nullptr, 0);
    set_viewport(c, g_assao.width, g_assao.height);
    wsmod_d3d11_fullscreen_draw(c);
    ID3D11DeviceContext_PSSetShaderResources(c, 4, 1, NO_VIEWS);
}
