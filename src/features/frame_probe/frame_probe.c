// frame_probe.c - the hooks, the trigger file and the capture
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "frame_probe.h"

#include "frame_record.h"
#include "object_ids.h"
#include "options.h"

#include "../../platform/files.h"
#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

// creating this file (empty is fine) while the game runs logs the next frame
#define TRIGGER_RELATIVE_PATH "wsmod\\capture_frame"
#define POLL_MILLISECONDS 500


// interface ids, written out so the loader needs no GUID library
static constexpr GUID TEXTURE2D_IID = {
        .Data1 = 0x6f15aaf2, .Data2 = 0xd208, .Data3 = 0x4e89, .Data4 = {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}
    };
static constexpr GUID FACTORY2_IID = {
        .Data1 = 0x50c83a1c, .Data2 = 0xe072, .Data3 = 0x4c48, .Data4 = {0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0}
    };
static constexpr GUID SWAP_CHAIN1_IID = {
        .Data1 = 0x790a45f7, .Data2 = 0x0d42, .Data3 = 0x4876, .Data4 = {0x98, 0x3a, 0x0a, 0x55, 0xcf, 0xe6, 0xf4, 0xaa}
    };

/// d3d11!D3D11CreateDevice: makes the device and its immediate context.
typedef HRESULT WINAPI CreateDevice(IDXGIAdapter* adapter, D3D_DRIVER_TYPE driver_type, HMODULE software, UINT flags,
                                    const D3D_FEATURE_LEVEL* levels, UINT level_count, UINT sdk_version,
                                    ID3D11Device** device, D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context);
/// dxgi!CreateDXGIFactory and CreateDXGIFactory1: make a DXGI factory with the interface `iid`.
typedef HRESULT WINAPI CreateFactory(REFIID iid, void** factory);
/// IDXGIFactory::CreateSwapChain: makes the swap chain for a window.
typedef HRESULT STDMETHODCALLTYPE CreateSwapChain(IDXGIFactory* factory, IUnknown* device, DXGI_SWAP_CHAIN_DESC* desc,
                                                  IDXGISwapChain** swap_chain);
/// IDXGIFactory2::CreateSwapChainForHwnd: the same, the newer way.
typedef HRESULT STDMETHODCALLTYPE CreateSwapChainForHwnd(IDXGIFactory2* factory, IUnknown* device, HWND window,
                                                         const DXGI_SWAP_CHAIN_DESC1* desc,
                                                         const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen,
                                                         IDXGIOutput* output, IDXGISwapChain1** swap_chain);
/// IDXGISwapChain::Present: shows the finished frame.
typedef HRESULT STDMETHODCALLTYPE Present(IDXGISwapChain* swap_chain, UINT interval, UINT flags);
/// IDXGISwapChain1::Present1: the same, with dirty rectangles and scrolling.
typedef HRESULT STDMETHODCALLTYPE Present1(IDXGISwapChain1* swap_chain, UINT interval, UINT flags,
                                           const DXGI_PRESENT_PARAMETERS* parameters);
/// IDXGISwapChain::ResizeBuffers: changes the size or format of the swap chain's buffers.
typedef HRESULT STDMETHODCALLTYPE ResizeBuffers(IDXGISwapChain* swap_chain, UINT count, UINT width, UINT height,
                                                DXGI_FORMAT format, UINT flags);
/// ID3D11Device::CreateTexture2D: makes a 2D texture, from `initial` if that is not nullptr.
typedef HRESULT STDMETHODCALLTYPE CreateTexture2D(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                                  const D3D11_SUBRESOURCE_DATA* initial, ID3D11Texture2D** texture);
/// ID3D11Device::CreateVertexShader: makes a vertex shader from its bytecode.
typedef HRESULT STDMETHODCALLTYPE CreateVertexShader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                                     ID3D11ClassLinkage* linkage, ID3D11VertexShader** shader);
/// ID3D11Device::CreatePixelShader: makes a pixel shader from its bytecode.
typedef HRESULT STDMETHODCALLTYPE CreatePixelShader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                                    ID3D11ClassLinkage* linkage, ID3D11PixelShader** shader);
/// ID3D11DeviceContext::Draw: draws `count` vertices from `first`.
typedef void STDMETHODCALLTYPE Draw(ID3D11DeviceContext* context, UINT count, UINT first);
/// ID3D11DeviceContext::DrawIndexed: draws `count` indices from `first`, each added to `base`.
typedef void STDMETHODCALLTYPE DrawIndexed(ID3D11DeviceContext* context, UINT count, UINT first, INT base);
/// ID3D11DeviceContext::DrawInstanced: draws `instances` copies of `count` vertices from `first`.
typedef void STDMETHODCALLTYPE DrawInstanced(ID3D11DeviceContext* context, UINT count, UINT instances, UINT first,
                                             UINT first_instance);
/// ID3D11DeviceContext::DrawIndexedInstanced: draws `instances` copies of `count` indices from `first`.
typedef void STDMETHODCALLTYPE DrawIndexedInstanced(ID3D11DeviceContext* context, UINT count, UINT instances,
                                                    UINT first, INT base, UINT first_instance);
/// ID3D11DeviceContext::Dispatch: runs the bound compute shader over x by y by z thread groups.
typedef void STDMETHODCALLTYPE Dispatch(ID3D11DeviceContext* context, UINT x, UINT y, UINT z);
/// ID3D11DeviceContext::ClearRenderTargetView: fills a render target with one colour.
typedef void STDMETHODCALLTYPE ClearRenderTargetView(ID3D11DeviceContext* context, ID3D11RenderTargetView* view,
                                                     const FLOAT color[4]);
/// ID3D11DeviceContext::ClearDepthStencilView: fills a depth target's depth and/or stencil, as `flags` say.
typedef void STDMETHODCALLTYPE ClearDepthStencilView(ID3D11DeviceContext* context, ID3D11DepthStencilView* view,
                                                     UINT flags, FLOAT depth, UINT8 stencil);
/// ID3D11DeviceContext::CopyResource: copies one whole resource into another.
typedef void STDMETHODCALLTYPE CopyResource(ID3D11DeviceContext* context, ID3D11Resource* to, ID3D11Resource* from);
/// ID3D11DeviceContext::CopySubresourceRegion: copies the `box` of one subresource to (x, y, z) in another.
typedef void STDMETHODCALLTYPE CopySubresourceRegion(ID3D11DeviceContext* context, ID3D11Resource* to, UINT to_sub,
                                                     UINT x, UINT y, UINT z, ID3D11Resource* from, UINT from_sub,
                                                     const D3D11_BOX* box);
