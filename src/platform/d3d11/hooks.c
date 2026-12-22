// hooks - one set of hooks on the game's Direct3D 11 device, shared by the features that need them
// (see hooks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hooks.h"

#include "predication.h"

#include "../com.h"
#include "../files.h"
#include "../game/dxvk_load.h"
#include "../game/image.h"
#include "../hook.h"
#include "../log.h"

#include <dxgi1_2.h>

#include <stdatomic.h>
#include <stdio.h>
#include <x86intrin.h>
#include <string.h>

#define MAX_LISTENERS 8

/// d3d11!D3D11CreateDevice: makes the device and its immediate context.
typedef HRESULT WINAPI CreateDevice(IDXGIAdapter* adapter, D3D_DRIVER_TYPE driver_type, HMODULE software, UINT flags,
                                    const D3D_FEATURE_LEVEL* levels, UINT level_count, UINT sdk_version,
                                    ID3D11Device** device, D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context);
/// ID3D11Device::CreatePixelShader: makes a pixel shader from its bytecode.
typedef HRESULT STDMETHODCALLTYPE CreatePixelShader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                                    ID3D11ClassLinkage* linkage, ID3D11PixelShader** shader);
/// ID3D11Device::CreateVertexShader: makes a vertex shader from its bytecode.
typedef HRESULT STDMETHODCALLTYPE CreateVertexShader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                                     ID3D11ClassLinkage* linkage, ID3D11VertexShader** shader);
/// ID3D11Device::CreateTexture2D: makes a 2D texture, from `initial` if that is not nullptr.
typedef HRESULT STDMETHODCALLTYPE CreateTexture2D(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                                  const D3D11_SUBRESOURCE_DATA* initial, ID3D11Texture2D** texture);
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
/// ID3D11DeviceContext::OMSetRenderTargets: binds `count` render targets and a depth target.
typedef void STDMETHODCALLTYPE SetTargets(ID3D11DeviceContext* context, UINT count,
                                          ID3D11RenderTargetView* const* targets, ID3D11DepthStencilView* depth);
/// ID3D11DeviceContext::OMSetRenderTargetsAndUnorderedAccessViews: the same, plus unordered-access views.
typedef void STDMETHODCALLTYPE SetTargetsAndViews(ID3D11DeviceContext* context, UINT count,
                                                  ID3D11RenderTargetView* const* targets,
                                                  ID3D11DepthStencilView* depth, UINT first_view, UINT view_count,
                                                  ID3D11UnorderedAccessView* const* views, const UINT* counts);

/// ID3D11DeviceContext::Dispatch: runs the bound compute shader over x by y by z thread groups.
typedef void STDMETHODCALLTYPE Dispatch(ID3D11DeviceContext* context, UINT x, UINT y, UINT z);
/// ID3D11DeviceContext::ClearRenderTargetView: fills a render target with one colour.
typedef void STDMETHODCALLTYPE ClearRenderTargetView(ID3D11DeviceContext* context, ID3D11RenderTargetView* target,
                                                     const FLOAT color[4]);
/// ID3D11DeviceContext::ClearDepthStencilView: fills a depth target's depth and/or stencil, as `flags` say.
typedef void STDMETHODCALLTYPE ClearDepthStencilView(ID3D11DeviceContext* context, ID3D11DepthStencilView* target,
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

// declared through the types, so the compiler checks that each detour matches the function it replaces
static CreateDevice create_device_detour;
static CreatePixelShader create_pixel_shader_detour;
static CreateVertexShader create_vertex_shader_detour;
static CreateTexture2D create_texture_2d_detour;
static Draw draw_detour;
static DrawIndexed draw_indexed_detour;
static DrawInstanced draw_instanced_detour;
static DrawIndexedInstanced draw_indexed_instanced_detour;
static SetTargets set_targets_detour;
static SetTargetsAndViews set_targets_and_views_detour;
static Draw deferred_draw_detour;
static DrawIndexed deferred_draw_indexed_detour;
static DrawInstanced deferred_draw_instanced_detour;
static DrawIndexedInstanced deferred_draw_indexed_instanced_detour;
static Dispatch dispatch_detour;
static ClearRenderTargetView clear_target_detour;
static ClearDepthStencilView clear_depth_detour;
static CopyResource copy_resource_detour;
static CopySubresourceRegion copy_region_detour;
static ResolveSubresource resolve_detour;
static CreateFactory create_factory_detour;
static CreateFactory create_factory1_detour;
static CreateSwapChain create_swap_chain_detour;
static CreateSwapChainForHwnd create_swap_chain_for_hwnd_detour;
static Present present_detour;
static Present1 present1_detour;
static ResizeBuffers resize_buffers_detour;

static const WSModD3D11Listener* g_listeners[MAX_LISTENERS];
static const char* g_listener_names[MAX_LISTENERS];

static atomic_size_t g_listener_count; // 0 again once the game's device was replaced (device_replaced)

// wsmod_d3d11_log_cost: the CPU time each listener takes on the thread that renders, in time-stamp counter ticks
// (rdtsc: a timer call per hook would cost as much as what it measures), turned into milliseconds against the tick
// count every COST_LOG_MS
#define COST_LOG_MS 10000
static bool g_cost_on;
static unsigned long long g_cost_ticks[MAX_LISTENERS];
static unsigned long long g_cost_draws;
static unsigned long long g_cost_start_tsc;
static ULONGLONG g_cost_start_ms;

/// Every COST_LOG_MS: how much of the time the listeners took.
static void cost_log() {
    const ULONGLONG now_ms = GetTickCount64();
    const unsigned long long now_tsc = __rdtsc();
    if (!g_cost_start_ms) {
        g_cost_start_ms = now_ms;
        g_cost_start_tsc = now_tsc;
        return;
    }
    if (now_ms - g_cost_start_ms < COST_LOG_MS) {
        return;
    }
    const double seconds = (double)(now_ms - g_cost_start_ms) / 1000.0;
    const double ticks_per_ms = (double)(now_tsc - g_cost_start_tsc) / (seconds * 1000.0);
    char line[512];
    int used = snprintf(line, sizeof line, "d3d11: CPU time in the features' hooks, a second (of the thread that "
                        "renders): ");
    double total = 0;
    for (size_t i = 0; i < g_listener_count && used > 0 && (size_t)used < sizeof line; i++) {
        const double ms = (double)g_cost_ticks[i] / ticks_per_ms / seconds;
        total += ms;
        used += snprintf(line + used, sizeof line - (size_t)used, "%s%s %.2f ms", i ? ", " : "", g_listener_names[i],
                         ms);
        g_cost_ticks[i] = 0;
    }
    if (used > 0 && (size_t)used < sizeof line) {
        snprintf(line + used, sizeof line - (size_t)used, "; %.2f ms in all (%.2f%% of the time), %.0f draws a second",
                 total, total / 10.0, (double)g_cost_draws / seconds);
    }
    wsmod_log("%s", line);
    g_cost_draws = 0;
    g_cost_start_ms = now_ms;
    g_cost_start_tsc = now_tsc;
}

static bool g_create_device_hooked;
static bool g_device_hooked;
static ID3D11DeviceContext* _Atomic g_context; // the game's immediate context; draws on any other are not passed on

static CreateDevice* g_real_create_device;
static CreatePixelShader* g_real_create_pixel_shader;
static CreateVertexShader* g_real_create_vertex_shader;
static CreateTexture2D* g_real_create_texture_2d;
static Draw* g_real_draw;
static DrawIndexed* g_real_draw_indexed;
static DrawInstanced* g_real_draw_instanced;
static DrawIndexedInstanced* g_real_draw_indexed_instanced;
static SetTargets* g_real_set_targets;
static SetTargetsAndViews* g_real_set_targets_and_views;

// the calls hooked only when a listener asks for them (wants_calls, wants_swap_chain)
static Dispatch* g_real_dispatch;
static ClearRenderTargetView* g_real_clear_target;
static ClearDepthStencilView* g_real_clear_depth;
static CopyResource* g_real_copy_resource;
static CopySubresourceRegion* g_real_copy_region;
static ResolveSubresource* g_real_resolve;
static bool g_factory_functions_hooked;
static atomic_bool g_factory_hooked; // the game's first factory's methods
static atomic_bool g_swap_chain_hooked; // the game's first swap chain's methods
static CreateFactory* g_real_create_factory;
static CreateFactory* g_real_create_factory1;
static CreateSwapChain* g_real_create_swap_chain;
static CreateSwapChainForHwnd* g_real_create_swap_chain_for_hwnd;
static Present* g_real_present;
static Present1* g_real_present1;
static ResizeBuffers* g_real_resize_buffers;

// ---------------------------------------------------------------------------------------------------------------
// the draws

static bool g_said_predicate; // the first draw under a predicate was logged
static WSModD3D11Draw g_draw; // the immediate context's draw being made now (only its thread writes it)
// Recorded command lists are being played back on the immediate context (thread that renders). Windows' D3D11 runtime,
// when the driver does not record command lists itself (AMD's), plays one back by calling the immediate context's own
// methods, through these hooks: its draws were given to the listeners when they were recorded, so not again.
static bool g_playing_back;

// the deferred contexts whose draws are the game's, recorded on other threads (wsmod_d3d11_watch_deferred): one per
// parallel_draws recorder, up to 32
#define MAX_DEFERRED WSMOD_D3D11_MAX_WATCHED_DEFERRED
static ID3D11DeviceContext* _Atomic g_deferred[MAX_DEFERRED];
static atomic_size_t g_deferred_count;
static SRWLOCK g_deferred_lock = SRWLOCK_INIT; // held while one is added
static bool g_deferred_hooked;
// the deferred contexts' own draw calls, when they are not the immediate context's
static Draw* g_real_deferred_draw;
static DrawIndexed* g_real_deferred_draw_indexed;
static DrawInstanced* g_real_deferred_draw_instanced;
static DrawIndexedInstanced* g_real_deferred_draw_indexed_instanced;

// each listener's state for the recording on each watched deferred context (recording_begin), by its index in
// g_deferred: written on the thread that renders before the recording thread starts, read by that thread
static void* g_sessions[MAX_DEFERRED][MAX_LISTENERS];

/// Finds which watched deferred context `c` is.
///
/// @param c  The context.
/// @return Its index in g_deferred, or -1 if it is not watched.
static int watched_index(const ID3D11DeviceContext* c) {
    const size_t count = atomic_load_explicit(&g_deferred_count, memory_order_acquire);
    for (size_t i = 0; i < count; i++) {
        if (atomic_load_explicit(&g_deferred[i], memory_order_relaxed) == c) {
            return (int)i;
        }
    }
    return -1;
}

/// Tells each listener about a draw recorded on a watched deferred context. Runs on the recording thread.
///
/// @param c      The deferred context.
/// @param index  Its index in g_deferred, or -1 for one that is not watched: then nothing.
/// @param draw   The draw's call and arguments.
/// @return The pixel shader the first listener that returned one asked for, or nullptr.
static ID3D11PixelShader* before_recorded_draw(ID3D11DeviceContext* c, const int index, const WSModD3D11Draw* draw) {
    if (index < 0) {
        return nullptr;
    }
    ID3D11PixelShader* instead = nullptr;
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_recorded_draw) {
            ID3D11PixelShader* shader = g_listeners[i]->before_recorded_draw(c, g_sessions[index][i], draw);
            if (!instead) {
                instead = shader;
            }
        }
    }
    return instead;
}

