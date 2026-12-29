// work_plan.c - sharing noted draws out among the recorders (see work_plan.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "work_plan.h"

/// `count / per_recorder` (`count` when per_recorder is 0), capped by the recorders there are; 1 when either is
/// under 2.
size_t wsmod_work_recorders(const size_t count, const size_t per_recorder, const size_t available) {
    const size_t worth = per_recorder != 0 ? count / per_recorder : count;
    if (worth < 2 || available < 2) {
        return 1;
    }
    return worth < available ? worth : available;
}

/// Without weights, equal runs; with them, each run takes calls until the weight so far reaches its part of the total,
/// keeping one call for each run after it.
void wsmod_work_share(const size_t count, const size_t recorders, WSModWorkWeight* weight, const void* context,
                      WSModWorkRange* out) {
    if (!weight) {
        for (size_t recorder = 0; recorder < recorders; recorder++) {
            out[recorder].first = count * recorder / recorders;
            out[recorder].end = count * (recorder + 1) / recorders;
            out[recorder].weight = out[recorder].end - out[recorder].first;
        }
        return;
    }
    uint64_t total = 0;
    for (size_t i = 0; i < count; i++) {
        total += weight(i, context);
    }
    size_t call = 0;
    uint64_t so_far = 0;
    for (size_t recorder = 0; recorder < recorders; recorder++) {
        out[recorder].first = call;
        out[recorder].weight = 0;
        const uint64_t until = total * (recorder + 1) / recorders;
        const size_t last_allowed = count - (recorders - 1 - recorder); // one call left for each run after this one
        while (call < last_allowed && (call == out[recorder].first || so_far < until || recorder + 1 == recorders)) {
            const uint64_t call_weight = weight(call, context);
            so_far += call_weight;
            out[recorder].weight += call_weight;
            call++;
        }
        out[recorder].end = call;
    }
}

/// Subtracts count by count in uint32_t, which wraps, so a count that wrapped still gives its growth.
void wsmod_work_add_growth(uint32_t* growth, const uint32_t* now, const uint32_t* before, const size_t count) {
    for (size_t i = 0; i < count; i++) {
        growth[i] += now[i] - before[i];
    }
}
