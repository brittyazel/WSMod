// asset_names.c - the two hooks (see asset_names.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "asset_names.h"

#include "options.h"
#include "right_names.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <wchar.h>

/// FUN_1401b5b50: opens a file by name, from the archives or the disk (any thread).
///
/// @param files  The game's file system.
/// @param name   The name.
/// @param flags  Bits: 1 to read, 2 to write.
/// @param mode   What to do if it is there or not, as CreateFile's (3: it must be there).
/// @param file   Receives the open file.
/// @return An HRESULT.
typedef uint64_t OpenGameFile(void* files, const wchar_t* name, uint64_t flags, int32_t mode, void** file);
static constexpr uint32_t OPEN_RVA = 0x1b5b50;
static constexpr uint8_t OPEN_BYTES[] = {
        0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x48, 0x8d, 0xac, 0x24, 0x10, 0xfa, 0xff, 0xff,
        0x48, 0x81, 0xec, 0xf0, 0x06, 0x00, 0x00,
    };
static constexpr uint64_t FLAG_WRITE = 2;

/// FUN_1401b58d0: whether there is a file of a name (any thread).
///
/// @param unused     Not read by the function; passed through.
/// @param name       The name.
/// @param passed_on  Passed through.
/// @return 1 if there is, 0 if not.
typedef uint64_t GameFileExists(void* unused, const wchar_t* name, void* passed_on);
static constexpr uint32_t EXISTS_RVA = 0x1b58d0;
static constexpr uint8_t EXISTS_BYTES[] = {
        0x48, 0x89, 0x6c, 0x24, 0x20, 0x57, 0x48, 0x81, 0xec, 0xa0, 0x06, 0x00, 0x00,
    };

/// What opening a file that is not there returns: "element not found" from the archives, and the disk's two.
static constexpr uint32_t NOT_IN_ARCHIVES = 0x80070490;
static constexpr uint32_t NO_FILE = 0x80070002;
static constexpr uint32_t NO_FOLDER = 0x80070003;

/// The longest name the game's functions take.
static constexpr size_t MOST_CHARACTERS = 260;
/// How many of the files that are nowhere are logged (debug_log_missing).
static constexpr size_t MOST_LOGGED = 2048;
/// More than the list has: one mark each.
static constexpr size_t MOST_NAMES = 1024;

static OpenGameFile open_detour;
static GameFileExists exists_detour;
static OpenGameFile* g_real_open;
static GameFileExists* g_real_exists;
static atomic_bool g_said[MOST_NAMES]; ///< Of each of the list: it was given to the game, and logged.
static bool g_log_missing; ///< Fixed after apply.
static SRWLOCK g_logged_lock = SRWLOCK_INIT;
static uint64_t g_logged[MOST_LOGGED]; ///< The names logged, as hashes.
static size_t g_logged_count;

/// The right name for a wrong one.
///
/// @param name   The name the game found nothing for.
/// @param right  Receives the right one.
/// @return Its place in the list, or -1 if it is not known.
static int right_name(const wchar_t* name, wchar_t right[MOST_CHARACTERS]) {
    static_assert(sizeof(wchar_t) == sizeof(uint16_t), "the game's wide strings are UTF-16");
    const int found = wsmod_asset_names_find((const uint16_t*)name);
    if (found < 0) {
        return -1;
    }
    const char* known = WSMOD_ASSET_NAMES[found].right;
    size_t length = 0;
    while (known[length] != '\0' && length < MOST_CHARACTERS - 1) {
        right[length] = (wchar_t)(unsigned char)known[length];
        length++;
    }
    right[length] = L'\0';
    return found;
}

/// Logs a file given to the game, the first time.
///
/// @param found  Its place in the list.
static void say(const int found) {
    if (!atomic_exchange_explicit(&g_said[found], true, memory_order_relaxed)) {
        wsmod_log("asset_names: the game asked for %s, which is not there: it gets %s", WSMOD_ASSET_NAMES[found].wrong,
                  WSMOD_ASSET_NAMES[found].right);
    }
}