/// Tells each listener a draw recorded on a watched deferred context is done. Runs on the recording thread.
///
/// @param c      The deferred context.
/// @param index  Its index in g_deferred, or -1 for one that is not watched: then nothing.
/// @param draw   The draw's call and arguments.
static void after_recorded_draw(ID3D11DeviceContext* c, const int index, const WSModD3D11Draw* draw) {
    if (index < 0) {
        return;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->after_recorded_draw) {
            g_listeners[i]->after_recorded_draw(c, g_sessions[index][i], draw);
        }
    }
}

/// Tells each listener's before_draw about a draw on the immediate context, after noting it in g_draw (and timing the
/// listeners for wsmod_d3d11_log_cost); a draw on another context goes to before_recorded_draw, and one played back
/// to no one. The game's predicate is off the context meanwhile (see predication.h), and back for its draw.
///
/// @param c     The context the draw is on.
/// @param draw  The draw's call and arguments.
/// @return The pixel shader the first listener that returned one asked for, or nullptr.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c, const WSModD3D11Draw* draw) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        // a deferred context that shares the immediate context's draw calls comes through here too
        return before_recorded_draw(c, watched_index(c), draw);
    }
    if (g_playing_back) {
        return nullptr; // a recorded draw played back: the listeners had it when it was recorded
    }
    g_draw = *draw;
    ID3D11PixelShader* instead = nullptr;
    if (g_cost_on) {
        g_cost_draws++;
        cost_log();
    }
    WSModD3D11Predication held;
    if (wsmod_d3d11_predication_lift(c, &held) && !g_said_predicate) {
        g_said_predicate = true;
        wsmod_log("d3d11: the game draws under a predicate (the GPU may skip the draw); it is taken off while WSMod's "
                  "own passes run");
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_draw) {
            const unsigned long long start = g_cost_on ? __rdtsc() : 0;
            ID3D11PixelShader* shader = g_listeners[i]->before_draw(c);
            if (g_cost_on) {
                g_cost_ticks[i] += __rdtsc() - start;
            }
            if (!instead) {
                instead = shader;
            }
        }
    }
    wsmod_d3d11_predication_restore(c, &held);
    return instead;
}

/// Tells each listener's after_draw that a draw on the immediate context is done; a draw on another context goes to
/// after_recorded_draw, and one played back to no one.
///
/// @param c     The context the draw was on.
/// @param draw  The draw's call and arguments.
static void after_draw(ID3D11DeviceContext* c, const WSModD3D11Draw* draw) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        // a deferred context that shares the immediate context's draw calls comes through here too
        after_recorded_draw(c, watched_index(c), draw);
        return;
    }
    if (g_playing_back) {
        return;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->after_draw) {
            const unsigned long long start = g_cost_on ? __rdtsc() : 0;
            g_listeners[i]->after_draw(c);
            if (g_cost_on) {
                g_cost_ticks[i] += __rdtsc() - start;
            }
        }
    }
}

/// Binds `shader` in place of the game's pixel shader for one draw of the game's.
///
/// @param c       The context the draw is on.
/// @param shader  The shader to draw with.
/// @return The game's pixel shader, with a reference, for swap_out; nullptr if none was bound.
static ID3D11PixelShader* swap_in(ID3D11DeviceContext* c, ID3D11PixelShader* shader) {
    ID3D11PixelShader* game = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &game, nullptr, nullptr);
    ID3D11DeviceContext_PSSetShader(c, shader, nullptr, 0);
    return game;
}

/// Binds the game's pixel shader that swap_in returned again and gives back swap_in's reference to it.
///
/// @param c     The context the draw was on.
/// @param game  What swap_in returned; may be nullptr.
static void swap_out(ID3D11DeviceContext* c, ID3D11PixelShader* game) {
    ID3D11DeviceContext_PSSetShader(c, game, nullptr, 0);
    if (game) {
        ID3D11PixelShader_Release(game);
    }
}

