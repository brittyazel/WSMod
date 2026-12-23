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

static uint64_t g_next_read_ms;
static uint32_t g_from_file; ///< 0 for none.

/// Reads the number.
///
/// @return It, or 0 when there is no file or no number in range in it.
static uint32_t read_file() {
    char path[WSMOD_MAX_PATH];
    if (!wsmod_files_install_path("wsmod\\foliage_density.txt", path, sizeof path) || !wsmod_files_exists(path)) {
        return 0;
    }
    char* text = wsmod_files_read_text(path);
    if (text == nullptr) {
        return 0;
    }
    const unsigned long percent = strtoul(text, nullptr, 10);
    free(text);
    const bool in_range = percent >= WSMOD_FOLIAGE_MIN_DENSITY_PERCENT && percent <= WSMOD_FOLIAGE_MAX_DENSITY_PERCENT;
    return in_range ? (uint32_t)percent : 0;
}

/// Keeps the number between two reads.
uint32_t wsmod_density_tune(const uint64_t now_ms, const uint32_t density_percent) {
    if (now_ms >= g_next_read_ms) {
        g_next_read_ms = now_ms + READ_INTERVAL_MS;
        g_from_file = read_file();
    }
    return g_from_file != 0 ? g_from_file : density_percent;
}
