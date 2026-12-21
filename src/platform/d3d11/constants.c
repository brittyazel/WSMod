// constants.c - copying rows of the game's constant buffers on the GPU (see constants.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "constants.h"

#include "compute_state.h"
#include "constants_shaders.h"

#include "../com.h"

#include <stdlib.h>
#include <string.h>

/// The rows each of copy_cs's thread groups reads.
static constexpr UINT ROWS_PER_GROUP = 64;

/// copy_cs's b1: which rows it reads.
typedef struct {
    UINT first_row; ///< The first row read, counted from the binding's first constant.
    UINT rows; ///< How many rows are read.
    UINT unused[2];
} Range;

static_assert(sizeof(Range) % 16 == 0, "a constant buffer is a multiple of 16 bytes");

struct WSModD3D11Constants {
    ID3D11ComputeShader* shader; ///< copy_cs.
    ID3D11Buffer* range; ///< Its b1, a Range.
    Range range_set; ///< What `range` holds now.
    bool range_known; ///< `range_set` has been written into `range`.
    ID3D11Buffer* copied; ///< Its u0: the rows read, WSMOD_D3D11_CONSTANTS_MAX_BYTES of them.
    ID3D11UnorderedAccessView* copied_view;
};

/// Gives back the copier's objects and frees it.
///
/// @param constants  The copier; its objects may be partly made.
static void destroy(WSModD3D11Constants* constants) {
    WSMOD_RELEASE(constants->shader);
    WSMOD_RELEASE(constants->range);
    WSMOD_RELEASE(constants->copied_view);
    WSMOD_RELEASE(constants->copied);
    free(constants);
}

/// Makes copy_cs, its range buffer and the raw buffer it writes, with a view on it.
WSModD3D11Constants* wsmod_d3d11_constants_create(ID3D11Device* device) {
    WSModD3D11Constants* constants = calloc(1, sizeof *constants);
    if (!constants) {
        return nullptr;
    }
    const D3D11_BUFFER_DESC range = {
            .ByteWidth = sizeof(Range), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_BUFFER_DESC copied = {
            .ByteWidth = WSMOD_D3D11_CONSTANTS_MAX_BYTES, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC copied_view = {
            .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {
                .FirstElement = 0, .NumElements = WSMOD_D3D11_CONSTANTS_MAX_BYTES / 4,
                .Flags = D3D11_BUFFER_UAV_FLAG_RAW
            },
        };
    const bool made = SUCCEEDED(ID3D11Device_CreateComputeShader(device, constants_copy_cs, sizeof constants_copy_cs,
            nullptr, &constants->shader)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(device, &range, nullptr, &constants->range)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(device, &copied, nullptr, &constants->copied)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource*)constants->copied, &copied_view,
            &constants->copied_view));
    if (!made) {
        destroy(constants);
        return nullptr;
    }
    return constants;
}

/// Reads the binding through the stage's GetConstantBuffers1, or its GetConstantBuffers without `c1`.
void wsmod_d3d11_constants_get(ID3D11DeviceContext* c, ID3D11DeviceContext1* c1, const WSModD3D11ConstantsStage stage,
                               const UINT slot, WSModD3D11ConstantBinding* binding) {
    binding->buffer = nullptr;
    binding->first = 0;
    binding->count = 0;
    if (c1) {
        switch (stage) {
        case WSMOD_D3D11_CONSTANTS_VERTEX:
            ID3D11DeviceContext1_VSGetConstantBuffers1(c1, slot, 1, &binding->buffer, &binding->first,
                                                       &binding->count);
            break;
        case WSMOD_D3D11_CONSTANTS_PIXEL:
            ID3D11DeviceContext1_PSGetConstantBuffers1(c1, slot, 1, &binding->buffer, &binding->first,
                                                       &binding->count);
            break;
        case WSMOD_D3D11_CONSTANTS_COMPUTE:
            ID3D11DeviceContext1_CSGetConstantBuffers1(c1, slot, 1, &binding->buffer, &binding->first,
                                                       &binding->count);
            break;
        }
        return;
    }
    switch (stage) {
    case WSMOD_D3D11_CONSTANTS_VERTEX:
        ID3D11DeviceContext_VSGetConstantBuffers(c, slot, 1, &binding->buffer);
        break;
    case WSMOD_D3D11_CONSTANTS_PIXEL:
        ID3D11DeviceContext_PSGetConstantBuffers(c, slot, 1, &binding->buffer);
        break;
    case WSMOD_D3D11_CONSTANTS_COMPUTE:
        ID3D11DeviceContext_CSGetConstantBuffers(c, slot, 1, &binding->buffer);
        break;
    }
}

/// Binds through the stage's SetConstantBuffers1 when there is a count and `c1`; otherwise its SetConstantBuffers
/// (SetConstantBuffers1 with a count of 0 is not the whole buffer).
void wsmod_d3d11_constants_set(ID3D11DeviceContext* c, ID3D11DeviceContext1* c1, const WSModD3D11ConstantsStage stage,
                               const UINT slot, const WSModD3D11ConstantBinding* binding) {
    ID3D11Buffer* const buffer = binding->buffer;
    if (c1 && binding->count) {
        switch (stage) {
        case WSMOD_D3D11_CONSTANTS_VERTEX:
            ID3D11DeviceContext1_VSSetConstantBuffers1(c1, slot, 1, &buffer, &binding->first, &binding->count);
            break;
        case WSMOD_D3D11_CONSTANTS_PIXEL:
            ID3D11DeviceContext1_PSSetConstantBuffers1(c1, slot, 1, &buffer, &binding->first, &binding->count);
            break;
        case WSMOD_D3D11_CONSTANTS_COMPUTE:
            ID3D11DeviceContext1_CSSetConstantBuffers1(c1, slot, 1, &buffer, &binding->first, &binding->count);
            break;
        }
        return;
    }
    switch (stage) {
    case WSMOD_D3D11_CONSTANTS_VERTEX:
        ID3D11DeviceContext_VSSetConstantBuffers(c, slot, 1, &buffer);
        break;
    case WSMOD_D3D11_CONSTANTS_PIXEL:
        ID3D11DeviceContext_PSSetConstantBuffers(c, slot, 1, &buffer);
        break;
    case WSMOD_D3D11_CONSTANTS_COMPUTE:
        ID3D11DeviceContext_CSSetConstantBuffers(c, slot, 1, &buffer);
        break;
    }
}