/// ID3D11DeviceContext::ResolveSubresource: resolves a multisampled subresource into a single-sampled one.
typedef void STDMETHODCALLTYPE ResolveSubresource(ID3D11DeviceContext* context, ID3D11Resource* to, UINT to_sub,
                                                  ID3D11Resource* from, UINT from_sub, DXGI_FORMAT format);

// declared through the types, so the compiler checks that each detour matches the function it replaces
static CreateDevice create_device_detour;
static CreateFactory create_factory_detour;
static CreateFactory create_factory1_detour;
static CreateSwapChain create_swap_chain_detour;
static CreateSwapChainForHwnd create_swap_chain_for_hwnd_detour;
static Present present_detour;
static Present1 present1_detour;
static ResizeBuffers resize_buffers_detour;
static CreateTexture2D create_texture2d_detour;
static CreateVertexShader create_vertex_shader_detour;
static CreatePixelShader create_pixel_shader_detour;
static Draw draw_detour;
static DrawIndexed draw_indexed_detour;
static DrawInstanced draw_instanced_detour;
static DrawIndexedInstanced draw_indexed_instanced_detour;
static Dispatch dispatch_detour;
static ClearRenderTargetView clear_rtv_detour;
static ClearDepthStencilView clear_dsv_detour;
static CopyResource copy_resource_detour;
static CopySubresourceRegion copy_region_detour;
static ResolveSubresource resolve_detour;

static CreateDevice* g_real_create_device;
static CreateFactory* g_real_create_factory;
static CreateFactory* g_real_create_factory1;
static CreateSwapChain* g_real_create_swap_chain;
static CreateSwapChainForHwnd* g_real_create_swap_chain_for_hwnd;
static Present* g_real_present;
static Present1* g_real_present1;
static ResizeBuffers* g_real_resize_buffers;
static CreateTexture2D* g_real_create_texture2d;
static CreateVertexShader* g_real_create_vertex_shader;
static CreatePixelShader* g_real_create_pixel_shader;
static Draw* g_real_draw;
static DrawIndexed* g_real_draw_indexed;
static DrawInstanced* g_real_draw_instanced;
static DrawIndexedInstanced* g_real_draw_indexed_instanced;
static Dispatch* g_real_dispatch;
static ClearRenderTargetView* g_real_clear_rtv;
static ClearDepthStencilView* g_real_clear_dsv;
static CopyResource* g_real_copy_resource;
static CopySubresourceRegion* g_real_copy_region;
static ResolveSubresource* g_real_resolve;

// numbers for the game's textures and shaders; objects can be made on any thread, so the tables are behind a lock
static SRWLOCK g_ids_lock = SRWLOCK_INIT;
static WSModObjectIds g_textures;
static WSModObjectIds g_vertex_shaders;
static WSModObjectIds g_pixel_shaders;

static bool g_device_hooked;
static bool g_factory_hooked;
static bool g_swap_chain_hooked;
static ID3D11DeviceContext* _Atomic g_context; // the game's immediate context; only compared, never used

static WSModFileSwitch g_trigger; // looked for each time the watcher wakes
static uint32_t g_frames = WSMOD_FRAME_PROBE_DEFAULT_FRAMES;
static bool g_detail; // also log each pass's pixel shader textures and samplers
static atomic_bool g_armed; // set by the watcher thread, taken by Present

// the capture, only touched by the thread that renders (the immediate context and Present)
static bool g_capturing;
static uint32_t g_frames_left;
static uint32_t g_frame_number;
static uint32_t g_draw_calls;
static bool g_pending; // a pass is being merged and not yet written
static WSModFrameDraw g_pass;
static uint32_t g_pass_draws;
static uint64_t g_pass_count;

// ---------------------------------------------------------------------------------------------------------------
// numbering objects

/// Looks up a resource's number: the number the probe gave it, WSMOD_FRAME_UNTRACKED if the probe did not number
/// it, 0 for nothing.
///
/// @param resource  The resource. May be nullptr.
/// @return Its number.
static uint32_t resource_id(ID3D11Resource* resource) {
    if (!resource) {
        return 0;
    }
    AcquireSRWLockShared(&g_ids_lock);
    const uint32_t id = wsmod_object_ids_find(&g_textures, resource);
    ReleaseSRWLockShared(&g_ids_lock);
    return id ? id : WSMOD_FRAME_UNTRACKED;
}

/// The number of the texture behind a view.
///
/// @param view  A render target, depth-stencil or shader resource view. May be nullptr.
/// @return Its texture's number, WSMOD_FRAME_UNTRACKED or 0.
static uint32_t view_id(ID3D11View* view) {
    if (!view) {
        return 0;
    }
    ID3D11Resource* resource = nullptr;
    ID3D11View_GetResource(view, &resource);
    const uint32_t id = resource_id(resource);
    if (resource) {
        ID3D11Resource_Release(resource);
    }
    return id;
}

/// Writes a texture number for the log: "x" for one made before the feature could see it.
///
/// @param id    A texture number, WSMOD_FRAME_UNTRACKED or 0.
/// @param text  Room for the number written as decimal text.
/// @return "x" for WSMOD_FRAME_UNTRACKED, otherwise `text`.
static const char* id_text(const uint32_t id, char text[12]) {
    if (id == WSMOD_FRAME_UNTRACKED) {
        return "x";
    }
    snprintf(text, 12, "%u", id);
    return text;
}

/// Numbers an object in a table, under the exclusive lock.
///
/// @param table   The table for this kind of object.
/// @param object  The object.
/// @return Its new number, or 0 if the table is full.
static uint32_t add_id(WSModObjectIds* table, const void* object) {
    AcquireSRWLockExclusive(&g_ids_lock);
    const uint32_t id = wsmod_object_ids_add(table, object);
    ReleaseSRWLockExclusive(&g_ids_lock);
    return id;
}

/// Writes a format as its name, or its number if the table does not know it.
///
/// @param format  A DXGI_FORMAT value.
/// @param out     Receives the text.
/// @param size    Size of `out`, in bytes.
static void format_text(const unsigned format, char* out, const size_t size) {
    const char* name = wsmod_dxgi_format_name(format);
    if (name) {
        snprintf(out, size, "%s", name);
    }
    else {
        snprintf(out, size, "format %u", format);
    }
}

/// Numbers a texture and logs what it is.
///
/// @param texture  The texture.
/// @param what     Extra words for the log, e.g. "the swap chain's back buffer", or "".
static void log_texture(ID3D11Texture2D* texture, const char* what) {
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(texture, &desc);
    const uint32_t id = add_id(&g_textures, texture);
    char format[40];
    format_text(desc.Format, format, sizeof format);
    wsmod_log("frame_probe: texture %u = %ux%u %s%s%s%s, %u mips, %u samples, %u layers%s%s", id, desc.Width,
              desc.Height, format, desc.BindFlags & D3D11_BIND_RENDER_TARGET ? " rt" : "",
              desc.BindFlags & D3D11_BIND_DEPTH_STENCIL ? " ds" : "",
              desc.BindFlags & D3D11_BIND_SHADER_RESOURCE ? " srv" : "", desc.MipLevels, desc.SampleDesc.Count,
              desc.ArraySize, what[0] ? ", " : "", what);
}