/// Replacement for the immediate context's Draw (and a deferred context's that shares it): tells the listeners before
/// and after the draw, with the pixel shader one of them returned bound for this draw alone.
///
/// @param c      The context.
/// @param count  Vertices to draw.
/// @param first  The first vertex.
static void STDMETHODCALLTYPE draw_detour(ID3D11DeviceContext* c, const UINT count, const UINT first) {
    const WSModD3D11Draw draw = {.kind = WSMOD_D3D11_DRAW, .count = count, .instances = 1, .first = first};
    ID3D11PixelShader* instead = before_draw(c, &draw);
    if (!instead) {
        g_real_draw(c, count, first);
        after_draw(c, &draw);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw(c, count, first);
    after_draw(c, &draw);
    swap_out(c, game);
}

/// Replacement for DrawIndexed, as draw_detour.
///
/// @param c      The context.
/// @param count  Indices to draw.
/// @param first  The first index.
/// @param base   Added to each index.
static void STDMETHODCALLTYPE draw_indexed_detour(ID3D11DeviceContext* c, const UINT count, const UINT first,
                                                  const INT base) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED, .count = count, .instances = 1, .first = first, .base = base,
        };
    ID3D11PixelShader* instead = before_draw(c, &draw);
    if (!instead) {
        g_real_draw_indexed(c, count, first, base);
        after_draw(c, &draw);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw_indexed(c, count, first, base);
    after_draw(c, &draw);
    swap_out(c, game);
}

/// Replacement for DrawInstanced, as draw_detour.
///
/// @param c               The context.
/// @param count           Vertices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first vertex.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE draw_instanced_detour(ID3D11DeviceContext* c, const UINT count, const UINT instances,
                                                    const UINT first, const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INSTANCED, .count = count, .instances = instances, .first = first,
            .first_instance = first_instance,
        };
    ID3D11PixelShader* instead = before_draw(c, &draw);
    if (!instead) {
        g_real_draw_instanced(c, count, instances, first, first_instance);
        after_draw(c, &draw);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw_instanced(c, count, instances, first, first_instance);
    after_draw(c, &draw);
    swap_out(c, game);
}

/// Replacement for DrawIndexedInstanced, as draw_detour.
///
/// @param c               The context.
/// @param count           Indices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first index.
/// @param base            Added to each index.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE draw_indexed_instanced_detour(ID3D11DeviceContext* c, const UINT count,
                                                            const UINT instances, const UINT first, const INT base,
                                                            const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED_INSTANCED, .count = count, .instances = instances, .first = first,
            .base = base, .first_instance = first_instance,
        };
    ID3D11PixelShader* instead = before_draw(c, &draw);
    if (!instead) {
        g_real_draw_indexed_instanced(c, count, instances, first, base, first_instance);
        after_draw(c, &draw);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw_indexed_instanced(c, count, instances, first, base, first_instance);
    after_draw(c, &draw);
    swap_out(c, game);
}

/// Tells each listener the game is setting render targets on the immediate context; not for another context, nor
/// while command lists are played back.
///
/// @param c        The context.
/// @param count    How many render targets (or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL).
/// @param targets  The render targets.
/// @param depth    The depth target, or nullptr.
static void before_set_targets(ID3D11DeviceContext* c, const UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed) || g_playing_back) {
        return; // a deferred context's, or a recorded bind played back
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_set_targets) {
            const unsigned long long start = g_cost_on ? __rdtsc() : 0;
            g_listeners[i]->before_set_targets(c, count, targets, depth);
            if (g_cost_on) {
                g_cost_ticks[i] += __rdtsc() - start;
            }
        }
    }
}

/// Replacement for OMSetRenderTargets: tells the listeners, then binds the targets.
///
/// @param c        The context.
/// @param count    How many render targets (or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL).
/// @param targets  The render targets.
/// @param depth    The depth target, or nullptr.
static void STDMETHODCALLTYPE set_targets_detour(ID3D11DeviceContext* c, const UINT count,
                                                 ID3D11RenderTargetView* const* targets,
                                                 ID3D11DepthStencilView* depth) {
    before_set_targets(c, count, targets, depth);
    g_real_set_targets(c, count, targets, depth);
}

/// Replacement for OMSetRenderTargetsAndUnorderedAccessViews: tells the listeners about the targets, then binds them
/// and the views.
///
/// @param c           The context.
/// @param count       How many render targets (or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL).
/// @param targets     The render targets.
/// @param depth       The depth target, or nullptr.
/// @param first_view  The first unordered-access slot.
/// @param view_count  How many unordered-access views.
/// @param views       The unordered-access views.
/// @param counts      Their initial counts, passed through.
static void STDMETHODCALLTYPE set_targets_and_views_detour(ID3D11DeviceContext* c, const UINT count,
                                                           ID3D11RenderTargetView* const* targets,
                                                           ID3D11DepthStencilView* depth, const UINT first_view,
                                                           const UINT view_count,
                                                           ID3D11UnorderedAccessView* const* views,
                                                           const UINT* counts) {
    before_set_targets(c, count, targets, depth);
    g_real_set_targets_and_views(c, count, targets, depth, first_view, view_count, views, counts);
}

// the deferred contexts' draw calls, when they are not the immediate context's: only the watched contexts' draws are
// passed on, to before_recorded_draw

/// Replacement for a deferred context's own Draw: a watched context's draw goes to before_recorded_draw and
/// after_recorded_draw, with the pixel shader one of them returned bound for this draw alone.
///
/// @param c      The context.
/// @param count  Vertices to draw.
/// @param first  The first vertex.
static void STDMETHODCALLTYPE deferred_draw_detour(ID3D11DeviceContext* c, const UINT count, const UINT first) {
    const WSModD3D11Draw draw = {.kind = WSMOD_D3D11_DRAW, .count = count, .instances = 1, .first = first};
    const int index = watched_index(c);
    ID3D11PixelShader* instead = before_recorded_draw(c, index, &draw);
    ID3D11PixelShader* game = instead ? swap_in(c, instead) : nullptr;
    g_real_deferred_draw(c, count, first);
    after_recorded_draw(c, index, &draw);
    if (instead) {
        swap_out(c, game);
    }
}

/// Replacement for a deferred context's own DrawIndexed, as deferred_draw_detour.
///
/// @param c      The context.
/// @param count  Indices to draw.
/// @param first  The first index.
/// @param base   Added to each index.
static void STDMETHODCALLTYPE deferred_draw_indexed_detour(ID3D11DeviceContext* c, const UINT count,
                                                           const UINT first, const INT base) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED, .count = count, .instances = 1, .first = first, .base = base,
        };
    const int index = watched_index(c);
    ID3D11PixelShader* instead = before_recorded_draw(c, index, &draw);
    ID3D11PixelShader* game = instead ? swap_in(c, instead) : nullptr;
    g_real_deferred_draw_indexed(c, count, first, base);
    after_recorded_draw(c, index, &draw);
    if (instead) {
        swap_out(c, game);
    }
}

/// Replacement for a deferred context's own DrawInstanced, as deferred_draw_detour.
///
/// @param c               The context.
/// @param count           Vertices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first vertex.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE deferred_draw_instanced_detour(ID3D11DeviceContext* c, const UINT count,
                                                             const UINT instances, const UINT first,
                                                             const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INSTANCED, .count = count, .instances = instances, .first = first,
            .first_instance = first_instance,
        };
    const int index = watched_index(c);
    ID3D11PixelShader* instead = before_recorded_draw(c, index, &draw);
    ID3D11PixelShader* game = instead ? swap_in(c, instead) : nullptr;
    g_real_deferred_draw_instanced(c, count, instances, first, first_instance);
    after_recorded_draw(c, index, &draw);
    if (instead) {
        swap_out(c, game);
    }
}

