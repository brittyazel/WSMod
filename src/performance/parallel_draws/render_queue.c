// render_queue.c - noting the render queue's batches and recording the model pass (see render_queue.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "render_queue.h"

#include "game_renderer.h"
#include "pass_census.h"
#include "record_cost.h"
#include "recorders.h"
#include "work_plan.h"

#include "../../platform/clock.h"
#include "../../platform/d3d11_hooks.h"
#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/array.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// The render queue's pass runner, FUN_1407c2170(queue, pass, mask).
static constexpr uint32_t PASS_RUN_RVA = 0x7c2170;
static constexpr uint8_t PASS_RUN_BYTES[] = {
        0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x57, 0x41, 0x54, 0x41, 0x55, 0x48,
    };
/// The passes that are recorded, each by the call that runs it (where it returns to) and its number: pass 0 of the
/// main scene (FUN_14035ff70), and pass 0 of the shadow map's view.
static constexpr uint32_t MAIN_PASS_SITE = 0x360368;
static constexpr uint32_t SHADOW_PASS_SITE = 0x361395;
/// The handlers' draws (the fourth function of each handler's vtable): the five of the model renderer's handlers (its
/// objects at +0x5d0 to +0x630), models (FUN_1403283c0) first, and FUN_1402d2ba0 (another mesh draw seen in the
/// same pass). Only the models' are recorded on other threads; the others are noted too, to keep the runner's order.
static constexpr size_t BATCH_KINDS = 6;
static constexpr size_t MODEL_KIND = 0;
static constexpr uint32_t BATCH_DRAW_RVAS[BATCH_KINDS] = {0x3283c0, 0x32abb0, 0x32af00, 0x32c4d0, 0x32c620, 0x2d2ba0};
static constexpr uint8_t BATCH_DRAW_BYTES[BATCH_KINDS][16] = {
        {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56},
        {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48},
        {0x4c, 0x8b, 0xdc, 0x55, 0x53, 0x56, 0x57, 0x41, 0x55, 0x41, 0x57, 0x49, 0x8d, 0xab, 0x48, 0xfa},
        {0x48, 0x81, 0xec, 0xf8, 0x00, 0x00, 0x00, 0x49, 0x8b, 0x01, 0x4c, 0x8d, 0x44, 0x24, 0x40, 0x48},
        {0x40, 0x53, 0x55, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xec, 0x10},
        {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57},
    };
/// Models are recorded only after this many frames on the feature's renderer, and once their draw's two helpers
/// have set up their static data (the game's compiler does not make that safe for two threads at once): each sets
/// bit 0 of its guard, then fills its data. FUN_1403282e0's (the material layers' constants) first runs at the first
/// model drawn with its own constants, which can come later than any number of frames; FUN_140262d50's runs early.
/// Until both bits are set the model passes are drawn by the game, which sets them.
static constexpr uint64_t WARM_UP_FRAMES = 300;
static constexpr uint32_t STATIC_GUARD_RVAS[] = {0xdc0e14, 0xdc0c60};
/// Fewer batches than this per recorder are not worth waking a thread for.
static constexpr size_t MIN_BATCHES_PER_RECORDER = 8;
/// What a model batch costs to record besides its items, in items: measured at 600 m (2026-12-18), a batch takes
/// about 0.0012 ms and an item about 0.0002 ms.
static constexpr uint64_t BATCH_COST_IN_ITEMS = 6;
/// The fewest batches, items and the like the arrays that note a pass are made room for.
static constexpr size_t NOTED_MINIMUM = 1024;
/// The render queue's lists, as the runner reads them: one list head per pass (8 bytes each, from +0, passes 0-6;
/// +0x38 is the runner's bit mask of sorted passes), and in each item its mask (+0x08, uint32), its handler (+0x18)
/// and the next item (+0x28). A handler's draw is its vtable's fourth function.
static constexpr int32_t QUEUE_PASSES = WSMOD_RENDER_QUEUE_PASSES;
static constexpr size_t ITEM_MASK = 0x08;
static constexpr size_t ITEM_HANDLER = 0x18;
static constexpr size_t ITEM_NEXT = 0x28;
static constexpr size_t HANDLER_DRAW_SLOT = 3;