/// Numbers a shader and logs the checksum of its bytecode, which names it (see tools/frame_map.py).
///
/// @param table     The table for this kind of shader.
/// @param kind      "vs" or "ps".
/// @param shader    The shader.
/// @param bytecode  What it was made from.
/// @param length    Its length.
static void log_shader(WSModObjectIds* table, const char* kind, const void* shader, const void* bytecode,
                       const SIZE_T length) {
    const uint32_t id = add_id(table, shader);
    char checksum[33] = "none";
    if (bytecode && length >= 20 && memcmp(bytecode, "DXBC", 4) == 0) {
        for (size_t i = 0; i < 16; i++) {
            snprintf(checksum + i * 2, 3, "%02x", ((const unsigned char*)bytecode)[4 + i]);
        }
    }
    wsmod_log("frame_probe: %s %u = checksum %s, %zu bytes", kind, id, checksum, (size_t)length);
}

// ---------------------------------------------------------------------------------------------------------------
// the capture

/// Writes the pass being merged, if any.
static void flush_pass() {
    if (!g_pending) {
        return;
    }
    char line[512];
    wsmod_frame_draw_format(&g_pass, g_pass_draws, g_pass_count, line, sizeof line);
    wsmod_log("frame_probe: %s", line);
    g_pending = false;
}

/// Reads the state a draw is made with.
///
/// @param context    The immediate context.
/// @param call       The draw method's name.
/// @param count      Vertices or indices.
/// @param instances  Instances (1 if not instanced).
/// @param draw       Receives the state.
static void read_draw(ID3D11DeviceContext* context, const char* call, const UINT count, const UINT instances,
                      WSModFrameDraw* draw) {
    const WSModFrameDraw fresh = {.call = call, .count = count, .instances = instances};
    *draw = fresh;

    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11DeviceContext_VSGetShader(context, &vs, nullptr, nullptr);
    ID3D11DeviceContext_PSGetShader(context, &ps, nullptr, nullptr);
    AcquireSRWLockShared(&g_ids_lock);
    draw->vs = wsmod_object_ids_find(&g_vertex_shaders, vs);
    draw->ps = wsmod_object_ids_find(&g_pixel_shaders, ps);
    ReleaseSRWLockShared(&g_ids_lock);
    if (vs) {
        ID3D11VertexShader_Release(vs);
    }
    if (ps) {
        ID3D11PixelShader_Release(ps);
    }

    ID3D11RenderTargetView* rtv[WSMOD_FRAME_SLOTS] = {};
    ID3D11DepthStencilView* dsv = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(context, WSMOD_FRAME_SLOTS, rtv, &dsv);
    for (size_t i = 0; i < WSMOD_FRAME_SLOTS; i++) {
        draw->rt[i] = view_id((ID3D11View*)rtv[i]);
        if (rtv[i]) {
            ID3D11RenderTargetView_Release(rtv[i]);
        }
    }
    draw->ds = view_id((ID3D11View*)dsv);
    if (dsv) {
        ID3D11DepthStencilView_Release(dsv);
    }

    ID3D11ShaderResourceView* srv[WSMOD_FRAME_SLOTS] = {};
    ID3D11DeviceContext_PSGetShaderResources(context, 0, WSMOD_FRAME_SLOTS, srv);
    for (size_t i = 0; i < WSMOD_FRAME_SLOTS; i++) {
        draw->srv[i] = view_id((ID3D11View*)srv[i]);
        if (srv[i]) {
            ID3D11ShaderResourceView_Release(srv[i]);
        }
    }

    UINT viewports = 1;
    D3D11_VIEWPORT viewport = {};
    ID3D11DeviceContext_RSGetViewports(context, &viewports, &viewport);
    if (viewports) {
        draw->viewport_width = (uint32_t)viewport.Width;
        draw->viewport_height = (uint32_t)viewport.Height;
    }

    ID3D11BlendState* blend = nullptr;
    ID3D11DeviceContext_OMGetBlendState(context, &blend, nullptr, nullptr);
    if (blend) {
        D3D11_BLEND_DESC desc;
        ID3D11BlendState_GetDesc(blend, &desc);
        draw->blend = desc.RenderTarget[0].BlendEnable;
        ID3D11BlendState_Release(blend);
    }

    // depth only matters with a depth buffer bound; no state object means D3D11's default (test and write)
    if (draw->ds) {
        ID3D11DepthStencilState* depth = nullptr;
        ID3D11DeviceContext_OMGetDepthStencilState(context, &depth, nullptr);
        draw->depth_test = true;
        draw->depth_write = true;
        if (depth) {
            D3D11_DEPTH_STENCIL_DESC desc;
            ID3D11DepthStencilState_GetDesc(depth, &desc);
            draw->depth_test = desc.DepthEnable;
            draw->depth_write = desc.DepthEnable && desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
            ID3D11DepthStencilState_Release(depth);
        }
    }
}

// D3D11 has 128 shader resource slots and 16 sampler slots; the game's shaders use at most a dozen of either
#define DETAIL_SLOTS 16

/// Names the sampler filters the game could use; anything else is logged as a number.
///
/// @param filter  The sampler's filter.
/// @return Its name, or nullptr for a filter not in the list.
static const char* filter_name(const D3D11_FILTER filter) {
    switch (filter) {
    case D3D11_FILTER_MIN_MAG_MIP_POINT:
        return "point";
    case D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR:
        return "point, linear mips";
    case D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT:
        return "bilinear";
    case D3D11_FILTER_MIN_MAG_MIP_LINEAR:
        return "trilinear";
    case D3D11_FILTER_ANISOTROPIC:
        return "anisotropic";
    case D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT:
        return "comparison bilinear";
    case D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR:
        return "comparison trilinear";
    default:
        return nullptr;
    }
}

