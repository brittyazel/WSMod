// depth_readback.c - copying, shrinking and reading back the scene's depth buffer (see depth_readback.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "depth_readback.h"

#include "occlusion_cull_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/compute_state.h"
#include "../../platform/d3d11/readback.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/log.h"

#include <stdio.h>
#include <string.h>

/// Staging textures in flight: a grid is read back up to this many captures later.
#define READBACK_SLOTS 3
/// A cell is at least this many pixels across, so the shader has some work in each.
static constexpr uint32_t MIN_CELL = 4;
/// reduce_cs's thread group, in cells across and down.
static constexpr uint32_t GROUP_SIDE = 8;

/// reduce_cs's constant buffer.
typedef struct {
    uint32_t depth_size[2];
    uint32_t cells_size[2];
    uint32_t cell;
    uint32_t unused[3];
} GridConstants;

static_assert(sizeof(GridConstants) % 16 == 0, "a constant buffer is whole rows of 16 bytes");

static ID3D11Device* g_device;
static ID3D11DeviceContext* g_context;
static ID3D11DeviceContext1* g_context1; ///< For the constant buffers' offsets, when saving the compute stage.
static ID3D11ComputeShader* g_shader;
static ID3D11Buffer* g_constants;
static bool g_failed; ///< Making something failed: logged, nothing more is captured.

// with timing (debug_log_counts): the GPU's time for the copy and for the shrinking, two stretches a capture
/// Timer slots: two a capture, for as many captures as the GPU can be behind and some.
static constexpr size_t TIMER_SLOTS = 16;
static WSModGpuTimer* g_timer;
static bool g_timed_copy[TIMER_SLOTS]; ///< What each slot timed: the copy (true) or the shrinking.
static double g_copy_ms; ///< Summed since the last describe.
static double g_shrink_ms;
static uint32_t g_copies_timed;
static uint32_t g_shrinks_timed;

// made for the depth buffer's size and format; remade when either changes
static D3D11_TEXTURE2D_DESC g_depth_desc; ///< The depth buffer they were made for (Width 0: none yet).
static ID3D11Texture2D* g_copy; ///< Our copy of it, which the shader reads.
static ID3D11ShaderResourceView* g_copy_view;
static ID3D11Texture2D* g_grid; ///< What the shader writes.
static ID3D11UnorderedAccessView* g_grid_view;
static WSModD3D11Readback* g_readback; ///< The grids on their way to the CPU, READBACK_SLOTS of them at most.
static WSModDepthReadbackTag g_tags[READBACK_SLOTS]; ///< What each readback slot's grid was captured with.
static uint32_t g_cell; ///< A cell's side, in pixels.
static uint32_t g_cells_width;
static uint32_t g_cells_height;

// the newest grid taken
static float g_latest[WSMOD_OCCLUSION_MAX_WIDTH * WSMOD_OCCLUSION_MAX_HEIGHT * 2];
static uint32_t g_latest_width;
static uint32_t g_latest_height;
static float g_latest_picture_width; ///< The depth buffer's size, in cells (not always a whole number).
static float g_latest_picture_height;
static WSModDepthReadbackTag g_latest_tag;
static bool g_have_latest;

