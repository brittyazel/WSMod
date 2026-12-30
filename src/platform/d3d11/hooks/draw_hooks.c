// draw_hooks.c - telling the listeners about the game's draws and render targets (see draw_hooks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "draw_hooks.h"

#include "draw_types.h"
#include "hook_cost.h"
#include "hook_state.h"
#include "recorded_hooks.h"

#include "../predication.h"
#include "../../hook.h"
#include "../../log.h"

/// ID3D11DeviceContext::OMSetRenderTargets: binds `count` render targets and a depth target.
typedef void STDMETHODCALLTYPE SetTargets(ID3D11DeviceContext* context, UINT count,
                                          ID3D11RenderTargetView* const* targets, ID3D11DepthStencilView* depth);
/// ID3D11DeviceContext::OMSetRenderTargetsAndUnorderedAccessViews: the same, plus unordered-access views.
typedef void STDMETHODCALLTYPE SetTargetsAndViews(ID3D11DeviceContext* context, UINT count,
                                                  ID3D11RenderTargetView* const* targets,
                                                  ID3D11DepthStencilView* depth, UINT first_view, UINT view_count,
                                                  ID3D11UnorderedAccessView* const* views, const UINT* counts);

// declared through the types, so the compiler checks that each detour matches the function it replaces
static WSModD3D11DrawCall draw_detour;
static WSModD3D11DrawIndexedCall draw_indexed_detour;
static WSModD3D11DrawInstancedCall draw_instanced_detour;
static WSModD3D11DrawIndexedInstancedCall draw_indexed_instanced_detour;
static SetTargets set_targets_detour;
static SetTargetsAndViews set_targets_and_views_detour;

static WSModD3D11DrawCall* g_real_draw;
static WSModD3D11DrawIndexedCall* g_real_draw_indexed;
static WSModD3D11DrawInstancedCall* g_real_draw_instanced;
static WSModD3D11DrawIndexedInstancedCall* g_real_draw_indexed_instanced;
static SetTargets* g_real_set_targets;
static SetTargetsAndViews* g_real_set_targets_and_views;

static bool g_said_predicate; ///< The first draw under a predicate was logged.
static WSModD3D11Draw g_draw; ///< The immediate context's draw being made now (only its thread writes it).

/// Tells each listener's before_draw about a draw on the immediate context, after noting it in g_draw (and timing the
/// listeners for wsmod_d3d11_log_cost); a draw on another context goes to wsmod_d3d11_before_recorded_draw, and one
/// played back to no one. The game's predicate is off the context meanwhile (see predication.h), and back for its draw.
///
/// @param context  The context the draw is on.
/// @param draw     The draw's call and arguments.
/// @return The pixel shader the first listener that returned one asked for, or nullptr.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* context, const WSModD3D11Draw* draw) {
    if (!wsmod_d3d11_is_immediate(context)) {
        // a deferred context that shares the immediate context's draw calls comes through here too
        return wsmod_d3d11_before_recorded_draw(context, draw);
    }
    if (wsmod_d3d11_hook_state.playing_back) {
        return nullptr; // a recorded draw played back: the listeners had it when it was recorded
    }
    g_draw = *draw;
    ID3D11PixelShader* instead = nullptr;
    if (wsmod_d3d11_hook_cost.on) {
        wsmod_d3d11_hook_cost_draw();
    }
    WSModD3D11Predication held;
    if (wsmod_d3d11_predication_lift(context, &held) && !g_said_predicate) {
        g_said_predicate = true;
        wsmod_log("d3d11: the game draws under a predicate (the GPU may skip the draw); it is taken off while WSMod's "
            "own passes run");
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->before_draw) {
            const unsigned long long start = wsmod_d3d11_hook_cost_begin();
            ID3D11PixelShader* shader = listener->before_draw(context);
            wsmod_d3d11_hook_cost_end(i, start);
            if (!instead) {
                instead = shader;
            }
        }
    }
    wsmod_d3d11_predication_restore(context, &held);
    return instead;
}

