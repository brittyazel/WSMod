// render_queue.c - recording the render queue's passes (see render_queue.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "render_queue.h"

#include "batches.h"
#include "game_renderer.h"
#include "pass_census.h"
#include "pass_pieces.h"
#include "readiness.h"
#include "record_cost.h"
#include "recordable.h"
#include "recorders.h"
#include "work_plan.h"

#include "../../platform/clock.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/pass_run.h"
#include "../../platform/game/render_sort.h"
#include "../../platform/log.h"
#include "../../utils/array.h"

#include <windows.h>

#include <stdint.h>

/// Where the call that runs pass 0 of the main scene (in FUN_14035ff70) returns to.
static constexpr uint32_t MAIN_PASS_SITE = 0x360368;
/// The same for pass 5: what is see-through (glows, glass, particles, ribbons), after the lighting.
static constexpr uint32_t SEE_THROUGH_PASS_SITE = 0x360b6f;
static constexpr int32_t SEE_THROUGH_PASS = 5;
/// Fewer batches than this per recorder are not worth waking a thread for.
static constexpr size_t MIN_BATCHES_PER_RECORDER = 8;
/// What a model batch costs to record besides its items, in items: measured at 600 m (2026-12-18), a batch takes
/// about 0.0012 ms and an item about 0.0002 ms.
static constexpr uint64_t BATCH_COST_IN_ITEMS = 6;
/// The same for a building's, which always sets everything: about twice a model batch (a profile, 2026-12-25).
static constexpr uint64_t BUILDING_COST_IN_ITEMS = 13;
/// And for an effect that draws something: about 0.0029 ms (a profile, 2026-12-29).
static constexpr uint64_t EFFECT_COST_IN_ITEMS = 13;
/// The fewest batches a list of them is made room for.
static constexpr size_t LISTED_MINIMUM = 1024;

/// A pass that is recorded.
typedef struct {
    uint32_t site; ///< Where the runner's call returns to.
    int32_t pass;
    /// Whether the order of its draws counts: then it is sorted, and the batches that cannot be recorded are drawn in
    /// their places between the runs of the others. The shadow map's does not (depth only, the nearest wins): its
    /// batches are recorded in any order, after the others, and it is not sorted, as its items batch little even sorted
    /// (~1.7 items a batch). In a city, not sorting it took ~1.1 ms off the main thread a frame and added ~0.4 ms of
    /// recording (~2,800 batches instead of ~1,700); the GPU's load did not change (measured 2026-12-19).
    bool in_order;
    WSModRecordCost cost;
    WSModPassPieces pieces; ///< Where its time goes, for debug_log_passes.
} RecordedPass;

static RecordedPass g_passes[] = {
        {.site = MAIN_PASS_SITE, .in_order = true, .cost = {.forks = "model passes", .calls = "batches"}},
        {.site = WSMOD_SHADOW_PASS_SITE, .in_order = false, .cost = {.forks = "shadow passes", .calls = "batches"}},
        {.site = SEE_THROUGH_PASS_SITE, .pass = SEE_THROUGH_PASS, .in_order = true,
         .cost = {.forks = "see-through passes", .calls = "batches"}},
    };

static bool g_census;
/// The pieces of the recorded pass running now, while the census is on; else nullptr.
static WSModPassPieces* g_pieces;

/// The batches the next fork records, or that are drawn here when they are too few: their indices, in order.
static size_t* g_listed;
static size_t g_listed_count;
static size_t g_listed_capacity;

/// wsmod\parallel_see_through_off is there.
static WSModFileSwitch g_see_through_switch;
/// Held while a ribbon is drawn: their draw works in two arrays that all of them share (effect).
static SRWLOCK g_ribbon_lock = SRWLOCK_INIT;