/// FUN_1407c2170: draws pass `pass` of the render queue `queue`, the items whose mask has a bit of `mask`. Returns an
/// HRESULT.
typedef uint64_t PassRun(void* queue, int32_t pass, uint32_t mask);
/// A handler's draw: draws `count` items of pass `pass` (`items`, which the runner reuses for the next batch).
/// `previous` is the first item of the batch before when it had the same handler, else nullptr: the draw then skips
/// state that batch set already; with nullptr it sets everything. Returns an HRESULT.
typedef uint64_t BatchDraw(void* handler, int32_t pass, uint32_t mask, void* const* items, uint64_t count,
                           void* previous);

// declared through the types, so the compiler checks that the detours match the functions they replace
static PassRun pass_run_detour;
static BatchDraw batch_0_detour;
static BatchDraw batch_1_detour;
static BatchDraw batch_2_detour;
static BatchDraw batch_3_detour;
static BatchDraw batch_4_detour;
static BatchDraw batch_5_detour;

static PassRun* g_real_pass_run;
static BatchDraw* g_real_batch_draws[BATCH_KINDS];

/// One batch that the runner asked a handler to draw.
typedef struct {
    size_t kind; ///< Which handler's draw (an index into BATCH_DRAW_RVAS).
    void* handler;
    int32_t pass;
    uint32_t mask;
    size_t first_item; ///< Its items, in g_items.
    uint64_t count;
    void* previous;
} BatchCall;

/// The thread whose batches are being noted (the one running the model pass), or 0.
static DWORD g_noting_thread;
static BatchCall* g_batches;
static size_t g_batch_count;
static size_t g_batch_capacity;
static void** g_items;
static size_t g_item_count;
static size_t g_item_capacity;
/// The first batch that the recorders' runs count from.
static size_t g_batch_base;

static bool g_census;
static WSModRecordCost g_main_cost = {.forks = "model passes", .calls = "batches"};
static WSModRecordCost g_shadow_cost = {.forks = "shadow passes", .calls = "batches"};

/// How a pass is recorded.
typedef enum {
    /// The models' batches when they come in one run, in order, on the thread that renders and the recording
    /// threads; the other handlers' before and after them on the thread that renders.
    RECORD_MODEL_RUN,
    /// The models' batches, wherever they are among the others, on the thread that renders and the recording
    /// threads; the other handlers' drawn here first. Only for a pass whose result does not depend on the order of
    /// its draws: the shadow map's (depth only, the nearest depth wins).
    RECORD_ANY_ORDER,
} PassWay;

/// A pass that is recorded.
typedef struct {
    uint32_t site; ///< Where the runner's call returns to.
    int32_t pass;
    PassWay way;
    WSModRecordCost* cost;
} RecordedPass;

static const RecordedPass RECORDED_PASSES[] = {
        {.site = MAIN_PASS_SITE, .pass = 0, .way = RECORD_MODEL_RUN, .cost = &g_main_cost},
        {.site = SHADOW_PASS_SITE, .pass = 0, .way = RECORD_ANY_ORDER, .cost = &g_shadow_cost},
    };

/// Set once a handler whose draw is not noted has been logged.
static bool g_said_unknown_handler;

