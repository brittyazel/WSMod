// ssao.c - the hooks, the round tracking and the passes
//
// How a frame of the game looks (from frame_probe): the G-buffer is drawn, then a lighting round adds every light
// into a lit-image target (FillPS marks a light's volume in the stencil, LightSunSkyPS and LightPS light it), then
// fog (FogDepthPS, FogPS) follows. A second round relights the scene with grass and clutter into another target,
// and a 64x64 round lights a preview. Here a round starts at its first lighting draw and ends at the first draw
// that is not one, or at a draw into another target.
//
// The game already has a slot for ambient occlusion: LightSunSkyPS multiplies its sky light (and only that) by the
// alpha of the G-buffer target it reads as t2, which also holds the normals. So by default (ambient_only) the
// occlusion is multiplied into that alpha when a round starts, the game's own lighting applies it to ambient light
// only, and the alpha is put back from a copy when the round ends (the second round relights the same G-buffer).
// With ambient_only = no, the occlusion is multiplied into the lit image when the round ends instead, which also
// darkens direct light.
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
#include "ssao_shaders.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdatomic.h>

static const char* const KEYS[] = {"strength", "radius_cm", "ambient_only", "show_ao", "log_cost", nullptr};
constexpr uint32_t DEFAULT_STRENGTH = 150; // percent
constexpr uint32_t MAX_STRENGTH = 400;
constexpr uint32_t DEFAULT_RADIUS_CM = 250;
constexpr uint32_t MIN_RADIUS_CM = 10;
constexpr uint32_t MAX_RADIUS_CM = 1000;

// a lit-image target smaller than this is a preview (the game lights a 64x64 one), not the scene
constexpr UINT MIN_TARGET_SIZE = 256;

// how many of the pixel shader's texture slots are saved and put back around the passes; the game uses 8
#define SAVED_TEXTURES 8

// the bytes of the camera constants: cb0[0..2] of the lighting shader
#define CAMERA_BYTES 48

// with log_cost: GPU timings in flight (read back a few frames later), and how many go into each logged average
#define TIMINGS 8
#define TIMINGS_PER_LOG 600

// marks a pixel shader with its WSModLightingRole (ID3D11DeviceChild private data)
static const GUID ROLE_GUID = {0x5e1d0a0c, 0x2b6f, 0x4c9e, {0x9a, 0x51, 0x3d, 0x7c, 0x11, 0xa4, 0x6b, 0x02}};
// IID_ID3D11DeviceContext1, written out so the loader needs no GUID library
static const GUID CONTEXT1_IID = {0xbb2c6faa, 0xb5fb, 0x4082, {0x8e, 0x6b, 0x38, 0x8b, 0x8c, 0xfa, 0x90, 0xe1}};

typedef HRESULT (WINAPI *CreateDeviceFn)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*,
                                         UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
typedef HRESULT (STDMETHODCALLTYPE *CreatePixelShaderFn)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*,
                                                         ID3D11PixelShader**);
typedef void (STDMETHODCALLTYPE *DrawFn)(ID3D11DeviceContext*, UINT, UINT);
typedef void (STDMETHODCALLTYPE *DrawIndexedFn)(ID3D11DeviceContext*, UINT, UINT, INT);
typedef void (STDMETHODCALLTYPE *DrawInstancedFn)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
typedef void (STDMETHODCALLTYPE *DrawIndexedInstancedFn)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);

static CreateDeviceFn g_real_create_device;
static CreatePixelShaderFn g_real_create_pixel_shader;
static DrawFn g_real_draw;
static DrawIndexedFn g_real_draw_indexed;
static DrawInstancedFn g_real_draw_instanced;
static DrawIndexedInstancedFn g_real_draw_indexed_instanced;

// settings, fixed after apply
static float g_radius;
static float g_strength;
static bool g_ambient_only;
static bool g_show_ao;
static bool g_log_cost;

static bool g_device_hooked;
static _Atomic(ID3D11DeviceContext*) g_context; // the game's immediate context; draws on any other are ignored
static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; NULL if there is none
static atomic_uint g_lighting_shaders; // how many of the game's lighting shaders were made (for the log)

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
    ID3D11Buffer* camera; // the copy of the game's camera constants
    ID3D11Buffer* settings; // radius, strength, bias
    ID3D11BlendState* opaque;
    ID3D11BlendState* multiply;       // the lit image's colour times the occlusion
    ID3D11BlendState* multiply_alpha; // the G-buffer's alpha (ambient occlusion) times the occlusion
    ID3D11RasterizerState* raster;
    ID3D11DepthStencilState* no_depth;
    UINT width;
    UINT height;
    ID3D11RenderTargetView* target[2]; // the raw occlusion, then the half-blurred one
    ID3D11ShaderResourceView* view[2];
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

