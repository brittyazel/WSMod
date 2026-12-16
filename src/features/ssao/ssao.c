// ssao.c - the hooks, the round tracking and the passes
//
// How a frame of the game looks (from frame_probe): the G-buffer is drawn, then a lighting round adds every light
// into a lit-image target (FillPS marks a light's volume in the stencil, LightSunSkyPS and LightPS light it), then
// fog (FogDepthPS, FogPS) follows. A second round relights the scene with grass and clutter into another target.
// The water is lit later (from a linear depth of its own), and the character portraits through small viewports on
// the scene's targets, one straight before the scene's own lighting; those rounds are left alone. Here a round
// starts at its first lighting draw and ends at the first draw that is not one, or at a draw into another target or
// through another viewport. The scene's rounds are split in two by a draw in the middle; each half is a round.
//
// The game already has a slot for ambient occlusion: LightSunSkyPS multiplies its sky light (and only that) by the
// alpha of the G-buffer target it reads as t2, which also holds the normals. So the occlusion is multiplied into that
// alpha when a round starts, the game's own lighting applies it to ambient light only, and the alpha is put back
// from a copy when the round ends (the second round relights the same G-buffer).
//
// LightSunSkyPS comes in pairs of variants: the odd one multiplies the sky light by that alpha, the even one is the
// same shader without the multiply. The game picks the even one for its light volumes, for the clutter round and, as
// the camera moves, for more of the screen, so the occlusion would come and go. While the occlusion is in the
// alpha, every even variant is drawn with its odd partner instead. The partner is the game's own shader when it has
// made it; otherwise it is made from the next variant in the .sho file, which the game holds in memory and which
// sits right after the even one's bytecode (it is used only if it is readable and its checksum is the partner's).
//
// What the passes need is taken from the game's own lighting draws: the depth and normal views LightSunSkyPS reads
// as t3 and t2, and the camera constants (the first 48 bytes of its cb0, copied on the GPU into a buffer of ours).
// Those constants are the projection only (pixel to uv, uv to view ray, depth to distance), not where the camera
// is, so the copy from an earlier round is right for the next one; the views are the same objects every frame.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ssao.h"

#include "lighting_shaders.h"
#include "rounds.h"
#include "ssao_shaders.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static const char* const KEYS[] = {
        "strength", "radius_cm", "enable_detail_pass", "detail_strength", "detail_radius_cm", "half_resolution",
        "debug_show_ao", "debug_log_cost", "debug_ao_trace",
        nullptr
    };
static constexpr uint32_t DEFAULT_STRENGTH = 250; // percent
static constexpr uint32_t MAX_STRENGTH = 400;
static constexpr uint32_t DEFAULT_RADIUS_CM = 250;
static constexpr uint32_t MIN_RADIUS_CM = 10;
static constexpr uint32_t MAX_RADIUS_CM = 1000;
static constexpr uint32_t DEFAULT_DETAIL_STRENGTH = 200; // percent
static constexpr uint32_t DEFAULT_DETAIL_RADIUS_CM = 40;
static constexpr uint32_t MAX_DETAIL_RADIUS_CM = 200;

// a lit-image target smaller than this is a preview (the game lights a 64x64 one), not the scene

// how many of the pixel shader's texture slots are saved and put back around the passes; the game uses 8
#define SAVED_TEXTURES 8

// the bytes of the camera constants: cb0[0..2] of the lighting shader
#define CAMERA_BYTES 48

// with debug_log_cost: GPU timings in flight (read back a few frames later), and how many go into each logged average
#define TIMINGS 8
#define TIMINGS_PER_LOG 600

// marks a pixel shader with its WSModLightingRole (ID3D11DeviceChild private data)
static const GUID ROLE_GUID = {
        .Data1 = 0x5e1d0a0c, .Data2 = 0x2b6f, .Data3 = 0x4c9e, .Data4 = {0x9a, 0x51, 0x3d, 0x7c, 0x11, 0xa4, 0x6b, 0x02}
    };
// IID_ID3D11DeviceContext1, written out so the loader needs no GUID library
static const GUID CONTEXT1_IID = {
        .Data1 = 0xbb2c6faa, .Data2 = 0xb5fb, .Data3 = 0x4082, .Data4 = {0x8e, 0x6b, 0x38, 0x8b, 0x8c, 0xfa, 0x90, 0xe1}
    };

typedef HRESULT (WINAPI *CreateDeviceFn)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*,
                                         UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
typedef HRESULT (STDMETHODCALLTYPE *CreatePixelShaderFn)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*,
                                                         ID3D11PixelShader**);
typedef void (STDMETHODCALLTYPE *DrawFn)(ID3D11DeviceContext*, UINT, UINT);
typedef void (STDMETHODCALLTYPE *SetTargetsFn)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*,
                                               ID3D11DepthStencilView*);
typedef void (STDMETHODCALLTYPE *SetTargetsAndViewsFn)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*,
                                                       ID3D11DepthStencilView*, UINT, UINT,
                                                       ID3D11UnorderedAccessView* const*, const UINT*);
typedef void (STDMETHODCALLTYPE *DrawIndexedFn)(ID3D11DeviceContext*, UINT, UINT, INT);
typedef void (STDMETHODCALLTYPE *DrawInstancedFn)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
typedef void (STDMETHODCALLTYPE *DrawIndexedInstancedFn)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);

static CreateDeviceFn g_real_create_device;
static CreatePixelShaderFn g_real_create_pixel_shader;
static DrawFn g_real_draw;
static SetTargetsFn g_real_set_targets;
static SetTargetsAndViewsFn g_real_set_targets_and_views;
static DrawIndexedFn g_real_draw_indexed;
static DrawInstancedFn g_real_draw_instanced;
static DrawIndexedInstancedFn g_real_draw_indexed_instanced;

// settings, fixed after apply
static float g_radius;
static float g_strength;
static float g_detail_radius; // 0: no detail passes (enable_detail_pass = no)
static float g_detail_strength;
static bool g_show_ao;
static bool g_log_cost;
static bool g_trace;
static unsigned g_trace_view_changes; // with trace: how often the camera's views changed
static UINT g_scale; // screen pixels per texel of our occlusion textures: 2 with half_resolution, else 1

static bool g_device_hooked;
static _Atomic(ID3D11DeviceContext*) g_context; // the game's immediate context; draws on any other are ignored
static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; NULL if there is none
static atomic_uint g_lighting_shaders; // how many of the game's lighting shaders were made (for the log)
// LightSunSkyPS's odd variants (the ones that apply the ambient occlusion), by variant, with a reference; made on
// any thread, used on the one that renders
static _Atomic(ID3D11PixelShader*) g_with_occlusion[WSMOD_SUN_VARIANTS];

// ---------------------------------------------------------------------------------------------------------------
// what is only touched by the thread that renders (all the draws are on the immediate context)

/// The objects of ours the passes use. Made at the first round, the textures again when the target size changes.
typedef struct {
    bool made;
    bool broken; // making something failed: the feature does nothing from then on
    ID3D11VertexShader* vertex;
    ID3D11PixelShader* occlusion;
    ID3D11PixelShader* blur_across;
    ID3D11PixelShader* blur_down;
    ID3D11PixelShader* apply;
    ID3D11PixelShader* detail;
    ID3D11PixelShader* detail_blur;
    ID3D11PixelShader* apply_detail;
    ID3D11Buffer* camera; // the copy of the game's camera constants
    ID3D11Buffer* settings; // radius, strength, bias, scale; the same for the detail
    ID3D11BlendState* opaque;
    ID3D11BlendState* multiply_alpha; // the G-buffer's alpha (ambient occlusion) times the occlusion
    ID3D11RasterizerState* raster;
    ID3D11DepthStencilState* no_depth;
    UINT width; // the screen's size (the lit image's)
    UINT height;
    UINT ao_width; // our occlusion textures' size: the screen's divided by g_scale, rounded up
    UINT ao_height;
    // [0] the raw occlusion, then the finished one; [1] the half-blurred one; at the screen's size, with the detail
    // passes: [2] the raw detail, [3] the finished detail
    ID3D11RenderTargetView* target[4];
    ID3D11ShaderResourceView* view[4];
} Resources;