/// The pointer at `at`.
///
/// @param at  Where the pointer is.
/// @return The pointer.
static const uint8_t* pointer_at(const uint8_t* at) {
    const uint8_t* value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// The model draw's offscreen branch (FUN_1403283c0, build 16042): in pass 0, when the handler's owner (handler +0x10)
/// has bit 0 of +0x570 set and the batch's first item is of kind 1, it pushes the renderer's render-target state
/// (slots 63 and 64), draws into targets of its own, and pops it (slots 84, 69, 68). Those stacks are lists linked
/// through the renderer (+0x2190, +0x2198) that a copy shares with the game's renderer, and slot 84 touches shared
/// render targets and a global counter: on a copy they corrupt the game's lists (a crash later, in its render-target
/// code). Such a batch is drawn by the game on the thread that renders. The kind: the first item's submesh entry
/// (item +0x40) has an index (u16 at +0x16) into the model's (item +0x30) entries (+0x450, 0x60 bytes each), whose
/// byte at +0x58 indexes the int table at the helper object's (PTR_140c65688) +0x450.
static constexpr uint32_t HELPER_POINTER_RVA = 0xc65688;
static constexpr size_t HELPER_KIND_TABLE = 0x450;
static constexpr size_t HANDLER_OWNER = 0x10;
static constexpr size_t OWNER_FLAGS = 0x570;
static constexpr size_t ITEM_MODEL = 0x30;
static constexpr size_t ITEM_SUBMESH = 0x40;
static constexpr size_t SUBMESH_INDEX = 0x16;
static constexpr size_t MODEL_ENTRIES = 0x450;
static constexpr size_t ENTRY_SIZE = 0x60;
static constexpr size_t ENTRY_KIND = 0x58;
static constexpr int32_t OFFSCREEN_KIND = 1;

static bool g_said_offscreen;

/// Whether the model draw takes its offscreen branch for noted batch `b` (see above). When the owner's flag is set but
/// what the kind is read from is missing, it says yes: drawn by the game, as it would have been.
///
/// @param b  The noted batch.
/// @return True if the game must draw it on the thread that renders.
static bool draws_offscreen(const BatchCall* b) {
    if (b->kind != MODEL_KIND || b->pass != 0 || b->count == 0) {
        return false;
    }
    const uint8_t* owner = pointer_at((const uint8_t*)b->handler + HANDLER_OWNER);
    if (!owner || (owner[OWNER_FLAGS] & 1) == 0) {
        return false;
    }
    const uint8_t* item = g_items[b->first_item];
    const uint8_t* model = item ? pointer_at(item + ITEM_MODEL) : nullptr;
    const uint8_t* submesh = item ? pointer_at(item + ITEM_SUBMESH) : nullptr;
    const uint8_t* entries = model ? pointer_at(model + MODEL_ENTRIES) : nullptr;
    const uint8_t* const* helper = wsmod_game_image_rva_to_ptr(HELPER_POINTER_RVA, sizeof(void*));
    const uint8_t* table = helper && *helper ? pointer_at(*helper + HELPER_KIND_TABLE) : nullptr;
    if (!submesh || !entries || !table) {
        return true;
    }
    uint16_t index;
    memcpy(&index, submesh + SUBMESH_INDEX, sizeof index);
    const uint8_t kind = entries[(size_t)index * ENTRY_SIZE + ENTRY_KIND];
    int32_t value;
    memcpy(&value, table + (size_t)kind * sizeof value, sizeof value);
    return value == OFFSCREEN_KIND;
}

/// Logs, once, that batches of the offscreen branch were drawn on the thread that renders.
///
/// @param how  What was drawn there, for the log.
static void say_offscreen(const char* how) {
    if (!g_said_offscreen) {
        g_said_offscreen = true;
        wsmod_log("parallel_draws: a model batch draws into targets of its own (the model draw's offscreen branch): "
                  "%s (logged once)", how);
    }
}

/// Whether every batch the runner will draw for `pass` (its items whose mask has a bit of `mask`) has a handler whose
/// draw is one of BATCH_DRAW_RVAS. A batch of any other handler would be drawn at once, inside the runner, ahead of
/// every noted batch: such a pass is drawn as it was. Consecutive items mostly share a handler, which is looked at
/// once.
///
/// @param queue  The render queue.
/// @param pass   The pass the runner is asked for.
/// @param mask   The mask it is asked for.
/// @return True if every batch's draw is noted; false for an unknown handler or a pass outside 0-6.
static bool handlers_known(const uint8_t* queue, const int32_t pass, const uint32_t mask) {
    if (pass < 0 || pass >= QUEUE_PASSES) {
        return false;
    }
    const uint8_t* checked = nullptr;
    for (const uint8_t* item = pointer_at(queue + (size_t)pass * 8); item; item = pointer_at(item + ITEM_NEXT)) {
        uint32_t item_mask;
        memcpy(&item_mask, item + ITEM_MASK, sizeof item_mask);
        const uint8_t* handler = pointer_at(item + ITEM_HANDLER);
        if ((item_mask & mask) == 0 || handler == checked) {
            continue;
        }
        const uint8_t* vtable = pointer_at(handler);
        const uint32_t draw = wsmod_game_image_rva_of(pointer_at(vtable + HANDLER_DRAW_SLOT * sizeof(void*)));
        bool known = false;
        for (size_t k = 0; k < BATCH_KINDS && !known; k++) {
            known = draw == BATCH_DRAW_RVAS[k];
        }
        if (!known) {
            if (!g_said_unknown_handler) {
                g_said_unknown_handler = true;
                wsmod_log("parallel_draws: pass %d has batches of a handler whose draw is not known (RVA 0x%x), so "
                          "such a pass is drawn as before", pass, draw);
            }
            return false;
        }
        checked = handler;
    }
    return true;
}

/// The noted model batches of a RECORD_ANY_ORDER pass, recorded: their indices in g_batches.
static size_t* g_models;
static size_t g_model_count;
static size_t g_model_capacity;

/// Draws noted batch `index` on the calling thread, given its `previous` only when `drawn_before` (the batch drawn
/// just before on this context) is the one the runner drew before it: otherwise as the first of its pass.
///
/// @param index         The batch, in g_batches.
/// @param drawn_before  The batch drawn just before on this context, or SIZE_MAX for none.
static void draw_batch(const size_t index, const size_t drawn_before) {
    const BatchCall* b = &g_batches[index];
    void* previous = index > 0 && drawn_before == index - 1 ? b->previous : nullptr;
    (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count, previous);
}

/// Draws the noted batches from `first` to before `end` here, on the immediate context, as the runner would have.
///
/// @param first  The first batch, in g_batches.
/// @param end    The one after the last.
static void draw_batches(const size_t first, const size_t end) {
    for (size_t i = first; i < end; i++) {
        const BatchCall* b = &g_batches[i];
        (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count,
                                          b->previous);
    }
}

/// A handler's draw while the model pass runs on this thread: notes the batch (copying its items, as the runner
/// reuses their array) instead of drawing it. With no memory to note it, draws the batches noted so far and this one
/// here, in the runner's order, and notes no more this pass.
///
/// @param kind      Which handler's draw (an index into BATCH_DRAW_RVAS).
/// @param handler   The handler.
/// @param pass      The pass.
/// @param mask      The runner's mask.
/// @param items     The batch's items (the runner's array).
/// @param count     How many.
/// @param previous  The first item of the batch before when it had the same handler, else nullptr.
/// @return 0 when noted (the HRESULT for success), else what the game's draw returns.
static uint64_t note_batch(const size_t kind, void* handler, const int32_t pass, const uint32_t mask,
                           void* const* items, const uint64_t count, void* previous) {
    if (g_noting_thread == GetCurrentThreadId()) {
        if (wsmod_array_reserve((void**)&g_batches, &g_batch_capacity, g_batch_count + 1, sizeof *g_batches,
                                NOTED_MINIMUM) &&
            wsmod_array_reserve((void**)&g_items, &g_item_capacity, g_item_count + count, sizeof *g_items,
                                NOTED_MINIMUM)) {
            memcpy(&g_items[g_item_count], items, count * sizeof *items);
            const BatchCall noted = {
                    .kind = kind, .handler = handler, .pass = pass, .mask = mask, .first_item = g_item_count,
                    .count = count, .previous = previous,
                };
            g_batches[g_batch_count++] = noted;
            g_item_count += count;
            return 0;
        }
        g_noting_thread = 0;
        draw_batches(0, g_batch_count);
        g_batch_count = 0;
        g_item_count = 0;
    }
    return g_real_batch_draws[kind](handler, pass, mask, items, count, previous);
}

/// Replacement for handler draw FUN_1403283c0 (models) (BATCH_DRAW_RVAS[0]): note_batch.
///
/// @param handler   The handler.
/// @param pass      The pass.
/// @param mask      The runner's mask.
/// @param items     The batch's items.
/// @param count     How many.
/// @param previous  The first item of the batch before when it had the same handler, else nullptr.
/// @return 0 when noted, else what the game's draw returns.
static uint64_t batch_0_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(0, handler, pass, mask, items, count, previous);
}