/// The lighting round in progress.
typedef struct {
    bool open;
    bool skip;        // a preview round, or the scene's views do not fit it
    bool took_camera; // the camera and views were refreshed from this round's lighting
    bool applied;     // the occlusion went into the G-buffer's alpha: put it back at the end
    ID3D11RenderTargetView* lit; // the game's lit-image target, with a reference
} Round;

static Round g_round;

/// GPU timestamps around our work, with log_cost.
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
    for (int i = 0; i < 2; i++) {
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
}

/// Makes the shaders, buffers and states, once. They do not depend on the screen size.
static bool make_fixed_objects() {
    const D3D11_BUFFER_DESC camera_desc = {
            .ByteWidth = CAMERA_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const float settings[4] = {g_radius, g_strength, g_radius * 0.02f, 0.0f};
    const D3D11_BUFFER_DESC settings_desc = {
            .ByteWidth = sizeof settings, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA settings_data = {.pSysMem = settings};

    D3D11_BLEND_DESC opaque = {0};
    opaque.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // the lit image times the occlusion; its alpha is kept
    D3D11_BLEND_DESC multiply = opaque;
    multiply.RenderTarget[0] = (D3D11_RENDER_TARGET_BLEND_DESC){
            .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ZERO, .DestBlend = D3D11_BLEND_SRC_COLOR,
            .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_ONE,
            .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL,
        };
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
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &camera_desc, nullptr, &g_res.camera)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings_desc, &settings_data, &g_res.settings)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &opaque, &g_res.opaque)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &multiply, &g_res.multiply)) &&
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
        release_textures();
        if (!make_texture(width, height, &g_res.target[0], &g_res.view[0]) ||
            !make_texture(width, height, &g_res.target[1], &g_res.view[1])) {
            wsmod_log("ssao: could not make its %ux%u textures; the picture stays as it was", width, height);
            release_textures();
            g_res.broken = true;
            return false;
        }
        g_res.width = width;
        g_res.height = height;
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
/// our first texture) and blurred across (into the second); then the second is blurred down into `out` with
/// `blend`. Without compute only the last pass runs, on what an earlier call left in the second texture.
static void run_passes(ID3D11DeviceContext* c, const bool compute, ID3D11RenderTargetView* out,
                       ID3D11BlendState* blend) {
    SavedState saved = {0};
    save(c, &saved);

    ID3D11ShaderResourceView* const none[3] = {nullptr, nullptr, nullptr};
    ID3D11Buffer* const constants[2] = {g_res.camera, g_res.settings};
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)g_res.width, .Height = (FLOAT)g_res.height, .MaxDepth = 1.0f};
    const FLOAT no_factor[4] = {0};

    ID3D11DeviceContext_IASetInputLayout(c, nullptr);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(c, g_res.vertex, nullptr, 0);
    ID3D11DeviceContext_GSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_HSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_DSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_RSSetState(c, g_res.raster);
    ID3D11DeviceContext_RSSetViewports(c, 1, &viewport);
    ID3D11DeviceContext_OMSetDepthStencilState(c, g_res.no_depth, 0);
    ID3D11DeviceContext_OMSetBlendState(c, g_res.opaque, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 2, constants);
    // the game's depth target is unbound first so its depth can be read
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 3, none);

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
    }

    // 3: blur down, from the second texture into `out`; the normals are unbound, `out` may be their texture
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 3, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &out, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &g_scene.depth);
    ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.view[1]);
    ID3D11DeviceContext_OMSetBlendState(c, blend, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetShader(c, g_res.blur_down, nullptr, 0);
    g_real_draw(c, 3, 0);

    ID3D11DeviceContext_PSSetShaderResources(c, 0, 3, none);
    restore(c, &saved);
}

// ---------------------------------------------------------------------------------------------------------------
// the GPU time our work takes (log_cost)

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
            wsmod_log("ssao: could not make timing queries; log_cost is off");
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
            wsmod_log("ssao: GPU time per lighting round %.3f ms on average, %.3f ms at most (%u rounds, %ux%u)",
                      g_timing_total_ms / g_timing_count, g_timing_max_ms, g_timing_count, g_res.width,
                      g_res.height);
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
        wsmod_log("ssao: drawing occlusion, %ux%u, %s%s", width, height,
                  g_ambient_only ? "into the G-buffer's ambient occlusion" : "over the lit image",
                  g_show_ao ? " (show_ao: the occlusion alone is shown)" : "");
    }
}

