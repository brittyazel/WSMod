// test_addresses.c - host unit tests of `custom_server`'s `addresses`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/custom_server/addresses.h"

#include <string.h>

static WSModServerAddresses g_out;

/// Works the addresses out.
///
/// @param line           The command line.
/// @param banners        The three settings.
/// @param crash_reports  See banners.
/// @param website        See banners.
static void make(const wchar_t* line, const char* banners, const char* crash_reports, const char* website) {
    static WSModCustomServerOptions options;
    memset(&options, 0, sizeof options);
    strcpy(options.auth, "not.asked.example"); // the line says which server it is
    strcpy(options.banners, banners);
    strcpy(options.crash_reports, crash_reports);
    strcpy(options.website, website);
    memset(&g_out, 0x55, sizeof g_out);
    wsmod_server_addresses(&options, line, &g_out);
}

/// Whether the two servers are these.
///
/// @param line     The command line.
/// @param auth     The login server.
/// @param auth_nc  The NCSoft login server.
/// @return True if so.
static bool servers_are(const wchar_t* line, const char* auth, const char* auth_nc) {
    make(line, "", "", "");
    return !strcmp(g_out.auth, auth) && !strcmp(g_out.auth_nc, auth_nc);
}

/// The servers are those of the command line, without their ports; the second is the first if it is not named. What
/// cannot stand in a web address is none.
static void test_servers() {
    CHECK(servers_are(L"/auth a-b_1.example /authNc b.example", "a-b_1.example", "b.example"));
    CHECK(servers_are(L"/lang en /AUTH a.example:6600 /AUTHNC 10.0.0.7:1", "a.example", "10.0.0.7"));
    CHECK(servers_are(L"/auth a.example", "a.example", "a.example"));
    CHECK(servers_are(L"", "", "") && servers_are(L"/auth", "", ""));
    CHECK(servers_are(L"/authNc b.example", "", "b.example"));
    CHECK(servers_are(L"/auth ::1", "", "") && servers_are(L"/auth a.example:x", "", ""));
    CHECK(servers_are(L"/auth a/b", "", "") && servers_are(L"/auth \x00e4.example", "", ""));
    CHECK(servers_are(L"/auth \"a b\"", "", ""));
    wchar_t line[400] = L"/auth ";
    for (size_t i = 6; i < 399; i++) {
        line[i] = L'a'; // longer than any name
    }
    CHECK(servers_are(line, "", ""));
}

/// What is empty lies on the server, what is set is taken as it is, and none is none; for the crash reports, which the
/// game would send to its old address, that is the player's own computer. No address is ever left to the game.
static void test_addresses() {
    make(L"/auth a.example:6600", "", "", "");
    CHECK(!strcmp(g_out.banners, "http://a.example/banners/") &&
          !strcmp(g_out.crash_reports, "http://a.example/errors.php") && !strcmp(g_out.website, "http://a.example/"));
    make(L"/auth a.example", "none", "none", "none");
    CHECK(!g_out.banners[0] && !strcmp(g_out.crash_reports, "http://127.0.0.1/errors.php") && !g_out.website[0]);
    make(L"/auth a.example", "http://b.example/x/", "http://c.example/r", "https://d.example");
    CHECK(!strcmp(g_out.banners, "http://b.example/x/") && !strcmp(g_out.crash_reports, "http://c.example/r") &&
          !strcmp(g_out.website, "https://d.example"));
    make(L"/auth a.example", "http://b.example/x", "", ""); // the game puts data.json right behind it
    CHECK(!strcmp(g_out.banners, "http://b.example/x/"));
    make(L"/lang en", "", "", ""); // no server
    CHECK(!g_out.banners[0] && !strcmp(g_out.crash_reports, "http://127.0.0.1/errors.php") && !g_out.website[0]);
    make(L"/lang en", "http://b.example/", "", "");
    CHECK(!strcmp(g_out.banners, "http://b.example/"));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_servers();
    test_addresses();
    return check_report();
}