/// Replacement for handler draw FUN_14032abb0 (BATCH_DRAW_RVAS[1]): note_batch.
///
/// @param handler   The handler.
/// @param pass      The pass.
/// @param mask      The runner's mask.
/// @param items     The batch's items.
/// @param count     How many.
/// @param previous  The first item of the batch before when it had the same handler, else nullptr.
/// @return 0 when noted, else what the game's draw returns.
static uint64_t batch_1_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(1, handler, pass, mask, items, count, previous);
}

/// Replacement for handler draw FUN_14032af00 (BATCH_DRAW_RVAS[2]): note_batch.
///
/// @param handler   The handler.
/// @param pass      The pass.
/// @param mask      The runner's mask.
/// @param items     The batch's items.
/// @param count     How many.
/// @param previous  The first item of the batch before when it had the same handler, else nullptr.
/// @return 0 when noted, else what the game's draw returns.
static uint64_t batch_2_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(2, handler, pass, mask, items, count, previous);
}

/// Replacement for handler draw FUN_14032c4d0 (BATCH_DRAW_RVAS[3]): note_batch.
///
/// @param handler   The handler.
/// @param pass      The pass.
/// @param mask      The runner's mask.
/// @param items     The batch's items.
/// @param count     How many.
/// @param previous  The first item of the batch before when it had the same handler, else nullptr.
/// @return 0 when noted, else what the game's draw returns.
static uint64_t batch_3_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(3, handler, pass, mask, items, count, previous);
}

