// depth_readback.c - copying, shrinking and reading back the scene's depth buffer (see depth_readback.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "depth_readback.h"

#include "occlusion_cull_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fence.h"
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

/// One staging texture and what it holds.
typedef struct {
    ID3D11Texture2D* texture;
    WSModGpuFence fence; ///< Reached once the grid is in it.
    bool pending; ///< A grid is on its way into it.
    WSModDepthReadbackTag tag;
} Slot;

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
static Slot g_slots[READBACK_SLOTS];
static unsigned g_next_slot; ///< The slot the next capture goes into.
static uint32_t g_cell; ///< A cell's side, in pixels.
static uint32_t g_cells_width;
static uint32_t g_cells_height;

// the newest grid taken
static float g_latest[WSMOD_OCCLUSION_MAX_WIDTH * WSMOD_OCCLUSION_MAX_HEIGHT * 2];
static uint32_t g_latest_width;
static uint32_t g_latest_height;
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
        wsmod_log("occlusion_cull: the device is below feature level 11_0 (no compute shaders); nothing counted");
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
        wsmod_log("occlusion_cull: could not make the depth shader; nothing counted");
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
    for (int i = 0; i < READBACK_SLOTS; i++) {
        WSMOD_RELEASE_CLEAR(g_slots[i].texture);
        wsmod_gpu_fence_release(&g_slots[i].fence);
        g_slots[i].pending = false;
    }
    g_next_slot = 0;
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
    D3D11_TEXTURE2D_DESC copy = *desc;
    copy.Usage = D3D11_USAGE_DEFAULT;
    copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copy.CPUAccessFlags = 0;
    copy.MiscFlags = 0;
    const D3D11_SHADER_RESOURCE_VIEW_DESC copy_view = {
            .Format = view_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
        };
    const D3D11_TEXTURE2D_DESC grid = {
            .Width = g_cells_width, .Height = g_cells_height, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_R32G32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        };
    D3D11_TEXTURE2D_DESC staging = grid;
    staging.Usage = D3D11_USAGE_STAGING;
    staging.BindFlags = 0;
    staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    bool made = SUCCEEDED(ID3D11Device_CreateTexture2D(g_device, &copy, nullptr, &g_copy)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_copy, &copy_view,
            &g_copy_view)) &&
        SUCCEEDED(ID3D11Device_CreateTexture2D(g_device, &grid, nullptr, &g_grid)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_grid, nullptr, &g_grid_view));
    for (int i = 0; made && i < READBACK_SLOTS; i++) {
        made = SUCCEEDED(ID3D11Device_CreateTexture2D(g_device, &staging, nullptr, &g_slots[i].texture));
    }
    if (!made) {
        wsmod_log("occlusion_cull: could not make the textures for a %ux%u depth buffer (format %d); nothing counted",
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

/// The compute stage's bindings the pass changes (shader, b0, t0, u0), to put back after it.
typedef struct {
    ID3D11ComputeShader* shader;
    ID3D11Buffer* constants;
    UINT first;
    UINT count;
    ID3D11ShaderResourceView* texture;
    ID3D11UnorderedAccessView* view;
} ComputeState;

/// Saves the compute stage's shader, first constant buffer (with its offsets), first resource and first UAV.
///
/// @param saved  Receives them, with references.
static void save_compute(ComputeState* saved) {
    memset(saved, 0, sizeof *saved);
    ID3D11DeviceContext_CSGetShader(g_context, &saved->shader, nullptr, nullptr);
    if (g_context1) {
        ID3D11DeviceContext1_CSGetConstantBuffers1(g_context1, 0, 1, &saved->constants, &saved->first,
                                                   &saved->count);
    }
    else {
        ID3D11DeviceContext_CSGetConstantBuffers(g_context, 0, 1, &saved->constants);
    }
    ID3D11DeviceContext_CSGetShaderResources(g_context, 0, 1, &saved->texture);
    ID3D11DeviceContext_CSGetUnorderedAccessViews(g_context, 0, 1, &saved->view);
}

/// Binds back what save_compute saved, and gives back its references.
///
/// @param saved  What save_compute saved.
static void restore_compute(ComputeState* saved) {
    ID3D11DeviceContext_CSSetShader(g_context, saved->shader, nullptr, 0);
    if (g_context1 && saved->count) {
        ID3D11DeviceContext1_CSSetConstantBuffers1(g_context1, 0, 1, &saved->constants, &saved->first,
                                                   &saved->count);
    }
    else {
        ID3D11DeviceContext_CSSetConstantBuffers(g_context, 0, 1, &saved->constants);
    }
    ID3D11DeviceContext_CSSetShaderResources(g_context, 0, 1, &saved->texture);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g_context, 0, 1, &saved->view, nullptr);
    WSMOD_RELEASE(saved->shader);
    WSMOD_RELEASE(saved->constants);
    WSMOD_RELEASE(saved->texture);
    WSMOD_RELEASE(saved->view);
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
    Slot* slot = &g_slots[g_next_slot];
    if (slot->pending) {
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
    ComputeState saved;
    save_compute(&saved);
    ID3D11DeviceContext_CSSetShader(g_context, g_shader, nullptr, 0);
    ID3D11DeviceContext_CSSetConstantBuffers(g_context, 0, 1, &g_constants);
    ID3D11DeviceContext_CSSetShaderResources(g_context, 0, 1, &g_copy_view);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g_context, 0, 1, &g_grid_view, nullptr);
    ID3D11DeviceContext_Dispatch(g_context, (g_cells_width + GROUP_SIDE - 1) / GROUP_SIDE,
                                 (g_cells_height + GROUP_SIDE - 1) / GROUP_SIDE, 1);
    // unbind ours before putting the game's back, so the grid is not left bound as a UAV when it is copied
    ID3D11UnorderedAccessView* const no_view = nullptr;
    ID3D11ShaderResourceView* const no_texture = nullptr;
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g_context, 0, 1, &no_view, nullptr);
    ID3D11DeviceContext_CSSetShaderResources(g_context, 0, 1, &no_texture);
    restore_compute(&saved);
    wsmod_gpu_timer_end(g_timer, g_context, shrink_timing);
    ID3D11DeviceContext_CopyResource(g_context, (ID3D11Resource*)slot->texture, (ID3D11Resource*)g_grid);
    wsmod_gpu_fence_set(&slot->fence, g_context);
    slot->tag = *tag;
    slot->pending = true;
    g_next_slot = (g_next_slot + 1) % READBACK_SLOTS;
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
        Slot* slot = &g_slots[(g_next_slot + n) % READBACK_SLOTS]; // the oldest first
        if (!slot->pending) {
            continue;
        }
        if (!wsmod_gpu_fence_reached(&slot->fence, g_context)) {
            break; // the later ones are not there either
        }
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (FAILED(ID3D11DeviceContext_Map(g_context, (ID3D11Resource*)slot->texture, 0, D3D11_MAP_READ,
            D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
            break;
        }
        take_grid(&mapped);
        ID3D11DeviceContext_Unmap(g_context, (ID3D11Resource*)slot->texture, 0);
        g_latest_tag = slot->tag;
        g_have_latest = true;
        slot->pending = false;
    }
    if (!g_have_latest) {
        return false;
    }
    grid->cells = g_latest;
    grid->width = g_latest_width;
    grid->height = g_latest_height;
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
