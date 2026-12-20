// frame_probe.c - the trigger file, the capture, and what the shared D3D11 hooks tell it
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "frame_probe.h"

#include "frame_record.h"
#include "object_ids.h"
#include "options.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

// creating this file (empty is fine) while the game runs logs the next frame
#define TRIGGER_RELATIVE_PATH "wsmod\\capture_frame"
#define POLL_MILLISECONDS 500

// numbers for the game's textures and shaders; objects can be made on any thread, so the tables are behind a lock
static SRWLOCK g_ids_lock = SRWLOCK_INIT;
static WSModObjectIds g_textures;
static WSModObjectIds g_vertex_shaders;
static WSModObjectIds g_pixel_shaders;

static atomic_bool g_swap_chain_seen; // the game has made its swap chain, so a capture can start at its Present

static WSModFileSwitch g_trigger; // looked for each time the watcher wakes
static uint32_t g_frames = WSMOD_FRAME_PROBE_DEFAULT_FRAMES;
static bool g_detail; // also log each pass's pixel shader textures and samplers
static atomic_bool g_armed; // set by the watcher thread, taken at the next Present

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

// ---------------------------------------------------------------------------------------------------------------
// what the shared D3D11 hooks tell it (the game's own calls on its immediate context, not WSMod's)

/// The game made its device: logs its feature level.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context; not used.
static void device_made(ID3D11Device* device, [[maybe_unused]] ID3D11DeviceContext* immediate) {
    wsmod_log("frame_probe: the game made its D3D11 device (feature level 0x%x)",
              (unsigned)ID3D11Device_GetFeatureLevel(device));
}

/// A pixel shader was made: numbers it and logs its bytecode checksum.
///
/// @param device    The device; not used.
/// @param bytecode  The compiled shader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    log_shader(&g_pixel_shaders, "ps", shader, bytecode, size);
}

/// A vertex shader was made: numbers it and logs its bytecode checksum.
///
/// @param device    The device; not used.
/// @param bytecode  The compiled shader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void vertex_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                               ID3D11VertexShader* shader) {
    log_shader(&g_vertex_shaders, "vs", shader, bytecode, size);
}

/// A 2D texture was made: numbers and logs it if it can be a render target or depth target.
///
/// @param device   The device; not used.
/// @param desc     How it was made.
/// @param texture  The texture.
static void texture_made([[maybe_unused]] ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                         ID3D11Texture2D* texture) {
    // only what a pass can draw into: the game's thousands of material textures stay "x" in the log
    if (desc->BindFlags & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_DEPTH_STENCIL)) {
        log_texture(texture, "");
    }
}

/// Names a draw call for the log.
///
/// @param kind  Which draw call.
/// @return The method's name.
static const char* draw_name(const WSModD3D11DrawKind kind) {
    switch (kind) {
    case WSMOD_D3D11_DRAW:
        return "Draw";
    case WSMOD_D3D11_DRAW_INDEXED:
        return "DrawIndexed";
    case WSMOD_D3D11_DRAW_INSTANCED:
        return "DrawInstanced";
    case WSMOD_D3D11_DRAW_INDEXED_INSTANCED:
        return "DrawIndexedInstanced";
    }
    return "draw";
}

/// Before each of the game's draws on the immediate context: records it while capturing.
///
/// @param context  The immediate context.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* context) {
    if (g_capturing) {
        const WSModD3D11Draw* draw = wsmod_d3d11_current_draw();
        record_draw(context, draw_name(draw->kind), draw->count, draw->instances);
    }
    return nullptr;
}

/// Before the game's Dispatch: while capturing, writes the pass being merged and logs the thread group counts.
///
/// @param context  The immediate context; not used.
/// @param x        Thread groups in x.
/// @param y        Thread groups in y.
/// @param z        Thread groups in z.
static void before_dispatch([[maybe_unused]] ID3D11DeviceContext* context, const UINT x, const UINT y, const UINT z) {
    if (g_capturing) {
        flush_pass();
        wsmod_log("frame_probe: dispatch %ux%ux%u", x, y, z);
    }
}

/// Before the game's ClearRenderTargetView: while capturing, writes the pass being merged and logs the target's
/// number and colour.
///
/// @param context  The immediate context; not used.
/// @param target   The render target.
/// @param color    The colour.
static void before_clear_target([[maybe_unused]] ID3D11DeviceContext* context, ID3D11RenderTargetView* target,
                                const FLOAT color[4]) {
    if (g_capturing) {
        flush_pass();
        char id[12];
        wsmod_log("frame_probe: clear rt %s to (%.2f %.2f %.2f %.2f)", id_text(view_id((ID3D11View*)target), id),
                  (double)color[0], (double)color[1], (double)color[2], (double)color[3]);
    }
}

