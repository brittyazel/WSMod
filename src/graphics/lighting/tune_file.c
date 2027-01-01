// tune_file.c - reading the settings from the file (see tune_file.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "tune_file.h"

#include "../../platform/files.h"
#include "../../platform/log.h"

static WSModFileText g_file;
static bool g_known; ///< Its path is.

/// Only a changed file is looked at closer.
bool wsmod_lighting_tune(const uint64_t now_ms, const WSModLightingOptions* settings, WSModLightingOptions* options) {
    if (!g_known) {
        g_known = true;
        (void)wsmod_file_text_init(&g_file, "wsmod\\lighting_tune.txt"); // else: never there
    }
    if (!wsmod_file_text_changed(&g_file, now_ms)) {
        return false;
    }
    WSModLightingOptions read = *settings;
    char error[160];
    if (!wsmod_lighting_options_tune(g_file.text, &read, error, sizeof error)) {
        wsmod_log("lighting: wsmod\\lighting_tune.txt not used (%s)", error);
        return false;
    }
    *options = read;
    char values[1024];
    wsmod_lighting_options_say(&read, values, sizeof values);
    wsmod_log("lighting: tuned: %s", values);
    return true;
}
