// request_limit.c - see request_limit.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "request_limit.h"

#include "../../platform/dll.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

/// How long each step of a request may take, in milliseconds: finding the server, reaching it, sending, waiting for the
/// answer, and each part of that.
static constexpr int LIMIT_MS = 10000;
/// WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT: the limit for the answer to begin, 90 s else. WinHttpSetTimeouts leaves it
/// as it is.
static constexpr DWORD ANSWER_LIMIT_OPTION = 7;

/// winhttp!WinHttpOpenRequest: makes a request on a connection.
///
/// @param connection  The connection.
/// @param verb        "GET", "HEAD", and the like; nullptr for the first.
/// @param object      What is asked for.
/// @param version     The version of HTTP, or nullptr.
/// @param referrer    The page it comes from, or nullptr.
/// @param types       What is accepted, or nullptr.
/// @param flags       Its flags.
/// @return Its handle, or nullptr.
typedef void* WINAPI OpenRequest(void* connection, LPCWSTR verb, LPCWSTR object, LPCWSTR version, LPCWSTR referrer,
                                 LPCWSTR* types, DWORD flags);
static OpenRequest open_request_detour;
static OpenRequest* g_real_open_request;

/// winhttp!WinHttpSetTimeouts: sets a handle's four limits, in milliseconds.
///
/// @param handle      The handle.
/// @param resolve_ms  For the server's address.
/// @param connect_ms  For the connection.
/// @param send_ms     For what is sent.
/// @param receive_ms  For what is received.
/// @return Zero if they could not be set.
typedef BOOL WINAPI SetTimeouts(void* handle, int resolve_ms, int connect_ms, int send_ms, int receive_ms);
static SetTimeouts* g_set_timeouts;

/// winhttp!WinHttpSetOption: sets one of a handle's options.
///
/// @param handle  The handle.
/// @param option  Which.
/// @param value   Its value.
/// @param size    The value's size, in bytes.
/// @return Zero if it could not be set.
typedef BOOL WINAPI SetOption(void* handle, DWORD option, void* value, DWORD size);
static SetOption* g_set_option;

/// Its four steps, and the wait for the answer.
bool wsmod_request_limit_give(void* request) {
    if (!g_set_timeouts || !g_set_option) {
        return false;
    }
    DWORD answer_ms = LIMIT_MS;
    const bool steps = g_set_timeouts(request, LIMIT_MS, LIMIT_MS, LIMIT_MS, LIMIT_MS);
    return g_set_option(request, ANSWER_LIMIT_OPTION, &answer_ms, sizeof answer_ms) && steps;
}

/// Makes the request, and gives it the limits if it is the game's.
static void* WINAPI open_request_detour(void* connection, LPCWSTR verb, LPCWSTR object, LPCWSTR version,
                                        LPCWSTR referrer, LPCWSTR* types, const DWORD flags) {
    void* request = g_real_open_request(connection, verb, object, version, referrer, types, flags);
    if (request && wsmod_game_image_contains(__builtin_return_address(0)) && !wsmod_request_limit_give(request)) {
        wsmod_log("custom_server: a web request has no limit (error %lu)", GetLastError());
    }
    return request;
}

/// The limits' functions first: without them there is nothing to hook for.
void wsmod_request_limit_install() {
    g_set_timeouts = (SetTimeouts*)wsmod_dll_system_export(L"winhttp.dll", "WinHttpSetTimeouts");
    g_set_option = (SetOption*)wsmod_dll_system_export(L"winhttp.dll", "WinHttpSetOption");
    if (!g_set_timeouts || !g_set_option ||
        !wsmod_hook_install_api(L"winhttp.dll", "WinHttpOpenRequest", (void*)open_request_detour,
                                (void**)&g_real_open_request)) {
        wsmod_log("custom_server: the game's web requests have no limit: it may hang as it closes if the server does "
            "not answer");
    }
}