static Resources g_res;

/// What carries over from round to round: the game's depth and normal views (with references), and, made for the
/// normal texture, a target on it and a copy of it to put its alpha back.
typedef struct {
    bool have_camera; // our camera buffer holds a copy of the game's constants
    ID3D11ShaderResourceView* normal;
    ID3D11ShaderResourceView* depth;
    ID3D11Texture2D* normal_texture;
    ID3D11RenderTargetView* normal_target;
    ID3D11Texture2D* normal_backup;
} Scene;

static Scene g_scene;

/// The lighting round in progress (see rounds.h), and its lit-image target, with a reference.
static WSModRound g_round;
static ID3D11RenderTargetView* g_lit;

// Whether our first texture holds the finished occlusion of the G-buffer as it is now. Set when it is worked out;
// cleared when the game binds the G-buffer's normal texture as a render target (the clutter round and the next
// frame draw into it), when the views or the size change. While set, a round only applies it: one cheap pass
// instead of the occlusion and two blurs.
static bool g_fresh;
static bool g_in_passes; // our own OMSetRenderTargets calls are not the game's
static unsigned g_computed; // rounds since the last cost line that worked the occlusion out, and that reused it
static unsigned g_reused;

/// GPU timestamps around our work, with debug_log_cost.
typedef struct {
    bool pending;
    ID3D11Query* disjoint;
    ID3D11Query* start;
    ID3D11Query* end;
} Timing;

static Timing g_timings[TIMINGS];
static unsigned g_timing_next;
static double g_timing_total_ms;
static double g_timing_max_ms;
static unsigned g_timing_count;

// each problem is logged once, not every frame
static bool g_said_running;
static bool g_said_no_views;
static bool g_said_no_target;
static bool g_said_offset_buffer;
static bool g_said_swapping;
static bool g_said_no_partner[WSMOD_SUN_VARIANTS];

// ---------------------------------------------------------------------------------------------------------------
// making our objects

/// Makes one occlusion texture with a target and a view on it.
static bool make_texture(const UINT width, const UINT height, ID3D11RenderTargetView** target,
                         ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
        };
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(ID3D11Device_CreateTexture2D(g_device, &desc, nullptr, &texture))) {
        return false;
    }
    const bool made = SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)texture, nullptr,
            target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)texture, nullptr,
            view));
    ID3D11Texture2D_Release(texture); // the views keep it
    return made;
}

static void release_textures() {
    for (int i = 0; i < 4; i++) {
        if (g_res.target[i]) {
            ID3D11RenderTargetView_Release(g_res.target[i]);
            g_res.target[i] = nullptr;
        }
        if (g_res.view[i]) {
            ID3D11ShaderResourceView_Release(g_res.view[i]);
            g_res.view[i] = nullptr;
        }
    }
    g_res.width = 0;
    g_res.height = 0;
    g_res.ao_width = 0;
    g_res.ao_height = 0;
}

/// Makes the shaders, buffers and states, once. They do not depend on the screen size.
static bool make_fixed_objects() {
    const D3D11_BUFFER_DESC camera_desc = {
            .ByteWidth = CAMERA_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const float settings[8] = {
            g_radius, g_strength, g_radius * 0.02f, (float)g_scale,
            g_detail_radius, g_detail_strength, g_detail_radius * 0.02f, 0.0f,
        };
    const D3D11_BUFFER_DESC settings_desc = {
            .ByteWidth = sizeof settings, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA settings_data = {.pSysMem = settings};

    D3D11_BLEND_DESC opaque = {0};
    opaque.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // the G-buffer target's alpha times the occlusion; its colour (the normal) is not written
    D3D11_BLEND_DESC multiply_alpha = opaque;
    multiply_alpha.RenderTarget[0] = (D3D11_RENDER_TARGET_BLEND_DESC){
            .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ZERO, .DestBlend = D3D11_BLEND_ONE,
            .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_SRC_ALPHA,
            .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA,
        };
    const D3D11_RASTERIZER_DESC raster = {
            .FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE,
        };
    const D3D11_DEPTH_STENCIL_DESC no_depth = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO};

    return SUCCEEDED(ID3D11Device_CreateVertexShader(g_device, ssao_fullscreen_vs, sizeof ssao_fullscreen_vs,
            nullptr, &g_res.vertex)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(g_device, ssao_occlusion_ps, sizeof ssao_occlusion_ps, nullptr,
            &g_res.occlusion)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(g_device, ssao_blur_across_ps, sizeof ssao_blur_across_ps,
            nullptr, &g_res.blur_across)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(g_device, ssao_blur_down_ps, sizeof ssao_blur_down_ps, nullptr,
            &g_res.blur_down)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(g_device, ssao_apply_ps, sizeof ssao_apply_ps, nullptr,
            &g_res.apply)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(g_device, ssao_detail_ps, sizeof ssao_detail_ps, nullptr,
            &g_res.detail)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(g_device, ssao_detail_blur_ps, sizeof ssao_detail_blur_ps,
            nullptr, &g_res.detail_blur)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(g_device, ssao_apply_detail_ps, sizeof ssao_apply_detail_ps,
            nullptr, &g_res.apply_detail)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &camera_desc, nullptr, &g_res.camera)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings_desc, &settings_data, &g_res.settings)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &opaque, &g_res.opaque)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &multiply_alpha, &g_res.multiply_alpha)) &&
        SUCCEEDED(ID3D11Device_CreateRasterizerState(g_device, &raster, &g_res.raster)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilState(g_device, &no_depth, &g_res.no_depth));
}

