// timer - how long the GPU took for a stretch of commands, read back later without waiting for it
//
// A timer holds a ring of slots, each a set of D3D11 timestamp queries (a disjoint query around two timestamps).
// begin() takes the next slot and stamps the start, end() stamps the end, and collect() hands each slot the GPU has
// finished to a callback, in milliseconds, and frees it. Nothing waits: a slot the GPU has not finished yet stays
// taken, and begin() skips a stretch (returns WSMOD_GPU_TIMER_NONE) while the next slot is still taken, so the ring
// only needs as many slots as stretches in flight over the frames the GPU is behind. Timings the GPU marks disjoint
// (its clock changed meanwhile) are dropped. For the debug_log_cost settings: a feature keeps whatever it wants to
// know per slot (a kind of work, a draw count) in an array of its own, indexed by the slot begin() returned.
// Used from the thread that renders, on the context the stretches are on.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_TIMER_H
#define WSMOD_D3D11_TIMER_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stddef.h>

/// What begin() returns when it times nothing: no timer, or the next slot is still in flight.
constexpr int WSMOD_GPU_TIMER_NONE = -1;

/// A timer.
typedef struct WSModGpuTimer WSModGpuTimer;

/// Called by collect() for each slot the GPU has finished.
///
/// @param slot     The slot, as begin() returned it.
/// @param ms       How long the GPU took between begin() and end(), in milliseconds.
/// @param context  What the caller passed to collect().
typedef void WSModGpuTimed(int slot, double ms, void* context);

/// Call once, when the device is there, to make a timer of `slots` slots with all their queries.
///
/// @param device  The device.
/// @param slots   How many stretches may be in flight at once.
/// @param name    The feature's name, for the log.
/// @return The timer, or nullptr (logged as "<name>: could not make timing queries; debug_log_cost is off").
[[nodiscard]] WSModGpuTimer* wsmod_gpu_timer_create(ID3D11Device* device, size_t slots, const char* name);

/// Call before the commands to time.
///
/// @param timer    The timer. May be nullptr: nothing is timed.
/// @param context  The context the commands go on.
/// @return The slot to pass to end(), or WSMOD_GPU_TIMER_NONE.
[[nodiscard]] int wsmod_gpu_timer_begin(WSModGpuTimer* timer, ID3D11DeviceContext* context);

/// Call after them.
///
/// @param timer    The timer begin() was given.
/// @param context  The same context.
/// @param slot     What begin() returned; WSMOD_GPU_TIMER_NONE does nothing.
void wsmod_gpu_timer_end(WSModGpuTimer* timer, ID3D11DeviceContext* context, int slot);

/// Call now and then (once a frame, say) to take the timings the GPU has finished, without waiting.
///
/// @param timer    The timer. May be nullptr.
/// @param context  The context the stretches were on.
/// @param timed    Called for each finished slot, before the slot is used again.
/// @param user     Passed to `timed`.
void wsmod_gpu_timer_collect(WSModGpuTimer* timer, ID3D11DeviceContext* context, WSModGpuTimed* timed, void* user);

#endif