/// A round starts at its first lighting draw. With ambient_only, the occlusion goes into the G-buffer's alpha now,
/// before any of the round's lighting reads it.
static void start_round(ID3D11DeviceContext* c, ID3D11RenderTargetView* lit) {
    g_round = (Round){.open = true, .lit = lit};
    UINT width = 0;
    UINT height = 0;
    if (lit) {
        view_size((ID3D11View*)lit, &width, &height);
    }
    if (width < MIN_TARGET_SIZE || height < MIN_TARGET_SIZE || !ready_for(width, height)) {
        g_round.skip = true;
        return;
    }
    if (!g_ambient_only) {
        return;
    }
    if (!scene_fits(width, height)) {
        // the first round: the camera and views come from its lighting, for the next one
        if (g_scene.have_camera && !g_said_no_views) {
            g_said_no_views = true;
            wsmod_log("ssao: the depth or normal views do not match the %ux%u target; waiting for new ones",
                      width, height);
        }
        return;
    }
    if (!have_normal_target()) {
        return;
    }
    const int timing = timing_begin(c);
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_scene.normal_backup,
                                     (ID3D11Resource*)g_scene.normal_texture);
    run_passes(c, true, g_scene.normal_target, g_res.multiply_alpha);
    timing_end(c, timing);
    g_round.applied = true;
    say_running(width, height);
}

/// A round ends at the first draw that is not lighting. With ambient_only the G-buffer's alpha is put back (and
/// with show_ao the occlusion is drawn over the lit image); otherwise the occlusion is multiplied into the lit image.
static void end_round(ID3D11DeviceContext* c) {
    if (!g_round.skip && !g_res.broken) {
        if (g_ambient_only) {
            if (g_round.applied) {
                ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_scene.normal_texture,
                                                 (ID3D11Resource*)g_scene.normal_backup);
                if (g_show_ao) {
                    run_passes(c, false, g_round.lit, g_res.opaque);
                }
            }
        }
        else if (scene_fits(g_res.width, g_res.height)) {
            const int timing = timing_begin(c);
            run_passes(c, true, g_round.lit, g_show_ao ? g_res.opaque : g_res.multiply);
            timing_end(c, timing);
            say_running(g_res.width, g_res.height);
        }
    }
    RELEASE(g_round.lit);
    g_round = (Round){0};
}

/// The role of the pixel shader bound now, from the mark create_pixel_shader_detour left on it.
static WSModLightingRole current_role(ID3D11DeviceContext* c) {
    ID3D11PixelShader* shader = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &shader, nullptr, nullptr);
    if (!shader) {
        return WSMOD_LIGHTING_NONE;
    }
    WSModLightingRole role = WSMOD_LIGHTING_NONE;
    UINT size = sizeof role;
    if (FAILED(ID3D11PixelShader_GetPrivateData(shader, &ROLE_GUID, &size, &role)) || size != sizeof role) {
        role = WSMOD_LIGHTING_NONE;
    }
    ID3D11PixelShader_Release(shader);
    return role;
}

/// Before each of the game's draws: follows the lighting rounds.
static void before_draw(ID3D11DeviceContext* c) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return;
    }
    if (g_res.broken) {
        if (g_round.open) {
            end_round(c); // gives back the round's references (and the G-buffer's alpha)
        }
        return;
    }
    const WSModLightingRole role = current_role(c);
    if (role == WSMOD_LIGHTING_NONE) {
        if (g_round.open) {
            end_round(c);
            if (g_log_cost) {
                timing_collect(c);
            }
        }
        return;
    }
    ID3D11RenderTargetView* lit = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &lit, nullptr);
    if (g_round.open && lit != g_round.lit) {
        end_round(c); // straight into the next round, on another target
    }
    if (!g_round.open) {
        start_round(c, lit); // keeps the reference
    }
    else {
        RELEASE(lit);
    }
    // LightSunSkyPS variants that read the hardware depth carry the camera; the first of each full-size round
    // refreshes it (for the next round with ambient_only, for this one otherwise)
    if (role == WSMOD_LIGHTING_SUN_DEPTH && !g_round.skip && !g_round.took_camera) {
        g_round.took_camera = true;
        take_camera(c);
    }
}

static void STDMETHODCALLTYPE draw_detour(ID3D11DeviceContext* c, const UINT count, const UINT first) {
    before_draw(c);
    g_real_draw(c, count, first);
}

static void STDMETHODCALLTYPE draw_indexed_detour(ID3D11DeviceContext* c, const UINT count, const UINT first,
                                                  const INT base) {
    before_draw(c);
    g_real_draw_indexed(c, count, first, base);
}