/// Makes what the passes need for a target of this size. On failure the feature turns itself off.
///
/// @return true when everything is ready.
static bool ready_for(const UINT width, const UINT height) {
    if (g_res.broken) {
        return false;
    }
    if (!g_res.made) {
        g_res.made = true;
        if (!make_fixed_objects()) {
            wsmod_log("ssao: could not make its shaders or states; the picture stays as it was");
            g_res.broken = true;
            return false;
        }
    }
    if (g_res.width != width || g_res.height != height) {
        g_fresh = false;
        release_textures();
        const UINT ao_width = (width + g_scale - 1) / g_scale;
        const UINT ao_height = (height + g_scale - 1) / g_scale;
        if (!make_texture(ao_width, ao_height, &g_res.target[0], &g_res.view[0]) ||
            !make_texture(ao_width, ao_height, &g_res.target[1], &g_res.view[1]) ||
            (g_detail_radius > 0 && (!make_texture(width, height, &g_res.target[2], &g_res.view[2]) ||
                !make_texture(width, height, &g_res.target[3], &g_res.view[3])))) {
            wsmod_log("ssao: could not make its %ux%u textures; the picture stays as it was", width, height);
            release_textures();
            g_res.broken = true;
            return false;
        }
        g_res.width = width;
        g_res.height = height;
        g_res.ao_width = ao_width;
        g_res.ao_height = ao_height;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// the game's state around the passes

typedef struct {
    ID3D11InputLayout* layout;
    D3D11_PRIMITIVE_TOPOLOGY topology;
    ID3D11VertexShader* vertex;
    ID3D11GeometryShader* geometry;
    ID3D11HullShader* hull;
    ID3D11DomainShader* domain;
    ID3D11PixelShader* pixel;
    ID3D11ShaderResourceView* textures[SAVED_TEXTURES];
    ID3D11Buffer* constants[2];
    UINT constants_first[2];
    UINT constants_count[2];
    ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
    ID3D11DepthStencilView* depth_target;
    ID3D11BlendState* blend;
    FLOAT blend_factor[4];
    UINT sample_mask;
    ID3D11DepthStencilState* depth_state;
    UINT stencil_ref;
    ID3D11RasterizerState* raster;
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT viewport_count;
} SavedState;

/// Takes everything the passes change. Every object comes with a reference, which restore() gives back.
static void save(ID3D11DeviceContext* c, SavedState* s) {
    ID3D11DeviceContext_IAGetInputLayout(c, &s->layout);
    ID3D11DeviceContext_IAGetPrimitiveTopology(c, &s->topology);
    ID3D11DeviceContext_VSGetShader(c, &s->vertex, nullptr, nullptr);
    ID3D11DeviceContext_GSGetShader(c, &s->geometry, nullptr, nullptr);
    ID3D11DeviceContext_HSGetShader(c, &s->hull, nullptr, nullptr);
    ID3D11DeviceContext_DSGetShader(c, &s->domain, nullptr, nullptr);
    ID3D11DeviceContext_PSGetShader(c, &s->pixel, nullptr, nullptr);
    ID3D11DeviceContext_PSGetShaderResources(c, 0, SAVED_TEXTURES, s->textures);
    if (g_context1) {
        ID3D11DeviceContext1_PSGetConstantBuffers1(g_context1, 0, 2, s->constants, s->constants_first,
                                                   s->constants_count);
    }
    else {
        ID3D11DeviceContext_PSGetConstantBuffers(c, 0, 2, s->constants);
    }
    ID3D11DeviceContext_OMGetRenderTargets(c, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, s->targets, &s->depth_target);
    ID3D11DeviceContext_OMGetBlendState(c, &s->blend, s->blend_factor, &s->sample_mask);
    ID3D11DeviceContext_OMGetDepthStencilState(c, &s->depth_state, &s->stencil_ref);
    ID3D11DeviceContext_RSGetState(c, &s->raster);
    s->viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &s->viewport_count, s->viewports);
}

#define RELEASE(object) do { if (object) { (object)->lpVtbl->Release(object); } } while (0)

/// Puts back what save() took, and gives back its references.
static void restore(ID3D11DeviceContext* c, SavedState* s) {
    ID3D11DeviceContext_IASetInputLayout(c, s->layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, s->topology);
    ID3D11DeviceContext_VSSetShader(c, s->vertex, nullptr, 0);
    ID3D11DeviceContext_GSSetShader(c, s->geometry, nullptr, 0);
    ID3D11DeviceContext_HSSetShader(c, s->hull, nullptr, 0);
    ID3D11DeviceContext_DSSetShader(c, s->domain, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(c, s->pixel, nullptr, 0);
    // targets before textures: a texture of the game's that our pass had as a target can be bound again
    ID3D11DeviceContext_OMSetRenderTargets(c, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, s->targets, s->depth_target);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, SAVED_TEXTURES, s->textures);
    if (g_context1) {
        ID3D11DeviceContext1_PSSetConstantBuffers1(g_context1, 0, 2, s->constants, s->constants_first,
                                                   s->constants_count);
    }
    else {
        ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 2, s->constants);
    }
    ID3D11DeviceContext_OMSetBlendState(c, s->blend, s->blend_factor, s->sample_mask);
    ID3D11DeviceContext_OMSetDepthStencilState(c, s->depth_state, s->stencil_ref);
    ID3D11DeviceContext_RSSetState(c, s->raster);
    ID3D11DeviceContext_RSSetViewports(c, s->viewport_count, s->viewports);

    RELEASE(s->layout);
    RELEASE(s->vertex);
    RELEASE(s->geometry);
    RELEASE(s->hull);
    RELEASE(s->domain);
    RELEASE(s->pixel);
    for (int i = 0; i < SAVED_TEXTURES; i++) {
        RELEASE(s->textures[i]);
    }
    for (int i = 0; i < 2; i++) {
        RELEASE(s->constants[i]);
    }
    for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        RELEASE(s->targets[i]);
    }
    RELEASE(s->depth_target);
    RELEASE(s->blend);
    RELEASE(s->depth_state);
    RELEASE(s->raster);
}

// ---------------------------------------------------------------------------------------------------------------
// the passes

/// Size of a 2D texture, or 0x0 if the resource is not one.
static void texture_size(ID3D11Resource* resource, UINT* width, UINT* height) {
    *width = 0;
    *height = 0;
    D3D11_RESOURCE_DIMENSION dimension;
    ID3D11Resource_GetType(resource, &dimension);
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        D3D11_TEXTURE2D_DESC desc;
        ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
        *width = desc.Width;
        *height = desc.Height;
    }
}

/// Size of the texture behind a view, or 0x0.
static void view_size(ID3D11View* view, UINT* width, UINT* height) {
    *width = 0;
    *height = 0;
    ID3D11Resource* resource = nullptr;
    ID3D11View_GetResource(view, &resource);
    if (resource) {
        texture_size(resource, width, height);
        ID3D11Resource_Release(resource);
    }
}

/// Our passes, between save() and restore() of the game's state. With compute, the occlusion is worked out (into
/// our first texture), blurred across (into the second) and blurred down (back into the first), and with the detail
/// passes the short-radius occlusion is worked out (into the third) and averaged (into the fourth); it is all fresh
/// from then on. Then the finished occlusion, times the detail, goes into `out` with `blend`.
static void run_passes(ID3D11DeviceContext* c, const bool compute, ID3D11RenderTargetView* out,
                       ID3D11BlendState* blend) {
    g_in_passes = true;
    SavedState saved = {0};
    save(c, &saved);

    constexpr ID3D11ShaderResourceView* const none[4] = {nullptr, nullptr, nullptr, nullptr};
    const bool detail = g_detail_radius > 0;
    ID3D11Buffer* const constants[2] = {g_res.camera, g_res.settings};
    const D3D11_VIEWPORT ao_viewport = {
            .Width = (FLOAT)g_res.ao_width, .Height = (FLOAT)g_res.ao_height,
            .MaxDepth = 1.0f
        };
    const D3D11_VIEWPORT screen_viewport = {
            .Width = (FLOAT)g_res.width, .Height = (FLOAT)g_res.height,
            .MaxDepth = 1.0f
        };
    constexpr FLOAT no_factor[4] = {0};

    ID3D11DeviceContext_IASetInputLayout(c, nullptr);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(c, g_res.vertex, nullptr, 0);
    ID3D11DeviceContext_GSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_HSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_DSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_RSSetState(c, g_res.raster);
    ID3D11DeviceContext_RSSetViewports(c, 1, &ao_viewport);
    ID3D11DeviceContext_OMSetDepthStencilState(c, g_res.no_depth, 0);
    ID3D11DeviceContext_OMSetBlendState(c, g_res.opaque, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 2, constants);
    // the game's depth target is unbound first so its depth can be read
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, none);

    if (compute) {
        // 1: occlusion, from the depth (t0) and normals (t1)
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.target[0], nullptr);
        ID3D11ShaderResourceView* const inputs[2] = {g_scene.depth, g_scene.normal};
        ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, inputs);
        ID3D11DeviceContext_PSSetShader(c, g_res.occlusion, nullptr, 0);
        g_real_draw(c, 3, 0);

        // 2: blur across, from the first texture (t2) into the second
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.target[1], nullptr);
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.view[0]);
        ID3D11DeviceContext_PSSetShader(c, g_res.blur_across, nullptr, 0);
        g_real_draw(c, 3, 0);

        // 3: blur down, from the second texture back into the first
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, none);
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.target[0], nullptr);
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.view[1]);
        ID3D11DeviceContext_PSSetShader(c, g_res.blur_down, nullptr, 0);
        g_real_draw(c, 3, 0);

        if (detail) {
            // 5: the detail at the screen's size, from the depth (t0) and normals (t1), still bound
            ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, none);
            ID3D11DeviceContext_RSSetViewports(c, 1, &screen_viewport);
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.target[2], nullptr);
            ID3D11DeviceContext_PSSetShader(c, g_res.detail, nullptr, 0);
            g_real_draw(c, 3, 0);

            // 6: the detail (t3) averaged into the fourth texture
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.target[3], nullptr);
            ID3D11DeviceContext_PSSetShaderResources(c, 3, 1, &g_res.view[2]);
            ID3D11DeviceContext_PSSetShader(c, g_res.detail_blur, nullptr, 0);
            g_real_draw(c, 3, 0);
        }
        g_fresh = true;
    }

    // 4: the finished occlusion (t2), times the finished detail (t3), into `out` at the screen's size, with the
    // depth (t0) to bring a half-size one up; the normals are unbound, `out` may be their texture
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &out, nullptr);
    ID3D11DeviceContext_RSSetViewports(c, 1, &screen_viewport);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &g_scene.depth);
    ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.view[0]);
    if (detail) {
        ID3D11DeviceContext_PSSetShaderResources(c, 3, 1, &g_res.view[3]);
    }
    ID3D11DeviceContext_OMSetBlendState(c, blend, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetShader(c, detail ? g_res.apply_detail : g_res.apply, nullptr, 0);
    g_real_draw(c, 3, 0);

    ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, none);
    restore(c, &saved);
    g_in_passes = false;
}

