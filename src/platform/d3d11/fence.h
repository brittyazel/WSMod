// fence - knowing when the GPU has finished the commands given so far, without waiting for it
//
// A feature that copies something into a staging buffer for the CPU reads it a few draws or frames later. A map with
// D3D11_MAP_FLAG_DO_NOT_WAIT is meant to fail while the copy is still on its way, but with NVIDIA's "Threaded
// optimization" on it returned at once with the buffer's old contents (the copy had not even reached the driver's
// thread). So after its copies, the feature sets a fence (a D3D11 event query), and maps the buffer only once the fence
// is reached: GetData of an event query is the documented way to know the GPU is done. The query is made on first use.
// Used from the thread that renders, on one context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_FENCE_H
#define WSMOD_D3D11_FENCE_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// A fence: zero-initialised, it holds no query yet.
typedef struct {
    ID3D11Query* query; ///< The event query, made on first use; nullptr if it could not be made.
    bool tried; ///< Making the query was tried.
} WSModGpuFence;

/// Call after the commands to wait for (a copy into a staging buffer), on the context they went on.
///
/// @param fence    The fence.
/// @param context  The context.
void wsmod_gpu_fence_set(WSModGpuFence* fence, ID3D11DeviceContext* context);

/// Call before reading what those commands wrote: tells, without waiting or flushing, whether the GPU has finished
/// them. Without a query (it could not be made), true: the map's own DO_NOT_WAIT is all there is.
///
/// @param fence    The fence, set before.
/// @param context  The same context.
/// @return True if the GPU has finished every command given before the fence was set.
[[nodiscard]] bool wsmod_gpu_fence_reached(WSModGpuFence* fence, ID3D11DeviceContext* context);

/// Call to give back the query (the fence can be set again after).
///
/// @param fence  The fence.
void wsmod_gpu_fence_release(WSModGpuFence* fence);

#endif