/// Makes the GPU timer (with timing), the shader and its constant buffer.
bool wsmod_depth_readback_init(ID3D11Device* device, ID3D11DeviceContext* immediate, const bool timing) {
    g_device = device;
    if (timing) {
        g_timer = wsmod_gpu_timer_create(device, TIMER_SLOTS, "occlusion_cull");
    }
    g_context = immediate;
    g_context1 = wsmod_d3d11_context1(immediate);
    if (ID3D11Device_GetFeatureLevel(device) < D3D_FEATURE_LEVEL_11_0) {
        wsmod_log("occlusion_cull: the device is below feature level 11_0 (no compute shaders); nothing culled");
        g_failed = true;
        return false;
    }
    const D3D11_BUFFER_DESC constants = {
            .ByteWidth = sizeof(GridConstants), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    if (FAILED(ID3D11Device_CreateComputeShader(device, occlusion_cull_reduce_cs, sizeof occlusion_cull_reduce_cs,
            nullptr, &g_shader)) ||
        FAILED(ID3D11Device_CreateBuffer(device, &constants, nullptr, &g_constants))) {
        wsmod_log("occlusion_cull: could not make the depth shader; nothing culled");
        WSMOD_RELEASE_CLEAR(g_shader);
        g_failed = true;
        return false;
    }
    return true;
}

/// Gives back everything made for the depth buffer's size and format (the slots' grids in flight are dropped).
static void release_sized() {
    WSMOD_RELEASE_CLEAR(g_copy_view);
    WSMOD_RELEASE_CLEAR(g_copy);
    WSMOD_RELEASE_CLEAR(g_grid_view);
    WSMOD_RELEASE_CLEAR(g_grid);
    wsmod_d3d11_readback_destroy(g_readback);
    g_readback = nullptr;
    memset(&g_depth_desc, 0, sizeof g_depth_desc);
}

/// The format a shader reads a typeless depth format's depth through.
///
/// @param format  The depth buffer's format.
/// @return The view's format, or DXGI_FORMAT_UNKNOWN if a shader cannot read it (not a typeless depth format).
static DXGI_FORMAT depth_view_format(const DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R24G8_TYPELESS:
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R32_TYPELESS:
        return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
        return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_R16_TYPELESS:
        return DXGI_FORMAT_R16_UNORM;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

/// Makes the copy, the grid and the staging textures for a depth buffer described by `desc`, unless they were made
/// for one of its size and format already.
///
/// @param desc  The depth buffer's description.
/// @return What happened: CAPTURED if they are ready.
static WSModDepthReadbackOutcome make_sized(const D3D11_TEXTURE2D_DESC* desc) {
    if (g_copy && desc->Width == g_depth_desc.Width && desc->Height == g_depth_desc.Height &&
        desc->Format == g_depth_desc.Format && desc->MipLevels == g_depth_desc.MipLevels) {
        return WSMOD_DEPTH_READBACK_CAPTURED;
    }
    release_sized();
    const DXGI_FORMAT view_format = depth_view_format(desc->Format);
    if (view_format == DXGI_FORMAT_UNKNOWN || desc->SampleDesc.Count != 1 || desc->ArraySize != 1 ||
        desc->Width == 0 || desc->Height == 0) {
        return WSMOD_DEPTH_READBACK_UNSUPPORTED;
    }
    uint32_t cell = MIN_CELL;
    const uint32_t across = (desc->Width + WSMOD_OCCLUSION_MAX_WIDTH - 1) / WSMOD_OCCLUSION_MAX_WIDTH;
    const uint32_t down = (desc->Height + WSMOD_OCCLUSION_MAX_HEIGHT - 1) / WSMOD_OCCLUSION_MAX_HEIGHT;
    if (across > cell) {
        cell = across;
    }
    if (down > cell) {
        cell = down;
    }
    g_cell = cell;
    g_cells_width = (desc->Width + cell - 1) / cell;
    g_cells_height = (desc->Height + cell - 1) / cell;
    // the copy: the same texture, for a shader to read (CopyResource needs the same size, format and mip levels)
    const D3D11_TEXTURE2D_DESC copy = wsmod_d3d11_texture_like(desc, D3D11_BIND_SHADER_RESOURCE);
    const D3D11_SHADER_RESOURCE_VIEW_DESC copy_view = {
            .Format = view_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
        };
    const D3D11_TEXTURE2D_DESC grid = {
            .Width = g_cells_width, .Height = g_cells_height, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_R32G32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        };
    bool made = SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &copy, nullptr, &g_copy)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_copy, &copy_view,
            &g_copy_view)) &&
        SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &grid, nullptr, &g_grid)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_grid, nullptr, &g_grid_view));
    if (made) {
        g_readback = wsmod_d3d11_readback_create_textures(g_device, &grid, READBACK_SLOTS);
        made = g_readback != nullptr;
    }
    if (!made) {
        wsmod_log("occlusion_cull: could not make the textures for a %ux%u depth buffer (format %d); nothing culled",
                  desc->Width, desc->Height, (int)desc->Format);
        release_sized();
        g_failed = true;
        return WSMOD_DEPTH_READBACK_FAILED;
    }
    g_depth_desc = *desc;
    const GridConstants constants = {
            .depth_size = {desc->Width, desc->Height}, .cells_size = {g_cells_width, g_cells_height}, .cell = cell,
        };
    ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_constants, 0, nullptr, &constants, 0, 0);
    return WSMOD_DEPTH_READBACK_CAPTURED;
}

/// Copies, shrinks, and copies the grid into the next slot with a fence after it.
WSModDepthReadbackOutcome wsmod_depth_readback_capture(ID3D11Texture2D* depth, const WSModDepthReadbackTag* tag) {
    if (g_failed || !g_shader) {
        return WSMOD_DEPTH_READBACK_FAILED;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(depth, &desc);
    const WSModDepthReadbackOutcome made = make_sized(&desc);
    if (made != WSMOD_DEPTH_READBACK_CAPTURED) {
        return made;
    }
    const int slot = wsmod_d3d11_readback_begin(g_readback);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return WSMOD_DEPTH_READBACK_BUSY;
    }
    const int copy_timing = wsmod_gpu_timer_begin(g_timer, g_context);
    ID3D11DeviceContext_CopyResource(g_context, (ID3D11Resource*)g_copy, (ID3D11Resource*)depth);
    wsmod_gpu_timer_end(g_timer, g_context, copy_timing);
    if (copy_timing != WSMOD_GPU_TIMER_NONE) {
        g_timed_copy[copy_timing] = true;
    }
    const int shrink_timing = wsmod_gpu_timer_begin(g_timer, g_context);
    if (shrink_timing != WSMOD_GPU_TIMER_NONE) {
        g_timed_copy[shrink_timing] = false;
    }
    // the compute stage's shader, b0, t0 and u0, put back after the pass (ours unbound first)
    constexpr WSModD3D11ComputeSlots SLOTS = {.constants = 1, .textures = 1, .views = 1};
    WSModD3D11ComputeState saved;
    wsmod_d3d11_compute_state_save(g_context, g_context1, &SLOTS, &saved);
    ID3D11DeviceContext_CSSetShader(g_context, g_shader, nullptr, 0);
    ID3D11DeviceContext_CSSetConstantBuffers(g_context, 0, 1, &g_constants);
    ID3D11DeviceContext_CSSetShaderResources(g_context, 0, 1, &g_copy_view);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g_context, 0, 1, &g_grid_view, nullptr);
    ID3D11DeviceContext_Dispatch(g_context, (g_cells_width + GROUP_SIDE - 1) / GROUP_SIDE,
                                 (g_cells_height + GROUP_SIDE - 1) / GROUP_SIDE, 1);
    wsmod_d3d11_compute_state_restore(g_context, g_context1, &saved);
    wsmod_gpu_timer_end(g_timer, g_context, shrink_timing);
    ID3D11DeviceContext_CopyResource(g_context, wsmod_d3d11_readback_resource(g_readback, slot),
                                     (ID3D11Resource*)g_grid);
    wsmod_d3d11_readback_end(g_readback, g_context, slot);
    g_tags[slot] = *tag;
    return WSMOD_DEPTH_READBACK_CAPTURED;
}

