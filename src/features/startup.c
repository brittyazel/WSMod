// startup.c - what runs when, at startup
//
// Called from DllMain, it only hooks the game's entry point. When the game then starts, the hook
// applies the server setting, the byte patches and the mods, in that order, and continues into
// the real entry point. This keeps real work out of DllMain, which runs under the loader lock.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "startup.h"

#include "../platform/files.h"
#include "../platform/hook.h"
#include "../platform/game_image.h"
#include "../platform/log.h"
#include "manifest.h"
#include "mod_loader.h"
#include "patch.h"
#include "custom_server.h"
#include "../utils/text.h"

// set by the build (meson.build) from the project version; the fallback keeps other builds working
#ifndef WSMOD_VERSION
#define WSMOD_VERSION "unknown"
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The mod system only acts inside this executable (the proxy may also be loaded by
// other programs in the same folder, e.g. the launcher). Overridable for tests.
#ifndef WSMOD_TARGET_EXE
#define WSMOD_TARGET_EXE "WildStar64.exe"
#endif

#define MANIFEST_RELATIVE_PATH "wsmod\\patches.ini"

static uint32_t (*g_original_entry)(); // the exe's entry point returns the exit code, a 32-bit value

/// Reads wsmod\patches.ini and applies it. A missing file is skipped; a manifest with any error is
/// rejected as a whole, so a half-applied patch set never happens.
static void apply_patch_manifest() {
    char path[WSMOD_MAX_PATH];
    static WSModManifest manifest; // large: keep off the stack
    char error[256];

    if (!wsmod_files_install_path(MANIFEST_RELATIVE_PATH, path, sizeof path)) {
        return;
    }

    char* text = wsmod_files_read_text(path);
    if (!text) {
        wsmod_log("patches: no readable %s, skipped", path);
        return;
    }

    if (!wsmod_manifest_parse(text, &manifest, error, sizeof error)) {
        wsmod_log("patches: manifest rejected, nothing applied (%s)", error);
    }
    else {
        size_t applied = wsmod_patch_apply_all(&manifest);
        wsmod_log("patches: %zu of %zu applied", applied, manifest.count);
    }
    free(text);
}

/// Runs in place of the game's entry point, applies the setting, patches and mods, then continues into
/// the real entry point.
///
/// @return Whatever the real entry point returns.
static uint32_t entry_detour() {
    wsmod_log("startup: WSMod %s, image base %p", WSMOD_VERSION, (void*)wsmod_game_image_base());
    wsmod_custom_server_apply();
    apply_patch_manifest();
    wsmod_mod_loader_load_all();
    return g_original_entry();
}

/// Installs the entry-point hook if the host exe is the game. Safe to call from DllMain; every
/// failure is logged and leaves the game running unmodified.
void wsmod_startup_install() {
    // The real work starts later, from entry_detour.
    char name[WSMOD_MAX_PATH];

    if (!wsmod_game_image_file_name(name, sizeof name) || wsmod_text_compare_nocase(name, WSMOD_TARGET_EXE) != 0) {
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
