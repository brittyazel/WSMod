// gpu_fence.c - knowing when the GPU has finished, without waiting (see gpu_fence.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "gpu_fence.h"

#include "com.h"

/// Makes the event query the first time, from the context's device, then ends it: it is reached once the GPU has done
/// every command before it.
void wsmod_gpu_fence_set(WSModGpuFence* fence, ID3D11DeviceContext* context) {
    if (!fence->tried) {
        fence->tried = true;
        ID3D11Device* device = nullptr;
        ID3D11DeviceContext_GetDevice(context, &device);
        if (device) {
            const D3D11_QUERY_DESC event = {.Query = D3D11_QUERY_EVENT};
            if (FAILED(ID3D11Device_CreateQuery(device, &event, &fence->query))) {
                fence->query = nullptr;
            }
            ID3D11Device_Release(device);
        }
    }
    if (fence->query) {
        ID3D11DeviceContext_End(context, (ID3D11Asynchronous*)fence->query);
    }
}

/// Asks the query with D3D11_ASYNC_GETDATA_DONOTFLUSH (Present flushes each frame): S_OK with TRUE means reached.
bool wsmod_gpu_fence_reached(WSModGpuFence* fence, ID3D11DeviceContext* context) {
    if (!fence->query) {
        return true;
    }
    BOOL done = FALSE;
    return ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous*)fence->query, &done, sizeof done,
                                       D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && done;
}

/// Releases the query and lets the next set make one again.
void wsmod_gpu_fence_release(WSModGpuFence* fence) {
    WSMOD_RELEASE_CLEAR(fence->query);
    fence->tried = false;
}