/// Tells each listener's after_draw that a draw on the immediate context is done; a draw on another context, or one
/// played back, goes to no one.
///
/// @param context  The context the draw was on.
static void after_draw(ID3D11DeviceContext* context) {
    if (!wsmod_d3d11_is_immediate(context)) {
        return; // a deferred context that shares the immediate context's draw calls
    }
    if (wsmod_d3d11_hook_state.playing_back) {
        return;
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->after_draw) {
            const unsigned long long start = wsmod_d3d11_hook_cost_begin();
            listener->after_draw(context);
            wsmod_d3d11_hook_cost_end(i, start);
        }
    }
}

/// Replacement for the immediate context's Draw (and a deferred context's that shares it): tells the listeners before
/// and after the draw, with the pixel shader one of them returned bound for this draw alone.
///
/// @param context  The context.
/// @param count    Vertices to draw.
/// @param first    The first vertex.
static void STDMETHODCALLTYPE draw_detour(ID3D11DeviceContext* context, const UINT count, const UINT first) {
    const WSModD3D11Draw draw = {.kind = WSMOD_D3D11_DRAW, .count = count, .instances = 1, .first = first};
    ID3D11PixelShader* instead = before_draw(context, &draw);
    if (!instead) {
        g_real_draw(context, count, first);
        after_draw(context);
        return;
    }
    ID3D11PixelShader* game = wsmod_d3d11_swap_in(context, instead);
    g_real_draw(context, count, first);
    after_draw(context);
    wsmod_d3d11_swap_out(context, game);
}

/// Replacement for DrawIndexed, as draw_detour.
///
/// @param context  The context.
/// @param count    Indices to draw.
/// @param first    The first index.
/// @param base     Added to each index.
static void STDMETHODCALLTYPE draw_indexed_detour(ID3D11DeviceContext* context, const UINT count, const UINT first,
                                                  const INT base) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED, .count = count, .instances = 1, .first = first, .base = base,
        };
    ID3D11PixelShader* instead = before_draw(context, &draw);
    if (!instead) {
        g_real_draw_indexed(context, count, first, base);
        after_draw(context);
        return;
    }
    ID3D11PixelShader* game = wsmod_d3d11_swap_in(context, instead);
    g_real_draw_indexed(context, count, first, base);
    after_draw(context);
    wsmod_d3d11_swap_out(context, game);
}

/// Replacement for DrawInstanced, as draw_detour.
///
/// @param context         The context.
/// @param count           Vertices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first vertex.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE draw_instanced_detour(ID3D11DeviceContext* context, const UINT count,
                                                    const UINT instances, const UINT first, const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INSTANCED, .count = count, .instances = instances, .first = first,
            .first_instance = first_instance,
        };
    ID3D11PixelShader* instead = before_draw(context, &draw);
    if (!instead) {
        g_real_draw_instanced(context, count, instances, first, first_instance);
        after_draw(context);
        return;
    }
    ID3D11PixelShader* game = wsmod_d3d11_swap_in(context, instead);
    g_real_draw_instanced(context, count, instances, first, first_instance);
    after_draw(context);
    wsmod_d3d11_swap_out(context, game);
}

/// Replacement for DrawIndexedInstanced, as draw_detour.
///
/// @param context         The context.
/// @param count           Indices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first index.
/// @param base            Added to each index.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE draw_indexed_instanced_detour(ID3D11DeviceContext* context, const UINT count,
                                                            const UINT instances, const UINT first, const INT base,
                                                            const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED_INSTANCED, .count = count, .instances = instances, .first = first,
            .base = base, .first_instance = first_instance,
        };
    ID3D11PixelShader* instead = before_draw(context, &draw);
    if (!instead) {
        g_real_draw_indexed_instanced(context, count, instances, first, base, first_instance);
        after_draw(context);
        return;
    }
    ID3D11PixelShader* game = wsmod_d3d11_swap_in(context, instead);
    g_real_draw_indexed_instanced(context, count, instances, first, base, first_instance);
    after_draw(context);
    wsmod_d3d11_swap_out(context, game);
}