/// Draws the listed batches from `first` to before `end` (a recorder's run of them).
///
/// @param first  The first, an index into g_listed.
/// @param end    The one after the last.
static void record_listed(const size_t first, const size_t end) {
    size_t drawn_before = SIZE_MAX;
    for (size_t i = first; i < end; i++) {
        const bool alone = wsmod_batches_get(g_listed[i])->ribbon;
        if (alone) {
            wsmod_recorders_take_lock(&g_ribbon_lock);
        }
        wsmod_batches_draw(g_listed[i], drawn_before);
        if (alone) {
            ReleaseSRWLockExclusive(&g_ribbon_lock);
        }
        drawn_before = g_listed[i];
    }
}

/// What a listed batch costs to record, for work_plan: its items, and what the batch itself costs (an effect with
/// nothing to draw: next to nothing).
///
/// @param index    The batch, an index into g_listed.
/// @param context  Unused (nullptr).
/// @return It, in items.
static uint64_t listed_weight(const size_t index, [[maybe_unused]] const void* context) {
    const WSModBatch* batch = wsmod_batches_get(g_listed[index]);
    switch (batch->kind) {
    case WSMOD_BATCH_BUILDING:
        return batch->count + BUILDING_COST_IN_ITEMS;
    case WSMOD_BATCH_EFFECT:
        return batch->count + (batch->draws_nothing ? 0 : EFFECT_COST_IN_ITEMS);
    default:
        return batch->count + BATCH_COST_IN_ITEMS;
    }
}

/// Draws noted batch `index` here, on the thread that renders, timing it for debug_log_passes.
///
/// @param index         The batch.
/// @param drawn_before  The one drawn just before on this context, or SIZE_MAX for none.
static void draw_here(const size_t index, const size_t drawn_before) {
    const int64_t start = g_pieces ? wsmod_clock_ticks() : 0;
    wsmod_batches_draw(index, drawn_before);
    if (g_pieces) {
        g_pieces->here_ticks += wsmod_clock_ticks() - start;
        g_pieces->here_batches++;
        g_pieces->here_items += wsmod_batches_get(index)->count;
    }
}

/// Draws every noted batch here, as the runner would have.
static void draw_all_here() {
    const size_t count = wsmod_batches_count();
    for (size_t i = 0; i < count; i++) {
        draw_here(i, i - 1); // the first has none before it
    }
}

/// How many recorders the listed batches that draw something are worth (work_plan); 1, to draw them here, when they are
/// too few, and until the renderer has loaded its default vertex shader (wsmod_game_renderer_shaders_loaded).
///
/// @return The recorders.
static size_t recorders_for_listed() {
    size_t drawing = 0;
    for (size_t i = 0; i < g_listed_count; i++) {
        drawing += wsmod_batches_get(g_listed[i])->draws_nothing ? 0 : 1;
    }
    return wsmod_game_renderer_shaders_loaded()
               ? wsmod_work_recorders(drawing, MIN_BATCHES_PER_RECORDER, wsmod_recorders_count())
               : 1;
}

/// Records the listed batches on the recorders and plays them back. If a command list cannot be finished, the feature
/// gives up (the router is gone then: another fork's threads would all draw through the game's renderer at once).
///
/// @param recorded   The pass.
/// @param recorders  How many recorders.
/// @return False after giving up.
static bool fork_listed(RecordedPass* recorded, const size_t recorders) {
    WSModForkReport report;
    const int64_t start = g_pieces ? wsmod_clock_ticks() : 0;
    const bool finished = wsmod_recorders_fork(g_listed_count, recorders, record_listed, listed_weight, nullptr,
                                               recorded->in_order ? WSMOD_FORK_ORDERED_PIECES : WSMOD_FORK_ANY_ORDER,
                                               &report);
    if (!finished) {
        wsmod_readiness_give_up(recorded->in_order
                                    ? "a command list of the scene could not be finished"
                                    : "a command list of the shadow map could not be finished");
    }
    if (g_pieces) {
        g_pieces->fork_ticks += wsmod_clock_ticks() - start;
    }
    wsmod_record_cost_add(&recorded->cost, &report);
    return finished;
}