/// Reads `size` bytes of `buffer`, bound as copy_cs's b0 as the game bound it (`first`, `count`), from its row `row`
/// into the copier's raw buffer, then copies them into `to` at `at`.
///
/// @param constants  The copier.
/// @param c          The immediate context.
/// @param c1         Its ID3D11DeviceContext1, or nullptr.
/// @param buffer     The game's constant buffer.
/// @param first      The binding's first constant.
/// @param count      The binding's constants, or 0 for the whole buffer without an offset.
/// @param row        The first row read, counted from `first`.
/// @param size       The bytes read: a multiple of 16, at most WSMOD_D3D11_CONSTANTS_MAX_BYTES.
/// @param to         The buffer copied into.
/// @param at         Where in `to` the copy goes, in bytes.
static void copy_through_shader(WSModD3D11Constants* constants, ID3D11DeviceContext* c, ID3D11DeviceContext1* c1,
                                ID3D11Buffer* buffer, const UINT first, const UINT count, const UINT row,
                                const UINT size, ID3D11Buffer* to, const UINT at) {
    const Range range = {.first_row = row, .rows = size / 16};
    if (!constants->range_known || memcmp(&range, &constants->range_set, sizeof range) != 0) {
        ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)constants->range, 0, nullptr, &range, 0, 0);
        constants->range_set = range;
        constants->range_known = true;
    }
    // the compute stage's shader, b0-b1 and u0, put back after the pass
    constexpr WSModD3D11ComputeSlots SLOTS = {.constants = 2, .views = 1};
    WSModD3D11ComputeState saved;
    wsmod_d3d11_compute_state_save(c, c1, &SLOTS, &saved);
    ID3D11DeviceContext_CSSetShader(c, constants->shader, nullptr, 0);
    const WSModD3D11ConstantBinding game = {.buffer = buffer, .first = first, .count = count};
    wsmod_d3d11_constants_set(c, c1, WSMOD_D3D11_CONSTANTS_COMPUTE, 0, &game);
    ID3D11DeviceContext_CSSetConstantBuffers(c, 1, 1, &constants->range);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &constants->copied_view, nullptr);
    ID3D11DeviceContext_Dispatch(c, (range.rows + ROWS_PER_GROUP - 1) / ROWS_PER_GROUP, 1, 1);
    wsmod_d3d11_compute_state_restore(c, c1, &saved);

    const D3D11_BOX box = {.left = 0, .right = size, .bottom = 1, .back = 1};
    ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)to, 0, at, 0, 0, (ID3D11Resource*)constants->copied,
                                              0, &box);
}

/// Reads the slot's binding (with its offsets through `c1`), works out how much of it there is from `row`, and copies
/// that through copy_cs, or directly from the buffer without a copier (or for rows a shader cannot see).
UINT wsmod_d3d11_constants_copy(WSModD3D11Constants* constants, ID3D11DeviceContext* c, ID3D11DeviceContext1* c1,
                                const WSModD3D11ConstantsStage stage, const UINT slot, const UINT row,
                                ID3D11Buffer* to, const UINT at, const UINT bytes, UINT* first_out) {
    WSModD3D11ConstantBinding binding;
    wsmod_d3d11_constants_get(c, c1, stage, slot, &binding);
    ID3D11Buffer* buffer = binding.buffer;
    const UINT first = binding.first;
    const UINT count = binding.count;
    if (first_out) {
        *first_out = first;
    }
    if (!buffer) {
        return 0;
    }
    D3D11_BUFFER_DESC desc;
    ID3D11Buffer_GetDesc(buffer, &desc);
    const UINT offset = (first + row) * 16;
    UINT size = offset < desc.ByteWidth ? desc.ByteWidth - offset : 0;
    if (count && (count <= row || (count - row) * 16 < size)) {
        size = count > row ? (count - row) * 16 : 0;
    }
    if (size > bytes) {
        size = bytes;
    }
    if (size > WSMOD_D3D11_CONSTANTS_MAX_BYTES) {
        size = WSMOD_D3D11_CONSTANTS_MAX_BYTES;
    }
    size -= size % 16;
    // bound without an offset, a binding shows only its buffer's first 4096 constants to a shader
    const bool shown = count || row + size / 16 <= WSMOD_D3D11_CONSTANTS_MAX_BYTES / 16;
    if (size && constants && shown) {
        copy_through_shader(constants, c, c1, buffer, first, count, row, size, to, at);
    }
    else if (size) {
        const D3D11_BOX box = {.left = offset, .right = offset + size, .bottom = 1, .back = 1};
        ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)to, 0, at, 0, 0, (ID3D11Resource*)buffer, 0,
                                                  &box);
    }
    ID3D11Buffer_Release(buffer);
    return size;
}
