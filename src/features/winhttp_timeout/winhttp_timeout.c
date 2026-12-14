// winhttp_timeout.c - time limits on the game's WinHTTP requests
//
// Hooks winhttp!WinHttpOpenRequest. When the game opens a request, the new request handle gets resolve, connect,
// send and receive timeouts from settings.ini, so a request nobody answers ends with an error callback instead
// of never finishing. With log_requests it also hooks winhttp!WinHttpConnect to log each host and port. Requests opened by anything other than the game's code are left alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "winhttp_timeout.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>

constexpr uint32_t DEFAULT_TIMEOUT_MS = 10000;
constexpr uint32_t MIN_TIMEOUT_MS = 1000;
constexpr uint32_t MAX_TIMEOUT_MS = 600000;

static const char* const KEYS[] = {"timeout_ms", "log_requests", nullptr};

static void* (WINAPI *g_real_open_request)(void*, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR*, DWORD);
static void* (WINAPI *g_real_connect)(void*, LPCWSTR, WORD, DWORD);
static BOOL (WINAPI *g_set_timeouts)(void*, int, int, int, int);
static int g_timeout_ms = DEFAULT_TIMEOUT_MS;
static bool g_log_requests;

/// Replacement for winhttp!WinHttpOpenRequest. Opens the request as usual, then, if the game's code asked for it,
/// sets the time limits on the new handle.
///
/// @param connect       The connection handle.
/// @param verb          "GET", "HEAD" and so on, or NULL for GET.
/// @param object        The path being requested.
/// @param version       The HTTP version, or NULL.
/// @param referrer      The referrer, or NULL.
/// @param accept_types  The accepted content types, or NULL.
/// @param flags         Request flags, passed through unchanged.
/// @return The request handle, or NULL if it could not be opened (the real function's result).
static void* WINAPI open_request_detour(void* connect, LPCWSTR verb, LPCWSTR object, LPCWSTR version,
                                        LPCWSTR referrer, LPCWSTR* accept_types, const DWORD flags) {
    void* request = g_real_open_request(connect, verb, object, version, referrer, accept_types, flags);
    if (request && wsmod_game_image_contains(__builtin_return_address(0))) {
        if (g_log_requests) {
            wsmod_log("winhttp_timeout: request %ls %ls", verb ? verb : L"GET", object ? object : L"/");
        }
        if (!g_set_timeouts(request, g_timeout_ms, g_timeout_ms, g_timeout_ms, g_timeout_ms)) {
            wsmod_log("winhttp_timeout: could not set the time limits (error %lu)", GetLastError());
        }
    }
    return request;
}

/// Replacement for winhttp!WinHttpConnect. Only used to log which host and port the game connects to, so a
/// request in the log can be tied to a server. Behaves exactly like the real function.
///
/// @param session  The session handle.
/// @param server   Host name or address.
/// @param port     Port number (0 for the default of the request's scheme).
/// @param reserved Reserved, passed through.
/// @return The connection handle, or NULL on failure (the real function's result).
static void* WINAPI connect_detour(void* session, LPCWSTR server, const WORD port, const DWORD reserved) {
    void* connection = g_real_connect(session, server, port, reserved);
    if (g_log_requests && wsmod_game_image_contains(__builtin_return_address(0))) {
        wsmod_log("winhttp_timeout: connect %ls port %u%s", server ? server : L"?", (unsigned)port,
                  connection ? "" : " (failed)");
    }
    return connection;
}

/// Reads the settings, then hooks WinHttpOpenRequest.
///
/// @param settings  The [winhttp_timeout] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    uint32_t timeout_ms = DEFAULT_TIMEOUT_MS;
    bool log_requests = false;
    char error[160];
    if (!wsmod_ini_section_uint(settings, "timeout_ms", MIN_TIMEOUT_MS, MAX_TIMEOUT_MS, &timeout_ms, error,
                                sizeof error) ||
        !wsmod_ini_section_flag(settings, "log_requests", &log_requests, error, sizeof error)) {
        wsmod_log("winhttp_timeout: [winhttp_timeout] rejected, nothing changed (%s)", error);
        return;
    }

    // the game uses winhttp already, so loading it here changes nothing; it just makes sure the hook finds it
    const HMODULE winhttp = LoadLibraryW(L"winhttp.dll");
    g_set_timeouts = winhttp
                         ? (BOOL (WINAPI *)(void*, int, int, int, int))(void*)GetProcAddress(
                             winhttp, "WinHttpSetTimeouts")
                         : nullptr;
    if (!g_set_timeouts) {
        wsmod_log("winhttp_timeout: winhttp.dll has no WinHttpSetTimeouts, nothing changed");
        return;
    }
    g_timeout_ms = (int)timeout_ms;
    g_log_requests = log_requests;
    if (!wsmod_hook_install_api(L"winhttp.dll", "WinHttpOpenRequest", (void*)open_request_detour,
                                (void**)&g_real_open_request)) {
        wsmod_log("winhttp_timeout: hook failed, requests keep their default time limits");
        return;
    }
    if (log_requests && !wsmod_hook_install_api(L"winhttp.dll", "WinHttpConnect", (void*)connect_detour,
                                                (void**)&g_real_connect)) {
        wsmod_log("winhttp_timeout: could not log connections, requests are still limited");
    }
    wsmod_log("winhttp_timeout: game requests now time out after %u ms", (unsigned)timeout_ms);
}

const WSModFeature wsmod_winhttp_timeout_feature = {
        .name = "winhttp_timeout",
        .enabled_by_default = false,
        .default_settings =
        "# Off by default. The game waits for its web requests (asset downloads) with no time limit, so one that\n"
        "# is never answered can freeze the game, for example when quitting. This gives each request a time limit.\n"
        "# enabled = yes\n"
        "# how long, in milliseconds, a request may take to connect, send or receive before it fails (1000-600000)\n"
        "# timeout_ms = 10000\n"
        "# log every connection's host and port and every request's verb and path, to see which one is not answered\n"
        "# log_requests = no\n",
        .keys = KEYS,
        .apply = apply,
    };
