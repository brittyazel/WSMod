// test_request_limit.c - tests of `custom_server`'s `request_limit`: the game's requests get their limits, nobody else's
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for winhttp's two functions.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/custom_server/request_limit.h"
#include "platform/dll.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <windows.h>

#include <string.h>

typedef void* WINAPI OpenRequest(void* connection, LPCWSTR verb, LPCWSTR object, LPCWSTR version, LPCWSTR referrer,
                                 LPCWSTR* types, DWORD flags);

static OpenRequest* g_open_request; ///< What the game runs now.
static bool g_has_limits; ///< winhttp has the function for them.
static bool g_games; ///< The game asks.
static bool g_opens; ///< The request can be made.
static int g_set; ///< How often limits were set.
static int g_answer_set; ///< And that for the answer.
static int g_logged;
static int g_connection;
static int g_request;
static LPCWSTR g_types[1];

void wsmod_log([[maybe_unused]] const char* format, ...) {
    g_logged++;
}

bool wsmod_game_image_contains([[maybe_unused]] const void* address) {
    return g_games;
}

/// winhttp's.
static BOOL WINAPI set_timeouts(void* handle, const int resolve_ms, const int connect_ms, const int send_ms,
                                const int receive_ms) {
    CHECK(handle == &g_request && resolve_ms == 10000 && connect_ms == 10000 && send_ms == 10000 &&
        receive_ms == 10000);
    g_set++;
    return TRUE;
}

/// winhttp's: the limit for the answer to begin.
static BOOL WINAPI set_option(void* handle, const DWORD option, void* value, const DWORD size) {
    DWORD ms = 0;
    CHECK(handle == &g_request && option == 7 && size == sizeof ms);
    memcpy(&ms, value, sizeof ms);
    CHECK(ms == 10000);
    g_answer_set++;
    return TRUE;
}

/// winhttp's: everything is passed on.
static void* WINAPI open_request(void* connection, LPCWSTR verb, LPCWSTR object, LPCWSTR version, LPCWSTR referrer,
                                 LPCWSTR* types, const DWORD flags) {
    CHECK(connection == &g_connection && wcscmp(verb, L"HEAD") == 0 && wcscmp(object, L"/banners/data.json") == 0 &&
        !version &&
        wcscmp(referrer, L"r") == 0 && types == g_types && flags == 5);
    return g_opens ? &g_request : nullptr;
}

void* wsmod_dll_system_export(const wchar_t* module, const char* name) {
    CHECK(wcscmp(module, L"winhttp.dll") == 0);
    if (strcmp(name, "WinHttpSetOption") == 0) {
        return (void*)set_option;
    }
    CHECK(strcmp(name, "WinHttpSetTimeouts") == 0);
    return g_has_limits ? (void*)set_timeouts : nullptr;
}

bool wsmod_hook_install_api(const wchar_t* module, const char* function, void* detour, void** original) {
    CHECK(wcscmp(module, L"winhttp.dll") == 0 && strcmp(function, "WinHttpOpenRequest") == 0);
    g_open_request = (OpenRequest*)detour;
    *original = (void*)open_request;
    return true;
}

/// Makes a request.
///
/// @return Its handle.
static void* ask() {
    return g_open_request(&g_connection, L"HEAD", L"/banners/data.json", nullptr, L"r", g_types, 5);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    wsmod_request_limit_install();
    CHECK(!g_open_request && g_logged == 1);
    g_has_limits = true;
    wsmod_request_limit_install();
    CHECK(g_open_request && g_logged == 1);
    CHECK(ask() == nullptr && g_set == 0);
    g_opens = true;
    CHECK(ask() == &g_request && g_set == 0 && g_answer_set == 0); // not the game's
    g_games = true;
    CHECK(ask() == &g_request && g_set == 1 && g_answer_set == 1);
    g_opens = false;
    CHECK(ask() == nullptr && g_set == 1);
    return check_report();
}