/// Logs a file that is nowhere, the first time (debug_log_missing).
///
/// @param name  Its name.
static void log_missing(const wchar_t* name) {
    uint64_t hash = 0xcbf29ce484222325; // FNV-1a
    for (size_t i = 0; name[i] != L'\0'; i++) {
        hash = (hash ^ (uint64_t)towlower(name[i])) * 0x100000001b3;
    }
    bool first = false;
    AcquireSRWLockExclusive(&g_logged_lock);
    size_t i = 0;
    while (i < g_logged_count && g_logged[i] != hash) {
        i++;
    }
    if (i == g_logged_count && g_logged_count < MOST_LOGGED) {
        g_logged[g_logged_count] = hash;
        g_logged_count++;
        first = true;
    }
    ReleaseSRWLockExclusive(&g_logged_lock);
    if (first) {
        wsmod_log("asset_names: not there: %ls", name);
    }
}

/// Replacement for FUN_1401b5b50 (see OpenGameFile): a file to read that is not there is opened by its right name.
///
/// @param files  Passed through.
/// @param name   The name.
/// @param flags  Passed through.
/// @param mode   Passed through.
/// @param file   Passed through.
/// @return What the game's function returns, for the right name if that is there.
static uint64_t open_detour(void* files, const wchar_t* name, const uint64_t flags, const int32_t mode, void** file) {
    const uint64_t result = g_real_open(files, name, flags, mode, file);
    const uint32_t status = (uint32_t)result;
    const bool missing = status == NOT_IN_ARCHIVES || status == NO_FILE || status == NO_FOLDER;
    if (!missing || !name || (flags & FLAG_WRITE)) {
        return result;
    }
    wchar_t right[MOST_CHARACTERS];
    const int found = right_name(name, right);
    if (found >= 0) {
        const uint64_t again = g_real_open(files, right, flags, mode, file);
        if ((int32_t)(uint32_t)again >= 0) {
            say(found);
            return again;
        }
    }
    if (g_log_missing) {
        log_missing(name);
    }
    return result;
}

/// Replacement for FUN_1401b58d0 (see GameFileExists): a file is there if it is by its right name.
///
/// @param unused     Passed through.
/// @param name       The name.
/// @param passed_on  Passed through.
/// @return What the game's function returns, for the right name if there is none of this one.
static uint64_t exists_detour(void* unused, const wchar_t* name, void* passed_on) {
    const uint64_t result = g_real_exists(unused, name, passed_on);
    if ((uint32_t)result != 0) {
        return result;
    }
    wchar_t right[MOST_CHARACTERS];
    return right_name(name, right) >= 0 ? g_real_exists(unused, right, passed_on) : result;
}

/// Reads the settings, checks the two functions' first bytes, and hooks them, as one.
///
/// @param settings  The [asset_names] section.
static void apply(const WSModIniSection* settings) {
    WSModAssetNamesOptions options;
    char error[160];
    if (!wsmod_asset_names_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("asset_names: [asset_names] rejected, nothing changed (%s)", error);
        return;
    }
    if (WSMOD_ASSET_NAME_COUNT > MOST_NAMES) {
        wsmod_log("asset_names: more names than there is room for, nothing changed");
        return;
    }
    if (!wsmod_game_image_matches(OPEN_RVA, OPEN_BYTES, sizeof OPEN_BYTES) ||
        !wsmod_game_image_matches(EXISTS_RVA, EXISTS_BYTES, sizeof EXISTS_BYTES)) {
        wsmod_log("asset_names: the code that opens files is not the build this knows, nothing changed");
        return;
    }
    g_log_missing = options.debug_log_missing;
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, OPEN_RVA, (void*)open_detour, (void**)&g_real_open);
    wsmod_hook_list_add(&hooks, EXISTS_RVA, (void*)exists_detour, (void**)&g_real_exists);
    if (!wsmod_hook_list_install(&hooks, "asset_names")) {
        wsmod_log("asset_names: hook failed, nothing changed");
        return;
    }
    wsmod_log("asset_names: %zu files the game asks for that are not there by that name are given by another%s",
              WSMOD_ASSET_NAME_COUNT, g_log_missing ? ", debug_log_missing" : "");
}

const WSModFeature wsmod_asset_names_feature = {
        .name = "asset_names",
        .enabled_by_default = true,
        .description = WSMOD_ASSET_NAMES_DESCRIPTION,
        .default_settings = WSMOD_ASSET_NAMES_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_ASSET_NAMES_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_ASSET_NAMES_KEYS,
        .apply = apply,
    };