// ---------------------------------------------------------------------------------------------------------------
// the GPU time our work takes (debug_log_cost)

/// Starts timing, if a slot is free. Returns the slot, or -1.
static int timing_begin(ID3D11DeviceContext* c) {
    if (!g_log_cost) {
        return -1;
    }
    Timing* t = &g_timings[g_timing_next];
    if (t->pending) {
        return -1; // the GPU is that far behind: skip this one
    }
    if (!t->disjoint) {
        const D3D11_QUERY_DESC disjoint = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
        const D3D11_QUERY_DESC stamp = {.Query = D3D11_QUERY_TIMESTAMP};
        if (FAILED(ID3D11Device_CreateQuery(g_device, &disjoint, &t->disjoint)) ||
            FAILED(ID3D11Device_CreateQuery(g_device, &stamp, &t->start)) ||
            FAILED(ID3D11Device_CreateQuery(g_device, &stamp, &t->end))) {
            wsmod_log("ssao: could not make timing queries; debug_log_cost is off");
            g_log_cost = false;
            return -1;
        }
    }
    ID3D11DeviceContext_Begin(c, (ID3D11Asynchronous*)t->disjoint);
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous*)t->start);
    const int slot = (int)g_timing_next;
    g_timing_next = (g_timing_next + 1) % TIMINGS;
    return slot;
}

static void timing_end(ID3D11DeviceContext* c, const int slot) {
    if (slot < 0) {
        return;
    }
    Timing* t = &g_timings[slot];
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous*)t->end);
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous*)t->disjoint);
    t->pending = true;
}

/// Collects the timings the GPU has finished, without waiting, and logs an average now and then.
static void timing_collect(ID3D11DeviceContext* c) {
    for (int i = 0; i < TIMINGS; i++) {
        Timing* t = &g_timings[i];
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint;
        if (!t->pending || ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous*)t->disjoint, &disjoint,
                                                       sizeof disjoint, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue;
        }
        UINT64 start = 0;
        UINT64 end = 0;
        if (ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous*)t->start, &start, sizeof start,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous*)t->end, &end, sizeof end,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue; // the disjoint query ends last, so this should not happen; try again later
        }
        t->pending = false;
        if (disjoint.Disjoint || disjoint.Frequency == 0 || end < start) {
            continue;
        }
        const double ms = (double)(end - start) * 1000.0 / (double)disjoint.Frequency;
        g_timing_total_ms += ms;
        g_timing_max_ms = ms > g_timing_max_ms ? ms : g_timing_max_ms;
        if (++g_timing_count == TIMINGS_PER_LOG) {
            wsmod_log("ssao: GPU time per lighting round %.3f ms on average, %.3f ms at most (%u rounds, %ux%u; "
                      "occlusion worked out %u times, reused %u times)",
                      g_timing_total_ms / g_timing_count, g_timing_max_ms, g_timing_count, g_res.width,
                      g_res.height, g_computed, g_reused);
            g_computed = 0;
            g_reused = 0;
            g_timing_total_ms = 0;
            g_timing_max_ms = 0;
            g_timing_count = 0;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// the game's depth and normals, and the target on the normal texture

static void forget_normal_texture() {
    RELEASE(g_scene.normal_target);
    RELEASE(g_scene.normal_backup);
    RELEASE(g_scene.normal_texture);
    g_scene.normal_target = nullptr;
    g_scene.normal_backup = nullptr;
    g_scene.normal_texture = nullptr;
}

/// Makes a target on the texture behind the normal view, and a texture to copy it into, once per texture.
static bool have_normal_target() {
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(g_scene.normal, &resource);
    if (!resource) {
        return false;
    }
    if ((ID3D11Texture2D*)resource == g_scene.normal_texture) {
        ID3D11Resource_Release(resource);
        return g_scene.normal_target && g_scene.normal_backup;
    }
    forget_normal_texture();
    g_scene.normal_texture = (ID3D11Texture2D*)resource; // keeps the reference
    D3D11_RESOURCE_DIMENSION dimension;
    ID3D11Resource_GetType(resource, &dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(g_scene.normal_texture, &desc);
    D3D11_TEXTURE2D_DESC backup = desc;
    backup.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    backup.CPUAccessFlags = 0;
    backup.MiscFlags = 0;
    backup.Usage = D3D11_USAGE_DEFAULT;
    const bool made = (desc.BindFlags & D3D11_BIND_RENDER_TARGET) && desc.SampleDesc.Count == 1 &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, resource, nullptr,
            &g_scene.normal_target)) &&
        SUCCEEDED(ID3D11Device_CreateTexture2D(g_device, &backup, nullptr, &g_scene.normal_backup));
    if (!made && !g_said_no_target) {
        g_said_no_target = true;
        wsmod_log("ssao: cannot write the G-buffer's normal texture (format %u, bind flags 0x%x); "
                  "no ambient occlusion", (unsigned)desc.Format, desc.BindFlags);
    }
    return made;
}

