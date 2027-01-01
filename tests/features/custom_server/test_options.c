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

/// Parses `text` as a settings.ini and reads its [custom_server] section into `options`. An ini that does not even
/// parse is a test failure here (use test_ini for that).
///
/// @param text      The whole settings.ini.
/// @param options   Receives the options.
/// @param err       Receives the reader's message when it refuses the section.
/// @param err_size  Size of `err`.
/// @return Whether the ini parsed and the section was accepted.
static bool read_section(const char* text, WSModCustomServerOptions* options, char* err, const size_t err_size) {
    WSModIni ini;
    char ini_err[160];
    if (!wsmod_ini_parse(text, &ini, ini_err, sizeof ini_err)) {
        printf("FAIL ini did not parse: %s\n", ini_err);
        failures++;
        return false;
    }
    const WSModIniSection section = {.ini = &ini, .name = "custom_server"};
    const bool ok = wsmod_custom_server_options_read(&section, options, err, err_size);
    wsmod_ini_free(&ini);
    return ok;
}

/// Runs the checks every feature's options get.
static void test_options() {
    const char* texts = WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS WSMOD_CUSTOM_SERVER_DIAGNOSTICS_SETTINGS;
    check_options("custom_server", WSMOD_CUSTOM_SERVER_KEYS, texts, read_custom_server,
                  sizeof(WSModCustomServerOptions));
    check_split("custom_server", WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS, WSMOD_CUSTOM_SERVER_DIAGNOSTICS_SETTINGS);
}