static void STDMETHODCALLTYPE draw_instanced_detour(ID3D11DeviceContext* c, const UINT count, const UINT instances,
                                                    const UINT first, const UINT first_instance) {
    before_draw(c);
    g_real_draw_instanced(c, count, instances, first, first_instance);
}

static void STDMETHODCALLTYPE draw_indexed_instanced_detour(ID3D11DeviceContext* c, const UINT count,
                                                            const UINT instances, const UINT first, const INT base,
                                                            const UINT first_instance) {
    before_draw(c);
    g_real_draw_indexed_instanced(c, count, instances, first, base, first_instance);
}

// ---------------------------------------------------------------------------------------------------------------
// the device

/// Marks the game's lighting shaders as they are made, so a draw can tell them apart without a lookup table.
static HRESULT STDMETHODCALLTYPE create_pixel_shader_detour(ID3D11Device* device, const void* bytecode,
                                                            const SIZE_T size, ID3D11ClassLinkage* linkage,
                                                            ID3D11PixelShader** shader) {
    const HRESULT hr = g_real_create_pixel_shader(device, bytecode, size, linkage, shader);
    if (SUCCEEDED(hr) && shader && *shader) {
        const WSModLightingRole role = wsmod_lighting_role(bytecode, size);
        if (role != WSMOD_LIGHTING_NONE &&
            SUCCEEDED(ID3D11PixelShader_SetPrivateData(*shader, &ROLE_GUID, sizeof role, &role))) {
            atomic_fetch_add(&g_lighting_shaders, 1);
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

static void hook_device(ID3D11Device* device, ID3D11DeviceContext* context) {
    g_device_hooked = true;
    const Method methods[] = {
            {
                (void*)device->lpVtbl->CreatePixelShader, "ID3D11Device::CreatePixelShader",
                (void*)create_pixel_shader_detour, (void**)&g_real_create_pixel_shader
            },
            {
                (void*)context->lpVtbl->Draw, "ID3D11DeviceContext::Draw",
                (void*)draw_detour, (void**)&g_real_draw
            },
            {
                (void*)context->lpVtbl->DrawIndexed, "ID3D11DeviceContext::DrawIndexed",
                (void*)draw_indexed_detour, (void**)&g_real_draw_indexed
            },
            {
                (void*)context->lpVtbl->DrawInstanced, "ID3D11DeviceContext::DrawInstanced",
                (void*)draw_instanced_detour, (void**)&g_real_draw_instanced
            },
            {
                (void*)context->lpVtbl->DrawIndexedInstanced, "ID3D11DeviceContext::DrawIndexedInstanced",
                (void*)draw_indexed_instanced_detour, (void**)&g_real_draw_indexed_instanced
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
    bool ambient_only = true;
    bool show_ao = false;
    bool log_cost = false;
    char error[160];
    if (!wsmod_ini_section_uint(settings, "strength", 0, MAX_STRENGTH, &strength, error, sizeof error) ||
        !wsmod_ini_section_uint(settings, "radius_cm", MIN_RADIUS_CM, MAX_RADIUS_CM, &radius_cm, error,
                                sizeof error) ||
        !wsmod_ini_section_flag(settings, "ambient_only", &ambient_only, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "show_ao", &show_ao, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "log_cost", &log_cost, error, sizeof error)) {
        wsmod_log("ssao: [ssao] rejected, nothing changed (%s)", error);
        return;
    }
    g_strength = (float)strength / 100.0f;
    g_radius = (float)radius_cm / 100.0f;
    g_ambient_only = ambient_only;
    g_show_ao = show_ao;
    g_log_cost = log_cost;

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
    wsmod_log("ssao: strength %u%%, radius %u cm, %s%s%s", strength, radius_cm,
              ambient_only ? "ambient light only" : "all light", show_ao ? ", show_ao" : "",
              log_cost ? ", log_cost" : "");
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
        "# strength = 150\n"
        "# how far around each point to look for things that hide it, in centimetres of the game world (10-1000)\n"
        "# radius_cm = 250\n"
        "# yes = darken only ambient (sky) light, as the game's lighting expects; no = darken the lit image, sun too\n"
        "# ambient_only = yes\n"
        "# yes = show only the occlusion, in grey, instead of the scene (to judge it)\n"
        "# show_ao = no\n"
        "# yes = log the GPU time of the occlusion every 600 lighting rounds\n"
        "# log_cost = no\n",
        .keys = KEYS,
        .apply = apply,
    };