/// Replacement for a deferred context's own DrawIndexedInstanced, as deferred_draw_detour.
///
/// @param c               The context.
/// @param count           Indices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first index.
/// @param base            Added to each index.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE deferred_draw_indexed_instanced_detour(ID3D11DeviceContext* c, const UINT count,
                                                                     const UINT instances, const UINT first,
                                                                     const INT base, const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED_INSTANCED, .count = count, .instances = instances, .first = first,
            .base = base, .first_instance = first_instance,
        };
    const int index = watched_index(c);
    ID3D11PixelShader* instead = before_recorded_draw(c, index, &draw);
    ID3D11PixelShader* game = instead ? swap_in(c, instead) : nullptr;
    g_real_deferred_draw_indexed_instanced(c, count, instances, first, base, first_instance);
    after_recorded_draw(c, index, &draw);
    if (instead) {
        swap_out(c, game);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// the device

/// Replacement for CreatePixelShader: makes the shader, then, if it was made, tells each listener's pixel_shader_made.
///
/// @param device    The device.
/// @param bytecode  The shader's bytecode.
/// @param size      Its size, in bytes.
/// @param linkage   Class linkage, passed through.
/// @param shader    Receives the shader.
/// @return What the real CreatePixelShader returned.
static HRESULT STDMETHODCALLTYPE create_pixel_shader_detour(ID3D11Device* device, const void* bytecode,
                                                            const SIZE_T size, ID3D11ClassLinkage* linkage,
                                                            ID3D11PixelShader** shader) {
    const HRESULT hr = g_real_create_pixel_shader(device, bytecode, size, linkage, shader);
    if (FAILED(hr) || !shader || !*shader) {
        return hr;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->pixel_shader_made) {
            g_listeners[i]->pixel_shader_made(device, bytecode, size, *shader);
        }
    }
    return hr;
}

/// Replacement for CreateVertexShader: makes the shader, then, if it was made, tells each listener's
/// vertex_shader_made.
///
/// @param device    The device.
/// @param bytecode  The shader's bytecode.
/// @param size      Its size, in bytes.
/// @param linkage   Class linkage, passed through.
/// @param shader    Receives the shader.
/// @return What the real CreateVertexShader returned.
static HRESULT STDMETHODCALLTYPE create_vertex_shader_detour(ID3D11Device* device, const void* bytecode,
                                                             const SIZE_T size, ID3D11ClassLinkage* linkage,
                                                             ID3D11VertexShader** shader) {
    const HRESULT hr = g_real_create_vertex_shader(device, bytecode, size, linkage, shader);
    if (FAILED(hr) || !shader || !*shader) {
        return hr;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->vertex_shader_made) {
            g_listeners[i]->vertex_shader_made(device, bytecode, size, *shader);
        }
    }
    return hr;
}

/// Makes a texture as the listeners' texture_making changed it (`changed`, `data`), or as the game asked (`desc`,
/// `initial`) when nothing was changed or the changed one cannot be made.
///
/// @param device   The device.
/// @param desc     The game's description of the texture.
/// @param initial  The game's data for it, or nullptr.
/// @param changed  The description as the listeners changed it.
/// @param data     The data the listeners offered instead, or `initial`.
/// @param texture  Receives the texture.
/// @param made_as  Receives the description the texture was made with: `desc` or `changed`.
/// @return What the last real CreateTexture2D call returned.
static HRESULT make_texture(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                            const D3D11_SUBRESOURCE_DATA* initial, const D3D11_TEXTURE2D_DESC* changed,
                            const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture,
                            const D3D11_TEXTURE2D_DESC** made_as) {
    *made_as = desc;
    if (data == initial && memcmp(changed, desc, sizeof *changed) == 0) {
        return g_real_create_texture_2d(device, desc, initial, texture);
    }
    const HRESULT hr = g_real_create_texture_2d(device, changed, data, texture);
    if (SUCCEEDED(hr) || !texture) {
        *made_as = changed;
        return hr;
    }
    wsmod_log("d3d11: a texture could not be made as changed (%ux%u, format %u: 0x%08lx); made as the game asked",
              changed->Width, changed->Height, (unsigned)changed->Format, (unsigned long)hr);
    return g_real_create_texture_2d(device, desc, initial, texture);
}

/// Replacement for CreateTexture2D: each listener's texture_making may change a copy of the description and offer other
/// data. Unchanged, the texture is made with the game's own arguments; changed, as changed, or as the game asked if
/// that fails. Once it is made, each listener's texture_made.
///
/// @param device   The device.
/// @param desc     The game's description of the texture.
/// @param initial  The game's data for it, or nullptr.
/// @param texture  Receives the texture.
/// @return What the last real CreateTexture2D call returned.
static HRESULT STDMETHODCALLTYPE create_texture_2d_detour(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                                          const D3D11_SUBRESOURCE_DATA* initial,
                                                          ID3D11Texture2D** texture) {
    if (!desc) {
        return g_real_create_texture_2d(device, desc, initial, texture);
    }
    D3D11_TEXTURE2D_DESC changed = *desc;
    const D3D11_SUBRESOURCE_DATA* data = initial;
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->texture_making) {
            const D3D11_SUBRESOURCE_DATA* instead = g_listeners[i]->texture_making(&changed, initial);
            if (instead && data == initial) {
                data = instead;
            }
        }
    }
    const D3D11_TEXTURE2D_DESC* made_as = nullptr;
    const HRESULT hr = make_texture(device, desc, initial, &changed, data, texture, &made_as);
    if (FAILED(hr) || !texture || !*texture) {
        return hr;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->texture_made) {
            g_listeners[i]->texture_made(device, made_as, *texture);
        }
    }
    return hr;
}

// ---------------------------------------------------------------------------------------------------------------
// the immediate context's other calls: Dispatch, the clears and the copies (hooked only when a listener asks)

/// Whether a listener has one of the callbacks for the context's other calls.
///
/// @return True if one has before_dispatch, before_clear_target, before_clear_depth, before_copy or
///         leave_out_clear_depth.
static bool wants_calls() {
    for (size_t i = 0; i < g_listener_count; i++) {
        const WSModD3D11Listener* l = g_listeners[i];
        if (l->before_dispatch || l->before_clear_target || l->before_clear_depth || l->before_copy ||
            l->leave_out_clear_depth) {
            return true;
        }
    }
    return false;
}

/// Whether one of the context's other calls is passed to the listeners: the game's own (WSMod's features copy and
/// dispatch on the same context), on the immediate context, and not while command lists are played back (Windows'
/// runtime plays them back through these methods on AMD's driver).
///
/// @param c       The context the call is on.
/// @param caller  The call's return address.
/// @return True if the listeners are told.
static bool game_call(const ID3D11DeviceContext* c, const void* caller) {
    return c == atomic_load_explicit(&g_context, memory_order_relaxed) && !g_playing_back &&
        wsmod_game_image_contains(caller);
}

/// Replacement for the immediate context's Dispatch: tells the listeners' before_dispatch about the game's, then
/// dispatches.
///
/// @param c  The context.
/// @param x  Thread groups in x.
/// @param y  Thread groups in y.
/// @param z  Thread groups in z.
static void STDMETHODCALLTYPE dispatch_detour(ID3D11DeviceContext* c, const UINT x, const UINT y, const UINT z) {
    if (game_call(c, __builtin_return_address(0))) {
        for (size_t i = 0; i < g_listener_count; i++) {
            if (g_listeners[i]->before_dispatch) {
                g_listeners[i]->before_dispatch(c, x, y, z);
            }
        }
    }
    g_real_dispatch(c, x, y, z);
}

/// Replacement for ClearRenderTargetView: tells the listeners' before_clear_target about the game's, then clears.
///
/// @param c       The context.
/// @param target  The render target.
/// @param color   The colour.
static void STDMETHODCALLTYPE clear_target_detour(ID3D11DeviceContext* c, ID3D11RenderTargetView* target,
                                                  const FLOAT color[4]) {
    if (game_call(c, __builtin_return_address(0))) {
        for (size_t i = 0; i < g_listener_count; i++) {
            if (g_listeners[i]->before_clear_target) {
                g_listeners[i]->before_clear_target(c, target, color);
            }
        }
    }
    g_real_clear_target(c, target, color);
}