/// At a lighting draw that reads the hardware depth: copies the game's camera constants (cb0[0..2]) into our
/// buffer on the GPU, and keeps the depth and normal views it reads (t3, t2).
static void take_camera(ID3D11DeviceContext* c) {
    ID3D11Buffer* buffer = nullptr;
    UINT first = 0;
    UINT count = 0;
    if (g_context1) {
        ID3D11DeviceContext1_PSGetConstantBuffers1(g_context1, 0, 1, &buffer, &first, &count);
    }
    else {
        ID3D11DeviceContext_PSGetConstantBuffers(c, 0, 1, &buffer);
    }
    if (!buffer) {
        return;
    }
    D3D11_BUFFER_DESC desc;
    ID3D11Buffer_GetDesc(buffer, &desc);
    const UINT offset = first * 16; // constant offsets count 16-byte constants
    if (offset + CAMERA_BYTES <= desc.ByteWidth) {
        const D3D11_BOX box = {.left = offset, .right = offset + CAMERA_BYTES, .bottom = 1, .back = 1};
        ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)g_res.camera, 0, 0, 0, 0,
                                                  (ID3D11Resource*)buffer, 0, &box);
        g_scene.have_camera = true;
    }
    else if (!g_said_offset_buffer) {
        g_said_offset_buffer = true;
        wsmod_log("ssao: the lighting constants are not where expected (%u bytes from %u); no occlusion",
                  desc.ByteWidth, offset);
    }
    ID3D11Buffer_Release(buffer);

    ID3D11ShaderResourceView* views[2] = {nullptr, nullptr}; // t2 normals, t3 depth
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 2, views);
    if (views[0] != g_scene.normal || views[1] != g_scene.depth) {
        g_fresh = false;
        if (g_trace && (++g_trace_view_changes <= 20 || g_trace_view_changes % 600 == 0)) {
            wsmod_log("ssao trace: the camera's views changed (%u times so far): normals %p -> %p, depth %p -> %p",
                      g_trace_view_changes, (void*)g_scene.normal, (void*)views[0], (void*)g_scene.depth,
                      (void*)views[1]);
        }
    }
    if (views[0] != g_scene.normal) {
        RELEASE(g_scene.normal);
        g_scene.normal = views[0];
    }
    else {
        RELEASE(views[0]);
    }
    if (views[1] != g_scene.depth) {
        RELEASE(g_scene.depth);
        g_scene.depth = views[1];
    }
    else {
        RELEASE(views[1]);
    }
}

/// Whether everything the passes need is there, for a target of this size.
static bool scene_fits(const UINT width, const UINT height) {
    if (!g_scene.have_camera || !g_scene.depth || !g_scene.normal) {
        return false;
    }
    UINT w = 0;
    UINT h = 0;
    view_size((ID3D11View*)g_scene.normal, &w, &h);
    UINT dw = 0;
    UINT dh = 0;
    view_size((ID3D11View*)g_scene.depth, &dw, &dh);
    return w == width && h == height && dw == width && dh == height;
}

// ---------------------------------------------------------------------------------------------------------------
// following the lighting rounds

static void say_running(const UINT width, const UINT height) {
    if (!g_said_running) {
        g_said_running = true;
        wsmod_log("ssao: drawing occlusion, %ux%u, into the G-buffer's ambient occlusion%s", width, height,
                  g_show_ao ? " (debug_show_ao: the occlusion alone is shown)" : "");
    }
}

/// What rounds.c needs to know about a lighting draw: its target (whose view comes back with a reference in `lit`),
/// the target's size, the viewport, and whether t3 holds a depth buffer.
static void describe_draw(ID3D11DeviceContext* c, WSModRoundDraw* draw, ID3D11RenderTargetView** lit) {
    *lit = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, lit, nullptr);
    draw->target = (uintptr_t)*lit;
    if (*lit) {
        UINT width = 0;
        UINT height = 0;
        view_size((ID3D11View*)*lit, &width, &height);
        draw->target_width = width;
        draw->target_height = height;
    }
    D3D11_VIEWPORT viewport = {0};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &viewport);
    if (viewports >= 1) {
        draw->viewport_x = viewport.TopLeftX;
        draw->viewport_y = viewport.TopLeftY;
        draw->viewport_width = viewport.Width;
        draw->viewport_height = viewport.Height;
    }
    ID3D11ShaderResourceView* normals = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 1, &normals);
    draw->normals = (uintptr_t)normals;
    RELEASE(normals); // only its identity is kept
    ID3D11ShaderResourceView* depth = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 3, 1, &depth);
    if (!depth) {
        return;
    }
    draw->depth_bound = true;
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(depth, &resource);
    ID3D11ShaderResourceView_Release(depth);
    if (resource) {
        D3D11_RESOURCE_DIMENSION dimension;
        ID3D11Resource_GetType(resource, &dimension);
        if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
            D3D11_TEXTURE2D_DESC desc;
            ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
            draw->depth_is_buffer = (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0;
        }
        ID3D11Resource_Release(resource);
    }
}

/// What came of a round, for the trace.
typedef enum {
    OUTCOME_NOT_SCENE = 0, // not a round that lights the scene
    OUTCOME_APPLIED, // the occlusion went into the G-buffer's alpha
    OUTCOME_NOT_READY, // our textures could not be made
    OUTCOME_NO_FIT, // no camera yet, or the depth and normal views are not the target's size
    OUTCOME_NO_NORMAL_TARGET, // the G-buffer's normal texture cannot be written
} Outcome;

static const char* const OUTCOME_NAMES[] = {
        [OUTCOME_NOT_SCENE] = "not the scene", [OUTCOME_APPLIED] = "applied",
        [OUTCOME_NOT_READY] = "textures not made", [OUTCOME_NO_FIT] = "no camera or views of another size",
        [OUTCOME_NO_NORMAL_TARGET] = "normal texture not writable",
    };

// the trace (debug_ao_trace = yes): what came of the round in progress, and whether the views its deciding draw reads (t2,
// t3) are the ones the occlusion is worked out from
static Outcome g_outcome;
static bool g_views_match = true;

/// Whether the pixel shader's t2 and t3 now are the normal and depth views the occlusion is worked out from.
static bool views_are_the_scenes(ID3D11DeviceContext* c) {
    ID3D11ShaderResourceView* views[2] = {nullptr, nullptr};
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 2, views);
    const bool same = views[0] == g_scene.normal && views[1] == g_scene.depth;
    RELEASE(views[0]);
    RELEASE(views[1]);
    return same;
}

/// At the draw that decides a round that lights the scene: puts the occlusion into the G-buffer's alpha, before any
/// of the round's sky light reads it.
///
/// @return true if it did.
static bool apply_occlusion(ID3D11DeviceContext* c) {
    UINT width = 0;
    UINT height = 0;
    view_size((ID3D11View*)g_lit, &width, &height);
    if (g_trace) {
        g_views_match = views_are_the_scenes(c);
    }
    if (!ready_for(width, height)) {
        g_outcome = OUTCOME_NOT_READY;
        return false;
    }
    if (!scene_fits(width, height)) {
        g_outcome = OUTCOME_NO_FIT;
        // the first round: the camera and views come from its lighting, for the next one
        if (g_scene.have_camera && !g_said_no_views) {
            g_said_no_views = true;
            wsmod_log("ssao: the depth or normal views do not match the %ux%u target; waiting for new ones",
                      width, height);
        }
        return false;
    }
    if (!have_normal_target()) {
        g_outcome = OUTCOME_NO_NORMAL_TARGET;
        return false;
    }
    g_outcome = OUTCOME_APPLIED;
    const int timing = timing_begin(c);
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_scene.normal_backup,
                                     (ID3D11Resource*)g_scene.normal_texture);
    *(g_fresh ? &g_reused : &g_computed) += 1;
    run_passes(c, !g_fresh, g_scene.normal_target, g_res.multiply_alpha);
    timing_end(c, timing);
    say_running(width, height);
    return true;
}

// kinds of round already logged by the trace, and how often scene rounds went without the occlusion
#define TRACE_KINDS 64
static char g_trace_kinds[TRACE_KINDS][320];
static unsigned g_trace_window[TRACE_KINDS];
static ULONGLONG g_trace_window_start;
static unsigned g_trace_kind_count;
static unsigned g_trace_missed;

