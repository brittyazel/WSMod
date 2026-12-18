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

#include "../../platform/d3d11_hooks.h"
#include "../../platform/game_image.h"
#include "../../platform/hook.h"

#include <windows.h>

#include <stdint.h>
#include <stdlib.h>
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
/// Models are recorded only after this many frames on the feature's renderer: two of their draw's helpers set up
/// static data the first time they run, which the main thread has done by then.
static constexpr uint64_t WARM_UP_FRAMES = 300;
/// Fewer batches than this per recorder are not worth waking a thread for.
static constexpr size_t MIN_BATCHES_PER_RECORDER = 8;
/// What a model batch costs to record besides its items, in items: measured at 600 m (2026-12-18), a batch takes
/// about 0.0012 ms and an item about 0.0002 ms.
static constexpr uint64_t BATCH_COST_IN_ITEMS = 6;
/// A model item's submesh descriptor (+0x40), which the draw takes its bone count from: what a batch draws, so whether
/// a listener keeps its draws on the immediate context (shadows' characters) is learned by it.
static constexpr size_t ITEM_SUBMESH = 0x40;
/// How many submeshes are remembered (in game: under 1,000 after running through several areas), and how far a lookup
/// looks for one: past that, it counts as not known (drawn on the thread that renders), however full the table.
static constexpr size_t SUBMESHES = 16384;
static constexpr size_t SUBMESH_PROBES = 64;
/// How often a RECORD_STATIC_BESIDE pass is drawn wholly on the thread that renders, to learn its submeshes again: a
/// submesh freed and its memory reused for another (a character's where a static one was) is seen then.
static constexpr uint64_t RELEARN_MS = 5000;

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
    /// The models' batches whose draws no listener keeps on the immediate context (learned per submesh), on the
    /// recording threads, while the thread that renders draws the others in order. Only for a pass whose result
    /// does not depend on the order of its draws: the shadow map's (depth only, the nearest depth wins).
    RECORD_STATIC_BESIDE,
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
        {.site = SHADOW_PASS_SITE, .pass = 0, .way = RECORD_STATIC_BESIDE, .cost = &g_shadow_cost},
    };

/// What is known of a submesh: whether a listener kept its draws on the immediate context (as shadows keeps a
/// character's into its map); one never seen is drawn on the thread that renders, and learned.
enum { SUBMESH_UNKNOWN = 0, SUBMESH_KEPT = 1, SUBMESH_STATIC = 2 };
static const void* g_submesh_key[SUBMESHES];
static uint8_t g_submesh_state[SUBMESHES];

/// The noted batches of a RECORD_STATIC_BESIDE pass, by where they are drawn: their indices in g_batches.
static size_t* g_static;
static size_t g_static_count;
static size_t g_static_capacity;
static size_t* g_beside;
static size_t g_beside_count;
static size_t g_beside_capacity;
static uint64_t g_relearn_ms; ///< When the next RECORD_STATIC_BESIDE pass is drawn wholly here, to learn.

/// Makes room for `more` entries of `size` bytes in the array `*array`, which holds `count` of `*capacity`.
///
/// @return False if there is no memory for them.
static bool grow(void** array, size_t* capacity, const size_t count, const size_t more, const size_t size) {
    if (count + more <= *capacity) {
        return true;
    }
    size_t wanted = *capacity ? 2 * *capacity : 1024;
    while (wanted < count + more) {
        wanted *= 2;
    }
    void* grown = realloc(*array, wanted * size);
    if (!grown) {
        return false;
    }
    *array = grown;
    *capacity = wanted;
    return true;
}

/// The slot of `submesh` in the table (its own, or the empty one it would take), or SUBMESHES when neither is within
/// SUBMESH_PROBES of where it hashes.
static size_t submesh_slot(const void* submesh) {
    size_t at = ((uintptr_t)submesh >> 4) % SUBMESHES;
    for (size_t tries = 0; tries < SUBMESH_PROBES; tries++, at = (at + 1) % SUBMESHES) {
        if (g_submesh_key[at] == submesh || !g_submesh_key[at]) {
            return at;
        }
    }
    return SUBMESHES;
}

/// What is known of the submesh of batch `index` (a model batch's).
static uint8_t submesh_state(const size_t index) {
    const BatchCall* b = &g_batches[index];
    const void* submesh;
    memcpy(&submesh, (const uint8_t*)g_items[b->first_item] + ITEM_SUBMESH, sizeof submesh);
    const size_t at = submesh ? submesh_slot(submesh) : SUBMESHES;
    return at < SUBMESHES && g_submesh_key[at] == submesh ? g_submesh_state[at] : SUBMESH_UNKNOWN;
}

