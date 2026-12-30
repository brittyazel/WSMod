// fork.c - see fork.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "fork.h"

#include "game_renderer.h"
#include "readiness.h"

#include "../../platform/d3d11/hooks.h"

/// The shader first, then the listeners.
bool wsmod_fork_allowed() {
    return wsmod_game_renderer_shaders_loaded() && wsmod_d3d11_recording_allowed(wsmod_game_renderer_context());
}

/// By work_plan, of the recorders there are.
size_t wsmod_fork_recorders(const size_t drawing, const size_t per_recorder) {
    return wsmod_work_recorders(drawing, per_recorder, wsmod_recorders_count());
}

/// On the recorders; gives up if a list was lost.
bool wsmod_fork(WSModForkKind* kind, const size_t count, const size_t recorders, WSModRecordRange* record,
                WSModWorkWeight* weight) {
    WSModForkReport report;
    const bool finished = wsmod_recorders_fork(count, recorders, record, weight, nullptr, kind->way, &report);
    if (!finished) {
        wsmod_readiness_give_up(kind->lost);
    }
    wsmod_record_cost_add(&kind->cost, &report);
    return finished;
}