/// Logs one pixel shader resource: its texture's size, format and mips, and the mips the view shows. A resource that
/// is not a 2D texture is logged with its resource and view dimensions only.
///
/// @param slot  The shader resource slot, for the log.
/// @param view  The view bound there.
static void log_detail_texture(const UINT slot, ID3D11ShaderResourceView* view) {
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc;
    ID3D11ShaderResourceView_GetDesc(view, &view_desc);
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(view, &resource);
    if (!resource) {
        return;
    }
    D3D11_RESOURCE_DIMENSION dimension;
    ID3D11Resource_GetType(resource, &dimension);
    char id[12];
    const char* number = id_text(resource_id(resource), id);
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        D3D11_TEXTURE2D_DESC desc;
        ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
        char format[40];
        format_text(desc.Format, format, sizeof format);
        char mips[48] = "";
        if (view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D) {
            snprintf(mips, sizeof mips, ", view mips %u+%d", view_desc.Texture2D.MostDetailedMip,
                     (int)view_desc.Texture2D.MipLevels);
        }
        wsmod_log("frame_probe:   t%u = %s %p %ux%u %s, %u mips, %u layers%s", slot, number, (void*)resource,
                  desc.Width, desc.Height, format, desc.MipLevels, desc.ArraySize, mips);
    }
    else {
        wsmod_log("frame_probe:   t%u = %s %p, resource dimension %d, view dimension %d", slot, number,
                  (void*)resource, (int)dimension, (int)view_desc.ViewDimension);
    }
    ID3D11Resource_Release(resource);
}

/// Logs one sampler: filter, anisotropy, LOD bias and range, and how it wraps.
///
/// @param slot     The sampler slot, for the log.
/// @param sampler  The sampler bound there.
static void log_detail_sampler(const UINT slot, ID3D11SamplerState* sampler) {
    D3D11_SAMPLER_DESC desc;
    ID3D11SamplerState_GetDesc(sampler, &desc);
    char filter[24];
    const char* name = filter_name(desc.Filter);
    if (name) {
        snprintf(filter, sizeof filter, "%s", name);
    }
    else {
        snprintf(filter, sizeof filter, "filter 0x%x", (unsigned)desc.Filter);
    }
    wsmod_log("frame_probe:   s%u = %p %s, max anisotropy %u, lod bias %.2f, lod %.1f to %.1f, address %d/%d/%d",
              slot, (void*)sampler, filter, desc.MaxAnisotropy, (double)desc.MipLODBias, (double)desc.MinLOD,
              (double)desc.MaxLOD, (int)desc.AddressU, (int)desc.AddressV, (int)desc.AddressW);
}

/// Logs every texture and sampler the pixel shader of the draw about to be made can read. Written before the
/// pass's own line, which is only written when the pass ends.
///
/// @param context  The immediate context.
/// @param draw     The draw's state, for its pixel shader's number.
static void log_detail(ID3D11DeviceContext* context, const WSModFrameDraw* draw) {
    wsmod_log("frame_probe: inputs of the next pass (ps %u):", draw->ps);
    ID3D11ShaderResourceView* views[DETAIL_SLOTS] = {};
    ID3D11DeviceContext_PSGetShaderResources(context, 0, DETAIL_SLOTS, views);
    for (UINT i = 0; i < DETAIL_SLOTS; i++) {
        if (views[i]) {
            log_detail_texture(i, views[i]);
            ID3D11ShaderResourceView_Release(views[i]);
        }
    }
    ID3D11SamplerState* samplers[DETAIL_SLOTS] = {};
    ID3D11DeviceContext_PSGetSamplers(context, 0, DETAIL_SLOTS, samplers);
    for (UINT i = 0; i < DETAIL_SLOTS; i++) {
        if (samplers[i]) {
            log_detail_sampler(i, samplers[i]);
            ID3D11SamplerState_Release(samplers[i]);
        }
    }
}

/// Called before each draw on the immediate context while capturing: adds it to the current pass, or writes that
/// pass and starts a new one.
///
/// @param context    The immediate context.
/// @param call       The draw method's name.
/// @param count      Vertices or indices.
/// @param instances  Instances (1 if not instanced).
static void record_draw(ID3D11DeviceContext* context, const char* call, const UINT count, const UINT instances) {
    WSModFrameDraw draw;
    read_draw(context, call, count, instances, &draw);
    g_draw_calls++;
    if (g_pending && wsmod_frame_draw_same_pass(&g_pass, &draw)) {
        g_pass_draws++;
        g_pass_count += count;
        return;
    }
    flush_pass();
    if (g_detail) {
        log_detail(context, &draw);
    }
    g_pass = draw;
    g_pass_draws = 1;
    g_pass_count = count;
    g_pending = true;
}

/// Tells whether a call should be logged: it is the game's immediate context and a capture is running. The context is
/// checked first: the hooks also run for other threads' (deferred) contexts, and only the thread that renders, which
/// alone uses the immediate context, may read the capture state it writes.
///
/// @param context  The context the call was made on.
/// @return True if the call should be logged.
static bool capturing_on(const ID3D11DeviceContext* context) {
    const bool immediate = context == atomic_load_explicit(&g_context, memory_order_relaxed);
    return immediate && g_capturing;
}

// ---------------------------------------------------------------------------------------------------------------
// context detours: each logs while capturing, then calls the real method

/// Replacement for ID3D11DeviceContext::Draw: records the draw while the immediate context is being captured, then
/// draws.
///
/// @param context  The context, passed through.
/// @param count    Vertices to draw, passed through.
/// @param start    The first vertex, passed through.
static void STDMETHODCALLTYPE draw_detour(ID3D11DeviceContext* context, const UINT count, const UINT start) {
    if (capturing_on(context)) {
        record_draw(context, "Draw", count, 1);
    }
    g_real_draw(context, count, start);
}

/// Replacement for ID3D11DeviceContext::DrawIndexed: records it as a draw of `count` indices while capturing, then
/// draws.
///
/// @param context  The context, passed through.
/// @param count    Indices to draw, passed through.
/// @param start    The first index, passed through.
/// @param base     Added to each index, passed through.
static void STDMETHODCALLTYPE draw_indexed_detour(ID3D11DeviceContext* context, const UINT count, const UINT start,
                                                  const INT base) {
    if (capturing_on(context)) {
        record_draw(context, "DrawIndexed", count, 1);
    }
    g_real_draw_indexed(context, count, start, base);
}

/// Replacement for ID3D11DeviceContext::DrawInstanced: records `count` vertices and `instances` while capturing,
/// then draws.
///
/// @param context    The context, passed through.
/// @param count      Vertices per instance, passed through.
/// @param instances  Instances to draw, passed through.
/// @param start      The first vertex, passed through.
/// @param first      The first instance, passed through.
static void STDMETHODCALLTYPE draw_instanced_detour(ID3D11DeviceContext* context, const UINT count,
                                                    const UINT instances, const UINT start, const UINT first) {
    if (capturing_on(context)) {
        record_draw(context, "DrawInstanced", count, instances);
    }
    g_real_draw_instanced(context, count, instances, start, first);
}

