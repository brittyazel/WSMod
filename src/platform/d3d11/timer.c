// timer.c - a ring of D3D11 timestamp queries (see timer.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "timer.h"

#include "../com.h"
#include "../log.h"

#include <stdlib.h>

/// One stretch's queries: a disjoint query around a start and an end timestamp.
typedef struct {
    bool pending; ///< Between end() and collect() taking its timing.
    ID3D11Query* disjoint;
    ID3D11Query* start;
    ID3D11Query* end;
} Slot;

struct WSModGpuTimer {
    size_t count;
    size_t next;
    Slot slots[];
};

/// Gives back every query made so far, and frees the timer.
///
/// @param timer  The timer.
static void destroy(WSModGpuTimer* timer) {
    for (size_t i = 0; i < timer->count; i++) {
        WSMOD_RELEASE(timer->slots[i].disjoint);
        WSMOD_RELEASE(timer->slots[i].start);
        WSMOD_RELEASE(timer->slots[i].end);
    }
    free(timer);
}

/// Allocates the timer and its slots in one block, then makes each slot's disjoint query and two timestamp queries;
/// if one fails, gives back the queries made so far and returns nullptr.
WSModGpuTimer* wsmod_gpu_timer_create(ID3D11Device* device, const size_t slots, const char* name) {
    WSModGpuTimer* timer = slots ? calloc(1, sizeof *timer + slots * sizeof(Slot)) : nullptr;
    if (!timer) {
        wsmod_log("%s: could not make timing queries; debug_log_cost is off", name);
        return nullptr;
    }
    timer->count = slots;
    const D3D11_QUERY_DESC disjoint = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
    const D3D11_QUERY_DESC stamp = {.Query = D3D11_QUERY_TIMESTAMP};
    for (size_t i = 0; i < slots; i++) {
        Slot* timing = &timer->slots[i];
        if (FAILED(ID3D11Device_CreateQuery(device, &disjoint, &timing->disjoint)) ||
            FAILED(ID3D11Device_CreateQuery(device, &stamp, &timing->start)) ||
            FAILED(ID3D11Device_CreateQuery(device, &stamp, &timing->end))) {
            wsmod_log("%s: could not make timing queries; debug_log_cost is off", name);
            destroy(timer);
            return nullptr;
        }
    }
    return timer;
}

/// Takes the slot at `next` unless it is still pending: begins its disjoint query, ends its start timestamp, and moves
/// `next` on around the ring.
int wsmod_gpu_timer_begin(WSModGpuTimer* timer, ID3D11DeviceContext* context) {
    if (!timer) {
        return WSMOD_GPU_TIMER_NONE;
    }
    Slot* timing = &timer->slots[timer->next];
    if (timing->pending) {
        return WSMOD_GPU_TIMER_NONE; // the GPU is that far behind: this stretch is not timed
    }
    ID3D11DeviceContext_Begin(context, (ID3D11Asynchronous*)timing->disjoint);
    ID3D11DeviceContext_End(context, (ID3D11Asynchronous*)timing->start);
    const int slot = (int)timer->next;
    timer->next = (timer->next + 1) % timer->count;
    return slot;
}

/// Ends the slot's end timestamp, then its disjoint query, and marks the slot pending.
void wsmod_gpu_timer_end(WSModGpuTimer* timer, ID3D11DeviceContext* context, const int slot) {
    if (!timer || slot < 0 || (size_t)slot >= timer->count) {
        return;
    }
    Slot* timing = &timer->slots[slot];
    ID3D11DeviceContext_End(context, (ID3D11Asynchronous*)timing->end);
    ID3D11DeviceContext_End(context, (ID3D11Asynchronous*)timing->disjoint);
    timing->pending = true;
}

/// Asks each pending slot's queries for their data with D3D11_ASYNC_GETDATA_DONOTFLUSH; once all three have it, frees
/// the slot and, unless the timing is disjoint, hands `timed` the end less the start in milliseconds.
void wsmod_gpu_timer_collect(WSModGpuTimer* timer, ID3D11DeviceContext* context, WSModGpuTimed* timed, void* user) {
    if (!timer) {
        return;
    }
    for (size_t i = 0; i < timer->count; i++) {
        Slot* timing = &timer->slots[i];
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint;
        if (!timing->pending || ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous*)timing->disjoint, &disjoint,
                                                            sizeof disjoint, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue;
        }
        UINT64 start = 0;
        UINT64 end = 0;
        if (ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous*)timing->start, &start, sizeof start,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous*)timing->end, &end, sizeof end,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue; // the disjoint query ends last, so this should not happen; try again later
        }
        timing->pending = false;
        if (disjoint.Disjoint || disjoint.Frequency == 0 || end < start) {
            continue;
        }
        timed((int)i, (double)(end - start) * 1000.0 / (double)disjoint.Frequency, user);
    }
}