/// With trace: logs a kind of round the first time it is seen, and scene rounds that went without the occlusion
/// (the first 20, then every 600th).
static void trace_round(const WSModRound* ended) {
    const WSModRoundDraw* d = &ended->deciding;
    char variants[96] = "";
    size_t used = 0;
    for (int v = 0; v < WSMOD_SUN_VARIANTS && used + 8 < sizeof variants; v++) {
        if (ended->sun_variants[v / 64] & ((uint64_t)1 << (v % 64))) {
            used += (size_t)snprintf(variants + used, sizeof variants - used, "%s%d", used ? " " : "", v);
        }
    }
    const char* normals = !d->normals ? "none" : d->normals == (uintptr_t)g_scene.normal ? "the scene's" : "other";
    char kind[sizeof g_trace_kinds[0]];
    snprintf(kind, sizeof kind,
             "target %ux%u, viewport %.1f,%.1f %.1fx%.1f, depth %s, normals %s, sun [%s]%s%s, %s%s%s",
             d->target_width, d->target_height, (double)d->viewport_x, (double)d->viewport_y,
             (double)d->viewport_width, (double)d->viewport_height,
             !ended->decided ? "?" : !d->depth_bound ? "none" : d->depth_is_buffer ? "buffer" : "not a buffer",
             normals, variants, ended->fill_draws ? ", fill" : "", ended->point_draws ? ", point lights" : "",
             OUTCOME_NAMES[g_outcome], ended->scene && !g_views_match ? ", reads other views than the occlusion's" : "",
             ended->scene && !ended->took_camera ? ", no camera taken" : "");
    unsigned index = 0;
    while (index < g_trace_kind_count && strcmp(g_trace_kinds[index], kind) != 0) {
        index++;
    }
    if (index == g_trace_kind_count && g_trace_kind_count < TRACE_KINDS) {
        memcpy(g_trace_kinds[g_trace_kind_count++], kind, sizeof kind);
        wsmod_log("ssao trace: kind %u, new (%u draws): %s", index, ended->draws, kind);
    }
    // every 2 seconds, how many rounds of each kind there were
    if (index < TRACE_KINDS) {
        g_trace_window[index]++;
    }
    const ULONGLONG now = GetTickCount64();
    if (now - g_trace_window_start >= 2000) {
        char line[512];
        size_t n = 0;
        for (unsigned i = 0; i < g_trace_kind_count && n + 16 < sizeof line; i++) {
            if (g_trace_window[i]) {
                n += (size_t)snprintf(line + n, sizeof line - n, " %u:%u", i, g_trace_window[i]);
            }
        }
        if (g_trace_window_start) {
            wsmod_log("ssao trace: rounds by kind in the last %.1f s (kind:count):%s",
                      (double)(now - g_trace_window_start) / 1000.0, line);
        }
        memset(g_trace_window, 0, sizeof g_trace_window);
        g_trace_window_start = now;
    }
    if (ended->scene && (g_outcome != OUTCOME_APPLIED || !g_views_match)) {
        g_trace_missed++;
        if (g_trace_missed <= 20 || g_trace_missed % 600 == 0) {
            wsmod_log("ssao trace: scene round without the occlusion where it is read (%u so far): %s",
                      g_trace_missed, kind);
        }
    }
}

/// When a round ends: if its occlusion went into the G-buffer's alpha, the alpha is put back, and with debug_show_ao the
/// occlusion is drawn over the lit image. Gives back the reference to the round's target.
static void end_round(ID3D11DeviceContext* c, const WSModRound* ended) {
    if (g_trace) {
        trace_round(ended);
    }
    g_outcome = OUTCOME_NOT_SCENE;
    g_views_match = true;
    if (ended->applied && !g_res.broken) {
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_scene.normal_texture,
                                         (ID3D11Resource*)g_scene.normal_backup);
        if (g_show_ao) {
            run_passes(c, false, g_lit, g_res.opaque);
        }
    }
    RELEASE(g_lit);
    g_lit = nullptr;
}

/// The pixel shader bound now (with a reference, or NULL), and which lighting shader it is, from the mark
/// create_pixel_shader_detour left on it.
static WSModLightingShader current_shader(ID3D11DeviceContext* c, ID3D11PixelShader** bound) {
    WSModLightingShader shader = {.role = WSMOD_LIGHTING_NONE, .variant = -1};
    *bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, bound, nullptr, nullptr);
    if (!*bound) {
        return shader;
    }
    UINT size = sizeof shader;
    if (FAILED(ID3D11PixelShader_GetPrivateData(*bound, &ROLE_GUID, &size, &shader)) || size != sizeof shader) {
        shader = (WSModLightingShader){.role = WSMOD_LIGHTING_NONE, .variant = -1};
    }
    return shader;
}

/// For an even LightSunSkyPS variant while the occlusion is in the G-buffer's alpha: its odd partner, which applies
/// it. NULL to draw with the game's shader.
static ID3D11PixelShader* partner_for(const WSModLightingShader shader) {
    if (!wsmod_round_swaps(&g_round, shader)) {
        return nullptr;
    }
    ID3D11PixelShader* partner = atomic_load_explicit(&g_with_occlusion[shader.variant + 1], memory_order_acquire);
    if (!partner && !g_said_no_partner[shader.variant]) {
        g_said_no_partner[shader.variant] = true;
        wsmod_log("ssao: the game drew LightSunSkyPS variant %d, which leaves out ambient occlusion, and variant %d "
                  "is not there to draw it with; those parts stay without it", shader.variant, shader.variant + 1);
    }
    else if (partner && !g_said_swapping) {
        g_said_swapping = true;
        wsmod_log("ssao: drawing the game's sky light with its ambient-occlusion variant where it had left it out "
                  "(first: %d for %d)", shader.variant + 1, shader.variant);
    }
    return partner;
}

/// Before each of the game's draws: follows the lighting rounds (rounds.c decides, this does the work).
///
/// @return the shader to draw with in place of the game's (see partner_for), or NULL.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return nullptr;
    }
    if (g_res.broken) {
        if (g_round.open) {
            const WSModRound ended = g_round;
            g_round = (WSModRound){0};
            end_round(c, &ended); // gives back the round's reference (and the G-buffer's alpha)
        }
        return nullptr;
    }
    ID3D11PixelShader* bound = nullptr;
    WSModRoundDraw draw = {.shader = current_shader(c, &bound)};
    RELEASE(bound); // the context keeps it; only its mark was needed
    ID3D11RenderTargetView* lit = nullptr;
    if (draw.shader.role != WSMOD_LIGHTING_NONE) {
        describe_draw(c, &draw, &lit);
    }
    const WSModRoundSteps steps = wsmod_round_step(&g_round, &draw);
    if (steps.end) {
        end_round(c, &steps.ended);
        if (g_log_cost && draw.shader.role == WSMOD_LIGHTING_NONE) {
            timing_collect(c);
        }
    }
    if (draw.shader.role == WSMOD_LIGHTING_NONE) {
        return nullptr;
    }
    if (!g_lit) {
        g_lit = lit; // keeps the reference for the round
    }
    else {
        RELEASE(lit);
    }
    if (steps.decide && steps.scene && apply_occlusion(c)) {
        wsmod_round_applied(&g_round);
    }
    if (steps.take_camera) {
        take_camera(c);
    }
    return partner_for(draw.shader);
}

/// Binds `partner` for one draw of the game's, then puts the game's shader back.
static ID3D11PixelShader* swap_in(ID3D11DeviceContext* c, ID3D11PixelShader* partner) {
    ID3D11PixelShader* game = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &game, nullptr, nullptr);
    ID3D11DeviceContext_PSSetShader(c, partner, nullptr, 0);
    return game;
}

static void swap_out(ID3D11DeviceContext* c, ID3D11PixelShader* game) {
    ID3D11DeviceContext_PSSetShader(c, game, nullptr, 0);
    RELEASE(game);
}

static void STDMETHODCALLTYPE draw_detour(ID3D11DeviceContext* c, const UINT count, const UINT first) {
    ID3D11PixelShader* partner = before_draw(c);
    if (!partner) {
        g_real_draw(c, count, first);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, partner);
    g_real_draw(c, count, first);
    swap_out(c, game);
}