/// Replacement for ID3D11DeviceContext::DrawIndexedInstanced: records `count` indices and `instances` while
/// capturing, then draws.
///
/// @param context    The context, passed through.
/// @param count      Indices per instance, passed through.
/// @param instances  Instances to draw, passed through.
/// @param start      The first index, passed through.
/// @param base       Added to each index, passed through.
/// @param first      The first instance, passed through.
static void STDMETHODCALLTYPE draw_indexed_instanced_detour(ID3D11DeviceContext* context, const UINT count,
                                                            const UINT instances, const UINT start, const INT base,
                                                            const UINT first) {
    if (capturing_on(context)) {
        record_draw(context, "DrawIndexedInstanced", count, instances);
    }
    g_real_draw_indexed_instanced(context, count, instances, start, base, first);
}

/// Replacement for ID3D11DeviceContext::Dispatch: while capturing, writes the pass being merged and logs the thread
/// group counts, then dispatches.
///
/// @param context  The context, passed through.
/// @param x        Thread groups in x, passed through.
/// @param y        Thread groups in y, passed through.
/// @param z        Thread groups in z, passed through.
static void STDMETHODCALLTYPE dispatch_detour(ID3D11DeviceContext* context, const UINT x, const UINT y,
                                              const UINT z) {
    if (capturing_on(context)) {
        flush_pass();
        wsmod_log("frame_probe: dispatch %ux%ux%u", x, y, z);
    }
    g_real_dispatch(context, x, y, z);
}

/// Replacement for ID3D11DeviceContext::ClearRenderTargetView: while capturing, writes the pass being merged and
/// logs the target's number and colour, then clears.
///
/// @param context  The context, passed through.
/// @param view     The render target, passed through.
/// @param color    The colour, passed through.
static void STDMETHODCALLTYPE clear_rtv_detour(ID3D11DeviceContext* context, ID3D11RenderTargetView* view,
                                               const FLOAT color[4]) {
    if (capturing_on(context)) {
        flush_pass();
        char id[12];
        wsmod_log("frame_probe: clear rt %s to (%.2f %.2f %.2f %.2f)", id_text(view_id((ID3D11View*)view), id),
                  (double)color[0],
                  (double)color[1], (double)color[2], (double)color[3]);
    }
    g_real_clear_rtv(context, view, color);
}

/// Replacement for ID3D11DeviceContext::ClearDepthStencilView: while capturing, writes the pass being merged and
/// logs the target's number and the depth and/or stencil value `flags` clears, then clears.
///
/// @param context  The context, passed through.
/// @param view     The depth-stencil target, passed through.
/// @param flags    D3D11_CLEAR_DEPTH and/or D3D11_CLEAR_STENCIL, passed through.
/// @param depth    The depth value, passed through.
/// @param stencil  The stencil value, passed through.
static void STDMETHODCALLTYPE clear_dsv_detour(ID3D11DeviceContext* context, ID3D11DepthStencilView* view,
                                               const UINT flags, const FLOAT depth, const UINT8 stencil) {
    if (capturing_on(context)) {
        flush_pass();
        char depth_text[24] = "";
        char stencil_text[24] = "";
        if (flags & D3D11_CLEAR_DEPTH) {
            snprintf(depth_text, sizeof depth_text, " depth %.2f", (double)depth);
        }
        if (flags & D3D11_CLEAR_STENCIL) {
            snprintf(stencil_text, sizeof stencil_text, " stencil %u", (unsigned)stencil);
        }
        char id[12];
        wsmod_log("frame_probe: clear ds %s to%s%s", id_text(view_id((ID3D11View*)view), id), depth_text,
                  stencil_text);
    }
    g_real_clear_dsv(context, view, flags, depth, stencil);
}

/// Replacement for ID3D11DeviceContext::CopyResource: while capturing, writes the pass being merged and logs the
/// source and destination numbers, then copies.
///
/// @param context  The context, passed through.
/// @param to       The destination, passed through.
/// @param from     The source, passed through.
static void STDMETHODCALLTYPE copy_resource_detour(ID3D11DeviceContext* context, ID3D11Resource* to,
                                                   ID3D11Resource* from) {
    if (capturing_on(context)) {
        flush_pass();
        char from_id[12];
        char to_id[12];
        wsmod_log("frame_probe: copy %s -> %s", id_text(resource_id(from), from_id), id_text(resource_id(to), to_id));
    }
    g_real_copy_resource(context, to, from);
}

/// Replacement for ID3D11DeviceContext::CopySubresourceRegion: while capturing, writes the pass being merged and
/// logs the source and destination numbers (not the subresources or the box), then copies.
///
/// @param context   The context, passed through.
/// @param to        The destination resource, passed through.
/// @param to_sub    The destination subresource, passed through.
/// @param x         Destination x, passed through.
/// @param y         Destination y, passed through.
/// @param z         Destination z, passed through.
/// @param from      The source resource, passed through.
/// @param from_sub  The source subresource, passed through.
/// @param box       The source region, or nullptr for all of it, passed through.
static void STDMETHODCALLTYPE copy_region_detour(ID3D11DeviceContext* context, ID3D11Resource* to,
                                                 const UINT to_sub, const UINT x, const UINT y, const UINT z,
                                                 ID3D11Resource* from, const UINT from_sub, const D3D11_BOX* box) {
    if (capturing_on(context)) {
        flush_pass();
        char from_id[12];
        char to_id[12];
        wsmod_log("frame_probe: copy region %s -> %s", id_text(resource_id(from), from_id),
                  id_text(resource_id(to), to_id));
    }
    g_real_copy_region(context, to, to_sub, x, y, z, from, from_sub, box);
}

/// Replacement for ID3D11DeviceContext::ResolveSubresource: while capturing, writes the pass being merged and logs
/// the source and destination numbers, then resolves.
///
/// @param context   The context, passed through.
/// @param to        The single-sampled destination, passed through.
/// @param to_sub    The destination subresource, passed through.
/// @param from      The multisampled source, passed through.
/// @param from_sub  The source subresource, passed through.
/// @param format    The format to resolve as, passed through.
static void STDMETHODCALLTYPE resolve_detour(ID3D11DeviceContext* context, ID3D11Resource* to, const UINT to_sub,
                                             ID3D11Resource* from, const UINT from_sub, const DXGI_FORMAT format) {
    if (capturing_on(context)) {
        flush_pass();
        char from_id[12];
        char to_id[12];
        wsmod_log("frame_probe: resolve %s -> %s", id_text(resource_id(from), from_id),
                  id_text(resource_id(to), to_id));
    }
    g_real_resolve(context, to, to_sub, from, from_sub, format);
}

// ---------------------------------------------------------------------------------------------------------------
// device detours: number what the game makes