/// Notes whether the submesh of batch `index` (a model batch's) had its draws kept.
static void learn_submesh(const size_t index, const bool kept) {
    const BatchCall* b = &g_batches[index];
    const void* submesh;
    memcpy(&submesh, (const uint8_t*)g_items[b->first_item] + ITEM_SUBMESH, sizeof submesh);
    const size_t at = submesh ? submesh_slot(submesh) : SUBMESHES;
    if (at == SUBMESHES) {
        return; // no room near where it hashes: it stays unknown, so drawn on the thread that renders
    }
    g_submesh_key[at] = submesh;
    if (g_submesh_state[at] != SUBMESH_KEPT) {
        g_submesh_state[at] = kept ? SUBMESH_KEPT : SUBMESH_STATIC; // once kept, always kept
    }
}

/// Draws noted batch `index` on the calling thread, given its `previous` only when `drawn_before` (the batch drawn
/// just before on this context) is the one the runner drew before it: otherwise as the first of its pass.
static void draw_batch(const size_t index, const size_t drawn_before) {
    const BatchCall* b = &g_batches[index];
    void* previous = index > 0 && drawn_before == index - 1 ? b->previous : nullptr;
    (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count, previous);
}

/// Draws the noted batches from `first` to before `end` here, on the immediate context, as the runner would have.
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
static uint64_t note_batch(const size_t kind, void* handler, const int32_t pass, const uint32_t mask,
                           void* const* items, const uint64_t count, void* previous) {
    if (g_noting_thread == GetCurrentThreadId()) {
        if (grow((void**)&g_batches, &g_batch_capacity, g_batch_count, 1, sizeof *g_batches) &&
            grow((void**)&g_items, &g_item_capacity, g_item_count, count, sizeof *g_items)) {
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

static uint64_t batch_0_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(0, handler, pass, mask, items, count, previous);
}

static uint64_t batch_1_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(1, handler, pass, mask, items, count, previous);
}

static uint64_t batch_2_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(2, handler, pass, mask, items, count, previous);
}

static uint64_t batch_3_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(3, handler, pass, mask, items, count, previous);
}

static uint64_t batch_4_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(4, handler, pass, mask, items, count, previous);
}

static uint64_t batch_5_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(5, handler, pass, mask, items, count, previous);
}

/// Records the noted model batches from `first` to before `end` (counted from g_batch_base). The first has no batch
/// before it on this thread's context, so it is drawn as the first of its pass (no `previous`): it sets everything.
static void record_batches(const size_t first, const size_t end) {
    for (size_t i = first; i < end; i++) {
        const BatchCall* b = &g_batches[g_batch_base + i];
        (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count,
                                          i == first ? nullptr : b->previous);
    }
}

/// A model batch's weight for work_plan: its items, and what the batch itself costs (counted from g_batch_base).
static uint64_t batch_weight(const size_t index, [[maybe_unused]] const void* context) {
    return g_batches[g_batch_base + index].count + BATCH_COST_IN_ITEMS;
}

/// How many recorders `count` model batches are worth, all of them if the renderer is ready (work_plan).
static size_t batch_recorders(const size_t count, const size_t available) {
    return wsmod_game_renderer_shaders_loaded() ? wsmod_work_recorders(count, MIN_BATCHES_PER_RECORDER, available) : 1;
}