/// Replacement for ClearDepthStencilView: unless a listener leaves it out, tells the listeners' before_clear_depth
/// about the game's, then clears.
///
/// @param c        The context.
/// @param target   The depth-stencil target.
/// @param flags    D3D11_CLEAR_DEPTH and/or D3D11_CLEAR_STENCIL.
/// @param depth    The depth value.
/// @param stencil  The stencil value.
static void STDMETHODCALLTYPE clear_depth_detour(ID3D11DeviceContext* c, ID3D11DepthStencilView* target,
                                                 const UINT flags, const FLOAT depth, const UINT8 stencil) {
    if (c == atomic_load_explicit(&g_context, memory_order_relaxed) && !g_playing_back) {
        for (size_t i = 0; i < g_listener_count; i++) {
            if (g_listeners[i]->leave_out_clear_depth && g_listeners[i]->leave_out_clear_depth(c, target)) {
                return;
            }
        }
    }
    if (game_call(c, __builtin_return_address(0))) {
        for (size_t i = 0; i < g_listener_count; i++) {
            if (g_listeners[i]->before_clear_depth) {
                g_listeners[i]->before_clear_depth(c, target, flags, depth, stencil);
            }
        }
    }
    g_real_clear_depth(c, target, flags, depth, stencil);
}

/// Tells the listeners' before_copy about one of the game's copies.
///
/// @param c     The context.
/// @param kind  Which copy call it is.
/// @param to    The destination.
/// @param from  The source.
static void tell_copy(ID3D11DeviceContext* c, const WSModD3D11CopyKind kind, ID3D11Resource* to,
                      ID3D11Resource* from) {
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_copy) {
            g_listeners[i]->before_copy(c, kind, to, from);
        }
    }
}

/// Replacement for CopyResource: tells the listeners' before_copy about the game's, then copies.
///
/// @param c     The context.
/// @param to    The destination.
/// @param from  The source.
static void STDMETHODCALLTYPE copy_resource_detour(ID3D11DeviceContext* c, ID3D11Resource* to, ID3D11Resource* from) {
    if (game_call(c, __builtin_return_address(0))) {
        tell_copy(c, WSMOD_D3D11_COPY_RESOURCE, to, from);
    }
    g_real_copy_resource(c, to, from);
}

/// Replacement for CopySubresourceRegion: tells the listeners' before_copy about the game's, then copies.
///
/// @param c         The context.
/// @param to        The destination resource.
/// @param to_sub    The destination subresource.
/// @param x         Destination x.
/// @param y         Destination y.
/// @param z         Destination z.
/// @param from      The source resource.
/// @param from_sub  The source subresource.
/// @param box       The source region, or nullptr for all of it.
static void STDMETHODCALLTYPE copy_region_detour(ID3D11DeviceContext* c, ID3D11Resource* to, const UINT to_sub,
                                                 const UINT x, const UINT y, const UINT z, ID3D11Resource* from,
                                                 const UINT from_sub, const D3D11_BOX* box) {
    if (game_call(c, __builtin_return_address(0))) {
        tell_copy(c, WSMOD_D3D11_COPY_REGION, to, from);
    }
    g_real_copy_region(c, to, to_sub, x, y, z, from, from_sub, box);
}

/// Replacement for ResolveSubresource: tells the listeners' before_copy about the game's, then resolves.
///
/// @param c         The context.
/// @param to        The single-sampled destination.
/// @param to_sub    The destination subresource.
/// @param from      The multisampled source.
/// @param from_sub  The source subresource.
/// @param format    The format to resolve as.
static void STDMETHODCALLTYPE resolve_detour(ID3D11DeviceContext* c, ID3D11Resource* to, const UINT to_sub,
                                             ID3D11Resource* from, const UINT from_sub, const DXGI_FORMAT format) {
    if (game_call(c, __builtin_return_address(0))) {
        tell_copy(c, WSMOD_D3D11_RESOLVE, to, from);
    }
    g_real_resolve(c, to, to_sub, from, from_sub, format);
}

// ---------------------------------------------------------------------------------------------------------------
// the swap chain (hooked only when a listener asks)

/// Whether a listener asks for the swap chain.
///
/// @param listener  The listener.
/// @return True if it has swap_chain_buffers or before_present.
static bool wants_swap_chain(const WSModD3D11Listener* listener) {
    return listener->swap_chain_buffers || listener->before_present;
}

/// Tells each listener's swap_chain_buffers that the swap chain's back buffer is new.
///
/// @param swap_chain  The game's swap chain.
static void tell_buffers(IDXGISwapChain* swap_chain) {
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->swap_chain_buffers) {
            g_listeners[i]->swap_chain_buffers(swap_chain);
        }
    }
}

// DXVK's Present calls its Present1, so both hooks run for one frame: only the outer one tells the listeners
static thread_local bool g_in_present;

/// Tells each listener's before_present that the game shows a frame.
///
/// @param swap_chain  The game's swap chain.
static void tell_present(IDXGISwapChain* swap_chain) {
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_present) {
            g_listeners[i]->before_present(swap_chain);
        }
    }
}

/// Replacement for IDXGISwapChain::Present: tells the listeners (unless called from inside Present1), then presents.
///
/// @param swap_chain  The swap chain.
/// @param interval    The sync interval.
/// @param flags       Present flags.
/// @return What the real Present returned.
static HRESULT STDMETHODCALLTYPE present_detour(IDXGISwapChain* swap_chain, const UINT interval, const UINT flags) {
    if (g_in_present) {
        return g_real_present(swap_chain, interval, flags);
    }
    tell_present(swap_chain);
    g_in_present = true;
    const HRESULT hr = g_real_present(swap_chain, interval, flags);
    g_in_present = false;
    return hr;
}

/// Replacement for IDXGISwapChain1::Present1: tells the listeners (unless called from inside Present), then presents.
///
/// @param swap_chain  The swap chain.
/// @param interval    The sync interval.
/// @param flags       Present flags.
/// @param parameters  Dirty rectangles and scrolling.
/// @return What the real Present1 returned.
static HRESULT STDMETHODCALLTYPE present1_detour(IDXGISwapChain1* swap_chain, const UINT interval, const UINT flags,
                                                 const DXGI_PRESENT_PARAMETERS* parameters) {
    if (g_in_present) {
        return g_real_present1(swap_chain, interval, flags, parameters);
    }
    tell_present((IDXGISwapChain*)swap_chain); // IDXGISwapChain1 begins with IDXGISwapChain's methods
    g_in_present = true;
    const HRESULT hr = g_real_present1(swap_chain, interval, flags, parameters);
    g_in_present = false;
    return hr;
}

/// Replacement for IDXGISwapChain::ResizeBuffers: resizes, then, if that worked, tells the listeners' swap_chain_buffers.
///
/// @param swap_chain  The swap chain.
/// @param count       Buffer count.
/// @param width       New width.
/// @param height      New height.
/// @param format      New format.
/// @param flags       Swap chain flags.
/// @return What the real ResizeBuffers returned.
static HRESULT STDMETHODCALLTYPE resize_buffers_detour(IDXGISwapChain* swap_chain, const UINT count, const UINT width,
                                                       const UINT height, const DXGI_FORMAT format, const UINT flags) {
    const HRESULT hr = g_real_resize_buffers(swap_chain, count, width, height, format, flags);
    if (SUCCEEDED(hr)) {
        tell_buffers(swap_chain);
    }
    return hr;
}

