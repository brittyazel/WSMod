// pass_census.c - timing and counting the render queue's passes (see pass_census.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pass_census.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/game/render_sort.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// The most call sites and passes counted, and handlers for each.
static constexpr size_t MAX_SITES = 48;
static constexpr size_t MAX_HANDLERS = 6;

/// What is counted for one call site and pass.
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
    Site* entry = &g_sites[g_site_count];
    g_site_count++;
    memset(entry, 0, sizeof *entry);
    entry->site = site;
    entry->pass = pass;
    return entry;
}

/// Counts the items of the pass that `mask` selects, and its runs, by handler.
///
/// @param entry  The site's counts, added to.
/// @param queue  The render queue.
/// @param pass   The pass.
/// @param mask   The runner's mask.
static void count_items(Site* entry, const uint8_t* queue, const int32_t pass, const uint32_t mask) {
    const uint8_t* item;
    memcpy(&item, queue + (size_t)pass * 8, sizeof item);
    const void* last_handler = nullptr;
    for (; item; memcpy(&item, item + WSMOD_RENDER_ITEM_NEXT, sizeof item)) {
        uint32_t item_mask;
        memcpy(&item_mask, item + WSMOD_RENDER_ITEM_MASK, sizeof item_mask);
        if ((item_mask & mask) == 0) {
            continue;
        }
        const void* const* const* handler;
        memcpy(&handler, item + WSMOD_RENDER_ITEM_HANDLER, sizeof handler);
        entry->items++;
        if (handler != last_handler) {
            entry->runs++;
            last_handler = handler;
        }
        const void* draw_address = handler && *handler ? (*handler)[WSMOD_RENDER_HANDLER_DRAW_SLOT] : nullptr;
        const uint32_t draw = wsmod_game_image_rva_of(draw_address); // 0 for none
        for (size_t i = 0; i < MAX_HANDLERS; i++) {
            if (entry->handler_draw[i] == draw || entry->handler_items[i] == 0) {
                entry->handler_draw[i] = draw;
                entry->handler_items[i]++;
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
        const Site* entry = &g_sites[done];
        char handlers[256];
        int used = 0;
        for (size_t i = 0; i < MAX_HANDLERS && entry->handler_items[i] != 0 && used >= 0 &&
             (size_t)used < sizeof handlers; i++) {
            used += snprintf(handlers + used, sizeof handlers - (size_t)used, "%s0x%x: %.0f", i ? ", " : "",
                             entry->handler_draw[i], (double)entry->handler_items[i] / (double)entry->calls);
        }
        wsmod_log("parallel_draws: pass %d from 0x%x: %.0f calls/s, %.3f ms a call (%.2f ms/s), %.0f items and "
                  "%.0f runs a call; items by handler draw: %s",
                  entry->pass, entry->site, (double)entry->calls / seconds,
                  wsmod_clock_ms(entry->ticks) / (double)entry->calls, wsmod_clock_ms(entry->ticks) / seconds,
                  (double)entry->items / (double)entry->calls, (double)entry->runs / (double)entry->calls,
                  used > 0 ? handlers : "none");
    }
    g_site_count = 0;
}

/// Under g_lock: adds the call to its site's counts (the queue's passes, 0-6: a pass beyond them has no list to count,
/// and +0x38 is not one), then logs when 10 seconds have passed.
void wsmod_pass_census_add(const uint32_t site, const void* queue, const int32_t pass, const uint32_t mask,
                           const int64_t ticks) {
    AcquireSRWLockExclusive(&g_lock);
    Site* entry = pass >= 0 && pass < WSMOD_RENDER_QUEUE_PASSES ? site_for(site, pass) : nullptr;
    if (entry) {
        entry->calls++;
        entry->ticks += ticks;
        count_items(entry, queue, pass, mask);
    }
    uint64_t elapsed_ms;
    if (wsmod_interval_due(&g_interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        log_sites(elapsed_ms);
    }
    ReleaseSRWLockExclusive(&g_lock);
}
