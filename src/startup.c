// startup.c - what runs when, at startup
//
// Called from DllMain, it only hooks the game's entry point. When the game then starts, the hook has the game use
// DXVK from its folder if it is there (platform/game/dxvk_load), runs the shipped features (the lists in
// features/registry.c, fixes/registry.c, gameplay/registry.c, performance/registry.c, then graphics/registry.c), then
// loads the mods, and continues into the real entry point. This keeps real work out of DllMain, which runs under the loader lock.
// This file only decides what runs and when; the work itself is in core and features.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "startup.h"

#include "core/command_line.h"
#include "core/mod_loader.h"
#include "core/settings.h"
#include "features/registry.h"
#include "fixes/registry.h"
#include "gameplay/registry.h"
#include "graphics/registry.h"
#include "performance/registry.h"
#include "platform/files.h"
#include "platform/game/dxvk_load.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/process.h"
#include "utils/cmdline.h"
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

/// The exe's entry point: takes nothing and returns the exit code, a 32-bit value.
typedef uint32_t EntryPoint();

// declared through the type, so the compiler checks that the detour matches the entry point it replaces
static EntryPoint entry_detour;

static EntryPoint* g_original_entry;

/// Runs each feature in a list, in order, skipping any that is switched off: by `enabled = no` in settings.ini or
/// diagnostics.ini, or by default when neither says. A feature that cannot do its job logs that itself and returns.
///
/// @param features  The list, from a registry.
/// @param count     How many features it has.
static void run_features(const WSModFeature* const* features, size_t count) {
    for (size_t i = 0; i < count; i++) {
        const WSModIniSection settings = wsmod_settings_section(features[i]->name);
        bool enabled = features[i]->enabled_by_default;
        char error[160];

        const char* file = wsmod_settings_file(features[i]->name, "enabled");
        if (!wsmod_ini_section_flag(&settings, "enabled", &enabled, error, sizeof error)) {
            wsmod_log("feature: %s skipped, %s", features[i]->name, error);
        }
        else if (!enabled) {
            if (wsmod_ini_section_get(&settings, "enabled", nullptr)) {
                wsmod_log("feature: %s disabled by %s", features[i]->name, file);
            }
            else {
                wsmod_log("feature: %s off by default (enabled = yes in %s turns it on)", features[i]->name, file);
            }
        }
        else {
            wsmod_log("feature: %s", features[i]->name);
            features[i]->apply(&settings);
        }
    }
}

/// Loads settings.ini and diagnostics.ini, then runs the features in src/features/, then those in src/fixes/,
/// src/gameplay/, src/performance/, and src/graphics/.
static void apply_features() {
    // the groups of a new settings.ini, in the order they are written: the settings players change most first; the
    // diagnostics go into diagnostics.ini
    const WSModSettingsGroup groups[] = {
            *wsmod_features_server_group(),
            *wsmod_graphics_settings_group(),
            *wsmod_gameplay_settings_group(),
            *wsmod_performance_settings_group(),
            *wsmod_fixes_settings_group(),
        };
    wsmod_settings_load(groups, sizeof groups / sizeof groups[0], wsmod_features_diagnostics_group());

    size_t count;
    const WSModFeature* const* features = wsmod_features_list(&count);
    run_features(features, count);
    features = wsmod_fixes_list(&count);
    run_features(features, count);
    features = wsmod_gameplay_list(&count);
    run_features(features, count);
    features = wsmod_performance_list(&count);
    run_features(features, count);
    features = wsmod_graphics_list(&count);
    run_features(features, count);
}

/// Runs in place of the game's entry point, sets DXVK up, applies the features, and loads the mods, then continues
/// into the real entry point.
///
/// @return Whatever the real entry point returns.
static uint32_t entry_detour() {
    wsmod_log("startup: WSMod %s, image base %p", WSMOD_VERSION, (void*)wsmod_game_image_base());
    wchar_t shown[1024]; // as long as a log line
    wsmod_cmdline_hide_secrets(wsmod_process_command_line(), shown, sizeof shown / sizeof shown[0]);
    wsmod_log("startup: the process was started with command line: %ls", shown);
    wsmod_game_dxvk_load_install();
    apply_features();
    wsmod_command_line_commit(); // the features that change the command line have each added a step
    wsmod_mod_loader_load_all();
    const uint32_t result = g_original_entry();
    wsmod_log("startup: the game's entry point returned %u", result);
    return result;
}

/// Checks the host exe's name, starts the hook engine, and hooks the exe's entry point, so the real work runs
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