/// After either way of making a swap chain: tells the listeners' swap_chain_buffers, and the first time hooks its
/// Present, ResizeBuffers and (if it has IDXGISwapChain1) Present1.
///
/// @param swap_chain  The new swap chain.
static void hook_swap_chain(IDXGISwapChain* swap_chain) {
    tell_buffers(swap_chain);
    if (atomic_exchange(&g_swap_chain_hooked, true)) {
        return;
    }
    if (!wsmod_hook_install_address((void*)swap_chain->lpVtbl->Present, "IDXGISwapChain::Present",
                                    (void*)present_detour, (void**)&g_real_present) ||
        !wsmod_hook_install_address((void*)swap_chain->lpVtbl->ResizeBuffers, "IDXGISwapChain::ResizeBuffers",
                                    (void*)resize_buffers_detour, (void**)&g_real_resize_buffers)) {
        wsmod_log("d3d11: could not hook the swap chain; the features that asked are not told about frames");
        return;
    }
    IDXGISwapChain1* swap_chain1 = nullptr;
    if (SUCCEEDED(IDXGISwapChain_QueryInterface(swap_chain, &WSMOD_IID_IDXGI_SWAP_CHAIN1, (void**)&swap_chain1)) &&
        swap_chain1) {
        if (!wsmod_hook_install_address((void*)swap_chain1->lpVtbl->Present1, "IDXGISwapChain1::Present1",
                                        (void*)present1_detour, (void**)&g_real_present1)) {
            wsmod_log("d3d11: could not hook Present1; frames the game shows with it are not told about");
        }
        IDXGISwapChain1_Release(swap_chain1);
    }
}

/// Replacement for IDXGIFactory::CreateSwapChain: makes the swap chain, then hooks it.
///
/// @param factory     The factory.
/// @param device      The device.
/// @param desc        The swap chain's description.
/// @param swap_chain  Receives the swap chain.
/// @return What the real CreateSwapChain returned.
static HRESULT STDMETHODCALLTYPE create_swap_chain_detour(IDXGIFactory* factory, IUnknown* device,
                                                          DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** swap_chain) {
    const HRESULT hr = g_real_create_swap_chain(factory, device, desc, swap_chain);
    if (SUCCEEDED(hr) && swap_chain && *swap_chain) {
        hook_swap_chain(*swap_chain);
    }
    return hr;
}

/// Replacement for IDXGIFactory2::CreateSwapChainForHwnd: makes the swap chain, then hooks it. The game makes its swap
/// chain this way: it asks its factory for IDXGIFactory2.
///
/// @param factory     The factory.
/// @param device      The device.
/// @param window      The window.
/// @param desc        The swap chain's description.
/// @param fullscreen  The fullscreen description, or nullptr.
/// @param output      The output to restrict to, or nullptr.
/// @param swap_chain  Receives the swap chain.
/// @return What the real CreateSwapChainForHwnd returned.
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
    if (FAILED(hr) || !factory || !*factory || atomic_load(&g_factory_hooked) || !wsmod_game_image_contains(caller) ||
        atomic_exchange(&g_factory_hooked, true)) {
        return;
    }
    IDXGIFactory* f = *factory; // IDXGIFactory1 begins with IDXGIFactory's methods
    const bool hooked_old = wsmod_hook_install_address((void*)f->lpVtbl->CreateSwapChain,
                                                       "IDXGIFactory::CreateSwapChain",
                                                       (void*)create_swap_chain_detour,
                                                       (void**)&g_real_create_swap_chain);
    bool hooked_hwnd = false;
    IDXGIFactory2* f2 = nullptr;
    if (SUCCEEDED(IDXGIFactory_QueryInterface(f, &WSMOD_IID_IDXGI_FACTORY2, (void**)&f2)) && f2) {
        hooked_hwnd = wsmod_hook_install_address((void*)f2->lpVtbl->CreateSwapChainForHwnd,
                                                 "IDXGIFactory2::CreateSwapChainForHwnd",
                                                 (void*)create_swap_chain_for_hwnd_detour,
                                                 (void**)&g_real_create_swap_chain_for_hwnd);
        IDXGIFactory2_Release(f2);
    }
    if (!hooked_old && !hooked_hwnd) {
        wsmod_log("d3d11: could not hook the DXGI factory; the features that asked are not told about frames");
    }
}

/// Replacement for dxgi!CreateDXGIFactory: makes the factory, then hooks its swap chain methods if the game's own code
/// asked for it.
///
/// @param iid      The interface wanted.
/// @param factory  Receives the factory.
/// @return What the real CreateDXGIFactory returned.
static HRESULT WINAPI create_factory_detour(REFIID iid, void** factory) {
    const HRESULT hr = g_real_create_factory(iid, factory);
    hook_factory(hr, factory, __builtin_return_address(0));
    return hr;
}

/// Replacement for dxgi!CreateDXGIFactory1, as create_factory_detour.
///
/// @param iid      The interface wanted.
/// @param factory  Receives the factory.
/// @return What the real CreateDXGIFactory1 returned.
static HRESULT WINAPI create_factory1_detour(REFIID iid, void** factory) {
    const HRESULT hr = g_real_create_factory1(iid, factory);
    hook_factory(hr, factory, __builtin_return_address(0));
    return hr;
}

/// Hooks a function of the DirectX DLL the game loads: by its full path, since by name alone another tool's in the game
/// folder would be found first.
///
/// @param module    The DLL's name.
/// @param function  The function's name.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline.
/// @return False if it cannot be hooked (logged).
static bool hook_directx(const wchar_t* module, const char* function, void* detour, void** original) {
    wchar_t path[WSMOD_MAX_PATH];
    if (!wsmod_game_directx_path(module, path, WSMOD_MAX_PATH)) {
        wsmod_log("d3d11: could not tell where the game loads %ls from", module);
        return false;
    }
    return wsmod_hook_install_api(path, function, detour, original);
}

/// Hooks dxgi's two factory functions, once: the game uses CreateDXGIFactory1 when dxgi.dll has it and falls back to
/// CreateDXGIFactory.
///
/// @param name  The feature that asked, for the log.
static void hook_factory_functions(const char* name) {
    if (g_factory_functions_hooked) {
        return;
    }
    g_factory_functions_hooked = true;
    const bool hooked1 = hook_directx(L"dxgi.dll", "CreateDXGIFactory1", (void*)create_factory1_detour,
                                      (void**)&g_real_create_factory1);
    const bool hooked = hook_directx(L"dxgi.dll", "CreateDXGIFactory", (void*)create_factory_detour,
                                     (void**)&g_real_create_factory);
    if (!hooked1 && !hooked) {
        wsmod_log("d3d11: could not hook the DXGI factory; %s is not told about the swap chain", name);
    }
}

/// A method to hook: its address, its name for the log, the detour and where the original goes.
typedef struct {
    void* target;
    const char* name;
    void* detour;
    void** original;
} Method;

/// Hooks the device's three Create methods and the context's four draw calls and two OMSetRenderTargets calls.
///
/// @param device   The game's device.
/// @param context  Its immediate context.
/// @return False if any could not be hooked: then none of the listeners is told about the device.
static bool hook_device(const ID3D11Device* device, const ID3D11DeviceContext* context) {
    const Method methods[] = {
            {
                .target = (void*)device->lpVtbl->CreatePixelShader, .name = "ID3D11Device::CreatePixelShader",
                .detour = (void*)create_pixel_shader_detour, .original = (void**)&g_real_create_pixel_shader
            },
            {
                .target = (void*)device->lpVtbl->CreateVertexShader, .name = "ID3D11Device::CreateVertexShader",
                .detour = (void*)create_vertex_shader_detour, .original = (void**)&g_real_create_vertex_shader
            },
            {
                .target = (void*)device->lpVtbl->CreateTexture2D, .name = "ID3D11Device::CreateTexture2D",
                .detour = (void*)create_texture_2d_detour, .original = (void**)&g_real_create_texture_2d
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
            // a draw hook missing would leave draws unseen: better nothing at all
            wsmod_log("d3d11: could not hook %s; the features that change the rendering are off", methods[i].name);
            return false;
        }
    }
    return true;
}

