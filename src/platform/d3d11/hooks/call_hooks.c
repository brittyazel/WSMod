// call_hooks.c - telling the listeners about the game's dispatches, clears, and copies (see call_hooks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "call_hooks.h"

#include "hook_state.h"

#include "../../game/image.h"
#include "../../hook.h"
#include "../../log.h"

/// ID3D11DeviceContext::Dispatch: runs the bound compute shader over x by y by z thread groups.
typedef void STDMETHODCALLTYPE Dispatch(ID3D11DeviceContext* context, UINT x, UINT y, UINT z);
/// ID3D11DeviceContext::ClearRenderTargetView: fills a render target with one color.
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

// declared through the types, so the compiler checks that each detour matches the function it replaces
static Dispatch dispatch_detour;
static ClearRenderTargetView clear_target_detour;
static ClearDepthStencilView clear_depth_detour;
static CopyResource copy_resource_detour;
static CopySubresourceRegion copy_region_detour;
static ResolveSubresource resolve_detour;

static Dispatch* g_real_dispatch;
static ClearRenderTargetView* g_real_clear_target;
static ClearDepthStencilView* g_real_clear_depth;
static CopyResource* g_real_copy_resource;
static CopySubresourceRegion* g_real_copy_region;
static ResolveSubresource* g_real_resolve;

/// Whether a listener has one of the callbacks for the context's other calls.
///
/// @return True if one has before_dispatch, before_clear_target, before_clear_depth, before_copy or
///         leave_out_clear_depth.
static bool wants_calls() {
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->before_dispatch || listener->before_clear_target || listener->before_clear_depth ||
            listener->before_copy || listener->leave_out_clear_depth) {
            return true;
        }
    }
    return false;
}

/// Whether one of the context's other calls is passed to the listeners: the game's own (WSMod's features copy and
/// dispatch on the same context), on the immediate context, and not while command lists are played back (Windows'
/// runtime plays them back through these methods on AMD's driver).
///
/// @param context  The context the call is on.
/// @param caller   The call's return address.
/// @return True if the listeners are told.
static bool game_call(const ID3D11DeviceContext* context, const void* caller) {
    return wsmod_d3d11_is_immediate(context) && !wsmod_d3d11_hook_state.playing_back &&
        wsmod_game_image_contains(caller);
}

/// Replacement for the immediate context's Dispatch: tells the listeners' before_dispatch about the game's, then
/// dispatches.
///
/// @param context  The context.
/// @param x        Thread groups in x.
/// @param y        Thread groups in y.
/// @param z        Thread groups in z.
static void STDMETHODCALLTYPE dispatch_detour(ID3D11DeviceContext* context, const UINT x, const UINT y, const UINT z) {
    if (game_call(context, __builtin_return_address(0))) {
        for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
            const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
            if (listener->before_dispatch) {
                listener->before_dispatch(context, x, y, z);
            }
        }
    }
    g_real_dispatch(context, x, y, z);
}

/// Replacement for ClearRenderTargetView: tells the listeners' before_clear_target about the game's, then clears.
///
/// @param context  The context.
/// @param target   The render target.
/// @param color    The color.
static void STDMETHODCALLTYPE clear_target_detour(ID3D11DeviceContext* context, ID3D11RenderTargetView* target,
                                                  const FLOAT color[4]) {
    if (game_call(context, __builtin_return_address(0))) {
        for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
            const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
            if (listener->before_clear_target) {
                listener->before_clear_target(context, target, color);
            }
        }
    }
    g_real_clear_target(context, target, color);
}

/// Replacement for ClearDepthStencilView: unless a listener leaves it out, tells the listeners' before_clear_depth
/// about the game's, then clears.
///
/// @param context  The context.
/// @param target   The depth-stencil target.
/// @param flags    D3D11_CLEAR_DEPTH and/or D3D11_CLEAR_STENCIL.
/// @param depth    The depth value.
/// @param stencil  The stencil value.
static void STDMETHODCALLTYPE clear_depth_detour(ID3D11DeviceContext* context, ID3D11DepthStencilView* target,
                                                 const UINT flags, const FLOAT depth, const UINT8 stencil) {
    if (wsmod_d3d11_is_immediate(context) && !wsmod_d3d11_hook_state.playing_back) {
        for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
            const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
            if (listener->leave_out_clear_depth && listener->leave_out_clear_depth(context, target)) {
                return;
            }
        }
    }
    if (game_call(context, __builtin_return_address(0))) {
        for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
            const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
            if (listener->before_clear_depth) {
                listener->before_clear_depth(context, target, flags, depth, stencil);
            }
        }
    }
    g_real_clear_depth(context, target, flags, depth, stencil);
}

/// Tells the listeners' before_copy about one of the game's copies.
///
/// @param context  The context.
/// @param kind     Which copy call it is.
/// @param to       The destination.
/// @param from     The source.
static void tell_copy(ID3D11DeviceContext* context, const WSModD3D11CopyKind kind, ID3D11Resource* to,
                      ID3D11Resource* from) {
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->before_copy) {
            listener->before_copy(context, kind, to, from);
        }
    }
}

/// Replacement for CopyResource: tells the listeners' before_copy about the game's, then copies.
///
/// @param context  The context.
/// @param to       The destination.
/// @param from     The source.
static void STDMETHODCALLTYPE copy_resource_detour(ID3D11DeviceContext* context, ID3D11Resource* to,
                                                   ID3D11Resource* from) {
    if (game_call(context, __builtin_return_address(0))) {
        tell_copy(context, WSMOD_D3D11_COPY_RESOURCE, to, from);
    }
    g_real_copy_resource(context, to, from);
}

/// Replacement for CopySubresourceRegion: tells the listeners' before_copy about the game's, then copies.
///
/// @param context   The context.
/// @param to        The destination resource.
/// @param to_sub    The destination subresource.
/// @param x         Destination x.
/// @param y         Destination y.
/// @param z         Destination z.
/// @param from      The source resource.
/// @param from_sub  The source subresource.
/// @param box       The source region, or nullptr for all of it.
static void STDMETHODCALLTYPE copy_region_detour(ID3D11DeviceContext* context, ID3D11Resource* to, const UINT to_sub,
                                                 const UINT x, const UINT y, const UINT z, ID3D11Resource* from,
                                                 const UINT from_sub, const D3D11_BOX* box) {
    if (game_call(context, __builtin_return_address(0))) {
        tell_copy(context, WSMOD_D3D11_COPY_REGION, to, from);
    }
    g_real_copy_region(context, to, to_sub, x, y, z, from, from_sub, box);
}

/// Replacement for ResolveSubresource: tells the listeners' before_copy about the game's, then resolves.
///
/// @param context   The context.
/// @param to        The single-sampled destination.
/// @param to_sub    The destination subresource.
/// @param from      The multisampled source.
/// @param from_sub  The source subresource.
/// @param format    The format to resolve as.
static void STDMETHODCALLTYPE resolve_detour(ID3D11DeviceContext* context, ID3D11Resource* to, const UINT to_sub,
                                             ID3D11Resource* from, const UINT from_sub, const DXGI_FORMAT format) {
    if (game_call(context, __builtin_return_address(0))) {
        tell_copy(context, WSMOD_D3D11_RESOLVE, to, from);
    }
    g_real_resolve(context, to, to_sub, from, from_sub, format);
}

/// Looks what the listeners have first.
void wsmod_d3d11_call_hooks_install(const ID3D11DeviceContext* context) {
    if (!wants_calls()) {
        return;
    }
    const WSModD3D11Method methods[] = {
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
