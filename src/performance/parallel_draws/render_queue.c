// render_queue.c - noting the render queue's batches and recording the model pass (see render_queue.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "render_queue.h"

#include "building.h"
#include "game_renderer.h"
#include "pass_census.h"
#include "record_cost.h"
#include "recorders.h"
#include "work_plan.h"

#include "../../platform/clock.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/game/model_layout.h"
#include "../../platform/game/pass_run.h"
#include "../../platform/game/render_sort.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/array.h"
#include "../../utils/interval.h"
#include "../../utils/fields.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// The passes that are recorded, each by the call that runs it (where it returns to) and its number: pass 0 of the
/// main scene (FUN_14035ff70), and pass 0 of the shadow map's view.
static constexpr uint32_t MAIN_PASS_SITE = 0x360368;
/// The handlers' draws (the fourth function of each handler's vtable): the five of the model renderer's handlers (its
/// objects at +0x5d0 to +0x630), models (FUN_1403283c0) first, and the buildings' (FUN_1402d2ba0: the game's
/// "interiors", with shaders of their own). Only the models' and the buildings' are recorded on other threads; the
/// others are noted too, to keep the runner's order.
static constexpr size_t BATCH_KINDS = 6;
static constexpr size_t MODEL_KIND = 0;
static constexpr size_t BUILDING_KIND = 5;
static constexpr uint32_t BATCH_DRAW_RVAS[BATCH_KINDS] = {
        WSMOD_MODEL_DRAW_RVA, 0x32abb0, 0x32af00, 0x32c4d0, 0x32c620, 0x2d2ba0,
    };
static constexpr uint8_t BATCH_DRAW_BYTES[BATCH_KINDS][16] = {
        {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56},
        {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48},
        {0x4c, 0x8b, 0xdc, 0x55, 0x53, 0x56, 0x57, 0x41, 0x55, 0x41, 0x57, 0x49, 0x8d, 0xab, 0x48, 0xfa},
        {0x48, 0x81, 0xec, 0xf8, 0x00, 0x00, 0x00, 0x49, 0x8b, 0x01, 0x4c, 0x8d, 0x44, 0x24, 0x40, 0x48},
        {0x40, 0x53, 0x55, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xec, 0x10},
        {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57},
    };
/// Models are recorded only once their draw's two helpers have set up their static data (the game's compiler does
/// not make that safe for two threads at once): each sets bit 0 of its guard, then fills its data. FUN_1403282e0's
/// (the material layers' constants) first runs at the first model drawn with its own constants; FUN_140262d50's runs
/// early. Until both bits are set the model passes are drawn by the game on the thread that renders, which sets them,
/// and a pass is recorded only after one drawn that way has returned. (A wait of 300 frames that stood in for this
/// check before it was written kept the models on the main thread for the first ~5 s in the world.)
static constexpr uint32_t STATIC_GUARD_RVAS[] = {0xdc0e14, 0xdc0c60};
/// The same for the buildings' draw (FUN_1402d8010): until it is set they are drawn on the thread that renders.
static constexpr uint32_t BUILDING_GUARD_RVA = 0xdc0c68;
/// Fewer batches than this per recorder are not worth waking a thread for.
static constexpr size_t MIN_BATCHES_PER_RECORDER = 8;
/// What a model batch costs to record besides its items, in items: measured at 600 m (2026-12-18), a batch takes
/// about 0.0012 ms and an item about 0.0002 ms.
static constexpr uint64_t BATCH_COST_IN_ITEMS = 6;
/// The same for a building's, which always sets everything: about twice a model batch (a profile, 2026-12-25).
static constexpr uint64_t BUILDING_COST_IN_ITEMS = 13;
/// The fewest batches, items and the like the arrays that note a pass are made room for.
static constexpr size_t NOTED_MINIMUM = 1024;

/// A handler's draw: draws `count` items of pass `pass` (`items`, which the runner reuses for the next batch).
/// `previous` is the first item of the batch before when it had the same handler, else nullptr: the draw then skips
/// state that batch set already; with nullptr it sets everything. Returns an HRESULT.
typedef uint64_t BatchDraw(void* handler, int32_t pass, uint32_t mask, void* const* items, uint64_t count,
                           void* previous);