/// Replacement for handler draw FUN_14032c620 (BATCH_DRAW_RVAS[4]): note_batch.
///
/// @param handler   The handler.
/// @param pass      The pass.
/// @param mask      The runner's mask.
/// @param items     The batch's items.
/// @param count     How many.
/// @param previous  The first item of the batch before when it had the same handler, else nullptr.
/// @return 0 when noted, else what the game's draw returns.
static uint64_t batch_4_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(4, handler, pass, mask, items, count, previous);
}

/// Replacement for handler draw FUN_1402d2ba0 (BATCH_DRAW_RVAS[5]): note_batch.
///
/// @param handler   The handler.
/// @param pass      The pass.
/// @param mask      The runner's mask.
/// @param items     The batch's items.
/// @param count     How many.
/// @param previous  The first item of the batch before when it had the same handler, else nullptr.
/// @return 0 when noted, else what the game's draw returns.
static uint64_t batch_5_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(5, handler, pass, mask, items, count, previous);
}

/// Records the noted model batches from `first` to before `end` (counted from g_batch_base). The first has no batch
/// before it on this thread's context, so it is drawn as the first of its pass (no `previous`): it sets everything.
///
/// @param first  The first batch, counted from g_batch_base.
/// @param end    The one after the last.
static void record_batches(const size_t first, const size_t end) {
    for (size_t i = first; i < end; i++) {
        const BatchCall* b = &g_batches[g_batch_base + i];
        (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count,
                                          i == first ? nullptr : b->previous);
    }
}

/// A model batch's weight for work_plan: its items, and what the batch itself costs (counted from g_batch_base).
///
/// @param index    The batch, counted from g_batch_base.
/// @param context  Unused (nullptr).
/// @return Its items plus BATCH_COST_IN_ITEMS.
static uint64_t batch_weight(const size_t index, [[maybe_unused]] const void* context) {
    return g_batches[g_batch_base + index].count + BATCH_COST_IN_ITEMS;
}

/// How many recorders `count` model batches are worth (work_plan); 1 until the renderer has loaded its default vertex
/// shader (wsmod_game_renderer_shaders_loaded).
///
/// @param count      The model batches.
/// @param available  The recorders there are.
/// @return The recorders to share them among; 1 to draw them here.
static size_t batch_recorders(const size_t count, const size_t available) {
    return wsmod_game_renderer_shaders_loaded() ? wsmod_work_recorders(count, MIN_BATCHES_PER_RECORDER, available) : 1;
}