static void STDMETHODCALLTYPE draw_indexed_detour(ID3D11DeviceContext* c, const UINT count, const UINT first,
                                                  const INT base) {
    ID3D11PixelShader* partner = before_draw(c);
    if (!partner) {
        g_real_draw_indexed(c, count, first, base);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, partner);
    g_real_draw_indexed(c, count, first, base);
    swap_out(c, game);
}

static void STDMETHODCALLTYPE draw_instanced_detour(ID3D11DeviceContext* c, const UINT count, const UINT instances,
                                                    const UINT first, const UINT first_instance) {
    ID3D11PixelShader* partner = before_draw(c);
    if (!partner) {
        g_real_draw_instanced(c, count, instances, first, first_instance);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, partner);
    g_real_draw_instanced(c, count, instances, first, first_instance);
    swap_out(c, game);
}

static void STDMETHODCALLTYPE draw_indexed_instanced_detour(ID3D11DeviceContext* c, const UINT count,
                                                            const UINT instances, const UINT first, const INT base,
                                                            const UINT first_instance) {
    ID3D11PixelShader* partner = before_draw(c);
    if (!partner) {
        g_real_draw_indexed_instanced(c, count, instances, first, base, first_instance);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, partner);
    g_real_draw_indexed_instanced(c, count, instances, first, base, first_instance);
    swap_out(c, game);
}

/// When the game binds the G-buffer's normal texture as a render target, the occlusion worked out from it is no
/// longer fresh.
static void before_set_targets(ID3D11DeviceContext* c, const UINT count, ID3D11RenderTargetView* const* targets) {
    if (!g_fresh || g_in_passes || !targets || count == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL ||
        c != atomic_load_explicit(&g_context, memory_order_relaxed) || !g_scene.normal_texture) {
        return;
    }
    for (UINT i = 0; i < count && i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        if (!targets[i]) {
            continue;
        }
        ID3D11Resource* resource = nullptr;
        ID3D11RenderTargetView_GetResource(targets[i], &resource);
        const bool normals = resource == (ID3D11Resource*)g_scene.normal_texture;
        RELEASE(resource);
        if (normals) {
            g_fresh = false;
            return;
        }
    }
}

static void STDMETHODCALLTYPE set_targets_detour(ID3D11DeviceContext* c, const UINT count,
                                                 ID3D11RenderTargetView* const* targets,
                                                 ID3D11DepthStencilView* depth) {
    before_set_targets(c, count, targets);
    g_real_set_targets(c, count, targets, depth);
}

static void STDMETHODCALLTYPE set_targets_and_views_detour(ID3D11DeviceContext* c, const UINT count,
                                                           ID3D11RenderTargetView* const* targets,
                                                           ID3D11DepthStencilView* depth, const UINT first_view,
                                                           const UINT view_count,
                                                           ID3D11UnorderedAccessView* const* views,
                                                           const UINT* counts) {
    before_set_targets(c, count, targets);
    g_real_set_targets_and_views(c, count, targets, depth, first_view, view_count, views, counts);
}

// ---------------------------------------------------------------------------------------------------------------
// the device

