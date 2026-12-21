// readback.c - a ring of staging resources read back without waiting (see readback.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "readback.h"

#include "fence.h"
#include "hooks.h"

#include "../com.h"

#include <stdlib.h>

/// One slot: its staging resource, and whether copies into it are on their way.
typedef struct {
    ID3D11Resource* resource;
    WSModGpuFence fence; ///< Set after the copies; reached once they are there.
    bool pending;
} Slot;

struct WSModD3D11Readback {
    size_t count;
    size_t next; ///< The slot begin() hands out next; the oldest on its way is from here on.
    bool buffers; ///< The slots are buffers (wsmod_d3d11_readback_buffer may be asked).
    Slot slots[];
};

/// Makes an empty readback of `slots` slots.
///
/// @param slots    How many.
/// @param buffers  Whether they will be buffers.
/// @return The readback, or nullptr without memory (or with no slots).
static WSModD3D11Readback* allocate(const size_t slots, const bool buffers) {
    if (slots == 0) {
        return nullptr;
    }
    WSModD3D11Readback* readback = calloc(1, sizeof *readback + slots * sizeof readback->slots[0]);
    if (!readback) {
        return nullptr;
    }
    readback->count = slots;
    readback->buffers = buffers;
    return readback;
}

/// Makes a staging buffer for each slot; on any failure gives back what was made.
WSModD3D11Readback* wsmod_d3d11_readback_create_buffers(ID3D11Device* device, const UINT bytes, const size_t slots) {
    WSModD3D11Readback* readback = allocate(slots, true);
    if (!readback) {
        return nullptr;
    }
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
        };
    for (size_t i = 0; i < slots; i++) {
        ID3D11Buffer* buffer = nullptr;
        if (FAILED(ID3D11Device_CreateBuffer(device, &desc, nullptr, &buffer)) || !buffer) {
            wsmod_d3d11_readback_destroy(readback);
            return nullptr;
        }
        readback->slots[i].resource = (ID3D11Resource*)buffer; // keeps the reference
    }
    return readback;
}

/// Makes a staging texture like `desc` for each slot; on any failure gives back what was made.
WSModD3D11Readback* wsmod_d3d11_readback_create_textures(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                                         const size_t slots) {
    WSModD3D11Readback* readback = allocate(slots, false);
    if (!readback) {
        return nullptr;
    }
    D3D11_TEXTURE2D_DESC staging = *desc;
    staging.Usage = D3D11_USAGE_STAGING;
    staging.BindFlags = 0;
    staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    staging.MiscFlags = 0;
    for (size_t i = 0; i < slots; i++) {
        ID3D11Texture2D* texture = nullptr;
        if (FAILED(wsmod_d3d11_create_texture_2d(device, &staging, nullptr, &texture)) || !texture) {
            wsmod_d3d11_readback_destroy(readback);
            return nullptr;
        }
        readback->slots[i].resource = (ID3D11Resource*)texture; // keeps the reference
    }
    return readback;
}

/// Releases each slot's resource and query, then frees it.
void wsmod_d3d11_readback_destroy(WSModD3D11Readback* readback) {
    if (!readback) {
        return;
    }
    for (size_t i = 0; i < readback->count; i++) {
        WSMOD_RELEASE(readback->slots[i].resource);
        wsmod_gpu_fence_release(&readback->slots[i].fence);
    }
    free(readback);
}

/// The next slot, unless it is on its way.
int wsmod_d3d11_readback_begin(WSModD3D11Readback* readback) {
    if (!readback || readback->slots[readback->next].pending) {
        return WSMOD_D3D11_READBACK_NONE;
    }
    return (int)readback->next;
}

/// The slot's resource, or nullptr for no slot.
ID3D11Resource* wsmod_d3d11_readback_resource(const WSModD3D11Readback* readback, const int slot) {
    if (!readback || slot == WSMOD_D3D11_READBACK_NONE) {
        return nullptr;
    }
    return readback->slots[slot].resource;
}

/// The slot's resource as a buffer, or nullptr for no slot or if the readback's slots are textures.
ID3D11Buffer* wsmod_d3d11_readback_buffer(const WSModD3D11Readback* readback, const int slot) {
    if (!readback || !readback->buffers || slot == WSMOD_D3D11_READBACK_NONE) {
        return nullptr;
    }
    return (ID3D11Buffer*)readback->slots[slot].resource;
}

/// Sets the slot's fence, marks it on its way and moves on to the next.
void wsmod_d3d11_readback_end(WSModD3D11Readback* readback, ID3D11DeviceContext* context, const int slot) {
    if (!readback || slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
    Slot* taken = &readback->slots[slot];
    wsmod_gpu_fence_set(&taken->fence, context);
    taken->pending = true;
    readback->next = ((size_t)slot + 1) % readback->count;
}

/// Looks at the slots from the next one on (the oldest first), skipping those not on their way; the first that is on
/// its way is mapped if its fence was reached and the map does not have to wait.
int wsmod_d3d11_readback_map(WSModD3D11Readback* readback, ID3D11DeviceContext* context,
                             D3D11_MAPPED_SUBRESOURCE* mapped) {
    if (!readback) {
        return WSMOD_D3D11_READBACK_NONE;
    }
    for (size_t n = 0; n < readback->count; n++) {
        const size_t index = (readback->next + n) % readback->count;
        Slot* slot = &readback->slots[index];
        if (!slot->pending) {
            continue;
        }
        if (!wsmod_gpu_fence_reached(&slot->fence, context) ||
            FAILED(ID3D11DeviceContext_Map(context, slot->resource, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT,
                mapped))) {
            return WSMOD_D3D11_READBACK_NONE; // the later ones are not there either
        }
        return (int)index;
    }
    return WSMOD_D3D11_READBACK_NONE;
}

/// Unmaps the slot and frees it.
void wsmod_d3d11_readback_unmap(WSModD3D11Readback* readback, ID3D11DeviceContext* context, const int slot) {
    if (!readback || slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
    ID3D11DeviceContext_Unmap(context, readback->slots[slot].resource, 0);
    readback->slots[slot].pending = false;
}

/// Any slot marked on its way.
bool wsmod_d3d11_readback_pending(const WSModD3D11Readback* readback) {
    if (!readback) {
        return false;
    }
    for (size_t i = 0; i < readback->count; i++) {
        if (readback->slots[i].pending) {
            return true;
        }
    }
    return false;
}
