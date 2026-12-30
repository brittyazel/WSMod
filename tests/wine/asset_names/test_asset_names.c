// test_asset_names.c - test of `asset_names`' two hooks on a stand-in for the game's files
//
// A Windows program, run under Wine by run_wine_test.sh.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "fixes/asset_names/asset_names.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "utils/ini.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef uint64_t OpenGameFile(void* files, const wchar_t* name, uint64_t flags, int32_t mode, void** file);
typedef uint64_t GameFileExists(void* unused, const wchar_t* name, void* passed_on);

static constexpr wchar_t WRONG[] = L"ui/icons\\UI_Disconnect_Icon.TEX";
static constexpr wchar_t RIGHT[] = L"UI\\Icon\\UI_Disconnect_Icon.tex";
static constexpr uint64_t NOT_FOUND = 0x80070490;

static OpenGameFile* g_open; ///< The hooks, as installed.
static GameFileExists* g_exists;
static bool g_known = true; ///< Whether the image is the build the feature knows.
static const wchar_t* g_there; ///< The one file there is.
static uint64_t g_failure = NOT_FOUND; ///< What opening another returns.
static int g_opens; ///< How often the game's function was called.
static int g_files; ///< Stand-ins, by address: the file system,
static int g_file; ///< and the file.

/// As g_known says.
bool wsmod_game_image_matches([[maybe_unused]] uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] size_t size) {
    return g_known;
}

/// The game's: opens g_there; every argument must have come through.
static uint64_t real_open(void* files, const wchar_t* name, const uint64_t flags, const int32_t mode, void** file) {
    g_opens++;
    CHECK(files == &g_files && mode == 3 && file);
    if (g_there && _wcsicmp(name, g_there) == 0) {
        *file = &g_file;
        return flags & 2 ? 5 : 0;
    }
    return g_failure;
}

/// The game's: whether it is g_there.
static uint64_t real_exists(void* unused, const wchar_t* name, void* passed_on) {
    CHECK(unused == &g_files && passed_on == &g_file);
    return g_there && name && _wcsicmp(name, g_there) == 0;
}

/// Hands out the stand-ins for the game's functions, in the order they are added.
void wsmod_hook_list_add([[maybe_unused]] WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    if (rva == 0x1b5b50) {
        g_open = (OpenGameFile*)detour;
        *original = (void*)real_open;
    }
    else {
        CHECK(rva == 0x1b58d0);
        g_exists = (GameFileExists*)detour;
        *original = (void*)real_exists;
    }
}

/// Nothing is left to do.
bool wsmod_hook_list_install([[maybe_unused]] const WSModHookList* list, [[maybe_unused]] const char* owner) {
    return true;
}

/// Applies the feature with a settings text.
///
/// @param text  The [asset_names] section.
static void apply(const char* text) {
    static WSModIni ini;
    char error[160];
    CHECK(wsmod_ini_parse(text, &ini, error, sizeof error));
    const WSModIniSection section = {.ini = &ini, .name = "asset_names"};
    stand_in_log_clear();
    wsmod_asset_names_feature.apply(&section);
    wsmod_ini_free(&ini);
}

/// Opens a file through the hook.
///
/// @param name    Its name.
/// @param flags   As the game's.
/// @param result  Receives what it returned.
/// @return Whether the file was handed out.
static bool opens(const wchar_t* name, const uint64_t flags, uint64_t* result) {
    void* file = nullptr;
    g_opens = 0;
    *result = g_open(&g_files, name, flags, 3, &file);
    return file == &g_file;
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_known = false;
    apply("[asset_names]\n");
    CHECK(!g_open && !g_exists && strstr(stand_in_log_all(), "not the build this knows"));
    g_known = true;
    apply("[asset_names]\n");
    CHECK(g_open && g_exists && strstr(stand_in_log_all(), "are given by another"));

    uint64_t result;
    g_there = RIGHT;
    stand_in_log_clear();
    // there: nothing changes
    CHECK(opens(RIGHT, 1, &result) && result == 0 && g_opens == 1 && stand_in_log_count() == 0);
    CHECK(opens(WRONG, 1, &result) && result == 0 && g_opens == 2 && strstr(stand_in_log_all(), "it gets UI\\Icon\\"));
    stand_in_log_clear();
    CHECK(opens(WRONG, 1, &result) && stand_in_log_count() == 0); // said once
    g_failure = 0x80070002; // as from the disk
    CHECK(opens(WRONG, 1, &result) && result == 0);
    g_failure = 0x80070005; // there, but not to be read: not a wrong name
    CHECK(!opens(WRONG, 1, &result) && result == 0x80070005 && g_opens == 1);
    g_failure = NOT_FOUND;
    CHECK(!opens(WRONG, 2, &result) && result == NOT_FOUND && g_opens == 1); // to write: as asked
    CHECK(!opens(L"UI\\Nothing.tex", 1, &result) && result == NOT_FOUND && g_opens == 1);
    CHECK(!opens(nullptr, 1, &result) || g_there == nullptr);
    CHECK(g_exists(&g_files, WRONG, &g_file) == 1 && g_exists(&g_files, RIGHT, &g_file) == 1);
    CHECK(g_exists(&g_files, L"UI\\Nothing.tex", &g_file) == 0 && g_exists(&g_files, nullptr, &g_file) == 0);

    g_there = L"UI\\Icons\\UI_Disconnect_Icon.tex"; // a file by the wrong name is taken as it is
    CHECK(opens(L"UI\\Icons\\UI_Disconnect_Icon.tex", 1, &result) && g_opens == 1);
    g_there = nullptr; // the right one is gone too: the first answer stands
    CHECK(!opens(WRONG, 1, &result) && result == NOT_FOUND && g_opens == 2 && g_exists(&g_files, WRONG, &g_file) == 0);
    CHECK(stand_in_log_count() == 0);

    apply("[asset_names]\ndebug_log_missing = yes\n");
    stand_in_log_clear();
    CHECK(!opens(L"UI\\Nothing.tex", 1, &result) && strstr(stand_in_log_all(), "not there: UI\\Nothing.tex"));
    stand_in_log_clear();
    CHECK(!opens(L"ui\\nothing.tex", 1, &result) && stand_in_log_count() == 0); // once
    apply("[asset_names]\ndebug_log_missing = maybe\n");
    CHECK(strstr(stand_in_log_all(), "rejected"));
    return check_report();
}