/// Draws the noted batches in the runner's order: each run of batches that can be recorded is recorded and played back;
/// every other batch, and a run too short to share out, is drawn here in its place. After a run that was played back
/// the immediate context does not hold what its last batch set, so the next is drawn as the first of its pass.
///
/// @param recorded  The pass.
static void draw_in_order(RecordedPass* recorded) {
    const size_t count = wsmod_batches_count();
    size_t drawn_before = SIZE_MAX;
    size_t next = 0;
    bool allowed = true;
    while (next < count) {
        g_listed_count = 0;
        while (allowed && next < count && wsmod_batches_get(next)->recordable) {
            g_listed[g_listed_count] = next;
            g_listed_count++;
            next++;
        }
        const size_t recorders = recorders_for_listed();
        if (recorders > 1) {
            allowed = fork_listed(recorded, recorders);
            drawn_before = SIZE_MAX;
        }
        else {
            for (size_t i = 0; i < g_listed_count; i++) {
                draw_here(g_listed[i], drawn_before);
                drawn_before = g_listed[i];
            }
        }
        if (next < count) {
            // the one the run ended at
            draw_here(next, drawn_before);
            drawn_before = next;
            next++;
        }
    }
}

/// Draws the noted batches of a pass whose order does not count: those that cannot be recorded here first, then the
/// others recorded and played back; all here when those are too few to share out.
///
/// @param recorded  The pass.
static void draw_any_order(RecordedPass* recorded) {
    const size_t count = wsmod_batches_count();
    g_listed_count = 0;
    for (size_t i = 0; i < count; i++) {
        if (wsmod_batches_get(i)->recordable) {
            g_listed[g_listed_count] = i;
            g_listed_count++;
        }
    }
    const size_t recorders = recorders_for_listed();
    if (recorders < 2) {
        draw_all_here();
        return;
    }
    size_t drawn_before = SIZE_MAX;
    for (size_t i = 0; i < count; i++) {
        if (!wsmod_batches_get(i)->recordable) {
            draw_here(i, drawn_before);
            drawn_before = i;
        }
    }
    (void)fork_listed(recorded, recorders);
}

/// Draws the noted batches the pass's way; all here when a listener needs the pass on the immediate context, or with no
/// memory to list them.
///
/// @param recorded  The pass.
static void draw_noted(RecordedPass* recorded) {
    if (!wsmod_d3d11_recording_allowed(wsmod_game_renderer_context()) ||
        !wsmod_array_reserve((void**)&g_listed, &g_listed_capacity, wsmod_batches_count(), sizeof *g_listed,
                             LISTED_MINIMUM)) {
        draw_all_here();
        return;
    }
    wsmod_recordable_mark();
    if (recorded->in_order) {
        draw_in_order(recorded);
    }
    else {
        draw_any_order(recorded);
    }
}

/// The recorded pass that the runner's call from `site` for `pass` is, or nullptr.
///
/// @param site  Where the runner's call returns to, as an RVA.
/// @param pass  The pass it runs.
/// @return The entry of g_passes, or nullptr.
static RecordedPass* recorded_pass(const uint32_t site, const int32_t pass) {
    for (size_t i = 0; i < sizeof g_passes / sizeof g_passes[0]; i++) {
        if (g_passes[i].site == site && g_passes[i].pass == pass) {
            return &g_passes[i];
        }
    }
    return nullptr;
}

/// Runs a recorded pass with its batches only noted, then draws them its way.
///
/// @param recorded  The pass.
/// @param queue     The render queue.
/// @param mask      Which items: those whose mask has a bit of it.
/// @return The game's runner's result (an HRESULT).
static uint64_t note_and_draw(RecordedPass* recorded, void* queue, const uint32_t mask) {
    const int64_t start = g_pieces ? wsmod_clock_ticks() : 0;
    const WSModRenderSortTally sorts_before = wsmod_render_sort_tally();
    wsmod_batches_note_begin();
    const uint64_t result = recorded->in_order
                                ? wsmod_pass_run_game(queue, recorded->pass, mask)
                                : wsmod_pass_run_game_unsorted(queue, recorded->pass, mask);
    wsmod_batches_note_end();
    if (g_pieces) {
        const WSModRenderSortTally sorts_after = wsmod_render_sort_tally();
        g_pieces->sort_ticks += sorts_after.ticks - sorts_before.ticks;
        g_pieces->sorts += sorts_after.calls - sorts_before.calls;
        g_pieces->runner_ticks += wsmod_clock_ticks() - start;
        g_pieces->batches += wsmod_batches_count();
        g_pieces->items += wsmod_batches_item_count();
    }
    draw_noted(recorded);
    return result;
}

