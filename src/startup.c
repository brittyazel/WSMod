// startup.c - what runs when, at startup
//
// Called from DllMain, it only hooks the game's entry point. When the game then starts, the hook
// runs the shipped features (the list in features/registry.c), applies the byte patches and the mods, in that order,
// and continues into the real entry point. This keeps real work out of DllMain, which runs under the loader
// lock. This file only decides what runs and when; the work itself is in core and features.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "startup.h"

#include "platform/files.h"
#include "platform/hook.h"
#include "platform/game_image.h"
#include "platform/log.h"
#include "platform/process.h"
#include "core/command_line.h"
#include "core/mod_loader.h"
#include "core/patch.h"
#include "core/settings.h"
#include "features/registry.h"
#include "utils/text.h"

// set by the build (meson.build) from the project version; the fallback keeps other builds working
#ifndef WSMOD_VERSION
#define WSMOD_VERSION "unknown"
#endif

#include <stdint.h>

// The mod system only acts inside this executable (the proxy may also be loaded by
// other programs in the same folder, e.g. the launcher). Overridable for tests.
#ifndef WSMOD_TARGET_EXE
#define WSMOD_TARGET_EXE "WildStar64.exe"
#endif

#define PATCH_MANIFEST_PATH "wsmod\\patches.ini"

static uint32_t (*g_original_entry)(); // the exe's entry point returns the exit code, a 32-bit value

/// Loads settings.ini, then runs every shipped feature in list order, skipping any that is switched off: by
/// `enabled = no` in settings.ini, or by default when settings.ini does not say. A feature that cannot do its job
/// logs that itself and returns.
static void apply_features() {
    size_t count;
    const WSModFeature* const* in_file_order = wsmod_registry_settings_list(&count);
    wsmod_settings_load(in_file_order, count);

    const WSModFeature* const* features = wsmod_registry_list(&count);
    for (size_t i = 0; i < count; i++) {
        const WSModIniSection settings = wsmod_settings_section(features[i]->name);
        bool enabled = features[i]->enabled_by_default;
        char error[160];

        if (!wsmod_ini_section_flag(&settings, "enabled", &enabled, error, sizeof error)) {
            wsmod_log("feature: %s skipped, settings.ini: %s", features[i]->name, error);
        }
        else if (!enabled) {
            if (wsmod_ini_section_get(&settings, "enabled", nullptr)) {
                wsmod_log("feature: %s disabled by settings.ini", features[i]->name);
            }
            else {
                wsmod_log("feature: %s off by default (enabled = yes in settings.ini turns it on)", features[i]->name);
            }
        }
        else {
            wsmod_log("feature: %s", features[i]->name);
            features[i]->apply(&settings);
        }
    }
}

/// Runs in place of the game's entry point, applies the features, patches and mods, then continues into
/// the real entry point.
///
/// @return Whatever the real entry point returns.
static uint32_t entry_detour() {
    wsmod_log("startup: WSMod %s, image base %p", WSMOD_VERSION, (void*)wsmod_game_image_base());
    wsmod_log("startup: the process was started with command line: %ls", wsmod_process_command_line());
    apply_features();
    wsmod_command_line_commit(); // the features that change the command line have each added a step
    wsmod_patch_apply_file(PATCH_MANIFEST_PATH);
    wsmod_mod_loader_load_all();
    const uint32_t result = g_original_entry();
    wsmod_log("startup: the game's entry point returned %u", result);
    return result;
}

/// Checks the host exe's name, starts the hook engine and hooks the exe's entry point, so the real work runs
/// later, from entry_detour.
void wsmod_startup_install() {
    char name[WSMOD_MAX_PATH];

    if (!wsmod_game_image_file_name(name, sizeof name)) {
        wsmod_log("startup: cannot read the host's file name; mod system idle");
        return;
    }
    if (wsmod_text_compare_nocase(name, WSMOD_TARGET_EXE) != 0) {
        wsmod_log("startup: host is '%s', not %s; mod system idle", name, WSMOD_TARGET_EXE);
        return;
    }
    if (!wsmod_hook_init()) {
        return;
    }
    if (!wsmod_hook_install(wsmod_game_image_entry_rva(), (void*)entry_detour, (void**)&g_original_entry)) {
        wsmod_log("startup: entry-point hook failed; mods will not run");
    }
}
