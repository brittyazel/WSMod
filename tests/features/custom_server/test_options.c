// test_options.c - host unit tests of `custom_server`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/custom_server/options.h"
#include "utils/ini.h"
#include <stdio.h>
#include <string.h>

OPTIONS_READER(read_custom_server, WSModCustomServerOptions, wsmod_custom_server_options_read)

/// Parses `text` as a settings.ini and reads its [custom_server] section into `c`. An ini that does not even parse is
/// a test failure here (use test_ini for that).
///
/// @param text      The whole settings.ini.
/// @param c         Receives the options.
/// @param err       Receives the reader's message when it refuses the section.
/// @param err_size  Size of `err`.
/// @return Whether the ini parsed and the section was accepted.
static bool read_section(const char* text, WSModCustomServerOptions* c, char* err, const size_t err_size) {
    WSModIni ini;
    char ini_err[160];
    if (!wsmod_ini_parse(text, &ini, ini_err, sizeof ini_err)) {
        printf("FAIL ini did not parse: %s\n", ini_err);
        failures++;
        return false;
    }
    const WSModIniSection section = {.ini = &ini, .name = "custom_server"};
    const bool ok = wsmod_custom_server_options_read(&section, c, err, err_size);
    wsmod_ini_free(&ini);
    return ok;
}

/// Runs the checks every feature's options get.
static void test_options() {
    check_options("custom_server", WSMOD_CUSTOM_SERVER_KEYS, WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS, read_custom_server,
                  sizeof(WSModCustomServerOptions), false);
}

/// The default section text reads back as the Bezgelor defaults, overrides and `supply_arguments` work, and every bad
/// value (including argument injection) is refused.
static void test_custom_server_options() {
    WSModCustomServerOptions c;
    char err[160];
    char args[WSMOD_CUSTOM_SERVER_MAX_ARGS];
    const char* bezgelor_args = "/auth bezgelor.com /authNc bezgelor.com /lang en /patcher bezgelor.com "
        "/SettingsKey WildStar /realmDataCenterId 9";

    // the section the loader creates: reads cleanly, means Bezgelor, and shows every key with its default
    const char* created = WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS;
    char file[2048];
    snprintf(file, sizeof file, "[custom_server]\n%s", created);
    CHECK(read_section(file, &c, err, sizeof err));
    CHECK(c.supply_arguments && !strcmp(c.auth, "bezgelor.com") && !strcmp(c.auth_nc, "bezgelor.com") &&
        !strcmp(c.patcher, "bezgelor.com") && !strcmp(c.language, "en") && !strcmp(c.settings_key, "WildStar") &&
        !strcmp(c.realm_data_center_id, "9"));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args, bezgelor_args));
    CHECK(strstr(created, "auth = bezgelor.com\n") && strstr(created, "auth_nc = bezgelor.com\n"));
    CHECK(strstr(created, "patcher = bezgelor.com\n") && strstr(created, "settings_key = WildStar\n"));
    CHECK(strstr(created, "language = en\n"));
    CHECK(strstr(created, "realm_data_center_id = 9\n"));
    CHECK(strstr(created, "\nsupply_arguments = yes\n") && strstr(created, "\nargs =\n")); // shown with their defaults
    CHECK(!strstr(created, "enabled")); // the core writes that line, not the feature

    // unset keys keep the defaults: an empty section, or no section at all, also means Bezgelor
    CHECK(read_section("[custom_server]\n", &c, err, sizeof err));
    CHECK(c.supply_arguments && wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args, bezgelor_args));
    CHECK(read_section("", &c, err, sizeof err) && !strcmp(c.auth, "bezgelor.com"));
    CHECK(read_section("[other]\nauth = elsewhere.example\n", &c, err, sizeof err) && !strcmp(c.auth, "bezgelor.com"));

    // overriding
    CHECK(read_section("[custom_server]\nauth=10.0.0.5:6600\nlanguage=de\nrealm_data_center_id=12\n", &c, err,
        sizeof err));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && strstr(args, "/auth 10.0.0.5:6600 ") && strstr(args,
        "/lang de ") && strstr(args, "Id 12"));
    // the hosts are independent: a different login server than the NCSoft login and patcher servers
    CHECK(read_section("[custom_server]\nauth = a.example\nauth_nc = b.example\npatcher = c.example\n"
        "settings_key = Other_1\n", &c, err, sizeof err));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args,
        "/auth a.example /authNc b.example /lang en /patcher c.example /SettingsKey Other_1 /realmDataCenterId 9"));
    CHECK(read_section("[custom_server]\nargs = /auth x /authNc x\nauth = ignored.example\n", &c, err, sizeof err));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args, "/auth x /authNc x"));

    // another feature's settings do not interfere
    CHECK(read_section("[stack_dump]\nenabled = no\n[custom_server]\nauth = a.example\n", &c, err, sizeof err) &&
        !strcmp(c.auth, "a.example"));

    // supply_arguments, and the uniform `enabled` (which the core handles) is accepted but not a setting of ours
    CHECK(read_section("[custom_server]\nsupply_arguments = no\n", &c, err, sizeof err) && !c.supply_arguments);
    CHECK(read_section("[custom_server]\nsupply_arguments = yes\n", &c, err, sizeof err) && c.supply_arguments);
    CHECK(read_section("[custom_server]\nenabled = no\n", &c, err, sizeof err) && c.supply_arguments);

    // too small an output buffer
    CHECK(read_section("", &c, err, sizeof err) && !wsmod_custom_server_args(&c, args, 4));

    const char* bad[] = {
            "auth = bad host\n", "auth = x\" /evil\n", "auth = \n", "auth_nc = bad host\n", "patcher = x /evil\n",
            "settings_key = bad key\n", "settings_key = \n", "server = x\n", "language = e\n", "language = e1\n",
            "realm_data_center_id = abc\n", "realm_data_center_id = 99999\n",
            "realm_data_center_id = 000000000000009\n",
            "realm_data_center_id = +5\n", "realm_data_center_id = -1\n", "bogus = 1\n",
            "args = caf\xc3\xa9\n", "supply_arguments = maybe\n", "enabeld = no\n",
        };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char text[256];
        snprintf(text, sizeof text, "[custom_server]\n%s", bad[i]);
        CHECK(!read_section(text, &c, err, sizeof err));
    }

    // the message names the line
    CHECK(!read_section("[custom_server]\nauth = a.example\nlanguage = e\n", &c, err, sizeof err) &&
        strstr(err, "line 3"));
}

/// Runs test_options and test_custom_server_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_custom_server_options();
    return check_report();
}