/// Tells each listener the game is setting render targets on the immediate context; not for another context, nor
/// while command lists are played back.
///
/// @param context  The context.
/// @param count    How many render targets (or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL).
/// @param targets  The render targets.
/// @param depth    The depth target, or nullptr.
static void before_set_targets(ID3D11DeviceContext* context, const UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    if (!wsmod_d3d11_is_immediate(context) || wsmod_d3d11_hook_state.playing_back) {
        return; // a deferred context's, or a recorded bind played back
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->before_set_targets) {
            const unsigned long long start = wsmod_d3d11_hook_cost_begin();
            listener->before_set_targets(context, count, targets, depth);
            wsmod_d3d11_hook_cost_end(i, start);
        }
    }
}

/// Replacement for OMSetRenderTargets: tells the listeners, then binds the targets.
///
/// @param context  The context.
/// @param count    How many render targets (or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL).
/// @param targets  The render targets.
/// @param depth    The depth target, or nullptr.
static void STDMETHODCALLTYPE set_targets_detour(ID3D11DeviceContext* context, const UINT count,
                                                 ID3D11RenderTargetView* const* targets,
                                                 ID3D11DepthStencilView* depth) {
    before_set_targets(context, count, targets, depth);
    g_real_set_targets(context, count, targets, depth);
}

/// Replacement for OMSetRenderTargetsAndUnorderedAccessViews: tells the listeners about the targets, then binds them
/// and the views.
///
/// @param context     The context.
/// @param count       How many render targets (or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL).
/// @param targets     The render targets.
/// @param depth       The depth target, or nullptr.
/// @param first_view  The first unordered-access slot.
/// @param view_count  How many unordered-access views.
/// @param views       The unordered-access views.
/// @param counts      Their initial counts, passed through.
static void STDMETHODCALLTYPE set_targets_and_views_detour(ID3D11DeviceContext* context, const UINT count,
                                                           ID3D11RenderTargetView* const* targets,
                                                           ID3D11DepthStencilView* depth, const UINT first_view,
                                                           const UINT view_count,
                                                           ID3D11UnorderedAccessView* const* views,
                                                           const UINT* counts) {
    before_set_targets(context, count, targets, depth);
    g_real_set_targets_and_views(context, count, targets, depth, first_view, view_count, views, counts);
}

/// One after the other.
bool wsmod_d3d11_draw_hooks_install(const ID3D11DeviceContext* context) {
    const WSModD3D11Method methods[] = {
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

/// Calls the original Draw that the hook saved.
void wsmod_d3d11_draw(ID3D11DeviceContext* context, const UINT count, const UINT first) {
    g_real_draw(context, count, first);
}

/// The trampoline.
void wsmod_d3d11_draw_indexed_instanced(ID3D11DeviceContext* context, const UINT count, const UINT instances) {
    g_real_draw_indexed_instanced(context, count, instances, 0, 0, 0);
}

/// Returns g_draw, which before_draw writes for each of the immediate context's draws.
const WSModD3D11Draw* wsmod_d3d11_current_draw() {
    return &g_draw;
}

/// A deferred context's through its own vtable: its OMSetRenderTargets is not hooked unless it shares the immediate
/// context's, and then the hook tells no listener about another context.
void wsmod_d3d11_set_targets(ID3D11DeviceContext* context, const UINT count, ID3D11RenderTargetView* const* targets,
                             ID3D11DepthStencilView* depth) {
    if (!wsmod_d3d11_is_immediate(context)) {
        ID3D11DeviceContext_OMSetRenderTargets(context, count, targets, depth);
        return;
    }
    g_real_set_targets(context, count, targets, depth);
}