/// Whether passes can be recorded now: the renderer records, there is a recording thread, and the model draw's static
/// data is set up.
///
/// @return True if they can.
static bool passes_recordable() {
    return wsmod_readiness_recording() && wsmod_recorders_count() > 1 && wsmod_recordable_models_ready();
}

/// Whether a pass is to be recorded as far as its off switch goes (a change is logged).
///
/// @param recorded  The pass.
/// @return False for the see-through one while the switch is on.
static bool switched_on(const RecordedPass* recorded) {
    if (recorded->site != SEE_THROUGH_PASS_SITE) {
        return true;
    }
    wsmod_file_switch_follow(&g_see_through_switch, GetTickCount64(),
                             "parallel_draws: what is see-through is drawn on the main thread",
                             "parallel_draws: what is see-through is drawn on several threads again");
    return !g_see_through_switch.on;
}

/// Draws each pass in the runner's place (game/pass_run): a recorded pass noted first and drawn its way, every other
/// pass as it was. Counts each for debug_log_passes.
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items: those whose mask has a bit of it.
/// @param site   Where the game's call returns to, as an RVA.
/// @return The game's runner's result (an HRESULT).
static uint64_t draw_pass(void* queue, const int32_t pass, const uint32_t mask, const uint32_t site) {
    const int64_t start = g_census ? wsmod_clock_ticks() : 0;
    RecordedPass* recorded = recorded_pass(site, pass);
    WSModPassPieces* pieces = g_census && recorded ? &recorded->pieces : nullptr;
    const bool can_record = recorded && switched_on(recorded) && passes_recordable();
    const int64_t check_start = pieces ? wsmod_clock_ticks() : 0;
    const bool known = can_record && wsmod_batches_handlers_known(queue, pass, mask);
    if (pieces) {
        pieces->check_ticks += wsmod_clock_ticks() - check_start;
        pieces->unrecorded += known ? 0 : 1;
    }
    uint64_t result;
    if (known) {
        g_pieces = pieces;
        result = note_and_draw(recorded, queue, mask);
        g_pieces = nullptr;
    }
    else {
        result = wsmod_pass_run_game(queue, pass, mask);
    }
    if (g_census) {
        const int64_t ticks = wsmod_clock_ticks() - start;
        wsmod_pass_census_add(site, queue, pass, mask, ticks);
        if (pieces) {
            wsmod_pass_pieces_add(pieces, site, pass, ticks);
        }
    }
    return result;
}

/// Checks the bytes of the runner and of the handlers' draws.
bool wsmod_render_queue_known() {
    return wsmod_pass_run_known() && wsmod_batches_known() && wsmod_recordable_known();
}

/// Sets the cost and census flags (the census has the queue's sorts timed), then adds the handlers' draws to the list.
void wsmod_render_queue_install(const bool log_cost, const bool census, WSModHookList* hooks) {
    for (size_t i = 0; i < sizeof g_passes / sizeof g_passes[0]; i++) {
        g_passes[i].cost.on = log_cost;
    }
    g_census = census;
    if (census && !wsmod_render_sort_time()) {
        wsmod_log("parallel_draws: the render queue's sort is not timed");
    }
    (void)wsmod_file_switch_init(&g_see_through_switch, "wsmod\\parallel_see_through_off"); // else: never off
    wsmod_recordable_install();
    wsmod_batches_install(hooks);
}

/// Hands the passes to draw_pass.
bool wsmod_render_queue_start() {
    return wsmod_pass_run_draw_with(draw_pass);
}
