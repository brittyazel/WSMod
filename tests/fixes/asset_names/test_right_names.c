// test_right_names.c - host unit tests of `asset_names`' list and how a name is looked up, and of its `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "fixes/asset_names/options.h"
#include "fixes/asset_names/right_names.h"

#include <ctype.h>
#include <string.h>

OPTIONS_READER(read_asset_names, WSModAssetNamesOptions, wsmod_asset_names_options_read)

/// The longest name the game's functions take, with its end.
static constexpr size_t MOST_CHARACTERS = 260;

/// Looks a name up.
///
/// @param name  The name.
/// @return As wsmod_asset_names_find.
static int find(const char* name) {
    uint16_t wide[MOST_CHARACTERS];
    size_t i = 0;
    for (; name[i] != '\0' && i < MOST_CHARACTERS - 1; i++) {
        wide[i] = (uint8_t)name[i];
    }
    wide[i] = 0;
    return wsmod_asset_names_find(wide);
}

/// Every entry is found by its own wrong name, in capitals and with slashes too: so the list is in order and has none
/// twice. No right name is a wrong one, and both are of the same kind of file and short enough.
static void test_list() {
    CHECK(WSMOD_ASSET_NAME_COUNT > 0);
    for (size_t i = 0; i < WSMOD_ASSET_NAME_COUNT; i++) {
        const WSModAssetName* entry = &WSMOD_ASSET_NAMES[i];
        CHECK(find(entry->wrong) == (int)i);
        char other[MOST_CHARACTERS];
        const size_t length = strlen(entry->wrong);
        CHECK(length < MOST_CHARACTERS && strlen(entry->right) < MOST_CHARACTERS);
        for (size_t letter = 0; letter <= length && letter < MOST_CHARACTERS; letter++) {
            other[letter] = entry->wrong[letter] == '\\' ? '/' : (char)toupper((unsigned char)entry->wrong[letter]);
        }
        CHECK(find(other) == (int)i);
        CHECK(find(entry->right) == -1);
        const char* kind = strrchr(entry->wrong, '.');
        const char* right_kind = strrchr(entry->right, '.');
        CHECK(kind && right_kind && tolower((unsigned char)kind[1]) == tolower((unsigned char)right_kind[1]));
    }
}

/// The pictures for a lost connection and for Auroria's surroundings are found; a name that only starts as one of the
/// list's, or goes on after it, one before the first and one after the last, an empty one, and none are not.
static void test_find() {
    const int icon = find("UI\\Icons\\UI_Disconnect_Icon.tex");
    CHECK(icon >= 0 && strcmp(WSMOD_ASSET_NAMES[icon].right, "UI\\Icon\\UI_Disconnect_Icon.tex") == 0);
    const int surroundings = find("EnvMap\\WESTERN\\Auroria\\Auroria_Field.tex");
    CHECK(surroundings >= 0 && strcmp(WSMOD_ASSET_NAMES[surroundings].right, "EnvMap\\EnvMap.10552.CF7BCA26.tex") == 0);
    CHECK(find("UI\\Icons\\UI_Disconnect_Icon.te") == -1 && find("UI\\Icons\\UI_Disconnect_Icon.tex2") == -1);
    CHECK(find("UI\\Icons\\UI_Disconnect_Icon.tga") == -1); // the game asks for the .tex next
    CHECK(find("!") == -1 && find("~") == -1 && find("") == -1);
    CHECK(wsmod_asset_names_find(nullptr) == -1);
    const uint16_t not_ascii[] = {'U', 'I', 0x0100 + '\\', 0};
    CHECK(wsmod_asset_names_find(not_ascii) == -1);
}

/// The checks every feature's options get.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_ASSET_NAMES_DEFAULT_SETTINGS WSMOD_ASSET_NAMES_DIAGNOSTICS_SETTINGS;
    check_options("asset_names", WSMOD_ASSET_NAMES_KEYS, texts, read_asset_names, sizeof(WSModAssetNamesOptions));
    check_split("asset_names", WSMOD_ASSET_NAMES_DEFAULT_SETTINGS, WSMOD_ASSET_NAMES_DIAGNOSTICS_SETTINGS);
    WSModAssetNamesOptions options;
    CHECK(read_options("asset_names", "", read_asset_names, &options, err, sizeof err) && !options.debug_log_missing);
    CHECK(read_options("asset_names", "debug_log_missing = yes\n", read_asset_names, &options, err, sizeof err) &&
        options.debug_log_missing);
    CHECK(rejects("asset_names", read_asset_names, "debug_log_missing = maybe\n", "line 2: debug_log_missing"));
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_list();
    test_find();
    test_options();
    return check_report();
}
