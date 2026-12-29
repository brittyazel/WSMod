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

/// Whether the server is this.
///
/// @param line  The command line.
/// @param auth  The login server.
/// @return True if so.
static bool server_is(const wchar_t* line, const char* auth) {
    make(line, "", "", "");
    return strcmp(g_out.auth, auth) == 0;
}

/// The server is that of the command line, without its port. What cannot stand in a web address is none.
static void test_server() {
    CHECK(server_is(L"/auth a-b_1.example /authNc b.example", "a-b_1.example"));
    CHECK(server_is(L"/lang en /AUTH a.example:6600", "a.example") && server_is(L"/auth 10.0.0.7:1", "10.0.0.7"));
    CHECK(server_is(L"", "") && server_is(L"/auth", "") && server_is(L"/authNc b.example", ""));
    CHECK(server_is(L"/auth ::1", "") && server_is(L"/auth a.example:x", ""));
    CHECK(server_is(L"/auth a/b", "") && server_is(L"/auth \x00e4.example", "") && server_is(L"/auth \"a b\"", ""));
    wchar_t line[400] = L"/auth ";
    for (size_t i = 6; i < 399; i++) {
        line[i] = L'a'; // longer than any name
    }
    CHECK(server_is(line, ""));
}

/// What is empty lies on the server, what is set is taken as it is, and none is an empty text.
static void test_addresses() {
    make(L"/auth a.example:6600", "", "", "");
    CHECK(strcmp(g_out.banners, "http://a.example/banners/") == 0 &&
        strcmp(g_out.crash_reports, "http://a.example/errors.php") == 0 &&
        strcmp(g_out.website, "http://a.example/") == 0);
    make(L"/auth a.example", "none", "none", "none");
    CHECK(!g_out.banners[0] && !g_out.crash_reports[0] && !g_out.website[0]);
    make(L"/auth a.example", "http://b.example/x/", "http://c.example/r", "https://d.example");
    CHECK(strcmp(g_out.banners, "http://b.example/x/") == 0 && strcmp(g_out.crash_reports, "http://c.example/r") == 0 &&
        strcmp(g_out.website, "https://d.example") == 0);
    make(L"/auth a.example", "http://b.example/x", "", ""); // the game puts data.json right behind it
    CHECK(strcmp(g_out.banners, "http://b.example/x/") == 0);
    make(L"/lang en", "", "", ""); // no server
    CHECK(!g_out.banners[0] && !g_out.crash_reports[0] && !g_out.website[0]);
    make(L"/lang en", "http://b.example/", "", "");
    CHECK(strcmp(g_out.banners, "http://b.example/") == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_server();
    test_addresses();
    return check_report();
}
