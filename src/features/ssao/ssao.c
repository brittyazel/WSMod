// ssao.c - the hooks, the round tracking and the three passes
//
// How a frame of the game looks (from frame_probe): the G-buffer is drawn, then a lighting round adds every light
// into a lit-image target (FillPS marks a light's volume in the stencil, LightSunSkyPS and LightPS light it), then
// fog (FogDepthPS, FogPS) follows. A second round relights the scene with grass and clutter into another target,
// and a 64x64 round lights a preview. Here a round starts at its first lighting draw and ends at the first draw
// that is not one; at that point, before the game's draw goes ahead, the occlusion is computed and multiplied in.
//
// What the passes need is taken from the game's own lighting draws, so it matches what the game sees: the lit-image
// target, the depth and normal views (LightSunSkyPS reads them as t3 and t2) and the camera constants (the first
// 48 bytes of its cb0, copied on the GPU into a buffer of ours).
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

static const char* const KEYS[] = {"strength", "radius_cm", "show_ao", nullptr};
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
static bool g_show_ao;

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
    ID3D11BlendState* multiply;
    ID3D11RasterizerState* raster;
    ID3D11DepthStencilState* no_depth;
    UINT width;
    UINT height;
    ID3D11RenderTargetView* target[2]; // the raw occlusion, then the half-blurred one
    ID3D11ShaderResourceView* view[2];
} Resources;

static Resources g_res;

/// The lighting round in progress. The views are references taken from the game's draws, given back at the end.
typedef struct {
    bool open;
    bool skip; // a preview round, or one whose shaders read a depth that is already linear
    bool have_camera; // the camera constants were copied and the depth and normal views taken
    ID3D11RenderTargetView* lit; // the game's lit-image target
    ID3D11ShaderResourceView* normal;
    ID3D11ShaderResourceView* depth;
} Round;

static Round g_round;

// each problem is logged once, not every frame
static bool g_said_running;
static bool g_said_no_camera;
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

/// Size of the texture behind a target view, or 0x0.
static void target_size(ID3D11RenderTargetView* view, UINT* width, UINT* height) {
    *width = 0;
    *height = 0;
    ID3D11Resource* resource = nullptr;
    ID3D11RenderTargetView_GetResource(view, &resource);
    if (!resource) {
        return;
    }
    D3D11_RESOURCE_DIMENSION dimension;
    ID3D11Resource_GetType(resource, &dimension);
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        D3D11_TEXTURE2D_DESC desc;
        ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
        *width = desc.Width;
        *height = desc.Height;
    }
    ID3D11Resource_Release(resource);
}

/// The three passes: occlusion into our first texture, the blur across into the second, the blur down into the
/// game's lit image (multiplied, or replacing it with show_ao).
static void draw_occlusion(ID3D11DeviceContext* c) {
    UINT width;
    UINT height;
    target_size(g_round.lit, &width, &height);
    if (!ready_for(width, height)) {
        return;
    }
    SavedState saved = {0};
    save(c, &saved);

    ID3D11ShaderResourceView* const none[3] = {nullptr, nullptr, nullptr};
    ID3D11Buffer* const constants[2] = {g_res.camera, g_res.settings};
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)width, .Height = (FLOAT)height, .MaxDepth = 1.0f};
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

    // 1: occlusion, from the depth (t0) and normals (t1); the depth target is unbound first so it can be read
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 3, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.target[0], nullptr);
    ID3D11ShaderResourceView* const inputs[2] = {g_round.depth, g_round.normal};
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, inputs);
    ID3D11DeviceContext_PSSetShader(c, g_res.occlusion, nullptr, 0);
    g_real_draw(c, 3, 0);

    // 2: blur across, from the first texture (t2) into the second
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.target[1], nullptr);
    ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.view[0]);
    ID3D11DeviceContext_PSSetShader(c, g_res.blur_across, nullptr, 0);
    g_real_draw(c, 3, 0);

    // 3: blur down, from the second texture into the game's lit image
    ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_round.lit, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.view[1]);
    ID3D11DeviceContext_OMSetBlendState(c, g_show_ao ? g_res.opaque : g_res.multiply, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetShader(c, g_res.blur_down, nullptr, 0);
    g_real_draw(c, 3, 0);

    ID3D11DeviceContext_PSSetShaderResources(c, 0, 3, none);
    restore(c, &saved);

    if (!g_said_running) {
        g_said_running = true;
        wsmod_log("ssao: drawing occlusion into the lit image, %ux%u%s", width, height,
                  g_show_ao ? " (show_ao: the occlusion alone is shown)" : "");
    }
}

// ---------------------------------------------------------------------------------------------------------------
// following the lighting rounds