/// Replacement for ID3D11Device::CreateTexture2D: makes the texture, then numbers and logs it if it can be a render
/// target or depth target.
///
/// @param device   The device, passed through.
/// @param desc     The texture's description, passed through.
/// @param data     Its initial contents or nullptr, passed through.
/// @param texture  Receives the texture.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE create_texture2d_detour(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                                         const D3D11_SUBRESOURCE_DATA* data,
                                                         ID3D11Texture2D** texture) {
    const HRESULT hr = g_real_create_texture2d(device, desc, data, texture);
    // only what a pass can draw into: the game's thousands of material textures stay "x" in the log
    if (SUCCEEDED(hr) && desc && texture && *texture &&
        desc->BindFlags & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_DEPTH_STENCIL)) {
        log_texture(*texture, "");
    }
    return hr;
}

/// Replacement for ID3D11Device::CreateVertexShader: makes the shader, then numbers it and logs its bytecode
/// checksum.
///
/// @param device    The device, passed through.
/// @param bytecode  The compiled shader, passed through.
/// @param length    Its length in bytes, passed through.
/// @param linkage   The class linkage or nullptr, passed through.
/// @param shader    Receives the shader.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE create_vertex_shader_detour(ID3D11Device* device, const void* bytecode,
                                                             const SIZE_T length, ID3D11ClassLinkage* linkage,
                                                             ID3D11VertexShader** shader) {
    const HRESULT hr = g_real_create_vertex_shader(device, bytecode, length, linkage, shader);
    if (SUCCEEDED(hr) && shader && *shader) {
        log_shader(&g_vertex_shaders, "vs", *shader, bytecode, length);
    }
    return hr;
}

/// Replacement for ID3D11Device::CreatePixelShader: makes the shader, then numbers it and logs its bytecode
/// checksum.
///
/// @param device    The device, passed through.
/// @param bytecode  The compiled shader, passed through.
/// @param length    Its length in bytes, passed through.
/// @param linkage   The class linkage or nullptr, passed through.
/// @param shader    Receives the shader.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE create_pixel_shader_detour(ID3D11Device* device, const void* bytecode,
                                                            const SIZE_T length, ID3D11ClassLinkage* linkage,
                                                            ID3D11PixelShader** shader) {
    const HRESULT hr = g_real_create_pixel_shader(device, bytecode, length, linkage, shader);
    if (SUCCEEDED(hr) && shader && *shader) {
        log_shader(&g_pixel_shaders, "ps", *shader, bytecode, length);
    }
    return hr;
}

// ---------------------------------------------------------------------------------------------------------------
// swap chain: Present marks the frames; the back buffer is numbered like the other targets

/// Numbers the swap chain's current back buffer and logs it.
///
/// @param swap_chain  The swap chain.
static void log_back_buffer(IDXGISwapChain* swap_chain) {
    ID3D11Texture2D* back_buffer = nullptr;
    if (SUCCEEDED(IDXGISwapChain_GetBuffer(swap_chain, 0, &TEXTURE2D_IID, (void**)&back_buffer)) && back_buffer) {
        log_texture(back_buffer, "the swap chain's back buffer");
        ID3D11Texture2D_Release(back_buffer);
    }
}

// DXVK's Present calls its Present1, so both hooks run for one frame: only the outer one marks it
static thread_local bool g_in_present;

/// At each present: ends the frame being captured, and starts a capture if one was asked for.
static void frame_boundary() {
    if (g_capturing) {
        flush_pass();
        wsmod_log("frame_probe: frame %u ends (%u draw calls)", g_frame_number, g_draw_calls);
        if (--g_frames_left == 0) {
            g_capturing = false;
            wsmod_log("frame_probe: capture done");
        }
        else {
            g_frame_number++;
            g_draw_calls = 0;
            wsmod_log("frame_probe: frame %u begins", g_frame_number);
        }
    }
    if (!g_capturing && atomic_exchange(&g_armed, false)) {
        g_capturing = true;
        g_frames_left = g_frames;
        g_frame_number = 1;
        g_draw_calls = 0;
        wsmod_log("frame_probe: capture of %u frame(s) begins; frame 1 begins", g_frames);
    }
}

/// Replacement for IDXGISwapChain::Present: marks the frame boundary (unless called from inside Present1), then
/// presents.
///
/// @param swap_chain  The swap chain, passed through.
/// @param interval    The sync interval, passed through.
/// @param flags       Present flags, passed through.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE present_detour(IDXGISwapChain* swap_chain, const UINT interval, const UINT flags) {
    if (g_in_present) {
        return g_real_present(swap_chain, interval, flags);
    }
    frame_boundary();
    g_in_present = true;
    const HRESULT hr = g_real_present(swap_chain, interval, flags);
    g_in_present = false;
    return hr;
}

/// Replacement for IDXGISwapChain1::Present1: marks the frame boundary (unless called from inside Present), then
/// presents.
///
/// @param swap_chain  The swap chain, passed through.
/// @param interval    The sync interval, passed through.
/// @param flags       Present flags, passed through.
/// @param parameters  Dirty rectangles and scrolling, passed through.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE present1_detour(IDXGISwapChain1* swap_chain, const UINT interval, const UINT flags,
                                                 const DXGI_PRESENT_PARAMETERS* parameters) {
    if (g_in_present) {
        return g_real_present1(swap_chain, interval, flags, parameters);
    }
    frame_boundary();
    g_in_present = true;
    const HRESULT hr = g_real_present1(swap_chain, interval, flags, parameters);
    g_in_present = false;
    return hr;
}

/// Replacement for IDXGISwapChain::ResizeBuffers: resizes, then numbers the new back buffer if that succeeded.
///
/// @param swap_chain  The swap chain, passed through.
/// @param count       Buffer count, passed through.
/// @param width       New width, passed through.
/// @param height      New height, passed through.
/// @param format      New format, passed through.
/// @param flags       Swap chain flags, passed through.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE resize_buffers_detour(IDXGISwapChain* swap_chain, const UINT count,
                                                       const UINT width, const UINT height, const DXGI_FORMAT format,
                                                       const UINT flags) {
    const HRESULT hr = g_real_resize_buffers(swap_chain, count, width, height, format, flags);
    if (SUCCEEDED(hr)) {
        log_back_buffer(swap_chain); // a new back buffer: number it again
    }
    return hr;
}

