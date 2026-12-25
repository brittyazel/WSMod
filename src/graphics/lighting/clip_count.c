// clip_count.c - the compute pass that counts clipped light, and its readback (see clip_count.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "clip_count.h"

#include "clip_stats.h"
#include "lighting_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/compute_state.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/readback.h"
#include "../../platform/d3d11/thread_groups.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <string.h>

static constexpr uint64_t COUNT_EVERY_MS = 1000;
static constexpr uint64_t LOG_EVERY_MS = 10000;
static constexpr size_t READBACK_SLOTS = 4;
static constexpr UINT GROUP_SIDE = WSMOD_CLIP_GROUP_PIXELS;

static_assert(sizeof(WSModClipCounts) == 8 * 4, "clip_cs writes eight 32-bit values");

static ID3D11DeviceContext* g_context; // the game's immediate context; nullptr: not counting
static ID3D11DeviceContext1* g_context1;
static ID3D11ComputeShader* g_shader;
static ID3D11Buffer* g_counts;
static ID3D11UnorderedAccessView* g_counts_view;
static WSModD3D11Readback* g_readback;

static WSModInterval g_count_interval;
static WSModInterval g_log_interval;
static WSModClipStats g_stats;

/// Makes the shader, the buffer it counts in and the readback.
bool wsmod_clip_count_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    const D3D11_BUFFER_DESC buffer = {
            .ByteWidth = sizeof(WSModClipCounts), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {
            .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {
                .FirstElement = 0, .NumElements = sizeof(WSModClipCounts) / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW
            },
        };
    bool made = ID3D11Device_GetFeatureLevel(device) >= D3D_FEATURE_LEVEL_11_0 &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(device, lighting_clip_cs, sizeof lighting_clip_cs, nullptr,
            &g_shader)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(device, &buffer, nullptr, &g_counts)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource*)g_counts, &view, &g_counts_view));
    if (made) {
        g_readback = wsmod_d3d11_readback_create_buffers(device, sizeof(WSModClipCounts), READBACK_SLOTS);
        made = g_readback != nullptr;
    }
    if (!made) {
        WSMOD_RELEASE(g_counts_view);
        WSMOD_RELEASE(g_counts);
        WSMOD_RELEASE(g_shader);
        wsmod_log("lighting: could not make the compute shader or buffers that count clipped light; not counting");
        return false;
    }
    g_context1 = wsmod_d3d11_context1(immediate);
    g_context = immediate;
    return true;
}

/// Counts the light into the next readback slot. Skipped while that slot's last counts are still on their way.
///
/// @param light   A view of the light target.
/// @param width   Its width in pixels.
/// @param height  Its height in pixels.
static void count(ID3D11ShaderResourceView* light, const UINT width, const UINT height) {
    static const WSModD3D11ComputeSlots SLOTS = {.textures = 1, .views = 1};
    static const UINT ZEROES[4] = {0, 0, 0, 0};
    const int slot = wsmod_d3d11_readback_begin(g_readback);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
    WSModD3D11ComputeState saved;
    wsmod_d3d11_compute_state_save(g_context, g_context1, &SLOTS, &saved);
    ID3D11DeviceContext_ClearUnorderedAccessViewUint(g_context, g_counts_view, ZEROES);
    ID3D11DeviceContext_CSSetShader(g_context, g_shader, nullptr, 0);
    ID3D11DeviceContext_CSSetShaderResources(g_context, 0, 1, &light);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g_context, 0, 1, &g_counts_view, nullptr);
    ID3D11DeviceContext_Dispatch(g_context, (width + GROUP_SIDE - 1) / GROUP_SIDE,
                                 (height + GROUP_SIDE - 1) / GROUP_SIDE, 1);
    wsmod_d3d11_compute_state_restore(g_context, g_context1, &saved);
    ID3D11DeviceContext_CopyResource(g_context, wsmod_d3d11_readback_resource(g_readback, slot),
                                     (ID3D11Resource*)g_counts);
    wsmod_d3d11_readback_end(g_readback, g_context, slot);
}

/// Adds up every count that has reached the CPU, without waiting.
static void collect() {
    for (size_t i = 0; i < READBACK_SLOTS; i++) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        const int slot = wsmod_d3d11_readback_map(g_readback, g_context, &mapped);
        if (slot == WSMOD_D3D11_READBACK_NONE) {
            return;
        }
        WSModClipCounts counts;
        memcpy(&counts, mapped.pData, sizeof counts);
        wsmod_d3d11_readback_unmap(g_readback, g_context, slot);
        wsmod_clip_stats_add(&g_stats, &counts);
    }
}

/// Collects, then counts and logs when each is due.
void wsmod_clip_count_frame(ID3D11ShaderResourceView* light, const UINT width, const UINT height) {
    if (!g_context) {
        return;
    }
    collect();
    const uint64_t now = GetTickCount64();
    if (wsmod_interval_due(&g_count_interval, now, COUNT_EVERY_MS, nullptr)) {
        count(light, width, height);
    }
    if (wsmod_interval_due(&g_log_interval, now, LOG_EVERY_MS, nullptr)) {
        char line[320];
        if (wsmod_clip_stats_take(&g_stats, line, sizeof line)) {
            wsmod_log("lighting: %s", line);
        }
    }
}