/// Draws the noted batches of a RECORD_MODEL_RUN pass in the runner's order: other handlers' batches before the
/// models' here, the models' recorded on the recorders and played back, other handlers' batches after them here.
/// When another handler's batch comes between two of the models', or there are too few to share out, all are drawn
/// here.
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
    const size_t recorders = batch_recorders(end - first, wsmod_recorders_count());
    if (later != g_batch_count || recorders < 2 || !wsmod_d3d11_recording_allowed(wsmod_game_renderer_context())) {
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

/// Draws noted batches here in the runner's order, learning of each model batch whether a listener kept its draws.
static void draw_and_learn(const size_t* indices, const size_t count) {
    size_t drawn_before = SIZE_MAX;
    for (size_t i = 0; i < count; i++) {
        const size_t index = indices[i];
        const bool model = g_batches[index].kind == MODEL_KIND;
        if (model) {
            (void)wsmod_d3d11_take_kept(); // forget any draw before this batch
        }
        draw_batch(index, drawn_before);
        if (model) {
            learn_submesh(index, wsmod_d3d11_take_kept());
        }
        drawn_before = index;
    }
}

/// What the thread that renders draws beside the recording of a RECORD_STATIC_BESIDE pass: the batches kept here.
static void draw_beside([[maybe_unused]] void* context) {
    draw_and_learn(g_beside, g_beside_count);
}

/// Records the static batches from `first` to before `end` of g_static (a recorder's run of them).
static void record_static(const size_t first, const size_t end) {
    size_t drawn_before = SIZE_MAX;
    for (size_t i = first; i < end; i++) {
        draw_batch(g_static[i], drawn_before);
        drawn_before = g_static[i];
    }
}

/// A static batch's weight for work_plan, as batch_weight.
static uint64_t static_weight(const size_t index, [[maybe_unused]] const void* context) {
    return g_batches[g_static[index]].count + BATCH_COST_IN_ITEMS;
}

/// Draws the noted batches of a RECORD_STATIC_BESIDE pass: the model batches known to be static recorded on the
/// recording threads, while the others (kept, not yet known, other handlers') are drawn here in the runner's order;
/// all here, and learned, when there are too few static ones, a listener needs the pass on the immediate context,
/// or it is time to learn the submeshes again (RELEARN_MS).
static void draw_static_beside(WSModRecordCost* cost) {
    g_static_count = 0;
    g_beside_count = 0;
    bool room = grow((void**)&g_static, &g_static_capacity, 0, g_batch_count, sizeof *g_static) &&
        grow((void**)&g_beside, &g_beside_capacity, 0, g_batch_count, sizeof *g_beside);
    for (size_t i = 0; room && i < g_batch_count; i++) {
        if (g_batches[i].kind == MODEL_KIND && submesh_state(i) == SUBMESH_STATIC) {
            g_static[g_static_count++] = i;
        }
        else {
            g_beside[g_beside_count++] = i;
        }
    }
    // even one recording thread is worth it: the thread that renders draws the others meanwhile
    const size_t available = wsmod_recorders_count() - 1;
    size_t threads = g_static_count / MIN_BATCHES_PER_RECORDER;
    threads = threads < available ? threads : available;
    const uint64_t now = GetTickCount64();
    const bool relearn = now >= g_relearn_ms;
    if (relearn) {
        g_relearn_ms = now + RELEARN_MS;
    }
    if (!room || relearn || threads < 1 || !wsmod_game_renderer_shaders_loaded() ||
        !wsmod_d3d11_recording_allowed(wsmod_game_renderer_context())) {
        g_beside_count = 0;
        for (size_t i = 0; room && i < g_batch_count; i++) {
            g_beside[g_beside_count++] = i;
        }
        if (room) {
            draw_and_learn(g_beside, g_beside_count);
        }
        else {
            draw_batches(0, g_batch_count);
        }
        return;
    }
    WSModForkReport report;
    if (!wsmod_recorders_fork_beside(g_static_count, threads, record_static, static_weight, nullptr, draw_beside,
                                     nullptr, &report)) {
        wsmod_game_renderer_give_up("a command list of the shadow map could not be finished");
    }
    wsmod_record_cost_add(cost, &report);
}

/// The recorded pass that the runner's call from `site` for `pass` is, or nullptr.
static const RecordedPass* recorded_pass(const uint32_t site, const int32_t pass) {
    for (size_t i = 0; i < sizeof RECORDED_PASSES / sizeof RECORDED_PASSES[0]; i++) {
        if (RECORDED_PASSES[i].site == site && RECORDED_PASSES[i].pass == pass) {
            return &RECORDED_PASSES[i];
        }
    }
    return nullptr;
}

/// Whether passes can be recorded now.
static bool passes_recordable() {
    return wsmod_game_renderer_recording() && wsmod_recorders_count() > 1 &&
        wsmod_game_renderer_frames() >= WARM_UP_FRAMES;
}

/// Replacement for the render queue's pass runner: for a recorded pass, runs it with the handlers' draws only noted,
/// then draws them its way; every other pass as it was. Counts each for debug_log_passes.
static uint64_t pass_run_detour(void* queue, const int32_t pass, const uint32_t mask) {
    const void* return_address = __builtin_return_address(0);
    const uint32_t site = wsmod_game_image_contains(return_address)
                              ? (uint32_t)((uintptr_t)return_address - wsmod_game_image_base())
                              : 0;
    const int64_t start = g_census ? wsmod_recorders_ticks() : 0;
    const RecordedPass* recorded = recorded_pass(site, pass);
    uint64_t result;
    if (recorded && passes_recordable()) {
        g_batch_count = 0;
        g_item_count = 0;
        g_noting_thread = GetCurrentThreadId();
        result = g_real_pass_run(queue, pass, mask);
        g_noting_thread = 0;
        if (recorded->way == RECORD_MODEL_RUN) {
            draw_model_run(recorded->cost);
        }
        else {
            draw_static_beside(recorded->cost);
        }
    }
    else {
        result = g_real_pass_run(queue, pass, mask);
    }
    if (g_census) {
        wsmod_pass_census_add(site, queue, pass, mask, wsmod_recorders_ticks() - start);
    }
    return result;
}

bool wsmod_render_queue_known() {
    const uint8_t* code = wsmod_game_image_rva_to_ptr(PASS_RUN_RVA, sizeof PASS_RUN_BYTES);
    if (!code || memcmp(code, PASS_RUN_BYTES, sizeof PASS_RUN_BYTES) != 0) {
        return false;
    }
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        code = wsmod_game_image_rva_to_ptr(BATCH_DRAW_RVAS[i], sizeof BATCH_DRAW_BYTES[i]);
        if (!code || memcmp(code, BATCH_DRAW_BYTES[i], sizeof BATCH_DRAW_BYTES[i]) != 0) {
            return false;
        }
    }
    return true;
}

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