/// Before the game's ClearDepthStencilView: while capturing, writes the pass being merged and logs the target's
/// number and the depth and/or stencil value `flags` clears.
///
/// @param context  The immediate context; not used.
/// @param target   The depth-stencil target.
/// @param flags    D3D11_CLEAR_DEPTH and/or D3D11_CLEAR_STENCIL.
/// @param depth    The depth value.
/// @param stencil  The stencil value.
static void before_clear_depth([[maybe_unused]] ID3D11DeviceContext* context, ID3D11DepthStencilView* target,
                               const UINT flags, const FLOAT depth, const UINT8 stencil) {
    if (g_capturing) {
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
        wsmod_log("frame_probe: clear ds %s to%s%s", id_text(view_id((ID3D11View*)target), id), depth_text,
                  stencil_text);
    }
}

/// Before the game's CopyResource, CopySubresourceRegion or ResolveSubresource: while capturing, writes the pass being
/// merged and logs the source and destination numbers (not the subresources or the box).
///
/// @param context  The immediate context; not used.
/// @param kind     Which copy call it is.
/// @param to       The destination.
/// @param from     The source.
static void before_copy([[maybe_unused]] ID3D11DeviceContext* context, const WSModD3D11CopyKind kind,
                        ID3D11Resource* to, ID3D11Resource* from) {
    if (!g_capturing) {
        return;
    }
    flush_pass();
    const char* what = kind == WSMOD_D3D11_COPY_RESOURCE
                           ? "copy"
                           : kind == WSMOD_D3D11_COPY_REGION
                           ? "copy region"
                           : "resolve";
    char from_id[12];
    char to_id[12];
    wsmod_log("frame_probe: %s %s -> %s", what, id_text(resource_id(from), from_id), id_text(resource_id(to), to_id));
}

/// The game made its swap chain or resized its buffers: numbers the new back buffer, and notes that a capture can
/// start.
///
/// @param swap_chain  The game's swap chain.
static void swap_chain_buffers(IDXGISwapChain* swap_chain) {
    ID3D11Texture2D* back_buffer = nullptr;
    if (SUCCEEDED(IDXGISwapChain_GetBuffer(swap_chain, 0, &WSMOD_IID_ID3D11_TEXTURE2D, (void**)&back_buffer)) &&
        back_buffer) {
        log_texture(back_buffer, "the swap chain's back buffer");
        ID3D11Texture2D_Release(back_buffer);
    }
    atomic_store(&g_swap_chain_seen, true);
}

/// At each frame the game shows: ends the frame being captured, and starts a capture if one was asked for.
///
/// @param swap_chain  The game's swap chain; not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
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

/// Before parallel_draws records the game's draws on other threads: not while capturing, so that every draw of the
/// captured frames is made on the immediate context, where before_draw sees it.
///
/// @param immediate  The immediate context; not used.
/// @return False while capturing.
static bool recording_allowed([[maybe_unused]] ID3D11DeviceContext* immediate) {
    return !g_capturing;
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made,
        .pixel_shader_made = pixel_shader_made,
        .vertex_shader_made = vertex_shader_made,
        .texture_made = texture_made,
        .before_draw = before_draw,
        .before_dispatch = before_dispatch,
        .before_clear_target = before_clear_target,
        .before_clear_depth = before_clear_depth,
        .before_copy = before_copy,
        .swap_chain_buffers = swap_chain_buffers,
        .before_present = before_present,
        .recording_allowed = recording_allowed,
    };

// ---------------------------------------------------------------------------------------------------------------
// the trigger

/// Each time the trigger file appears (on the watcher's thread): arms a capture for the next Present.
///
/// @param unused  Not used.
static void arm([[maybe_unused]] void* unused) {
    if (!atomic_load(&g_swap_chain_seen)) {
        wsmod_log("frame_probe: capture asked for, but the game has no swap chain yet");
        return;
    }
    atomic_store(&g_armed, true);
    wsmod_log("frame_probe: capture asked for; it starts at the next frame");
}

/// Reads `frames`, listens to the shared D3D11 hooks and starts the watcher.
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

    if (!wsmod_d3d11_listen("frame_probe", &LISTENER)) {
        wsmod_log("frame_probe: not told about the game's device, nothing will be logged");
        return;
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
