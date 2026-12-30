// batches.c - noting the render queue's batches and drawing them (see batches.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "batches.h"

#include "../../platform/game/image.h"
#include "../../platform/game/model_layout.h"
#include "../../platform/game/render_sort.h"
#include "../../platform/log.h"
#include "../../utils/array.h"
#include "../../utils/fields.h"

#include <windows.h>

#include <string.h>

/// The handlers' draws (the fourth function of each handler's vtable): the five of the model renderer's handlers (its
/// objects at +0x5d0 to +0x630), models (FUN_1403283c0) first, and the buildings' (FUN_1402d2ba0: the game's
/// "interiors", with shaders of their own). Only the models', the effects' (FUN_14032c620), and the buildings' are
/// recorded on other threads; the others are noted too, to keep the runner's order.
static constexpr size_t BATCH_KINDS = 6; // by WSModBatchKind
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
/// The fewest batches and items the arrays that note a pass are made room for.
static constexpr size_t NOTED_MINIMUM = 1024;

/// A handler's draw: draws `count` items of pass `pass` (`items`, which the runner reuses for the next batch).
/// `previous` is the first item of the batch before when it had the same handler, else nullptr: the draw then skips
/// state that batch set already; with nullptr it sets everything. Returns an HRESULT.
typedef uint64_t BatchDraw(void* handler, int32_t pass, uint32_t mask, void* const* items, uint64_t count,
                           void* previous);

// declared through the type, so the compiler checks that the detours match the functions they replace
static BatchDraw batch_0_detour;
static BatchDraw batch_1_detour;
static BatchDraw batch_2_detour;
static BatchDraw batch_3_detour;
static BatchDraw batch_4_detour;
static BatchDraw batch_5_detour;

static BatchDraw* g_real_batch_draws[BATCH_KINDS];

/// The thread whose batches are being noted (the one running the pass), or 0.
static DWORD g_noting_thread;
static WSModBatch* g_batches;
static size_t g_batch_count;
static size_t g_batch_capacity;
static void** g_items;
static size_t g_item_count;
static size_t g_item_capacity;

/// Set once a handler whose draw is not noted has been logged.
static bool g_said_unknown_handler;

/// Walks the pass's items; consecutive ones mostly share a handler, which is looked at once.
bool wsmod_batches_handlers_known(const uint8_t* queue, const int32_t pass, const uint32_t mask) {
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

/// Starts again with no batches.
void wsmod_batches_note_begin() {
    g_batch_count = 0;
    g_item_count = 0;
    g_noting_thread = GetCurrentThreadId();
}

/// The draws draw again.
void wsmod_batches_note_end() {
    g_noting_thread = 0;
}

/// g_batch_count.
size_t wsmod_batches_count() {
    return g_batch_count;
}

/// g_item_count.
size_t wsmod_batches_item_count() {
    return g_item_count;
}

/// In g_batches.
WSModBatch* wsmod_batches_get(const size_t index) {
    return &g_batches[index];
}

/// In g_items.
void* const* wsmod_batches_items(const WSModBatch* batch) {
    return &g_items[batch->first_item];
}

/// With the game's own draw.
void wsmod_batches_draw(const size_t index, const size_t drawn_before) {
    const WSModBatch* batch = &g_batches[index];
    void* previous = index > 0 && drawn_before == index - 1 ? batch->previous : nullptr;
    (void)g_real_batch_draws[batch->kind](batch->handler, batch->pass, batch->mask, &g_items[batch->first_item],
                                          batch->count, previous);
}

/// A handler's draw while a pass is noted on this thread: notes the batch (copying its items, as the runner reuses
/// their array) instead of drawing it. With no memory to note it, draws the batches noted so far and this one here, in
/// the runner's order, and notes no more this pass.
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
            const WSModBatch noted = {
                    .kind = kind, .handler = handler, .pass = pass, .mask = mask, .first_item = g_item_count,
                    .count = count, .previous = previous,
                };
            g_batches[g_batch_count] = noted;
            g_batch_count++;
            g_item_count += count;
            return 0;
        }
        g_noting_thread = 0;
        for (size_t i = 0; i < g_batch_count; i++) {
            wsmod_batches_draw(i, i - 1); // the first has none before it
        }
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

/// Checks the bytes of each handler's draw.
bool wsmod_batches_known() {
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        if (!wsmod_game_image_matches(BATCH_DRAW_RVAS[i], BATCH_DRAW_BYTES[i], sizeof BATCH_DRAW_BYTES[i])) {
            return false;
        }
    }
    return true;
}

/// Adds each handler's draw to the list.
void wsmod_batches_install(WSModHookList* hooks) {
    BatchDraw* const detours[BATCH_KINDS] = {
            batch_0_detour, batch_1_detour, batch_2_detour, batch_3_detour, batch_4_detour, batch_5_detour,
        };
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        wsmod_hook_list_add(hooks, BATCH_DRAW_RVAS[i], (void*)detours[i], (void**)&g_real_batch_draws[i]);
    }
}
