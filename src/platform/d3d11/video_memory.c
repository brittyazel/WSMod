// video_memory.c - see video_memory.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "video_memory.h"

#include "../com.h"

#include <dxgi.h>

/// From the description of the adapter that its device is on.
uint64_t wsmod_d3d11_video_memory(ID3D11DeviceContext* context) {
    ID3D11Device* device = nullptr;
    IDXGIDevice* dxgi_device = nullptr;
    IDXGIAdapter* adapter = nullptr;
    DXGI_ADAPTER_DESC desc = {};
    ID3D11DeviceContext_GetDevice(context, &device);
    if (SUCCEEDED(ID3D11Device_QueryInterface(device, &WSMOD_IID_DXGI_DEVICE, (void**)&dxgi_device)) &&
        SUCCEEDED(IDXGIDevice_GetAdapter(dxgi_device, &adapter)) && FAILED(IDXGIAdapter_GetDesc(adapter, &desc))) {
        desc.DedicatedVideoMemory = 0;
    }
    if (adapter) {
        IDXGIAdapter_Release(adapter);
    }
    if (dxgi_device) {
        IDXGIDevice_Release(dxgi_device);
    }
    ID3D11Device_Release(device);
    return desc.DedicatedVideoMemory;
}