// declared through the types, so the compiler checks that the detours match the functions they replace
static WSModPassDrawer draw_pass;
static BatchDraw batch_0_detour;
static BatchDraw batch_1_detour;
static BatchDraw batch_2_detour;
static BatchDraw batch_3_detour;
static BatchDraw batch_4_detour;
static BatchDraw batch_5_detour;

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
    int8_t recordable; ///< recordable's answer, once it has been asked (-1 before).
} BatchCall;

/// The thread whose batches are being noted (the one running the model pass), or 0.
static DWORD g_noting_thread;
/// Whether the pass whose batches are being noted is left unsorted (its RecordedPass's `sorted` is false).
static bool g_noting_unsorted;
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

/// wsmod\parallel_buildings_off is there: the buildings are drawn on the thread that renders (to compare).
static WSModFileSwitch g_buildings_switch;
/// Whether buildings are recorded in the pass being drawn.
static bool g_record_buildings;

/// Where a recorded pass's time goes, summed for debug_log_passes (only the thread that renders writes it).
typedef struct {
    uint64_t calls; ///< runs of the pass, recorded or not
    int64_t total_ticks; ///< the whole call of the runner, as the census times it
    int64_t check_ticks; ///< handlers_known's walk over the pass's items
    int64_t runner_ticks; ///< the game's runner, noting the batches instead of drawing them (its sort included)
    int64_t sort_ticks; ///< the game's sort of the pass, inside the runner
    uint64_t sorts; ///< calls in which the runner asked for the pass to be sorted (and it was, or was left as it is)
    uint64_t batches; ///< batches noted
    uint64_t items; ///< items noted
    int64_t here_ticks; ///< batches drawn here, on the thread that renders (other handlers', and models not recorded)
    uint64_t here_batches;
    uint64_t here_items;
    int64_t fork_ticks; ///< the models' batches recorded on the recorders and played back
    uint64_t unrecorded; ///< calls drawn as they were (not recordable now, or an unknown handler)
    WSModInterval interval;
} PassPieces;

static PassPieces g_main_pieces;
static PassPieces g_shadow_pieces;
/// The pieces of the recorded pass running now, while the census is on; else nullptr.
static PassPieces* g_pieces;

/// How a pass is recorded.
typedef enum {
    /// In the runner's order: each run of batches that can be recorded (recordable: models' and buildings') recorded
    /// on the thread that renders and the recording threads and played back, the others drawn here in their places
    /// between the runs.
    RECORD_MODEL_RUN,
    /// The batches that can be recorded, wherever they are among the others, on the thread that renders and the
    /// recording threads; the others drawn here first. Only for a pass whose result does not depend on the order of
    /// its draws: the shadow map's (depth only, the nearest depth wins).
    RECORD_ANY_ORDER,
} PassWay;

/// A pass that is recorded.
typedef struct {
    uint32_t site; ///< Where the runner's call returns to.
    int32_t pass;
    PassWay way;
    WSModRecordCost* cost;
    PassPieces* pieces; ///< where its time goes, for debug_log_passes
    /// Whether it is sorted. The shadow map's pass is not: it writes only depth, the nearest wins in any order, and
    /// its items batch little even sorted (~1.7 items a batch). In a city, not sorting it took ~1.1 ms off the main
    /// thread a frame and added ~0.4 ms of recording (~2,800 batches instead of ~1,700); the GPU's load did not
    /// change (measured 2026-12-19).
    bool sorted;
} RecordedPass;

static const RecordedPass RECORDED_PASSES[] = {
        {
            .site = MAIN_PASS_SITE, .pass = 0, .way = RECORD_MODEL_RUN, .cost = &g_main_cost,
            .pieces = &g_main_pieces, .sorted = true,
        },
        {
            .site = WSMOD_SHADOW_PASS_SITE, .pass = 0, .way = RECORD_ANY_ORDER, .cost = &g_shadow_cost,
            .pieces = &g_shadow_pieces, .sorted = false,
        },
    };

/// Set once a handler whose draw is not noted has been logged.
static bool g_said_unknown_handler;