/// Hooks the immediate context's Dispatch, clears and copies, for the listeners that asked. One that cannot be hooked
/// is logged and left out: the others still work.
///
/// @param context  The game's immediate context.
static void hook_calls(const ID3D11DeviceContext* context) {
    const Method methods[] = {
            {
                .target = (void*)context->lpVtbl->Dispatch, .name = "ID3D11DeviceContext::Dispatch",
                .detour = (void*)dispatch_detour, .original = (void**)&g_real_dispatch
            },
            {
                .target = (void*)context->lpVtbl->ClearRenderTargetView,
                .name = "ID3D11DeviceContext::ClearRenderTargetView",
                .detour = (void*)clear_target_detour, .original = (void**)&g_real_clear_target
            },
            {
                .target = (void*)context->lpVtbl->ClearDepthStencilView,
                .name = "ID3D11DeviceContext::ClearDepthStencilView",
                .detour = (void*)clear_depth_detour, .original = (void**)&g_real_clear_depth
            },
            {
                .target = (void*)context->lpVtbl->CopyResource, .name = "ID3D11DeviceContext::CopyResource",
                .detour = (void*)copy_resource_detour, .original = (void**)&g_real_copy_resource
            },
            {
                .target = (void*)context->lpVtbl->CopySubresourceRegion,
                .name = "ID3D11DeviceContext::CopySubresourceRegion",
                .detour = (void*)copy_region_detour, .original = (void**)&g_real_copy_region
            },
            {
                .target = (void*)context->lpVtbl->ResolveSubresource,
                .name = "ID3D11DeviceContext::ResolveSubresource",
                .detour = (void*)resolve_detour, .original = (void**)&g_real_resolve
            },
        };
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        if (!wsmod_hook_install_address(methods[i].target, methods[i].name, methods[i].detour,
                                        methods[i].original)) {
            wsmod_log("d3d11: could not hook %s; the features that asked are not told about it", methods[i].name);
        }
    }
}

/// g_real_clear_depth is set as its hook is installed.
bool wsmod_d3d11_clear_depth_hooked() {
    return g_real_clear_depth != nullptr;
}

/// The game made another device in place of its first (FUN_140276df0, build 16042: after a display error, or when its
/// window moved to a monitor of another graphics card). What the listeners made belongs to the first one and cannot be
/// used with the new one, so each is told its device is gone, and from then on none is told anything: the new device's
/// draws, shaders and textures are the game's own. The old context's address is forgotten first, as the new one could
/// get the same.
static void device_replaced() {
    if (!atomic_exchange(&g_context, nullptr)) {
        return; // the listeners were never told of a device, or are done with it already
    }
    const size_t count = atomic_exchange(&g_listener_count, 0);
    for (size_t i = 0; i < count; i++) {
        if (g_listeners[i]->device_lost) {
            g_listeners[i]->device_lost();
        }
    }
    wsmod_log("d3d11: the game made a new Direct3D device (after a display error, or its window moved to a monitor of "
              "another graphics card): WSMod's graphics features are off until the game is started again");
}

/// Replacement for D3D11CreateDevice: makes the device, and for the game's first one (called from the game's image),
/// hooks the device's and the immediate context's methods (Dispatch, the clears and the copies too if a listener asks)
/// and, if all of the first were hooked, tells each listener's device_made. A later one of the game's replaces the
/// first (device_replaced).
///
/// @param adapter      Passed through.
/// @param driver_type  Passed through.
/// @param software     Passed through.
/// @param flags        Passed through.
/// @param levels       Passed through.
/// @param level_count  Passed through.
/// @param sdk_version  Passed through.
/// @param device       Receives the device; nullptr when the caller only asks
///                     what the hardware supports.
/// @param level        Receives the feature level made.
/// @param context      Receives the immediate context.
/// @return What the real D3D11CreateDevice returned.
static HRESULT WINAPI create_device_detour(IDXGIAdapter* adapter, const D3D_DRIVER_TYPE driver_type,
                                           const HMODULE software, const UINT flags,
                                           const D3D_FEATURE_LEVEL* levels, const UINT level_count,
                                           const UINT sdk_version, ID3D11Device** device,
                                           D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context) {
    const HRESULT hr = g_real_create_device(adapter, driver_type, software, flags, levels, level_count, sdk_version,
                                            device, level, context);
    // only the game's real devices; a call without a device pointer only asks what the hardware supports
    if (FAILED(hr) || !device || !*device || !wsmod_game_image_contains(__builtin_return_address(0))) {
        return hr;
    }
    if (g_device_hooked) {
        device_replaced();
        return hr;
    }
    g_device_hooked = true;
    ID3D11DeviceContext* immediate = nullptr;
    ID3D11Device_GetImmediateContext(*device, &immediate);
    if (!immediate) {
        return hr;
    }
    if (hook_device(*device, immediate)) {
        if (wants_calls()) {
            hook_calls(immediate);
        }
        atomic_store(&g_context, immediate);
        for (size_t i = 0; i < g_listener_count; i++) {
            if (g_listeners[i]->device_made) {
                g_listeners[i]->device_made(*device, immediate);
            }
        }
    }
    ID3D11DeviceContext_Release(immediate); // the device keeps it
    return hr;
}

/// Hooks D3D11CreateDevice on the first call, and the DXGI factory functions on the first that asks for the swap
/// chain, then adds the listener and its name to the list.
bool wsmod_d3d11_listen(const char* name, const WSModD3D11Listener* listener) {
    if (g_listener_count == MAX_LISTENERS) {
        wsmod_log("d3d11: too many features to tell about the device; %s is not told", name);
        return false;
    }
    if (!g_create_device_hooked) {
        if (!hook_directx(L"d3d11.dll", "D3D11CreateDevice", (void*)create_device_detour,
                          (void**)&g_real_create_device)) {
            wsmod_log("d3d11: could not hook D3D11CreateDevice, %s does nothing", name);
            return false;
        }
        g_create_device_hooked = true;
    }
    if (wants_swap_chain(listener)) {
        hook_factory_functions(name);
    }
    g_listener_names[g_listener_count] = name;
    g_listeners[g_listener_count++] = listener;
    return true;
}

/// Hooks a deferred context's four draw calls, except those it shares with the immediate context (hooked already,
/// and those detours pass a watched context's draws on too).
///
/// @param deferred  A deferred context of the game's device.
/// @return False if one could not be hooked; true also when the device's own calls were never hooked.
static bool hook_deferred(const ID3D11DeviceContext* deferred) {
    const ID3D11DeviceContext* immediate = atomic_load(&g_context);
    if (!immediate) {
        return true; // the device's calls were never hooked: no listener is told anything
    }
    const Method methods[] = {
            {
                .target = (void*)deferred->lpVtbl->Draw, .name = "deferred ID3D11DeviceContext::Draw",
                .detour = (void*)deferred_draw_detour, .original = (void**)&g_real_deferred_draw
            },
            {
                .target = (void*)deferred->lpVtbl->DrawIndexed, .name = "deferred ID3D11DeviceContext::DrawIndexed",
                .detour = (void*)deferred_draw_indexed_detour, .original = (void**)&g_real_deferred_draw_indexed
            },
            {
                .target = (void*)deferred->lpVtbl->DrawInstanced,
                .name = "deferred ID3D11DeviceContext::DrawInstanced",
                .detour = (void*)deferred_draw_instanced_detour, .original = (void**)&g_real_deferred_draw_instanced
            },
            {
                .target = (void*)deferred->lpVtbl->DrawIndexedInstanced,
                .name = "deferred ID3D11DeviceContext::DrawIndexedInstanced",
                .detour = (void*)deferred_draw_indexed_instanced_detour,
                .original = (void**)&g_real_deferred_draw_indexed_instanced
            },
        };
    const void* shared[] = {
            (void*)immediate->lpVtbl->Draw, (void*)immediate->lpVtbl->DrawIndexed,
            (void*)immediate->lpVtbl->DrawInstanced, (void*)immediate->lpVtbl->DrawIndexedInstanced,
        };
    size_t shared_count = 0;
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        shared_count += methods[i].target == shared[i] ? 1 : 0;
    }
    wsmod_log("d3d11: deferred contexts share %zu of the immediate context's 4 draw methods (%s)", shared_count,
              shared_count == 4 ? "their draws come through its hooks" : "theirs are hooked apart");
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        if (methods[i].target == shared[i]) {
            continue;
        }
        if (!wsmod_hook_install_address(methods[i].target, methods[i].name, methods[i].detour,
                                        methods[i].original)) {
            wsmod_log("d3d11: could not hook %s; draws recorded on other threads are drawn as the game made them",
                      methods[i].name);
            return false;
        }
    }
    return true;
}

