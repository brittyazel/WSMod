// pass_census.c - timing and counting the render queue's passes (see pass_census.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pass_census.h"

#include "render_queue.h"

#include "../../platform/clock.h"
#include "../../platform/game_image.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// The queue: the first item of each pass's list at +8 * pass. An item: the passes it is in (a bit mask, +0x08),
/// its handler (+0x18: an object embedded in the model renderer, whose vtable's four functions are an unused one,
/// sort, can-batch and draw), the next item (+0x28).
static constexpr size_t ITEM_MASK = 0x08;
static constexpr size_t ITEM_HANDLER = 0x18;
static constexpr size_t ITEM_NEXT = 0x28;
/// The handler's draw: the fourth function of its vtable.
static constexpr size_t HANDLER_DRAW = 3;

/// What is counted for one call site and pass.
#define MAX_SITES 48
#define MAX_HANDLERS 6

typedef struct {
    uint32_t site; ///< The call's return address, as an RVA.
    int32_t pass;
    uint64_t calls;
    int64_t ticks;
    uint64_t items;
    uint64_t runs; ///< Runs of items with the same handler.
    uint32_t handler_draw[MAX_HANDLERS]; ///< Each handler's draw, as an RVA.
    uint64_t handler_items[MAX_HANDLERS];
} Site;

static Site g_sites[MAX_SITES];
static size_t g_site_count;
static SRWLOCK g_lock = SRWLOCK_INIT;
static WSModInterval g_interval;

/// The site's counts, made if new; nullptr if the table is full.
///
/// @param site  The call's return address, as an RVA.
/// @param pass  The pass.
/// @return The counts, or nullptr if the table is full.
static Site* site_for(const uint32_t site, const int32_t pass) {
    for (size_t i = 0; i < g_site_count; i++) {
        if (g_sites[i].site == site && g_sites[i].pass == pass) {
            return &g_sites[i];
        }
    }
    if (g_site_count == MAX_SITES) {
        return nullptr;
    }
    Site* s = &g_sites[g_site_count++];
    memset(s, 0, sizeof *s);
    s->site = site;
    s->pass = pass;
    return s;
}

/// Counts the items of the pass that `mask` selects, and its runs, by handler.
///
/// @param s      The site's counts, added to.
/// @param queue  The render queue.
/// @param pass   The pass.
/// @param mask   The runner's mask.
static void count_items(Site* s, const uint8_t* queue, const int32_t pass, const uint32_t mask) {
    const uint8_t* item;
    memcpy(&item, queue + (size_t)pass * 8, sizeof item);
    const void* last_handler = nullptr;
    for (; item; memcpy(&item, item + ITEM_NEXT, sizeof item)) {
        uint32_t item_mask;
        memcpy(&item_mask, item + ITEM_MASK, sizeof item_mask);
        if ((item_mask & mask) == 0) {
            continue;
        }
        const void* const* const* handler;
        memcpy(&handler, item + ITEM_HANDLER, sizeof handler);
        s->items++;
        if (handler != last_handler) {
            s->runs++;
            last_handler = handler;
        }
        const void* draw_address = handler && *handler ? (*handler)[HANDLER_DRAW] : nullptr;
        const uint32_t draw = draw_address && wsmod_game_image_contains(draw_address)
                                  ? (uint32_t)((uintptr_t)draw_address - wsmod_game_image_base())
                                  : 0;
        for (size_t i = 0; i < MAX_HANDLERS; i++) {
            if (s->handler_draw[i] == draw || s->handler_items[i] == 0) {
                s->handler_draw[i] = draw;
                s->handler_items[i]++;
                break;
            }
        }
    }
}

/// Logs every site seen in the last `elapsed_ms` (10 seconds), the slowest first, then starts counting again.
///
/// @param elapsed_ms  Milliseconds since the last log.
static void log_sites(const uint64_t elapsed_ms) {
    const double seconds = (double)elapsed_ms / 1000.0;
    for (size_t done = 0; done < g_site_count; done++) {
        size_t slowest = done;
        for (size_t i = done + 1; i < g_site_count; i++) {
            if (g_sites[i].ticks > g_sites[slowest].ticks) {
                slowest = i;
            }
        }
        const Site swap = g_sites[done];
        g_sites[done] = g_sites[slowest];
        g_sites[slowest] = swap;
        const Site* s = &g_sites[done];
        char handlers[256];
        int used = 0;
        for (size_t i = 0; i < MAX_HANDLERS && s->handler_items[i] != 0 && used >= 0 &&
             (size_t)used < sizeof handlers; i++) {
            used += snprintf(handlers + used, sizeof handlers - (size_t)used, "%s0x%x: %.0f", i ? ", " : "",
                             s->handler_draw[i], (double)s->handler_items[i] / (double)s->calls);
        }
        wsmod_log("parallel_draws: pass %d from 0x%x: %.0f calls/s, %.3f ms a call (%.2f ms/s), %.0f items and "
                  "%.0f runs a call; items by handler draw: %s",
                  s->pass, s->site, (double)s->calls / seconds,
                  wsmod_clock_ms(s->ticks) / (double)s->calls, wsmod_clock_ms(s->ticks) / seconds,
                  (double)s->items / (double)s->calls, (double)s->runs / (double)s->calls,
                  used > 0 ? handlers : "none");
    }
    g_site_count = 0;
}

/// Under g_lock: adds the call to its site's counts (the queue's passes, 0-6: a pass beyond them has no list to count,
/// and +0x38 is not one), then logs when 10 seconds have passed.
void wsmod_pass_census_add(const uint32_t site, const void* queue, const int32_t pass, const uint32_t mask,
                           const int64_t ticks) {
    AcquireSRWLockExclusive(&g_lock);
    Site* s = pass >= 0 && pass < WSMOD_RENDER_QUEUE_PASSES ? site_for(site, pass) : nullptr;
    if (s) {
        s->calls++;
        s->ticks += ticks;
        count_items(s, queue, pass, mask);
    }
    uint64_t elapsed_ms;
    if (wsmod_interval_due(&g_interval, GetTickCount64(), 10000, &elapsed_ms)) {
        log_sites(elapsed_ms);
    }
    ReleaseSRWLockExclusive(&g_lock);
}