/// The model draw's offscreen branch (FUN_1403283c0, build 16042): in pass 0, when the handler's owner (handler +0x10)
/// has bit 0 of +0x570 set and the batch's first item is of kind 1, it pushes the renderer's render-target state
/// (slots 63 and 64), draws into targets of its own, and pops it (slots 84, 69, 68). Those stacks are lists linked
/// through the renderer (+0x2190, +0x2198) that a copy shares with the game's renderer, and slot 84 touches shared
/// render targets and a global counter: on a copy they corrupt the game's lists (a crash later, in its render-target
/// code). Such a batch is drawn by the game on the thread that renders. The kind: the first item's submesh entry
/// (item +0x40) has an index (u16 at +0x16) into the model's (item +0x30) entries (+0x450, 0x60 bytes each), whose
/// byte at +0x58 indexes the int table at the helper object's (PTR_140c65688) +0x450.
static constexpr uint32_t HELPER_POINTER_RVA = 0xc65688;
/// The helper's pointer (PTR_140c65688), found at install.
static const uint8_t* const* g_helper;
static constexpr size_t HELPER_KIND_TABLE = 0x450;
static constexpr size_t HANDLER_OWNER = 0x10;
static constexpr size_t OWNER_FLAGS = 0x570;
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
static bool works_out_offscreen(const BatchCall* b) {
    if (b->kind != MODEL_KIND || b->pass != 0 || b->count == 0) {
        return false;
    }
    const uint8_t* owner = wsmod_pointer_at((const uint8_t*)b->handler + HANDLER_OWNER);
    if (!owner || (owner[OWNER_FLAGS] & 1) == 0) {
        return false;
    }
    const uint8_t* item = g_items[b->first_item];
    const uint8_t* model = item ? wsmod_pointer_at(item + WSMOD_RENDER_ITEM_MODEL) : nullptr;
    const uint8_t* submesh = item ? wsmod_pointer_at(item + WSMOD_RENDER_ITEM_SUBMESH) : nullptr;
    const uint8_t* entries = model ? wsmod_pointer_at(model + MODEL_ENTRIES) : nullptr;
    const uint8_t* table = g_helper && *g_helper ? wsmod_pointer_at(*g_helper + HELPER_KIND_TABLE) : nullptr;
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

/// Logs, once, that a batch of the offscreen branch was drawn on the thread that renders.
static void say_offscreen() {
    if (!g_said_offscreen) {
        g_said_offscreen = true;
        wsmod_log("parallel_draws: a model batch draws into targets of its own (the model draw's offscreen branch): "
                  "the game draws such a batch on the thread that renders, the others are recorded (logged once)");
    }
}

/// Whether noted batch `b` can be recorded on another thread: a model batch that does not take the model draw's
/// offscreen branch (logged once when one does), or a building that is not still being loaded (building.h).
///
/// @param b  The noted batch.
/// @return True if it can.
static bool works_out_recordable(const BatchCall* b) {
    if (b->kind == BUILDING_KIND) {
        return g_record_buildings && b->count > 0 && !wsmod_building_loading(g_items[b->first_item]);
    }
    if (b->kind != MODEL_KIND) {
        return false;
    }
    if (works_out_offscreen(b)) {
        say_offscreen();
        return false;
    }
    return true;
}

/// works_out_recordable's answer for noted batch `index`, worked out once and kept in it: a pass asks for a batch more
/// than once (the shadow pass's two loops, a run's first and last batch), and a load may be finished in between. Only
/// the thread noting the pass asks.
///
/// @param index  The batch, in g_batches.
/// @return True if it can be recorded.
static bool recordable(const size_t index) {
    BatchCall* b = &g_batches[index];
    if (b->recordable < 0) {
        b->recordable = works_out_recordable(b) ? 1 : 0;
    }
    return b->recordable != 0;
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
    if (pass < 0 || pass >= WSMOD_RENDER_QUEUE_PASSES) {
        return false;
    }
    const uint8_t* checked = nullptr;
    const uint8_t* first = wsmod_pointer_at(queue + (size_t)pass * 8);
    for (const uint8_t* item = first; item; item = wsmod_pointer_at(item + WSMOD_RENDER_ITEM_NEXT)) {
        uint32_t item_mask;
        memcpy(&item_mask, item + WSMOD_RENDER_ITEM_MASK, sizeof item_mask);
        const uint8_t* handler = wsmod_pointer_at(item + WSMOD_RENDER_ITEM_HANDLER);
        if ((item_mask & mask) == 0 || handler == checked) {
            continue;
        }
        const uint8_t* vtable = wsmod_pointer_at(handler);
        const uint8_t* draw_slot = vtable + WSMOD_RENDER_HANDLER_DRAW_SLOT * sizeof(void*);
        const uint32_t draw = wsmod_game_image_rva_of(wsmod_pointer_at(draw_slot));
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

/// The noted batches of a RECORD_ANY_ORDER pass that are recorded, models' and buildings': their indices in g_batches.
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
    const int64_t start = g_pieces ? wsmod_clock_ticks() : 0;
    for (size_t i = first; i < end; i++) {
        const BatchCall* b = &g_batches[i];
        (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count,
                                          b->previous);
        if (g_pieces) {
            g_pieces->here_items += b->count;
        }
    }
    if (g_pieces) {
        g_pieces->here_ticks += wsmod_clock_ticks() - start;
        g_pieces->here_batches += end - first;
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
                    .count = count, .previous = previous, .recordable = -1,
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

/// Records the noted batches from `first` to before `end` (counted from g_batch_base). The first has no batch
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

/// What noted batch `b` costs to record, for work_plan: its items, and what the batch itself costs.
///
/// @param b  The noted batch.
/// @return It, in items.
static uint64_t cost_in_items(const BatchCall* b) {
    return b->count + (b->kind == BUILDING_KIND ? BUILDING_COST_IN_ITEMS : BATCH_COST_IN_ITEMS);
}

/// A batch's weight for work_plan (counted from g_batch_base).
///
/// @param index    The batch, counted from g_batch_base.
/// @param context  Unused (nullptr).
/// @return cost_in_items.
static uint64_t batch_weight(const size_t index, [[maybe_unused]] const void* context) {
    return cost_in_items(&g_batches[g_batch_base + index]);
}

/// How many recorders `count` batches are worth (work_plan); 1 until the renderer has loaded its default vertex
/// shader (wsmod_game_renderer_shaders_loaded).
///
/// @param count      The batches.
/// @param available  The recorders there are.
/// @return The recorders to share them among; 1 to draw them here.
static size_t batch_recorders(const size_t count, const size_t available) {
    return wsmod_game_renderer_shaders_loaded() ? wsmod_work_recorders(count, MIN_BATCHES_PER_RECORDER, available) : 1;
}

/// Draws noted batch `index` here, on the thread that renders, as draw_batch, timing it for debug_log_passes.
///
/// @param index         The batch, in g_batches.
/// @param drawn_before  The batch drawn just before on this context, or SIZE_MAX for none.
static void draw_here(const size_t index, const size_t drawn_before) {
    const int64_t start = g_pieces ? wsmod_clock_ticks() : 0;
    draw_batch(index, drawn_before);
    if (g_pieces) {
        g_pieces->here_ticks += wsmod_clock_ticks() - start;
        g_pieces->here_batches++;
        g_pieces->here_items += g_batches[index].count;
    }
}

/// Draws the noted batches of a RECORD_MODEL_RUN pass in the runner's order: each run of batches that can be
/// recorded (recordable) is recorded on the recorders and played back; every other batch, and a run too short
/// to share out, is drawn here in its place. All are drawn here when a listener needs the pass on the immediate
/// context, and from the first run that could not be finished on (the router is gone then: a later run's recording
/// threads would all draw through the game's renderer at once). A batch drawn here after a run that was played back is
/// drawn as the first of its pass (no `previous`): the immediate context does not hold what the run's last batch set.
///
/// @param cost  The pass's sums for debug_log_cost.
static void draw_model_run(WSModRecordCost* cost) {
    bool allowed = wsmod_d3d11_recording_allowed(wsmod_game_renderer_context());
    size_t drawn_before = SIZE_MAX;
    size_t first = 0;
    while (first < g_batch_count) {
        if (!allowed || !recordable(first)) {
            draw_here(first, drawn_before);
            drawn_before = first++;
            continue;
        }
        size_t end = first + 1;
        while (end < g_batch_count && recordable(end)) {
            end++;
        }
        const size_t recorders = batch_recorders(end - first, wsmod_recorders_count());
        if (recorders < 2) {
            for (size_t i = first; i < end; i++) {
                draw_here(i, drawn_before);
                drawn_before = i;
            }
        }
        else {
            g_batch_base = first;
            WSModForkReport report;
            const int64_t start = g_pieces ? wsmod_clock_ticks() : 0;
            if (!wsmod_recorders_fork(end - first, recorders, record_batches, batch_weight, nullptr,
                                      WSMOD_FORK_ORDERED_PIECES, &report)) {
                wsmod_game_renderer_give_up("a command list of the models could not be finished");
                allowed = false; // the rest of the pass is drawn here
            }
            if (g_pieces) {
                g_pieces->fork_ticks += wsmod_clock_ticks() - start;
            }
            wsmod_record_cost_add(cost, &report);
            drawn_before = SIZE_MAX;
        }
        first = end;
    }
}

/// Records the batches from `first` to before `end` of g_models (a recorder's run of them).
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
/// @return cost_in_items.
static uint64_t model_weight(const size_t index, [[maybe_unused]] const void* context) {
    return cost_in_items(&g_batches[g_models[index]]);
}

/// Draws the noted batches of a RECORD_ANY_ORDER pass: those that cannot be recorded here first, in the runner's order,
/// then the others recorded on the thread that renders and the recording threads and played back; all here when they
/// are too few to share out or a listener needs the pass on the immediate context.
///
/// @param cost  The pass's sums for debug_log_cost.
static void draw_any_order(WSModRecordCost* cost) {
    g_model_count = 0;
    const bool room = wsmod_array_reserve((void**)&g_models, &g_model_capacity, g_batch_count, sizeof *g_models,
                                          NOTED_MINIMUM);
    for (size_t i = 0; room && i < g_batch_count; i++) {
        if (recordable(i)) {
            g_models[g_model_count++] = i;
        }
    }
    const size_t recorders = room ? batch_recorders(g_model_count, wsmod_recorders_count()) : 1;
    if (recorders < 2 || !wsmod_d3d11_recording_allowed(wsmod_game_renderer_context())) {
        draw_batches(0, g_batch_count);
        return;
    }
    size_t drawn_before = SIZE_MAX;
    const int64_t here_start = g_pieces ? wsmod_clock_ticks() : 0;
    for (size_t i = 0; i < g_batch_count; i++) {
        if (!recordable(i)) {
            draw_batch(i, drawn_before);
            drawn_before = i;
            if (g_pieces) {
                g_pieces->here_batches++;
                g_pieces->here_items += g_batches[i].count;
            }
        }
    }
    if (g_pieces) {
        g_pieces->here_ticks += wsmod_clock_ticks() - here_start;
    }
    WSModForkReport report;
    const int64_t start = g_pieces ? wsmod_clock_ticks() : 0;
    // the shadow map's depth does not depend on the order of its draws: taken in small runs as the recorders go
    if (!wsmod_recorders_fork(g_model_count, recorders, record_models, model_weight, nullptr, WSMOD_FORK_ANY_ORDER,
                              &report)) {
        wsmod_game_renderer_give_up("a command list of the shadow map could not be finished");
    }
    if (g_pieces) {
        g_pieces->fork_ticks += wsmod_clock_ticks() - start;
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

/// Whether a function of the game's has set up its static data.
///
/// @param guard_rva  Its guard.
/// @return True once bit 0 of it is set.
static bool set_up(const uint32_t guard_rva) {
    const volatile uint8_t* guard = wsmod_game_image_rva_to_ptr(guard_rva, 1);
    return guard && (*guard & 1) != 0;
}

/// Whether the model draw's helpers have set up their static data (STATIC_GUARD_RVAS).
///
/// @return True once both have.
static bool statics_ready() {
    for (size_t i = 0; i < sizeof STATIC_GUARD_RVAS / sizeof STATIC_GUARD_RVAS[0]; i++) {
        if (!set_up(STATIC_GUARD_RVAS[i])) {
            return false;
        }
    }
    return true;
}

/// Whether buildings can be recorded now: their draw's static data is set up, and the switch is not on (a change is
/// logged).
///
/// @return True if they can.
static bool buildings_recordable() {
    if (wsmod_file_switch_changed(&g_buildings_switch, GetTickCount64())) {
        wsmod_log("parallel_draws: the buildings are drawn %s", g_buildings_switch.on
                                                                        ? "on the main thread"
                                                                        : "on several threads again");
    }
    return !g_buildings_switch.on && set_up(BUILDING_GUARD_RVA);
}

/// Whether passes can be recorded now: the renderer records, there is a recording thread, and the model draw's static
/// data is set up.
///
/// @return True if they can.
static bool passes_recordable() {
    return wsmod_game_renderer_recording() && wsmod_recorders_count() > 1 && statics_ready();
}

/// The milliseconds a call that `ticks` sum to over `calls` calls.
///
/// @param ticks  The sum, in performance-counter ticks.
/// @param calls  How many calls; 0 gives 0.
/// @return Milliseconds a call.
static double ms_a_call(const int64_t ticks, const uint64_t calls) {
    return calls ? wsmod_clock_ms(ticks) / (double)calls : 0.0;
}

/// Adds one call of a recorded pass to its pieces, and every 10 seconds logs where its time went and starts again.
///
/// @param pieces  The pass's sums.
/// @param site    Where the runner's call returns to, as an RVA, for the log.
/// @param pass    The pass, for the log.
/// @param ticks   The whole call's time, in performance-counter ticks.
static void pieces_add(PassPieces* pieces, const uint32_t site, const int32_t pass, const int64_t ticks) {
    pieces->calls++;
    pieces->total_ticks += ticks;
    uint64_t elapsed_ms;
    if (!wsmod_interval_due(&pieces->interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        return;
    }
    const uint64_t n = pieces->calls;
    const uint64_t recorded = n - pieces->unrecorded;
    const int64_t known = pieces->check_ticks + pieces->runner_ticks + pieces->here_ticks + pieces->fork_ticks;
    wsmod_log("parallel_draws: pass %d from 0x%x, a call (%.0f calls/s, %llu drawn as before): %.3f ms; checking its "
              "handlers %.3f, the game's runner %.3f (%.0f batches of %.0f items noted) of which its sort %.3f (asked "
              "for in %.0f%% of calls), batches drawn here %.3f "
              "(%.0f batches, %.0f items), models recorded and played back %.3f, the rest %.3f", pass, site,
              (double)n * 1000.0 / (double)(elapsed_ms ? elapsed_ms : 1),
              (unsigned long long)pieces->unrecorded, ms_a_call(pieces->total_ticks, n),
              ms_a_call(pieces->check_ticks, n), ms_a_call(pieces->runner_ticks, n),
              recorded ? (double)pieces->batches / (double)recorded : 0.0,
              recorded ? (double)pieces->items / (double)recorded : 0.0, ms_a_call(pieces->sort_ticks, n),
              100.0 * (double)pieces->sorts / (double)n,
              ms_a_call(pieces->here_ticks, n),
              (double)pieces->here_batches / (double)n, (double)pieces->here_items / (double)n,
              ms_a_call(pieces->fork_ticks, n), ms_a_call(pieces->total_ticks - known, n));
    const WSModInterval interval = pieces->interval;
    memset(pieces, 0, sizeof *pieces);
    pieces->interval = interval;
}

/// The render queue's sort (game/render_sort's handler): leaves the list as it is when the runner of a recorded pass
/// that is not sorted calls it, on the thread noting that pass's batches (the runner still marks the pass sorted).
/// Every other call is left to the other handlers and the game.
///
/// @param context  Unused.
/// @param list     The pass's item list.
/// @param sorters  The table of comparisons.
/// @param sorter   This pass's.
/// @param pass     A pointer to the pass's number.
/// @param count    The queue's item count for the pass.
/// @return True when it leaves the list as it is.
static bool leave_unsorted(void* context, void* list, void* sorters, void* sorter, void* pass, const int64_t count) {
    (void)context;
    (void)list;
    (void)sorters;
    (void)sorter;
    (void)pass;
    (void)count;
    return g_noting_thread == GetCurrentThreadId() && g_noting_unsorted;
}

/// Draws each pass in the runner's place (game/pass_run): for a recorded pass, runs it with the handlers' draws only
/// noted, then draws them its way; every other pass as it was. Counts each for debug_log_passes.
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items: those whose mask has a bit of it.
/// @param site   Where the game's call returns to, as an RVA.
/// @return The game's runner's result (an HRESULT).
static uint64_t draw_pass(void* queue, const int32_t pass, const uint32_t mask, const uint32_t site) {
    const int64_t start = g_census ? wsmod_clock_ticks() : 0;
    const RecordedPass* recorded = recorded_pass(site, pass);
    g_pieces = g_census && recorded ? recorded->pieces : nullptr;
    uint64_t result;
    const bool recordable = recorded && passes_recordable();
    const int64_t check_start = g_pieces ? wsmod_clock_ticks() : 0;
    const bool known = recordable && handlers_known(queue, pass, mask);
    if (g_pieces) {
        g_pieces->check_ticks += wsmod_clock_ticks() - check_start;
    }
    if (known) {
        g_batch_count = 0;
        g_item_count = 0;
        g_noting_thread = GetCurrentThreadId();
        g_noting_unsorted = !recorded->sorted;
        g_record_buildings = buildings_recordable();
        const int64_t runner_start = g_pieces ? wsmod_clock_ticks() : 0;
        const WSModRenderSortTally sorts_before = wsmod_render_sort_tally();
        result = wsmod_pass_run_game(queue, pass, mask);
        if (g_pieces) {
            const WSModRenderSortTally sorts_after = wsmod_render_sort_tally();
            g_pieces->sort_ticks += sorts_after.ticks - sorts_before.ticks;
            g_pieces->sorts += sorts_after.calls - sorts_before.calls;
            g_pieces->runner_ticks += wsmod_clock_ticks() - runner_start;
            g_pieces->batches += g_batch_count;
            g_pieces->items += g_item_count;
        }
        g_noting_thread = 0;
        if (recorded->way == RECORD_MODEL_RUN) {
            draw_model_run(recorded->cost);
        }
        else {
            draw_any_order(recorded->cost);
        }
    }
    else {
        if (g_pieces) {
            g_pieces->unrecorded++;
        }
        PassPieces* pieces = g_pieces;
        g_pieces = nullptr; // the game draws it: nothing of it is timed as a piece
        result = wsmod_pass_run_game(queue, pass, mask);
        g_pieces = pieces;
    }
    if (g_census) {
        const int64_t ticks = wsmod_clock_ticks() - start;
        wsmod_pass_census_add(site, queue, pass, mask, ticks);
        if (g_pieces) {
            pieces_add(g_pieces, site, pass, ticks);
        }
    }
    g_pieces = nullptr;
    return result;
}

/// Checks the bytes of the runner, of the sort (game/render_sort) and of each handler's draw.
bool wsmod_render_queue_known() {
    if (!wsmod_pass_run_known() || !wsmod_render_sort_known()) {
        return false;
    }
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        if (!wsmod_game_image_matches(BATCH_DRAW_RVAS[i], BATCH_DRAW_BYTES[i], sizeof BATCH_DRAW_BYTES[i])) {
            return false;
        }
    }
    return true;
}

/// Sets the cost and census flags, registers the sort's handler, then adds each handler's draw to the list.
bool wsmod_render_queue_install(const bool log_cost, const bool census, WSModHookList* hooks) {
    g_main_cost.on = log_cost;
    g_shadow_cost.on = log_cost;
    g_census = census;
    (void)wsmod_file_switch_init(&g_buildings_switch, "wsmod\\parallel_buildings_off");
    g_helper = wsmod_game_image_rva_to_ptr(HELPER_POINTER_RVA, sizeof(void*));
    BatchDraw* const detours[BATCH_KINDS] = {
            batch_0_detour, batch_1_detour, batch_2_detour, batch_3_detour, batch_4_detour, batch_5_detour,
        };
    const WSModRenderSortHandler handler = {.sort = leave_unsorted};
    if (!wsmod_render_sort_handle(&handler)) {
        return false;
    }
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        wsmod_hook_list_add(hooks, BATCH_DRAW_RVAS[i], (void*)detours[i], (void**)&g_real_batch_draws[i]);
    }
    return true;
}

/// Hands the passes to draw_pass.
bool wsmod_render_queue_start() {
    return wsmod_pass_run_draw_with(draw_pass);
}