/// False as soon as one listener's recording_allowed returns false.
bool wsmod_d3d11_recording_allowed(ID3D11DeviceContext* immediate) {
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->recording_allowed && !g_listeners[i]->recording_allowed(immediate)) {
            return false;
        }
    }
    return true;
}

/// Keeps what each listener's recording_begin returns in g_sessions, at the deferred context's index in g_deferred;
/// nothing for a context that is not watched.
void wsmod_d3d11_recording_begin(ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred) {
    const int index = watched_index(deferred);
    if (index < 0) {
        return;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        g_sessions[index][i] = g_listeners[i]->recording_begin
                                   ? g_listeners[i]->recording_begin(immediate, deferred)
                                   : nullptr;
    }
}

/// Hands each listener's session to its recording_end, then clears it in g_sessions.
void wsmod_d3d11_recording_end(ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred) {
    const int index = watched_index(deferred);
    if (index < 0) {
        return;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->recording_end) {
            g_listeners[i]->recording_end(immediate, g_sessions[index][i]);
        }
        g_sessions[index][i] = nullptr;
    }
}

/// Tells the listeners first, then sets g_playing_back so that the played-back draws and target binds are passed over.
void wsmod_d3d11_playing_back(ID3D11DeviceContext* immediate) {
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_played_back) {
            g_listeners[i]->before_played_back(immediate);
        }
    }
    g_playing_back = true; // after the listeners: what they put on the immediate context now is theirs
}

/// Clears g_playing_back first, then tells the listeners.
void wsmod_d3d11_played_back(ID3D11DeviceContext* immediate) {
    g_playing_back = false; // before the listeners: what they do now is theirs again
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->after_played_back) {
            g_listeners[i]->after_played_back(immediate);
        }
    }
}

/// Under g_deferred_lock: hooks the deferred draw calls on the first call that succeeds (a failed attempt is retried
/// on the next call), then appends the context to g_deferred, its count stored with release ordering for the detours.
bool wsmod_d3d11_watch_deferred(ID3D11DeviceContext* deferred) {
    AcquireSRWLockExclusive(&g_deferred_lock);
    bool watched = g_deferred_hooked || (g_deferred_hooked = hook_deferred(deferred));
    const size_t count = atomic_load(&g_deferred_count);
    if (watched && count == MAX_DEFERRED) {
        wsmod_log("d3d11: too many deferred contexts to watch; the draws on one are drawn as the game made them");
        watched = false;
    }
    if (watched) {
        atomic_store(&g_deferred[count], deferred);
        atomic_store_explicit(&g_deferred_count, count + 1, memory_order_release);
    }
    ReleaseSRWLockExclusive(&g_deferred_lock);
    return watched;
}

/// Calls the original Draw that the hook saved.
void wsmod_d3d11_draw(ID3D11DeviceContext* context, const UINT count, const UINT first) {
    g_real_draw(context, count, first);
}

/// Returns g_draw, which before_draw writes for each of the immediate context's draws.
const WSModD3D11Draw* wsmod_d3d11_current_draw() {
    return &g_draw;
}

/// On a deferred context whose draw calls are its own (hooked apart), its originals; otherwise the immediate
/// context's, which it shares.
void wsmod_d3d11_redraw(ID3D11DeviceContext* context, const WSModD3D11Draw* draw) {
    const bool own = context != atomic_load_explicit(&g_context, memory_order_relaxed);
    switch (draw->kind) {
    case WSMOD_D3D11_DRAW: {
        Draw* call = own && g_real_deferred_draw ? g_real_deferred_draw : g_real_draw;
        call(context, draw->count, draw->first);
        break;
    }
    case WSMOD_D3D11_DRAW_INDEXED: {
        DrawIndexed* call = own && g_real_deferred_draw_indexed ? g_real_deferred_draw_indexed : g_real_draw_indexed;
        call(context, draw->count, draw->first, draw->base);
        break;
    }
    case WSMOD_D3D11_DRAW_INSTANCED: {
        DrawInstanced* call = own && g_real_deferred_draw_instanced
                                  ? g_real_deferred_draw_instanced
                                  : g_real_draw_instanced;
        call(context, draw->count, draw->instances, draw->first, draw->first_instance);
        break;
    }
    case WSMOD_D3D11_DRAW_INDEXED_INSTANCED: {
        DrawIndexedInstanced* call = own && g_real_deferred_draw_indexed_instanced
                                         ? g_real_deferred_draw_indexed_instanced
                                         : g_real_draw_indexed_instanced;
        call(context, draw->count, draw->instances, draw->first, draw->base, draw->first_instance);
        break;
    }
    }
}

/// A deferred context's through its own vtable: its OMSetRenderTargets is not hooked unless it shares the immediate
/// context's, and then the hook tells no listener about another context.
void wsmod_d3d11_set_targets(ID3D11DeviceContext* context, const UINT count, ID3D11RenderTargetView* const* targets,
                             ID3D11DepthStencilView* depth) {
    if (context != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        ID3D11DeviceContext_OMSetRenderTargets(context, count, targets, depth);
        return;
    }
    g_real_set_targets(context, count, targets, depth);
}

/// Calls the original CreatePixelShader, with no class linkage.
HRESULT wsmod_d3d11_create_pixel_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    return g_real_create_pixel_shader(device, bytecode, size, nullptr, shader);
}

/// Calls the original CreateVertexShader, with no class linkage.
HRESULT wsmod_d3d11_create_vertex_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                         ID3D11VertexShader** shader) {
    return g_real_create_vertex_shader(device, bytecode, size, nullptr, shader);
}

/// Calls the original CreateTexture2D.
HRESULT wsmod_d3d11_create_texture_2d(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      const D3D11_SUBRESOURCE_DATA* initial, ID3D11Texture2D** texture) {
    return g_real_create_texture_2d(device, desc, initial, texture);
}

/// Asks the context for IID_ID3D11DeviceContext1 with QueryInterface.
ID3D11DeviceContext1* wsmod_d3d11_context1(ID3D11DeviceContext* context) {
    ID3D11DeviceContext1* context1 = nullptr;
    if (FAILED(ID3D11DeviceContext_QueryInterface(context, &WSMOD_IID_ID3D11_DEVICE_CONTEXT1, (void**)&context1))) {
        return nullptr;
    }
    return context1;
}

/// Sets g_cost_on (logging that it did, once): before_draw then times the listeners and calls cost_log.
void wsmod_d3d11_log_cost() {
    if (!g_cost_on) {
        g_cost_on = true;
        wsmod_log("d3d11: logging the CPU time the features' hooks take, every %d seconds", COST_LOG_MS / 1000);
    }
}