/// Copies a mapped staging texture's grid into g_latest, row by row (the rows of a mapped texture are padded).
///
/// @param mapped  The mapping.
static void take_grid(const D3D11_MAPPED_SUBRESOURCE* mapped) {
    const size_t row_bytes = (size_t)g_cells_width * 2 * sizeof(float);
    const uint8_t* source = mapped->pData;
    for (uint32_t row = 0; row < g_cells_height; row++) {
        memcpy(&g_latest[(size_t)row * g_cells_width * 2], source + (size_t)row * mapped->RowPitch, row_bytes);
    }
    g_latest_width = g_cells_width;
    g_latest_height = g_cells_height;
    g_latest_picture_width = (float)g_depth_desc.Width / (float)g_cell;
    g_latest_picture_height = (float)g_depth_desc.Height / (float)g_cell;
}

/// Adds a finished timing to the copy's or the shrinking's sum (WSModGpuTimed).
///
/// @param slot     The timer slot.
/// @param ms       The GPU's time.
/// @param unused   Nothing.
static void timed(const int slot, const double ms, [[maybe_unused]] void* unused) {
    if (g_timed_copy[slot]) {
        g_copy_ms += ms;
        g_copies_timed++;
    }
    else {
        g_shrink_ms += ms;
        g_shrinks_timed++;
    }
}

/// Takes the finished timings, then maps each pending slot whose fence was reached, oldest first; stops at the first
/// that has not arrived.
bool wsmod_depth_readback_latest(WSModOcclusionGrid* grid, WSModDepthReadbackTag* tag) {
    if (g_context) {
        wsmod_gpu_timer_collect(g_timer, g_context, timed, nullptr);
    }
    for (unsigned n = 0; n < READBACK_SLOTS && g_context; n++) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        const int slot = wsmod_d3d11_readback_map(g_readback, g_context, &mapped); // the oldest first
        if (slot == WSMOD_D3D11_READBACK_NONE) {
            break; // none on its way, or the oldest (and so the later ones) not there yet
        }
        take_grid(&mapped);
        wsmod_d3d11_readback_unmap(g_readback, g_context, slot);
        g_latest_tag = g_tags[slot];
        g_have_latest = true;
    }
    if (!g_have_latest) {
        return false;
    }
    grid->cells = g_latest;
    grid->width = g_latest_width;
    grid->height = g_latest_height;
    grid->picture_width = g_latest_picture_width;
    grid->picture_height = g_latest_picture_height;
    grid->view_projection = g_latest_tag.view_projection;
    grid->scale = g_latest_tag.scale;
    *tag = g_latest_tag;
    return true;
}

/// Writes the depth buffer's size, format and grid, then with timing the average GPU times, and starts the sums again.
void wsmod_depth_readback_describe(char* out, const size_t size) {
    if (g_depth_desc.Width == 0) {
        snprintf(out, size, "none yet");
        return;
    }
    const int written = snprintf(out, size, "%ux%u format %d, cells of %u px: %ux%u", g_depth_desc.Width,
                                 g_depth_desc.Height, (int)g_depth_desc.Format, g_cell, g_cells_width,
                                 g_cells_height);
    if (g_timer && written > 0 && (size_t)written < size) {
        snprintf(out + written, size - (size_t)written, ", GPU %.3f ms copying and %.3f ms shrinking a capture",
                 g_copies_timed ? g_copy_ms / g_copies_timed : 0.0,
                 g_shrinks_timed ? g_shrink_ms / g_shrinks_timed : 0.0);
    }
    g_copy_ms = 0.0;
    g_shrink_ms = 0.0;
    g_copies_timed = 0;
    g_shrinks_timed = 0;
}
