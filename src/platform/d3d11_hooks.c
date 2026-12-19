// d3d11_hooks - one set of hooks on the game's Direct3D 11 device, shared by the features that need them
// (see d3d11_hooks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "d3d11_hooks.h"

#include "com.h"
#include "game_image.h"
#include "hook.h"
#include "log.h"

#include <stdatomic.h>
#include <stdio.h>
#include <x86intrin.h>
#include <string.h>

#define MAX_LISTENERS 4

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

static const WSModD3D11Listener* g_listeners[MAX_LISTENERS];
static const char* g_listener_names[MAX_LISTENERS];

static size_t g_listener_count;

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
static _Atomic(ID3D11DeviceContext*) g_context; // the game's immediate context; draws on any other are not passed on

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

// ---------------------------------------------------------------------------------------------------------------
// the draws

static WSModD3D11Draw g_draw; // the immediate context's draw being made now (only its thread writes it)
// Recorded command lists are being played back on the immediate context (thread that renders). Windows' D3D11 runtime,
// when the driver does not record command lists itself (AMD's), plays one back by calling the immediate context's own
// methods, through these hooks: its draws were given to the listeners when they were recorded, so not again.
static bool g_playing_back;

// the deferred contexts whose draws are the game's, recorded on other threads (wsmod_d3d11_watch_deferred): one per
// parallel_draws recorder, up to 32
#define MAX_DEFERRED 64
static _Atomic(ID3D11DeviceContext*) g_deferred[MAX_DEFERRED];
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

/// Which watched deferred context `c` is: its index in g_deferred, or -1.
static int watched_index(const ID3D11DeviceContext* c) {
    const size_t count = atomic_load_explicit(&g_deferred_count, memory_order_acquire);
    for (size_t i = 0; i < count; i++) {
        if (atomic_load_explicit(&g_deferred[i], memory_order_relaxed) == c) {
            return (int)i;
        }
    }
    return -1;
}

/// Tells each listener about a draw recorded on a watched deferred context (its index `index`, or -1 for one that is
/// not watched: then nothing). Returns the shader to draw with instead, or nullptr. Runs on the recording thread.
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

/// Tells each listener a draw recorded on a watched deferred context (index `index`, or -1: nothing) is done.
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

/// Tells each listener about the draw. Returns the shader to draw with instead, or nullptr.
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
    return instead;
}

/// Tells each listener the draw is done.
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

/// Binds `shader` for one draw of the game's; returns the game's, with a reference, for swap_out.
static ID3D11PixelShader* swap_in(ID3D11DeviceContext* c, ID3D11PixelShader* shader) {
    ID3D11PixelShader* game = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &game, nullptr, nullptr);
    ID3D11DeviceContext_PSSetShader(c, shader, nullptr, 0);
    return game;
}

static void swap_out(ID3D11DeviceContext* c, ID3D11PixelShader* game) {
    ID3D11DeviceContext_PSSetShader(c, game, nullptr, 0);
    if (game) {
        ID3D11PixelShader_Release(game);
    }
}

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

static void STDMETHODCALLTYPE set_targets_detour(ID3D11DeviceContext* c, const UINT count,
                                                 ID3D11RenderTargetView* const* targets,
                                                 ID3D11DepthStencilView* depth) {
    before_set_targets(c, count, targets, depth);
    g_real_set_targets(c, count, targets, depth);
}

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
    if (data == initial && memcmp(&changed, desc, sizeof changed) == 0) {
        return g_real_create_texture_2d(device, desc, initial, texture);
    }
    const HRESULT hr = g_real_create_texture_2d(device, &changed, data, texture);
    if (SUCCEEDED(hr) || !texture) {
        return hr;
    }
    wsmod_log("d3d11: a texture could not be made as changed (%ux%u, format %u: 0x%08lx); made as the game asked",
              changed.Width, changed.Height, (unsigned)changed.Format, (unsigned long)hr);
    return g_real_create_texture_2d(device, desc, initial, texture);
}

typedef struct {
    void* target;
    const char* name;
    void* detour;
    void** original;
} Method;

/// Hooks the device's and the context's methods. False if any could not be: then none of the listeners is told.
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
    g_device_hooked = true;
    ID3D11DeviceContext* immediate = nullptr;
    ID3D11Device_GetImmediateContext(*device, &immediate);
    if (!immediate) {
        return hr;
    }
    if (hook_device(*device, immediate)) {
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

bool wsmod_d3d11_listen(const char* name, const WSModD3D11Listener* listener) {
    if (g_listener_count == MAX_LISTENERS) {
        wsmod_log("d3d11: too many features to tell about the device; %s is not told", name);
        return false;
    }
    if (!g_create_device_hooked) {
        if (!wsmod_hook_install_api(L"d3d11.dll", "D3D11CreateDevice", (void*)create_device_detour,
                                    (void**)&g_real_create_device)) {
            wsmod_log("d3d11: could not hook D3D11CreateDevice, %s does nothing (frame_probe hooks the same "
                      "functions: it cannot be on together with %s)", name, name);
            return false;
        }
        g_create_device_hooked = true;
    }
    g_listener_names[g_listener_count] = name;
    g_listeners[g_listener_count++] = listener;
    return true;
}

/// Hooks a deferred context's four draw calls, except those it shares with the immediate context (hooked already,
/// and those detours pass a watched context's draws on too).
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

bool wsmod_d3d11_recording_allowed(ID3D11DeviceContext* immediate) {
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->recording_allowed && !g_listeners[i]->recording_allowed(immediate)) {
            return false;
        }
    }
    return true;
}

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

void wsmod_d3d11_playing_back(ID3D11DeviceContext* immediate) {
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_played_back) {
            g_listeners[i]->before_played_back(immediate);
        }
    }
    g_playing_back = true; // after the listeners: what they put on the immediate context now is theirs
}

void wsmod_d3d11_played_back(ID3D11DeviceContext* immediate) {
    g_playing_back = false; // before the listeners: what they do now is theirs again
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->after_played_back) {
            g_listeners[i]->after_played_back(immediate);
        }
    }
}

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

void wsmod_d3d11_draw(ID3D11DeviceContext* context, const UINT count, const UINT first) {
    g_real_draw(context, count, first);
}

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

HRESULT wsmod_d3d11_create_pixel_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    return g_real_create_pixel_shader(device, bytecode, size, nullptr, shader);
}

ID3D11DeviceContext1* wsmod_d3d11_context1(ID3D11DeviceContext* context) {
    ID3D11DeviceContext1* context1 = nullptr;
    if (FAILED(ID3D11DeviceContext_QueryInterface(context, &WSMOD_IID_ID3D11_DEVICE_CONTEXT1, (void**)&context1))) {
        return nullptr;
    }
    return context1;
}

void wsmod_d3d11_log_cost() {
    if (!g_cost_on) {
        g_cost_on = true;
        wsmod_log("d3d11: logging the CPU time the features' hooks take, every %d seconds", COST_LOG_MS / 1000);
    }
}