/// Draws the noted batches of a RECORD_MODEL_RUN pass in the runner's order: other handlers' batches before the
/// models' here, the models' recorded on the recorders and played back, other handlers' batches after them here.
/// When another handler's batch comes between two of the models', or there are too few to share out, all are drawn
/// here.
///
/// @param cost  The pass's sums for debug_log_cost.
static void draw_model_run(WSModRecordCost* cost) {
    size_t first = 0;
    while (first < g_batch_count && g_batches[first].kind != MODEL_KIND) {
        first++;
    }
    size_t end = first;
    while (end < g_batch_count && g_batches[end].kind == MODEL_KIND) {
        end++;
    }
    size_t later = end;
    while (later < g_batch_count && g_batches[later].kind != MODEL_KIND) {
        later++;
    }
    bool offscreen = false;
    for (size_t i = first; i < end && !offscreen; i++) {
        offscreen = draws_offscreen(&g_batches[i]);
    }
    if (offscreen) {
        say_offscreen("its pass is drawn by the game on the thread that renders");
    }
    const size_t recorders = batch_recorders(end - first, wsmod_recorders_count());
    if (offscreen || later != g_batch_count || recorders < 2 ||
        !wsmod_d3d11_recording_allowed(wsmod_game_renderer_context())) {
        draw_batches(0, g_batch_count);
        return;
    }
    draw_batches(0, first);
    g_batch_base = first;
    WSModForkReport report;
    if (!wsmod_recorders_fork(end - first, recorders, record_batches, batch_weight, nullptr, &report)) {
        wsmod_game_renderer_give_up("a command list of the models could not be finished");
    }
    wsmod_record_cost_add(cost, &report);
    draw_batches(end, g_batch_count);
}

/// Records the model batches from `first` to before `end` of g_models (a recorder's run of them).
///
/// @param first  The first, an index into g_models.
/// @param end    The one after the last.
static void record_models(const size_t first, const size_t end) {
    size_t drawn_before = SIZE_MAX;
    for (size_t i = first; i < end; i++) {
        draw_batch(g_models[i], drawn_before);
        drawn_before = g_models[i];
    }
}

/// A batch of g_models' weight for work_plan, as batch_weight.
///
/// @param index    The batch, an index into g_models.
/// @param context  Unused (nullptr).
/// @return Its items plus BATCH_COST_IN_ITEMS.
static uint64_t model_weight(const size_t index, [[maybe_unused]] const void* context) {
    return g_batches[g_models[index]].count + BATCH_COST_IN_ITEMS;
}

/// Draws the noted batches of a RECORD_ANY_ORDER pass: the other handlers' here first, in the runner's order, then
/// the models' recorded on the thread that renders and the recording threads and played back; all here when they are
/// too few to share out or a listener needs the pass on the immediate context.
///
/// @param cost  The pass's sums for debug_log_cost.
static void draw_any_order(WSModRecordCost* cost) {
    g_model_count = 0;
    const bool room = wsmod_array_reserve((void**)&g_models, &g_model_capacity, g_batch_count, sizeof *g_models,
                                          NOTED_MINIMUM);
    for (size_t i = 0; room && i < g_batch_count; i++) {
        if (g_batches[i].kind == MODEL_KIND && !draws_offscreen(&g_batches[i])) {
            g_models[g_model_count++] = i;
        }
    }
    const size_t recorders = room ? batch_recorders(g_model_count, wsmod_recorders_count()) : 1;
    if (recorders < 2 || !wsmod_d3d11_recording_allowed(wsmod_game_renderer_context())) {
        draw_batches(0, g_batch_count);
        return;
    }
    size_t drawn_before = SIZE_MAX;
    for (size_t i = 0; i < g_batch_count; i++) {
        if (g_batches[i].kind != MODEL_KIND || draws_offscreen(&g_batches[i])) {
            if (g_batches[i].kind == MODEL_KIND) {
                say_offscreen("the batch is drawn by the game on the thread that renders");
            }
            draw_batch(i, drawn_before);
            drawn_before = i;
        }
    }
    WSModForkReport report;
    if (!wsmod_recorders_fork(g_model_count, recorders, record_models, model_weight, nullptr, &report)) {
        wsmod_game_renderer_give_up("a command list of the shadow map could not be finished");
    }
    wsmod_record_cost_add(cost, &report);
}

