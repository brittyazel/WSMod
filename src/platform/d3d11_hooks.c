// d3d11_hooks - one set of hooks on the game's Direct3D 11 device, shared by the features that need them
// (see d3d11_hooks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "d3d11_hooks.h"

#include "game_image.h"
#include "hook.h"
#include "log.h"

#include <stdatomic.h>
#include <string.h>

#define MAX_LISTENERS 4

typedef HRESULT (WINAPI *CreateDeviceFn)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*,
                                         UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
typedef HRESULT (STDMETHODCALLTYPE *CreatePixelShaderFn)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*,
                                                         ID3D11PixelShader**);
typedef HRESULT (STDMETHODCALLTYPE *CreateTexture2DFn)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*,
                                                       const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
typedef void (STDMETHODCALLTYPE *DrawFn)(ID3D11DeviceContext*, UINT, UINT);
typedef void (STDMETHODCALLTYPE *DrawIndexedFn)(ID3D11DeviceContext*, UINT, UINT, INT);
typedef void (STDMETHODCALLTYPE *DrawInstancedFn)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
typedef void (STDMETHODCALLTYPE *DrawIndexedInstancedFn)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
typedef void (STDMETHODCALLTYPE *SetTargetsFn)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*,
                                               ID3D11DepthStencilView*);
typedef void (STDMETHODCALLTYPE *SetTargetsAndViewsFn)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*,
                                                       ID3D11DepthStencilView*, UINT, UINT,
                                                       ID3D11UnorderedAccessView* const*, const UINT*);

static const WSModD3D11Listener* g_listeners[MAX_LISTENERS];
static size_t g_listener_count;
static bool g_create_device_hooked;
static bool g_device_hooked;
static _Atomic(ID3D11DeviceContext*) g_context; // the game's immediate context; draws on any other are not passed on

static CreateDeviceFn g_real_create_device;
static CreatePixelShaderFn g_real_create_pixel_shader;
static CreateTexture2DFn g_real_create_texture_2d;
static DrawFn g_real_draw;
static DrawIndexedFn g_real_draw_indexed;
static DrawInstancedFn g_real_draw_instanced;
static DrawIndexedInstancedFn g_real_draw_indexed_instanced;
static SetTargetsFn g_real_set_targets;
static SetTargetsAndViewsFn g_real_set_targets_and_views;

// ---------------------------------------------------------------------------------------------------------------
// the draws

/// Tells each listener about the draw. Returns the shader to draw with instead, or NULL.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return nullptr;
    }
    ID3D11PixelShader* instead = nullptr;
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_draw) {
            ID3D11PixelShader* shader = g_listeners[i]->before_draw(c);
            if (!instead) {
                instead = shader;
            }
        }
    }
    return instead;
}

/// Tells each listener the draw is done.
static void after_draw(ID3D11DeviceContext* c) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->after_draw) {
            g_listeners[i]->after_draw(c);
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
    ID3D11PixelShader* instead = before_draw(c);
    if (!instead) {
        g_real_draw(c, count, first);
        after_draw(c);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw(c, count, first);
    after_draw(c);
    swap_out(c, game);
}

static void STDMETHODCALLTYPE draw_indexed_detour(ID3D11DeviceContext* c, const UINT count, const UINT first,
                                                  const INT base) {
    ID3D11PixelShader* instead = before_draw(c);
    if (!instead) {
        g_real_draw_indexed(c, count, first, base);
        after_draw(c);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw_indexed(c, count, first, base);
    after_draw(c);
    swap_out(c, game);
}

static void STDMETHODCALLTYPE draw_instanced_detour(ID3D11DeviceContext* c, const UINT count, const UINT instances,
                                                    const UINT first, const UINT first_instance) {
    ID3D11PixelShader* instead = before_draw(c);
    if (!instead) {
        g_real_draw_instanced(c, count, instances, first, first_instance);
        after_draw(c);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw_instanced(c, count, instances, first, first_instance);
    after_draw(c);
    swap_out(c, game);
}

static void STDMETHODCALLTYPE draw_indexed_instanced_detour(ID3D11DeviceContext* c, const UINT count,
                                                            const UINT instances, const UINT first, const INT base,
                                                            const UINT first_instance) {
    ID3D11PixelShader* instead = before_draw(c);
    if (!instead) {
        g_real_draw_indexed_instanced(c, count, instances, first, base, first_instance);
        after_draw(c);
        return;
    }
    ID3D11PixelShader* game = swap_in(c, instead);
    g_real_draw_indexed_instanced(c, count, instances, first, base, first_instance);
    after_draw(c);
    swap_out(c, game);
}

static void before_set_targets(ID3D11DeviceContext* c, const UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return;
    }
    for (size_t i = 0; i < g_listener_count; i++) {
        if (g_listeners[i]->before_set_targets) {
            g_listeners[i]->before_set_targets(c, count, targets, depth);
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
        // the game loads it later itself; loading it now (the same DLL, DXVK's under Wine) lets the hook find it
        if (!LoadLibraryW(L"d3d11.dll")) {
            wsmod_log("d3d11: could not load d3d11.dll (error %lu), %s does nothing", GetLastError(), name);
            return false;
        }
        if (!wsmod_hook_install_api(L"d3d11.dll", "D3D11CreateDevice", (void*)create_device_detour,
                                    (void**)&g_real_create_device)) {
            wsmod_log("d3d11: could not hook D3D11CreateDevice, %s does nothing (frame_probe hooks the same "
                      "functions: it cannot be on together with %s)", name, name);
            return false;
        }
        g_create_device_hooked = true;
    }
    g_listeners[g_listener_count++] = listener;
    return true;
}

void wsmod_d3d11_draw(ID3D11DeviceContext* context, const UINT count, const UINT first) {
    g_real_draw(context, count, first);
}

HRESULT wsmod_d3d11_create_pixel_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    return g_real_create_pixel_shader(device, bytecode, size, nullptr, shader);
}