/// The default section text reads back as the Bezgelor defaults, overrides work, and every bad value (including
/// argument injection) is refused.
static void test_custom_server_options() {
    WSModCustomServerOptions options;
    char err[160];
    char args[WSMOD_CUSTOM_SERVER_MAX_ARGS];
    const char* bezgelor_args = "/auth bezgelor.com /authNc bezgelor.com /lang en /patcher bezgelor.com "
        "/SettingsKey WildStar /realmDataCenterId 9";

    // the section the loader creates: reads cleanly, means Bezgelor, and shows every key with its default
    const char* created = WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS;
    char file[4096];
    snprintf(file, sizeof file, "[custom_server]\n%s", created);
    CHECK(read_section(file, &options, err, sizeof err));
    CHECK(strcmp(options.auth, "bezgelor.com") == 0 && strcmp(options.auth_nc, "bezgelor.com") == 0 &&
        strcmp(options.patcher, "bezgelor.com") == 0 &&
        strcmp(options.language, "en") == 0 && strcmp(options.settings_folder, "WildStar") == 0 &&
        strcmp(options.realm_data_center_id, "9") == 0 &&
        !options.banners[0] && !options.crash_reports[0] && !options.website[0] && !options.custom_args[0]);
    CHECK(wsmod_custom_server_args(&options, args, sizeof args) && strcmp(args, bezgelor_args) == 0);
    CHECK(strstr(created, "\nauth = bezgelor.com\n") && strstr(created, "\nauth_nc =\n") &&
        strstr(created, "\npatcher =\n") && strstr(created, "\nbanners =\n") &&
        strstr(created, "\ncrash_reports =\n") && strstr(created, "\nwebsite =\n"));
    CHECK(strstr(created, "\nlanguage = en\n") && strstr(created, "\nsettings_folder = WildStar\n") &&
        strstr(created, "\nrealm_data_center_id = 9\n\n# for special cases")); // set apart from the last
    CHECK(strstr(created, "\ncustom_args =\n") && !strstr(created, "supply_arguments"));
    CHECK(!strstr(created, "enabled")); // the core writes that line, not the feature

    // a dump of the game's memory for an error it goes on after: only when asked for
    CHECK(!options.debug_dump_errors);
    CHECK(read_section("[custom_server]\ndebug_dump_errors = yes\n", &options, err, sizeof err) &&
        options.debug_dump_errors);
    CHECK(err[0] == '\0');

    // a mistake in that debugging key does not keep the player from the server: it is told, and stays off
    static const char MISTAKE[] = "[custom_server]\nauth = play.example.org\ndebug_dump_errors = on\n";
    CHECK(read_section(MISTAKE, &options, err, sizeof err));
    CHECK(strcmp(err, "line 3: debug_dump_errors: expected yes or no: on") == 0);
    CHECK(!options.debug_dump_errors && strcmp(options.auth, "play.example.org") == 0 &&
        strcmp(options.auth_nc, "play.example.org") == 0);

    // unset keys keep the defaults: an empty section, or no section at all, also means Bezgelor
    CHECK(read_section("[custom_server]\n", &options, err, sizeof err));
    CHECK(wsmod_custom_server_args(&options, args, sizeof args) && strcmp(args, bezgelor_args) == 0);
    CHECK(read_section("", &options, err, sizeof err) && strcmp(options.auth, "bezgelor.com") == 0);
    CHECK(read_section("[other]\nauth = elsewhere.example\n", &options, err, sizeof err) &&
        strcmp(options.auth, "bezgelor.com") == 0);

    // overriding
    CHECK(read_section("[custom_server]\nauth=10.0.0.5:6600\nlanguage=de\nrealm_data_center_id=12\n", &options, err,
        sizeof err));
    CHECK(wsmod_custom_server_args(&options, args, sizeof args) && strstr(args, "/auth 10.0.0.5:6600 ") && strstr(args,
        "/lang de ") && strstr(args, "Id 12"));
    // the hosts are independent: a different login server than the NCSoft login and patcher servers
    CHECK(read_section("[custom_server]\nauth = a.example\nauth_nc = b.example\npatcher = c.example\n"
        "settings_folder = Other_1\n", &options, err, sizeof err));
    static const char three_hosts[] = "/auth a.example /authNc b.example /lang en /patcher c.example "
        "/SettingsKey Other_1 /realmDataCenterId 9";
    CHECK(wsmod_custom_server_args(&options, args, sizeof args) && strcmp(args, three_hosts) == 0);
    // auth alone is enough: what is not set, or empty, follows from it
    CHECK(read_section("[custom_server]\nauth = a.example:6600\npatcher =\n", &options, err, sizeof err));
    static const char one_host[] = "/auth a.example:6600 /authNc a.example:6600 /lang en /patcher a.example:6600 "
        "/SettingsKey WildStar /realmDataCenterId 9";
    CHECK(wsmod_custom_server_args(&options, args, sizeof args) && strcmp(args, one_host) == 0);
    // custom_args is kept apart, for the rule of cmdline_supply
    CHECK(read_section("[custom_server]\ncustom_args = /auth x /NoSound\nauth = a.example\n", &options, err,
        sizeof err));
    CHECK(strcmp(options.custom_args, "/auth x /NoSound") == 0 &&
        wsmod_custom_server_args(&options, args, sizeof args) &&
        strstr(args, "/auth a.example ") == args && !strstr(args, "NoSound"));

    // another feature's settings do not interfere
    CHECK(read_section("[stack_dump]\nenabled = no\n[custom_server]\nauth = a.example\n", &options, err, sizeof err) &&
        strcmp(options.auth, "a.example") == 0);

    // the uniform `enabled` (which the core handles) is accepted but not a setting of ours
    CHECK(read_section("[custom_server]\nenabled = no\n", &options, err, sizeof err));

    // the web addresses: what the game asks itself is never encrypted, what the browser opens may be
    CHECK(read_section("[custom_server]\nbanners = http://cdn.example:8080/b\ncrash_reports = none\n"
        "website = https://a.example/play?x=1&y=2\n", &options, err, sizeof err));
    CHECK(strcmp(options.banners, "http://cdn.example:8080/b") == 0 && strcmp(options.crash_reports, "none") == 0 &&
        strcmp(options.website, "https://a.example/play?x=1&y=2") == 0);

    // too small an output buffer
    CHECK(read_section("", &options, err, sizeof err) && !wsmod_custom_server_args(&options, args, 4));

    const char* bad[] = {
            "auth = bad host\n", "auth = x\" /evil\n", "auth = \n", "auth_nc = bad host\n", "patcher = x /evil\n",
            "settings_folder = bad key\n", "settings_folder = \n", "server = x\n", "language = e\n", "language = e1\n",
            "realm_data_center_id = abc\n", "realm_data_center_id = 99999\n",
            "realm_data_center_id = 000000000000009\n",
            "realm_data_center_id = +5\n", "realm_data_center_id = -1\n", "bogus = 1\n",
            "custom_args = /auth caf\xc3\xa9\n", "args = /auth x\n", "supply_arguments = yes\n", "enabeld = no\n",
            "banners = a.example/banners/\n", "banners = https://a.example/\n", "banners = http://\n",
            "banners = http://a b/\n", "banners = None\n", "crash_reports = https://a.example/\n",
            "crash_reports = http:///errors.php\n", "website = ftp://a.example/\n", "website = a.example\n",
            "website = http://a.example/\"\n", "website = http://caf\xc3\xa9.example/\n",
        };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char text[256];
        snprintf(text, sizeof text, "[custom_server]\n%s", bad[i]);
        CHECK(!read_section(text, &options, err, sizeof err));
    }

    // the message names the line
    CHECK(!read_section("[custom_server]\nauth = a.example\nlanguage = e\n", &options, err, sizeof err) &&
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
