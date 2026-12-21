// test_settings_update.c - host unit tests of core's settings_update
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "core/settings_update.h"

#include <string.h>

/// The version comes from a first line "# WSMod <version> ...", and is missing from anything else.
static void test_version() {
    char version[16];
    CHECK(wsmod_settings_update_version("# WSMod 0.1.11 settings\n#\n", version, sizeof version) &&
          strcmp(version, "0.1.11") == 0);
    CHECK(wsmod_settings_update_version("# WSMod 0.1.11-dev diagnostics\r\n", version, sizeof version) &&
          strcmp(version, "0.1.11-dev") == 0);
    CHECK(wsmod_settings_update_version("# WSMod 0.2", version, sizeof version) && strcmp(version, "0.2") == 0);
    // a file from before versions were written, and others
    CHECK(!wsmod_settings_update_version("# WSMod settings\n", version, sizeof version) && version[0] == '\0');
    CHECK(!wsmod_settings_update_version("# WSMod diagnostics\n", version, sizeof version));
    CHECK(!wsmod_settings_update_version("[ssao]\nenabled = yes\n", version, sizeof version));
    CHECK(!wsmod_settings_update_version("", version, sizeof version));
    CHECK(!wsmod_settings_update_version("\n# WSMod 0.1.11 settings\n", version, sizeof version)); // not the first
    CHECK(!wsmod_settings_update_version("# WSMod 0.1.11 settings", version, 4)); // does not fit
    CHECK(!wsmod_settings_update_version("# WSMod 0.1.11 settings", version, 0));
}

/// A value is kept unless it is a changed default's old value in a file older than the change.
static void test_keeps() {
    static const WSModDefaultChange CHANGES[] = {
            {.version = "0.1.11", .key = "enabled", .value = "no"},
            {.version = "0.2", .key = "threads", .value = "4"},
            {},
        };
    const WSModFeature changed = {.name = "changed", .changed_defaults = CHANGES};
    const WSModFeature unchanged = {.name = "unchanged"};

    // older files: the old default gives way, the player's other values stay
    CHECK(!wsmod_settings_update_keeps(&changed, "enabled", "no", ""));
    CHECK(!wsmod_settings_update_keeps(&changed, "enabled", "No", "0.1.10"));
    CHECK(!wsmod_settings_update_keeps(&changed, "Enabled", "NO", "0.1.9"));
    CHECK(wsmod_settings_update_keeps(&changed, "enabled", "yes", ""));
    CHECK(wsmod_settings_update_keeps(&changed, "threads", "auto", "0.1.10"));
    CHECK(!wsmod_settings_update_keeps(&changed, "threads", "4", "0.1.11"));
    // files made with the new default: their value is the player's
    CHECK(wsmod_settings_update_keeps(&changed, "enabled", "no", "0.1.11"));
    CHECK(wsmod_settings_update_keeps(&changed, "enabled", "no", "0.1.12"));
    CHECK(wsmod_settings_update_keeps(&changed, "threads", "4", "0.2.0"));
    // other keys and features with no changes
    CHECK(wsmod_settings_update_keeps(&changed, "debug_log_cost", "no", ""));
    CHECK(wsmod_settings_update_keeps(&unchanged, "enabled", "no", ""));
}

/// Runs test_version and test_keeps.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_version();
    test_keeps();
    return check_report();
}