/// Ends the round: draws the occlusion if the round had what it needs, and gives back its references.
static void end_round(ID3D11DeviceContext* c) {
    if (!g_round.skip) {
        if (g_round.have_camera && g_round.depth && g_round.normal) {
            draw_occlusion(c);
        }
        else if (!g_said_no_camera) {
            g_said_no_camera = true;
            wsmod_log("ssao: a lighting round without the camera or the depth (its shaders read a linear depth?); "
                "no occlusion for it");
        }
    }
    RELEASE(g_round.lit);
    RELEASE(g_round.normal);
    RELEASE(g_round.depth);
    g_round = (Round){0};
}

/// Copies the game's camera constants (cb0[0..2] of the lighting shader) into our buffer, on the GPU, and takes the
/// depth and normal views the lighting shader reads.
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
    if (offset + CAMERA_BYTES > desc.ByteWidth) {
        if (!g_said_offset_buffer) {
            g_said_offset_buffer = true;
            wsmod_log("ssao: the lighting constants are not where expected (%u bytes from %u); no occlusion",
                      desc.ByteWidth, offset);
        }
        ID3D11Buffer_Release(buffer);
        return;
    }
    const D3D11_BOX box = {.left = offset, .right = offset + CAMERA_BYTES, .bottom = 1, .back = 1};
    ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)g_res.camera, 0, 0, 0, 0,
                                              (ID3D11Resource*)buffer, 0, &box);
    ID3D11Buffer_Release(buffer);

    ID3D11ShaderResourceView* views[2] = {nullptr, nullptr}; // t2 normals, t3 depth
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 2, views);
    g_round.normal = views[0];
    g_round.depth = views[1];
    g_round.have_camera = true;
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

/// Before each of the game's draws: follows the lighting rounds, and draws the occlusion when one ends.
static void before_draw(ID3D11DeviceContext* c) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return;
    }
    if (g_res.broken) {
        if (g_round.open) {
            end_round(c); // gives back the round's references; nothing is drawn
        }
        return;
    }
    const WSModLightingRole role = current_role(c);
    if (role == WSMOD_LIGHTING_NONE) {
        if (g_round.open) {
            end_round(c);
        }
        return;
    }
    ID3D11RenderTargetView* lit = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &lit, nullptr);
    if (g_round.open && lit != g_round.lit) {
        end_round(c); // straight into the next round, on another target
    }
    if (!g_round.open) {
        g_round.open = true;
        g_round.lit = lit; // keeps the reference
        lit = nullptr;
        UINT width = 0;
        UINT height = 0;
        if (g_round.lit) {
            target_size(g_round.lit, &width, &height);
        }
        g_round.skip = width < MIN_TARGET_SIZE || height < MIN_TARGET_SIZE || !ready_for(width, height);
    }
    RELEASE(lit);
    if (role == WSMOD_LIGHTING_SUN) {
        g_round.skip = true; // this round's depth is already linear: not the depth these shaders expect
    }
    else if (role == WSMOD_LIGHTING_SUN_DEPTH && !g_round.skip && !g_round.have_camera) {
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
    bool show_ao = false;
    char error[160];
    if (!wsmod_ini_section_uint(settings, "strength", 0, MAX_STRENGTH, &strength, error, sizeof error) ||
        !wsmod_ini_section_uint(settings, "radius_cm", MIN_RADIUS_CM, MAX_RADIUS_CM, &radius_cm, error,
                                sizeof error) ||
        !wsmod_ini_section_flag(settings, "show_ao", &show_ao, error, sizeof error)) {
        wsmod_log("ssao: [ssao] rejected, nothing changed (%s)", error);
        return;
    }
    g_strength = (float)strength / 100.0f;
    g_radius = (float)radius_cm / 100.0f;
    g_show_ao = show_ao;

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
    wsmod_log("ssao: strength %u%%, radius %u cm%s", strength, radius_cm, show_ao ? ", show_ao" : "");
}

const WSModFeature wsmod_ssao_feature = {
        .name = "ssao",
        .enabled_by_default = false,
        .description =
        "# Off by default. Ambient occlusion: darkens creases, corners and the ground under things, which the game's\n"
        "# lighting leaves as bright as open surfaces. Drawn into the lit scene before fog, water, particles and the\n"
        "# interface. Cannot be on together with frame_probe.\n",
        .default_settings =
        "# how dark hidden places get, in percent (0-400; 100 = about a third darker in a right-angled corner)\n"
        "# strength = 150\n"
        "# how far around each point to look for things that hide it, in centimetres of the game world (10-1000)\n"
        "# radius_cm = 250\n"
        "# yes = show only the occlusion, in grey, instead of the scene (to judge it)\n"
        "# show_ao = no\n",
        .keys = KEYS,
        .apply = apply,
    };
