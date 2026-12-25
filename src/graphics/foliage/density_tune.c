// density_tune.c - reading the density from its file (see density_tune.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "density_tune.h"

#include "options.h"

#include "../../platform/files.h"

#include <stdlib.h>

/// How often the file is read, in milliseconds.
static constexpr uint64_t READ_INTERVAL_MS = 1000;

static WSModFileText g_file;
static bool g_known; ///< Its path is.
static uint32_t g_from_file; ///< 0 for none.

/// The number in the file is kept between two reads; one out of range does not count.
uint32_t wsmod_density_tune(const uint64_t now_ms, const uint32_t density_percent) {
    if (!g_known) {
        g_known = true;
        (void)wsmod_file_text_init(&g_file, "wsmod\\foliage_density.txt", READ_INTERVAL_MS); // else: never there
    }
    if (wsmod_file_text_changed(&g_file, now_ms)) {
        const unsigned long percent = strtoul(g_file.text, nullptr, 10);
        const bool in_range = percent >= WSMOD_FOLIAGE_MIN_DENSITY_PERCENT &&
            percent <= WSMOD_FOLIAGE_MAX_DENSITY_PERCENT;
        g_from_file = in_range ? (uint32_t)percent : 0;
    }
    return g_from_file != 0 ? g_from_file : density_percent;
}