/// Whether `size` bytes from `start` can be read: committed memory, readable, not a guard page.
static bool readable(const unsigned char* start, const size_t size) {
    const unsigned char* at = start;
    while (at < start + size) {
        MEMORY_BASIC_INFORMATION info;
        if (VirtualQuery(at, &info, sizeof info) != sizeof info || info.State != MEM_COMMIT ||
            (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            !(info.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
            return false;
        }
        at = (const unsigned char*)info.BaseAddress + info.RegionSize;
    }
    return true;
}

/// Keeps an odd variant (with a reference) unless one is kept already; otherwise gives the reference back.
static void keep_with_occlusion(const int variant, ID3D11PixelShader* shader) {
    ID3D11PixelShader* none = nullptr;
    if (!atomic_compare_exchange_strong_explicit(&g_with_occlusion[variant], &none, shader, memory_order_acq_rel,
                                                 memory_order_acquire)) {
        ID3D11PixelShader_Release(shader);
    }
}

/// When the game makes an even LightSunSkyPS variant, makes its odd partner from the bytecode that follows it in the
/// game's copy of the .sho file: the next "DXBC" within 16 bytes, if it is readable and has the partner's checksum.
static void make_partner(ID3D11Device* device, const unsigned char* bytecode, const SIZE_T size, const int variant) {
    if (atomic_load_explicit(&g_with_occlusion[variant + 1], memory_order_acquire)) {
        return;
    }
    for (SIZE_T gap = 0; gap <= 16; gap += 4) {
        const unsigned char* next = bytecode + size + gap;
        if (!readable(next, 32) || memcmp(next, "DXBC", 4) != 0) {
            continue;
        }
        uint32_t next_size = 0;
        memcpy(&next_size, next + 24, sizeof next_size);
        if (next_size < 32 || next_size > 1u << 20 || !readable(next, next_size)) {
            return;
        }
        const WSModLightingShader partner = wsmod_lighting_shader(next, next_size);
        if (partner.variant != variant + 1) {
            return;
        }
        ID3D11PixelShader* shader = nullptr;
        if (SUCCEEDED(g_real_create_pixel_shader(device, next, next_size, nullptr, &shader)) && shader) {
            keep_with_occlusion(variant + 1, shader);
        }
        return;
    }
}

/// Marks the game's lighting shaders as they are made, so a draw can tell them apart without a lookup table, and
/// keeps or makes the LightSunSkyPS variants that apply the ambient occlusion.
static HRESULT STDMETHODCALLTYPE create_pixel_shader_detour(ID3D11Device* device, const void* bytecode,
                                                            const SIZE_T size, ID3D11ClassLinkage* linkage,
                                                            ID3D11PixelShader** shader) {
    const HRESULT hr = g_real_create_pixel_shader(device, bytecode, size, linkage, shader);
    if (FAILED(hr) || !shader || !*shader) {
        return hr;
    }
    const WSModLightingShader found = wsmod_lighting_shader(bytecode, size);
    if (found.role == WSMOD_LIGHTING_NONE ||
        FAILED(ID3D11PixelShader_SetPrivateData(*shader, &ROLE_GUID, sizeof found, &found))) {
        return hr;
    }
    atomic_fetch_add(&g_lighting_shaders, 1);
    if (found.variant >= 0 && found.variant < WSMOD_SUN_VARIANTS) {
        if (found.variant % 2 == 1) {
            ID3D11PixelShader_AddRef(*shader);
            keep_with_occlusion(found.variant, *shader);
        }
        else {
            make_partner(device, bytecode, size, found.variant);
        }
    }
    return hr;
}

typedef struct {
    void* target;
    const char* name;
    void* detour;
    void** original;
} Method;

static void hook_device(const ID3D11Device* device, const ID3D11DeviceContext* context) {
    g_device_hooked = true;
    const Method methods[] = {
            {
                .target = (void*)device->lpVtbl->CreatePixelShader, .name = "ID3D11Device::CreatePixelShader",
                .detour = (void*)create_pixel_shader_detour, .original = (void**)&g_real_create_pixel_shader
            },
            {
                .target = (void*)context->lpVtbl->Draw, .name = "ID3D11DeviceContext::Draw",
                .detour = (void*)draw_detour, .original = (void**)&g_real_draw
            },
            {
                .target = (void*)context->lpVtbl->DrawIndexed, .name = "ID3D11DeviceContext::DrawIndexed",
                .detour = (void*)draw_indexed_detour, .original = (void**)&g_real_draw_indexed
            },
            {
                .target = (void*)context->lpVtbl->DrawInstanced, .name = "ID3D11DeviceContext::DrawInstanced",
                .detour = (void*)draw_instanced_detour, .original = (void**)&g_real_draw_instanced
            },
            {
                .target = (void*)context->lpVtbl->DrawIndexedInstanced,
                .name = "ID3D11DeviceContext::DrawIndexedInstanced",
                .detour = (void*)draw_indexed_instanced_detour, .original = (void**)&g_real_draw_indexed_instanced
            },
            {
                .target = (void*)context->lpVtbl->OMSetRenderTargets, .name = "ID3D11DeviceContext::OMSetRenderTargets",
                .detour = (void*)set_targets_detour, .original = (void**)&g_real_set_targets
            },
            {
                .target = (void*)context->lpVtbl->OMSetRenderTargetsAndUnorderedAccessViews,
                .name = "ID3D11DeviceContext::OMSetRenderTargetsAndUnorderedAccessViews",
                .detour = (void*)set_targets_and_views_detour, .original = (void**)&g_real_set_targets_and_views
            },
        };
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        if (!wsmod_hook_install_address(methods[i].target, methods[i].name, methods[i].detour,
                                        methods[i].original)) {
            // a draw hook missing would leave rounds unseen or unended: better no occlusion at all
            wsmod_log("ssao: could not hook %s; turned off", methods[i].name);
            g_res.broken = true;
            return;
        }
    }
}

static HRESULT WINAPI create_device_detour(IDXGIAdapter* adapter, const D3D_DRIVER_TYPE driver_type,
                                           const HMODULE software, const UINT flags,
                                           const D3D_FEATURE_LEVEL* levels, const UINT level_count,
                                           const UINT sdk_version, ID3D11Device** device,
                                           D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context) {
    const HRESULT hr = g_real_create_device(adapter, driver_type, software, flags, levels, level_count, sdk_version,
                                            device, level, context);
    // only the game's first real device; a call without a device pointer only asks what the hardware supports
    if (FAILED(hr) || !device || !*device || g_device_hooked ||
        !wsmod_game_image_contains(__builtin_return_address(0))) {
        return hr;
    }
    ID3D11DeviceContext* immediate = nullptr;
    ID3D11Device_GetImmediateContext(*device, &immediate);
    if (!immediate) {
        return hr;
    }
    g_device = *device; // the game keeps it for as long as it runs
    ID3D11DeviceContext1* context1 = nullptr;
    if (SUCCEEDED(ID3D11DeviceContext_QueryInterface(immediate, &CONTEXT1_IID, (void**)&context1)) && context1) {
        g_context1 = context1;
        ID3D11DeviceContext1_Release(context1); // the same object as the immediate context, which the device keeps
    }
    hook_device(*device, immediate);
    atomic_store(&g_context, immediate);
    ID3D11DeviceContext_Release(immediate);
    wsmod_log("ssao: the game made its D3D11 device; waiting for its lighting shaders");
    return hr;
}

/// Reads the settings and hooks D3D11CreateDevice.
///
/// @param settings  The [ssao] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    uint32_t strength = DEFAULT_STRENGTH;
    uint32_t radius_cm = DEFAULT_RADIUS_CM;
    bool enable_detail_pass = true;
    uint32_t detail_strength = DEFAULT_DETAIL_STRENGTH;
    uint32_t detail_radius_cm = DEFAULT_DETAIL_RADIUS_CM;
    bool show_ao = false;
    bool half_resolution = true;
    bool log_cost = false;
    bool trace = false;
    char error[160];
    if (!wsmod_ini_section_uint(settings, "strength", 0, MAX_STRENGTH, &strength, error,
                                sizeof error) ||
        !wsmod_ini_section_uint(settings, "radius_cm", MIN_RADIUS_CM, MAX_RADIUS_CM, &radius_cm, error,
                                sizeof error) ||
        !wsmod_ini_section_flag(settings, "enable_detail_pass", &enable_detail_pass, error, sizeof error) ||
        !wsmod_ini_section_uint(settings, "detail_strength", 0, MAX_STRENGTH, &detail_strength, error,
                                sizeof error) ||
        !wsmod_ini_section_uint(settings, "detail_radius_cm", MIN_RADIUS_CM, MAX_DETAIL_RADIUS_CM, &detail_radius_cm,
                                error,
                                sizeof error) ||
        !wsmod_ini_section_flag(settings, "half_resolution", &half_resolution, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "debug_show_ao", &show_ao, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "debug_log_cost", &log_cost, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "debug_ao_trace", &trace, error, sizeof error)) {
        wsmod_log("ssao: [ssao] rejected, nothing changed (%s)", error);
        return;
    }
    g_strength = (float)strength / 100.0f;
    g_radius = (float)radius_cm / 100.0f;
    g_detail_strength = (float)detail_strength / 100.0f;
    g_detail_radius = enable_detail_pass ? (float)detail_radius_cm / 100.0f : 0.0f;
    g_show_ao = show_ao;
    g_log_cost = log_cost;
    g_trace = trace;
    g_scale = half_resolution ? 2 : 1;

    // the game loads it later itself; loading it now (the same DLL, DXVK's under Wine) lets the hook find it
    if (!LoadLibraryW(L"d3d11.dll")) {
        wsmod_log("ssao: could not load d3d11.dll (error %lu), nothing changed", GetLastError());
        return;
    }
    if (!wsmod_hook_install_api(L"d3d11.dll", "D3D11CreateDevice", (void*)create_device_detour,
                                (void**)&g_real_create_device)) {
        wsmod_log("ssao: could not hook D3D11CreateDevice, nothing changed (frame_probe hooks the same functions: "
            "the two cannot be on together)");
        return;
    }
    char detail_text[64] = "no detail";
    if (g_detail_radius > 0) {
        snprintf(detail_text, sizeof detail_text, "detail %u%% at %u cm", detail_strength, detail_radius_cm);
    }
    wsmod_log("ssao: strength %u%%, radius %u cm, %s, %s resolution%s%s%s", strength, radius_cm, detail_text,
              half_resolution ? "half" : "full", show_ao ? ", debug_show_ao" : "", log_cost ? ", debug_log_cost" : "",
              trace ? ", debug_ao_trace" : "");
}

const WSModFeature wsmod_ssao_feature = {
        .name = "ssao",
        .enabled_by_default = false,
        .description =
        "# Off by default. Ambient occlusion: darkens creases, corners and the ground under things, which the game's\n"
        "# lighting leaves as bright as open surfaces. It goes into the game's own ambient occlusion, so only the sky's\n"
        "# light is darkened, not the sun's; fog, water, particles and the interface are not touched. Cannot be on\n"
        "# together with frame_probe.\n",
        .default_settings =
        "# how dark hidden places get, in percent (0-400)\n"
        "# strength = 250\n"
        "# how far around each point to look for things that hide it, in centimetres of the game world (10-1000)\n"
        "# radius_cm = 250\n"
        "# yes = look a second time, close up and at the screen's full size, for small detail such as grass and\n"
        "# creases, which the wide look steps over\n"
        "# enable_detail_pass = yes\n"
        "# how dark and how far for that second look (0-400; 10-200 cm)\n"
        "# detail_strength = 200\n"
        "# detail_radius_cm = 40\n"
        "# yes = work the occlusion out at half the screen's size (about a quarter of the cost), no = at full size\n"
        "# half_resolution = yes\n"
        "#\n"
        "# for debugging only: these make the game look broken or fill the log, leave them off to play\n"
        "# yes = show only the occlusion, in grey, instead of the scene (to judge it)\n"
        "# debug_show_ao = no\n"
        "# yes = log the GPU time of the occlusion every 600 lighting rounds\n"
        "# debug_log_cost = no\n"
        "# yes = log the kinds of lighting round seen and why one went without the occlusion (to find bugs)\n"
        "# debug_ao_trace = no\n",
        .keys = KEYS,
        .apply = apply,
    };