/// The recorded pass that the runner's call from `site` for `pass` is, or nullptr.
///
/// @param site  Where the runner's call returns to, as an RVA.
/// @param pass  The pass it runs.
/// @return The entry of RECORDED_PASSES, or nullptr.
static const RecordedPass* recorded_pass(const uint32_t site, const int32_t pass) {
    for (size_t i = 0; i < sizeof RECORDED_PASSES / sizeof RECORDED_PASSES[0]; i++) {
        if (RECORDED_PASSES[i].site == site && RECORDED_PASSES[i].pass == pass) {
            return &RECORDED_PASSES[i];
        }
    }
    return nullptr;
}

/// Whether the model draw's helpers have set up their static data (STATIC_GUARD_RVAS).
///
/// @return True once bit 0 of both guards is set.
static bool statics_ready() {
    for (size_t i = 0; i < sizeof STATIC_GUARD_RVAS / sizeof STATIC_GUARD_RVAS[0]; i++) {
        const volatile uint8_t* guard = wsmod_game_image_rva_to_ptr(STATIC_GUARD_RVAS[i], 1);
        if (!guard || (*guard & 1) == 0) {
            return false;
        }
    }
    return true;
}

/// Whether passes can be recorded now: the renderer records, there is a recording thread, the warm-up frames have
/// passed and the model draw's static data is set up.
///
/// @return True if they can.
static bool passes_recordable() {
    return wsmod_game_renderer_recording() && wsmod_recorders_count() > 1 &&
        wsmod_game_renderer_frames() >= WARM_UP_FRAMES && statics_ready();
}

/// Replacement for the render queue's pass runner: for a recorded pass, runs it with the handlers' draws only noted,
/// then draws them its way; every other pass as it was. Counts each for debug_log_passes.
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items: those whose mask has a bit of it.
/// @return The game's runner's result (an HRESULT).
static uint64_t pass_run_detour(void* queue, const int32_t pass, const uint32_t mask) {
    const uint32_t site = wsmod_game_image_rva_of(__builtin_return_address(0));
    const int64_t start = g_census ? wsmod_clock_ticks() : 0;
    const RecordedPass* recorded = recorded_pass(site, pass);
    uint64_t result;
    if (recorded && passes_recordable() && handlers_known(queue, pass, mask)) {
        g_batch_count = 0;
        g_item_count = 0;
        g_noting_thread = GetCurrentThreadId();
        result = g_real_pass_run(queue, pass, mask);
        g_noting_thread = 0;
        if (recorded->way == RECORD_MODEL_RUN) {
            draw_model_run(recorded->cost);
        }
        else {
            draw_any_order(recorded->cost);
        }
    }
    else {
        result = g_real_pass_run(queue, pass, mask);
    }
    if (g_census) {
        wsmod_pass_census_add(site, queue, pass, mask, wsmod_clock_ticks() - start);
    }
    return result;
}

/// Checks the bytes of the runner and of each handler's draw.
bool wsmod_render_queue_known() {
    if (!wsmod_game_image_matches(PASS_RUN_RVA, PASS_RUN_BYTES, sizeof PASS_RUN_BYTES)) {
        return false;
    }
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        if (!wsmod_game_image_matches(BATCH_DRAW_RVAS[i], BATCH_DRAW_BYTES[i], sizeof BATCH_DRAW_BYTES[i])) {
            return false;
        }
    }
    return true;
}

/// Sets the cost and census flags, then hooks each handler's draw and last the runner.
bool wsmod_render_queue_install(const bool log_cost, const bool census) {
    g_main_cost.on = log_cost;
    g_shadow_cost.on = log_cost;
    g_census = census;
    BatchDraw* const detours[BATCH_KINDS] = {
            batch_0_detour, batch_1_detour, batch_2_detour, batch_3_detour, batch_4_detour, batch_5_detour,
        };
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        if (!wsmod_hook_install(BATCH_DRAW_RVAS[i], (void*)detours[i], (void**)&g_real_batch_draws[i])) {
            return false;
        }
    }
    return wsmod_hook_install(PASS_RUN_RVA, (void*)pass_run_detour, (void**)&g_real_pass_run);
}