/// After either way of making a swap chain: numbers its back buffer, and the first time hooks its Present,
/// ResizeBuffers and (if it has IDXGISwapChain1) Present1.
///
/// @param swap_chain  The new swap chain.
static void hook_swap_chain(IDXGISwapChain* swap_chain) {
    log_back_buffer(swap_chain);
    if (g_swap_chain_hooked) {
        return;
    }
    g_swap_chain_hooked = true;
    if (!wsmod_hook_install_address((void*)swap_chain->lpVtbl->Present, "IDXGISwapChain::Present",
                                    (void*)present_detour, (void**)&g_real_present) ||
        !wsmod_hook_install_address((void*)swap_chain->lpVtbl->ResizeBuffers, "IDXGISwapChain::ResizeBuffers",
                                    (void*)resize_buffers_detour, (void**)&g_real_resize_buffers)) {
        wsmod_log("frame_probe: could not hook the swap chain, frames cannot be captured");
        return;
    }
    IDXGISwapChain1* swap_chain1 = nullptr;
    if (SUCCEEDED(IDXGISwapChain_QueryInterface(swap_chain, &SWAP_CHAIN1_IID, (void**)&swap_chain1)) && swap_chain1) {
        if (!wsmod_hook_install_address((void*)swap_chain1->lpVtbl->Present1, "IDXGISwapChain1::Present1",
                                        (void*)present1_detour, (void**)&g_real_present1)) {
            wsmod_log("frame_probe: could not hook Present1; frames the game shows with it are not seen");
        }
        IDXGISwapChain1_Release(swap_chain1);
    }
}

/// Replacement for IDXGIFactory::CreateSwapChain: makes the swap chain, then numbers its back buffer and hooks it.
///
/// @param factory     The factory, passed through.
/// @param device      The device, passed through.
/// @param desc        The swap chain's description, passed through.
/// @param swap_chain  Receives the swap chain.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE create_swap_chain_detour(IDXGIFactory* factory, IUnknown* device,
                                                          DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** swap_chain) {
    const HRESULT hr = g_real_create_swap_chain(factory, device, desc, swap_chain);
    if (SUCCEEDED(hr) && swap_chain && *swap_chain) {
        hook_swap_chain(*swap_chain);
    }
    return hr;
}

/// Replacement for IDXGIFactory2::CreateSwapChainForHwnd: makes the swap chain, then numbers its back buffer and
/// hooks it. The game makes its swap chain this way: it asks its factory for IDXGIFactory2.
///
/// @param factory     The factory, passed through.
/// @param device      The device, passed through.
/// @param window      The window, passed through.
/// @param desc        The swap chain's description, passed through.
/// @param fullscreen  The fullscreen description or nullptr, passed through.
/// @param output      The output to restrict to or nullptr, passed through.
/// @param swap_chain  Receives the swap chain.
/// @return The real method's result.
static HRESULT STDMETHODCALLTYPE create_swap_chain_for_hwnd_detour(IDXGIFactory2* factory, IUnknown* device,
                                                                   const HWND window,
                                                                   const DXGI_SWAP_CHAIN_DESC1* desc,
                                                                   const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen,
                                                                   IDXGIOutput* output, IDXGISwapChain1** swap_chain) {
    const HRESULT hr = g_real_create_swap_chain_for_hwnd(factory, device, window, desc, fullscreen, output,
                                                         swap_chain);
    if (SUCCEEDED(hr) && swap_chain && *swap_chain) {
        hook_swap_chain((IDXGISwapChain*)*swap_chain); // IDXGISwapChain1 begins with IDXGISwapChain's methods
    }
    return hr;
}

/// After either factory function: the first time the game's own code makes a factory, hooks its CreateSwapChain
/// and, through IDXGIFactory2, its CreateSwapChainForHwnd.
///
/// @param hr       What the factory function returned.
/// @param factory  Where it put the factory.
/// @param caller   The return address of the factory function's caller, to tell the game's calls from others.
static void hook_factory(const HRESULT hr, void** factory, const void* caller) {
    if (FAILED(hr) || !factory || !*factory || g_factory_hooked || !wsmod_game_image_contains(caller)) {
        return;
    }
    g_factory_hooked = true;
    IDXGIFactory* f = *factory; // IDXGIFactory1 begins with IDXGIFactory's methods
    const bool hooked_old = wsmod_hook_install_address((void*)f->lpVtbl->CreateSwapChain,
                                                       "IDXGIFactory::CreateSwapChain",
                                                       (void*)create_swap_chain_detour,
                                                       (void**)&g_real_create_swap_chain);
    bool hooked_hwnd = false;
    IDXGIFactory2* f2 = nullptr;
    if (SUCCEEDED(IDXGIFactory_QueryInterface(f, &FACTORY2_IID, (void**)&f2)) && f2) {
        hooked_hwnd = wsmod_hook_install_address((void*)f2->lpVtbl->CreateSwapChainForHwnd,
                                                 "IDXGIFactory2::CreateSwapChainForHwnd",
                                                 (void*)create_swap_chain_for_hwnd_detour,
                                                 (void**)&g_real_create_swap_chain_for_hwnd);
        IDXGIFactory2_Release(f2);
    }
    if (!hooked_old && !hooked_hwnd) {
        wsmod_log("frame_probe: could not hook the DXGI factory, frames cannot be captured");
    }
}

/// Replacement for dxgi!CreateDXGIFactory: makes the factory, then hooks its swap chain methods if the game's own
/// code asked for it.
///
/// @param iid      The interface wanted, passed through.
/// @param factory  Receives the factory.
/// @return The real function's result.
static HRESULT WINAPI create_factory_detour(REFIID iid, void** factory) {
    const HRESULT hr = g_real_create_factory(iid, factory);
    hook_factory(hr, factory, __builtin_return_address(0));
    return hr;
}

/// Replacement for dxgi!CreateDXGIFactory1: makes the factory, then hooks its swap chain methods if the game's own
/// code asked for it.
///
/// @param iid      The interface wanted, passed through.
/// @param factory  Receives the factory.
/// @return The real function's result.
static HRESULT WINAPI create_factory1_detour(REFIID iid, void** factory) {
    const HRESULT hr = g_real_create_factory1(iid, factory);
    hook_factory(hr, factory, __builtin_return_address(0));
    return hr;
}

// ---------------------------------------------------------------------------------------------------------------
// the device

/// One method to hook: where it is, what to call it, the detour and where the trampoline goes.
typedef struct {
    void* target;
    const char* name;
    void* detour;
    void** original;
} Method;

