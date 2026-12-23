// scene_depth.c - watching for the scene's depth buffer (see scene_depth.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "scene_depth.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

/// A depth buffer narrower than this is never the scene's.
static constexpr UINT MIN_DEPTH_WIDTH = 256;

/// The last render's depth buffer is taken only when that render started at most this long ago, in milliseconds.
static constexpr uint64_t MAX_AGE_MS = 200;

static ID3D11DepthStencilView* g_last_view; ///< The last depth view looked at this render (skips repeats)...
static ID3D11RenderTargetView* g_last_target; ///< ...with this first render target.
static ID3D11Texture2D* g_found; ///< The largest depth buffer bound this render, with a reference.
static UINT64 g_found_area;
static ID3D11Texture2D* g_previous; ///< The last render's, with a reference.
static uint64_t g_started_ms; ///< When this render started, or the last one between renders.
static const void* g_in_time; ///< The last one bound before it was wanted: only to compare, no reference.
static bool g_logged_late;

/// Starts looking afresh.
void wsmod_scene_depth_frame_starts(const uint64_t now_ms) {
    if (now_ms - g_started_ms > MAX_AGE_MS) {
        WSMOD_RELEASE_CLEAR(g_previous);
    }
    g_started_ms = now_ms;
    g_last_view = nullptr;
    g_last_target = nullptr;
    g_found_area = 0;
    WSMOD_RELEASE_CLEAR(g_found);
}

/// Compares sizes; a view and target seen last are not looked at again.
void wsmod_scene_depth_bound(ID3D11DepthStencilView* view, ID3D11RenderTargetView* target) {
    if (!view || !target || (view == g_last_view && target == g_last_target)) {
        return;
    }
    g_last_view = view;
    g_last_target = target;
    D3D11_TEXTURE2D_DESC target_desc;
    ID3D11Texture2D* target_texture = wsmod_d3d11_view_texture((ID3D11View*)target, &target_desc);
    if (!target_texture) {
        return;
    }
    WSMOD_RELEASE(target_texture);
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)view, &desc);
    if (!texture) {
        return;
    }
    const UINT64 area = (UINT64)desc.Width * desc.Height;
    const bool same_size = desc.Width == target_desc.Width && desc.Height == target_desc.Height;
    const bool readable = desc.SampleDesc.Count == 1 && (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0;
    if (same_size && readable && desc.Width >= MIN_DEPTH_WIDTH && area > g_found_area) {
        WSMOD_RELEASE_CLEAR(g_found);
        g_found = texture; // with the reference it came with
        g_found_area = area;
        return;
    }
    WSMOD_RELEASE(texture);
}

/// Prefers this render's; logs the first time it has to take the last one's.
ID3D11Texture2D* wsmod_scene_depth_texture() {
    if (g_found) {
        g_in_time = g_found;
        return g_found;
    }
    if (g_previous && !g_logged_late) {
        g_logged_late = true;
        wsmod_log("occlusion_cull: no depth buffer is bound before the depth is wanted (every draw is recorded): the "
                  "last frame's is taken (%s)", g_in_time == nullptr ? "none was bound in time so far"
                  : g_in_time == g_previous ? "the one that was bound in time before"
                                            : "not the one that was bound in time before");
    }
    return g_previous;
}

/// Moves this render's to the last one's; a render that found none leaves none, so nothing old is kept for long.
void wsmod_scene_depth_frame_ends() {
    WSMOD_RELEASE_CLEAR(g_previous);
    g_previous = g_found;
    g_found = nullptr;
}

/// Releases both.
void wsmod_scene_depth_forget() {
    WSMOD_RELEASE_CLEAR(g_found);
    WSMOD_RELEASE_CLEAR(g_previous);
}
