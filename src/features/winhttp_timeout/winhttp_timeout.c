// winhttp_timeout.c - time limits on the game's WinHTTP requests
//
// Hooks winhttp!WinHttpOpenRequest. When the game opens a request, the new request handle gets resolve, connect,
// send and receive timeouts from settings.ini, so a request nobody answers ends with an error callback instead
// of never finishing. With log_requests it also hooks winhttp!WinHttpConnect to log each host and port. Requests opened by anything other than the game's code are left alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "winhttp_timeout.h"

#include "options.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>

/// winhttp!WinHttpOpenRequest: opens a request on a connection and returns its handle (nullptr on failure).
typedef void* WINAPI OpenRequest(void* connect, LPCWSTR verb, LPCWSTR object, LPCWSTR version, LPCWSTR referrer,
                                 LPCWSTR* accept_types, DWORD flags);
/// winhttp!WinHttpConnect: opens a connection to a server and returns its handle (nullptr on failure).
typedef void* WINAPI Connect(void* session, LPCWSTR server, WORD port, DWORD reserved);

// declared through the types, so the compiler checks that each detour matches the function it replaces
static OpenRequest open_request_detour;
static Connect connect_detour;

static OpenRequest* g_real_open_request;
static Connect* g_real_connect;

/// winhttp!WinHttpSetTimeouts: sets a handle's four time limits, in milliseconds. Looked up when the feature is on,
/// so the proxy does not load winhttp.dll otherwise.
typedef BOOL WINAPI SetTimeouts(void* handle, int resolve_ms, int connect_ms, int send_ms, int receive_ms);
static SetTimeouts* g_set_timeouts;
static int g_timeout_ms = WSMOD_WINHTTP_TIMEOUT_DEFAULT_TIMEOUT_MS;
static bool g_log_requests;

/// Replacement for winhttp!WinHttpOpenRequest. Opens the request as usual, then, if the game's code asked for it,
/// sets the time limits on the new handle.
///
/// @param connect       The connection handle.
/// @param verb          "GET", "HEAD" and so on, or nullptr for GET.
/// @param object        The path being requested.
/// @param version       The HTTP version, or nullptr.
/// @param referrer      The referrer, or nullptr.
/// @param accept_types  The accepted content types, or nullptr.
/// @param flags         Request flags, passed through unchanged.
/// @return The request handle, or nullptr if it could not be opened (the real function's result).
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
/// @return The connection handle, or nullptr on failure (the real function's result).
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
    WSModWinhttpTimeoutOptions options;
    char error[160];
    if (!wsmod_winhttp_timeout_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("winhttp_timeout: [winhttp_timeout] rejected, nothing changed (%s)", error);
        return;
    }

    // the game uses winhttp already, so loading it here changes nothing; it just makes sure the hook finds it
    const HMODULE winhttp = LoadLibraryW(L"winhttp.dll");
    g_set_timeouts = winhttp ? (SetTimeouts*)(void*)GetProcAddress(winhttp, "WinHttpSetTimeouts") : nullptr;
    if (!g_set_timeouts) {
        wsmod_log("winhttp_timeout: winhttp.dll has no WinHttpSetTimeouts, nothing changed");
        return;
    }
    g_timeout_ms = (int)options.timeout_ms;
    g_log_requests = options.log_requests;
    if (!wsmod_hook_install_api(L"winhttp.dll", "WinHttpOpenRequest", (void*)open_request_detour,
                                (void**)&g_real_open_request)) {
        wsmod_log("winhttp_timeout: hook failed, requests keep their default time limits");
        return;
    }
    if (options.log_requests && !wsmod_hook_install_api(L"winhttp.dll", "WinHttpConnect", (void*)connect_detour,
                                                        (void**)&g_real_connect)) {
        wsmod_log("winhttp_timeout: could not log connections, requests are still limited");
    }
    wsmod_log("winhttp_timeout: game requests now time out after %u ms", (unsigned)options.timeout_ms);
}

const WSModFeature wsmod_winhttp_timeout_feature = {
        .name = "winhttp_timeout",
        .enabled_by_default = false,
        .description = WSMOD_WINHTTP_TIMEOUT_DESCRIPTION,
        .default_settings = WSMOD_WINHTTP_TIMEOUT_DEFAULT_SETTINGS,
        .keys = WSMOD_WINHTTP_TIMEOUT_KEYS,
        .apply = apply,
    };