/// Hooks the device's and the immediate context's methods, once (the hooks cover every object of the same driver).
///
/// @param device   The game's device: CreateTexture2D, CreateVertexShader and CreatePixelShader.
/// @param context  Its immediate context: the draw, dispatch, clear, copy and resolve methods.
static void hook_device(const ID3D11Device* device, const ID3D11DeviceContext* context) {
    if (g_device_hooked) {
        return;
    }
    g_device_hooked = true;
    const Method methods[] = {
            {
                (void*)device->lpVtbl->CreateTexture2D, "ID3D11Device::CreateTexture2D",
                (void*)create_texture2d_detour, (void**)&g_real_create_texture2d
            },
            {
                (void*)device->lpVtbl->CreateVertexShader, "ID3D11Device::CreateVertexShader",
                (void*)create_vertex_shader_detour, (void**)&g_real_create_vertex_shader
            },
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
            {
                (void*)context->lpVtbl->Dispatch, "ID3D11DeviceContext::Dispatch",
                (void*)dispatch_detour, (void**)&g_real_dispatch
            },
            {
                (void*)context->lpVtbl->ClearRenderTargetView, "ID3D11DeviceContext::ClearRenderTargetView",
                (void*)clear_rtv_detour, (void**)&g_real_clear_rtv
            },
            {
                (void*)context->lpVtbl->ClearDepthStencilView, "ID3D11DeviceContext::ClearDepthStencilView",
                (void*)clear_dsv_detour, (void**)&g_real_clear_dsv
            },
            {
                (void*)context->lpVtbl->CopyResource, "ID3D11DeviceContext::CopyResource",
                (void*)copy_resource_detour, (void**)&g_real_copy_resource
            },
            {
                (void*)context->lpVtbl->CopySubresourceRegion, "ID3D11DeviceContext::CopySubresourceRegion",
                (void*)copy_region_detour, (void**)&g_real_copy_region
            },
            {
                (void*)context->lpVtbl->ResolveSubresource, "ID3D11DeviceContext::ResolveSubresource",
                (void*)resolve_detour, (void**)&g_real_resolve
            },
        };
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        if (!wsmod_hook_install_address(methods[i].target, methods[i].name, methods[i].detour,
                                        methods[i].original)) {
            wsmod_log("frame_probe: could not hook %s, the capture will miss it", methods[i].name);
        }
    }
}

/// Replacement for d3d11!D3D11CreateDevice: makes the device, then, for a device the game's own code made, hooks
/// its methods and its immediate context's and remembers that context.
///
/// @param adapter      The adapter, passed through.
/// @param driver_type  The driver type, passed through.
/// @param software     The software rasterizer module, passed through.
/// @param flags        Creation flags, passed through.
/// @param levels       The feature levels to try, passed through.
/// @param level_count  How many, passed through.
/// @param sdk_version  D3D11_SDK_VERSION, passed through.
/// @param device       Receives the device; nullptr only asks what the hardware supports.
/// @param level        Receives the feature level made, or nullptr.
/// @param context      Receives the immediate context, or nullptr.
/// @return The real function's result.
static HRESULT WINAPI create_device_detour(IDXGIAdapter* adapter, const D3D_DRIVER_TYPE driver_type,
                                           const HMODULE software, const UINT flags,
                                           const D3D_FEATURE_LEVEL* levels, const UINT level_count,
                                           const UINT sdk_version, ID3D11Device** device,
                                           D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context) {
    const HRESULT hr = g_real_create_device(adapter, driver_type, software, flags, levels, level_count, sdk_version,
                                            device, level, context);
    // a call without a device pointer only asks what the hardware supports; devices made by anything but the
    // game (an overlay, say) are left alone
    if (FAILED(hr) || !device || !*device || !wsmod_game_image_contains(__builtin_return_address(0))) {
        return hr;
    }
    ID3D11DeviceContext* immediate = nullptr;
    ID3D11Device_GetImmediateContext(*device, &immediate);
    if (!immediate) {
        return hr;
    }
    hook_device(*device, immediate);
    atomic_store(&g_context, immediate);
    ID3D11DeviceContext_Release(immediate); // the device keeps it alive; the pointer is only compared
    wsmod_log("frame_probe: the game made its D3D11 device (feature level 0x%x)", level ? (unsigned)*level : 0u);
    return hr;
}

// ---------------------------------------------------------------------------------------------------------------
// the trigger

/// Each time the trigger file appears (on the watcher's thread): arms a capture for the next Present.
///
/// @param unused  Not used.
static void arm([[maybe_unused]] void* unused) {
    if (!g_swap_chain_hooked) {
        wsmod_log("frame_probe: capture asked for, but the game has no swap chain hooked yet");
        return;
    }
    atomic_store(&g_armed, true);
    wsmod_log("frame_probe: capture asked for; it starts at the next frame");
}

/// Reads `frames`, hooks the D3D11 and DXGI entry points and starts the watcher.
///
/// @param settings  The [frame_probe] section of diagnostics.ini.
static void apply(const WSModIniSection* settings) {
    WSModFrameProbeOptions options;
    char error[160];
    if (!wsmod_frame_probe_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("frame_probe: [frame_probe] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_file_switch_init(&g_trigger, TRIGGER_RELATIVE_PATH, 0)) {
        wsmod_log("frame_probe: trigger path too long, nothing changed");
        return;
    }
    g_frames = options.frames;
    g_detail = options.detail;

    if (!wsmod_hook_install_api(L"d3d11.dll", "D3D11CreateDevice", (void*)create_device_detour,
                                (void**)&g_real_create_device)) {
        wsmod_log("frame_probe: could not hook D3D11CreateDevice, nothing will be logged");
        return;
    }
    // the game uses CreateDXGIFactory1 when dxgi.dll has it and falls back to CreateDXGIFactory
    const bool hooked_factory1 = wsmod_hook_install_api(L"dxgi.dll", "CreateDXGIFactory1",
                                                        (void*)create_factory1_detour,
                                                        (void**)&g_real_create_factory1);
    const bool hooked_factory = wsmod_hook_install_api(L"dxgi.dll", "CreateDXGIFactory", (void*)create_factory_detour,
                                                       (void**)&g_real_create_factory);
    if (!hooked_factory1 && !hooked_factory) {
        wsmod_log("frame_probe: could not hook the DXGI factory, frames cannot be captured");
    }

    if (!wsmod_file_switch_watch(&g_trigger, POLL_MILLISECONDS, arm, nullptr)) {
        wsmod_log("frame_probe: watcher not started, frames cannot be captured");
        return;
    }
    wsmod_log("frame_probe: create %s to log the next %u frame(s)%s", g_trigger.path, options.frames,
              options.detail ? ", with each pass's textures and samplers" : "");
}

const WSModFeature wsmod_frame_probe_feature = {
        .name = "frame_probe",
        .enabled_by_default = false,
        .description = WSMOD_FRAME_PROBE_DESCRIPTION,
        .default_settings = WSMOD_FRAME_PROBE_DEFAULT_SETTINGS,
        .keys = WSMOD_FRAME_PROBE_KEYS,
        .apply = apply,
    };
