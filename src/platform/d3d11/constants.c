// constants.c - reading, binding, and copying the game's constant buffers (see constants.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "constants.h"

#include "../com.h"

/// Reads the binding through the stage's GetConstantBuffers1, or its GetConstantBuffers without `c1`.
void wsmod_d3d11_constants_get(ID3D11DeviceContext* context, ID3D11DeviceContext1* c1,
                               const WSModD3D11ConstantsStage stage,
                               const UINT slot, WSModD3D11ConstantBinding* binding) {
    binding->buffer = nullptr;
    binding->first = 0;
    binding->count = 0;
    if (c1) {
        switch (stage) {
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
    case WSMOD_D3D11_CONSTANTS_PIXEL:
        ID3D11DeviceContext_PSGetConstantBuffers(context, slot, 1, &binding->buffer);
        break;
    case WSMOD_D3D11_CONSTANTS_COMPUTE:
        ID3D11DeviceContext_CSGetConstantBuffers(context, slot, 1, &binding->buffer);
        break;
    }
}

/// Binds through the stage's SetConstantBuffers1 when there is a count and `c1`; otherwise its SetConstantBuffers
/// (SetConstantBuffers1 with a count of 0 is not the whole buffer).
void wsmod_d3d11_constants_set(ID3D11DeviceContext* context, ID3D11DeviceContext1* c1,
                               const WSModD3D11ConstantsStage stage,
                               const UINT slot, const WSModD3D11ConstantBinding* binding) {
    ID3D11Buffer* const buffer = binding->buffer;
    if (c1 && binding->count) {
        switch (stage) {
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
    case WSMOD_D3D11_CONSTANTS_PIXEL:
        ID3D11DeviceContext_PSSetConstantBuffers(context, slot, 1, &buffer);
        break;
    case WSMOD_D3D11_CONSTANTS_COMPUTE:
        ID3D11DeviceContext_CSSetConstantBuffers(context, slot, 1, &buffer);
        break;
    }
}

/// Reads the slot's binding (with its offsets through `c1`), works out how much of it there is from `row`, and copies
/// that.
UINT wsmod_d3d11_constants_copy(ID3D11DeviceContext* context, ID3D11DeviceContext1* c1,
                                const WSModD3D11ConstantsStage stage, const UINT slot, const UINT row,
                                ID3D11Buffer* to, const UINT at, const UINT bytes) {
    WSModD3D11ConstantBinding binding;
    wsmod_d3d11_constants_get(context, c1, stage, slot, &binding);
    ID3D11Buffer* buffer = binding.buffer;
    const UINT first = binding.first;
    const UINT count = binding.count;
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
    size -= size % 16;
    if (size) {
        const D3D11_BOX box = {.left = offset, .right = offset + size, .bottom = 1, .back = 1};
        ID3D11DeviceContext_CopySubresourceRegion(context, (ID3D11Resource*)to, 0, at, 0, 0, (ID3D11Resource*)buffer, 0,
                                                  &box);
    }
    ID3D11Buffer_Release(buffer);
    return size;
}

/// A dynamic one.
HRESULT wsmod_d3d11_constants_make(ID3D11Device* device, const size_t size, ID3D11Buffer** buffer) {
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = (UINT)size, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
            .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
        };
    return ID3D11Device_CreateBuffer(device, &desc, nullptr, buffer);
}

/// By a map that throws away what was there.
bool wsmod_d3d11_constants_write(ID3D11DeviceContext* context, ID3D11Buffer* buffer, const void* data,
                                 const size_t size) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(context, (ID3D11Resource*)buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    memcpy(mapped.pData, data, size);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource*)buffer, 0);
    return true;
}
