// report_sender.c - see report_sender.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "report_sender.h"

#include "request_limit.h"

#include "../../platform/clock.h"
#include "../../platform/dll.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>
#include <winhttp.h>

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/// FUN_140192440: writes the report of a crash or of an error, and sends it. One thread at a time is in it.
///
/// @param what  The exception, or what the game made up for an error of its own.
/// @return What to do about the exception.
typedef int32_t Report(EXCEPTION_POINTERS* what);
static constexpr uint32_t REPORT_RVA = 0x192440;
#define REPORT_START "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 54 41 55 41 56 41 57 48 8D AC 24 80 DB FF FF"
static Report report_detour;
static Report* g_real_report;

/// FUN_1401c37f0: opens a session with winhttp, with the player's proxy. Looking for that can take seconds.
///
/// @param session   Receives it.
/// @param address   The address that will be asked for.
/// @param in_steps  Not 0: the session's calls do not wait.
/// @return An HRESULT.
typedef int32_t OpenSession(HINTERNET* session, const wchar_t* address, int32_t in_steps);
static constexpr uint32_t OPEN_SESSION_RVA = 0x1c37f0;
#define OPEN_SESSION_START "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 48 8D 6C 24 A9 48 81 EC A0 00 00 00 33 C0"
static OpenSession open_session_detour;
static OpenSession* g_real_open_session;

/// The game's report on its way.
typedef struct {
    HINTERNET connection;
    HINTERNET request;
    HANDLE file; ///< All that is sent but the last line. It is deleted with its last handle.
    char boundary[64]; ///< What its parts have between them.
} GameUpload;

static_assert(offsetof(GameUpload, boundary) == 0x18);

/// The game's address, taken apart (its text, then a URL_COMPONENTS).
typedef struct {
    const wchar_t* text;
    URL_COMPONENTS parts;
} GameAddress;

static_assert(offsetof(GameAddress, parts.lpszHostName) == 0x20 && offsetof(GameAddress, parts.nPort) == 0x2c &&
    offsetof(GameAddress, parts.lpszUrlPath) == 0x50);

/// FUN_1401c4540: writes the report's last line and sends it, and waits for the answer.
///
/// @param upload   The report.
/// @param address  Where to.
/// @return An HRESULT. After a failure the game sends none for 30 s, then for twice that, and so on.
typedef int32_t Send(GameUpload* upload, const GameAddress* address);
static constexpr uint32_t SEND_RVA = 0x1c4540;
#define SEND_START "40 55 56 57 41 56 41 57 48 8D AC 24 80 FE FF FF 48 81 EC 80 02 00 00"
static Send send_detour;
static Send* g_real_send;

/// FUN_140191340: writes a dump of the game's memory, with dbghelp.
///
/// @param process     The game's.
/// @param process_id  Its id.
/// @param file        Where to.
/// @param type        How much of the memory.
/// @param what        The exception, and whose it is.
/// @return 0 if it could not be: then the game does not send the report.
typedef int32_t WriteDump(HANDLE process, DWORD process_id, HANDLE file, int32_t type, void* what);
static constexpr uint32_t WRITE_DUMP_RVA = 0x191340;
#define WRITE_DUMP_START "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 40 8B F2 48 8B E9"
static WriteDump write_dump_detour;
static WriteDump* g_real_write_dump;

/// The codes the game makes up for what it finds itself and goes on after. Two more, for fatal errors, end it.
static constexpr DWORD GAME_WARNING = 0xcfff0000;
static constexpr DWORD GAME_ERROR = 0xcfff0001;

static constexpr int MOST_AT_ONCE = 4; ///< Reports being sent. The game writes that many in a row at the most.
static constexpr size_t LONGEST_ADDRESS = 1024; ///< The game has room for this much.
static constexpr DWORD PIECE = 0x4000; ///< Of the file, sent at once.

/// A report for a thread to send.
typedef struct {
    HANDLE file;
    char boundary[64];
    wchar_t address[LONGEST_ADDRESS];
    wchar_t host[LONGEST_ADDRESS];
    wchar_t path[LONGEST_ADDRESS];
    INTERNET_PORT port;
    uint8_t piece[PIECE];
} Job;

static typeof(WinHttpOpen)* g_open;
static typeof(WinHttpConnect)* g_connect;
static typeof(WinHttpOpenRequest)* g_open_request;
static typeof(WinHttpSendRequest)* g_send_request;
static typeof(WinHttpWriteData)* g_write_data;
static typeof(WinHttpReceiveResponse)* g_receive_response;
static typeof(WinHttpQueryHeaders)* g_query_headers;
static typeof(WinHttpCloseHandle)* g_close_handle;

static _Atomic DWORD g_reporting; ///< The thread that reports an error the game goes on after; 0: none.
static bool g_dump_errors; ///< debug_dump_errors
static atomic_int g_sending; ///< How many reports are being sent.

/// Finds winhttp's functions.
///
/// @return False if one is missing.
static bool find_functions() {
    const struct {
        const char* name;
        void** place;
    } wanted[] = {
            {"WinHttpOpen", (void**)&g_open},
            {"WinHttpConnect", (void**)&g_connect},
            {"WinHttpOpenRequest", (void**)&g_open_request},
            {"WinHttpSendRequest", (void**)&g_send_request},
            {"WinHttpWriteData", (void**)&g_write_data},
            {"WinHttpReceiveResponse", (void**)&g_receive_response},
            {"WinHttpQueryHeaders", (void**)&g_query_headers},
            {"WinHttpCloseHandle", (void**)&g_close_handle},
        };
    for (size_t i = 0; i < sizeof wanted / sizeof wanted[0]; i++) {
        *wanted[i].place = wsmod_dll_system_export(L"winhttp.dll", wanted[i].name);
        if (!*wanted[i].place) {
            return false;
        }
    }
    return true;
}

/// Writes the last line behind the report, as the game does before it sends one.
///
/// @param job   The report.
/// @param size  Receives how long it is now.
/// @return False if it could not be, or if it is too long to send.
static bool finish_file(const Job* job, DWORD* size) {
    char line[128];
    const int length = snprintf(line, sizeof line, "\r\n--%s--\r\n", job->boundary);
    const LARGE_INTEGER nowhere = {};
    LARGE_INTEGER all;
    DWORD written = 0;
    if (length <= 0 || !SetFilePointerEx(job->file, nowhere, nullptr, FILE_END) ||
        !WriteFile(job->file, line, (DWORD)length, &written, nullptr) || written != (DWORD)length ||
        !GetFileSizeEx(job->file, &all) || all.HighPart != 0) {
        return false;
    }
    *size = all.LowPart;
    return SetFilePointerEx(job->file, nowhere, nullptr, FILE_BEGIN);
}

/// Sends the file on a request.
///
/// @param job      The report.
/// @param request  The request.
/// @param size     How long the file is.
/// @return The server's answer (200 and the like); 0 if there was none.
static DWORD send_file(Job* job, HINTERNET request, const DWORD size) {
    wchar_t header[128];
    swprintf(header, sizeof header / sizeof header[0], L"Content-Type: multipart/form-data; boundary=\"%hs\"\r\n",
             job->boundary);
    if (!g_send_request(request, header, (DWORD)-1, nullptr, 0, size, 0)) {
        return 0;
    }
    for (DWORD left = size; left > 0;) {
        DWORD got = 0;
        DWORD sent = 0;
        if (!ReadFile(job->file, job->piece, left < PIECE ? left : PIECE, &got, nullptr) || got == 0 ||
            !g_write_data(request, job->piece, got, &sent) || sent != got) {
            return 0;
        }
        left -= got;
    }
    DWORD status = 0;
    DWORD status_size = sizeof status;
    if (!g_receive_response(request, nullptr) ||
        !g_query_headers(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status,
                         &status_size, nullptr)) {
        return 0;
    }
    return status;
}

/// Sends a report, with a session of its own: the game closes its own at once.
///
/// @param job  The report.
/// @return The server's answer; 0 if there was none.
static DWORD send_report(Job* job) {
    HINTERNET session = nullptr;
    HINTERNET connection = nullptr;
    HINTERNET request = nullptr;
    DWORD status = 0;
    DWORD size;
    if (finish_file(job, &size) && g_real_open_session(&session, job->address, 0) >= 0 && session) {
        connection = g_connect(session, job->host, job->port, 0);
    }
    if (connection) {
        request = g_open_request(connection, L"POST", job->path, nullptr, nullptr, nullptr, 0);
    }
    // never without a limit: a server that does not answer would keep the thread, and the file, for ever
    if (request && wsmod_request_limit_give(request)) {
        status = send_file(job, request, size);
    }
    const HINTERNET handles[] = {request, connection, session};
    for (size_t i = 0; i < sizeof handles / sizeof handles[0]; i++) {
        if (handles[i]) {
            g_close_handle(handles[i]);
        }
    }
    return status;
}

/// Closes a report's file, which deletes it, and frees the rest.
///
/// @param job  The report.
static void free_job(Job* job) {
    if (job->file) {
        CloseHandle(job->file);
    }
    free(job);
}

/// The thread of one report. Nothing waits for it: if the game closes first, the report is in its folder all the same.
///
/// @param parameter  The Job; freed here.
/// @return 0.
static DWORD WINAPI send_thread(void* parameter) {
    Job* job = parameter;
    const int64_t start = wsmod_clock_ticks();
    const DWORD status = send_report(job);
    const double seconds = wsmod_clock_ms(wsmod_clock_ticks() - start) / 1000.0;
    // before the log says so: its line means that the file is gone and that there is room for another report
    free_job(job);
    atomic_fetch_sub(&g_sending, 1);
    if (status != 0) {
        wsmod_log(
            "custom_server: the game found an error; its report was sent in the background in %.1f s (answer %lu)",
            seconds, status);
    }
    else {
        wsmod_log("custom_server: the game found an error; its report could not be sent (tried for %.1f s), it is in "
                  "the game's folder Errors", seconds);
    }
    return 0;
}

/// Copies one of the game's texts.
///
/// @param from  The text; may be nullptr.
/// @param to    Receives it.
/// @return False if there is none, or if it is too long.
static bool copy_text(const wchar_t* from, wchar_t to[LONGEST_ADDRESS]) {
    const size_t length = from ? wcsnlen(from, LONGEST_ADDRESS) : LONGEST_ADDRESS;
    if (length == LONGEST_ADDRESS) {
        return false;
    }
    memcpy(to, from, (length + 1) * sizeof *to);
    return true;
}

/// Takes from the game what is needed to send a report without it.
///
/// @param upload   The report.
/// @param address  Where to.
/// @return It; nullptr if that failed.
static Job* make_job(const GameUpload* upload, const GameAddress* address) {
    Job* job = calloc(1, sizeof *job);
    if (!job) {
        return nullptr;
    }
    const HANDLE process = GetCurrentProcess();
    memcpy(job->boundary, upload->boundary, sizeof job->boundary);
    job->boundary[sizeof job->boundary - 1] = '\0';
    job->port = address->parts.nPort;
    // the game closes its handle of the file: with one of our own the file stays until it is sent
    if (!copy_text(address->text, job->address) || !copy_text(address->parts.lpszHostName, job->host) ||
        !copy_text(address->parts.lpszUrlPath, job->path) ||
        !DuplicateHandle(process, upload->file, process, &job->file, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
        free_job(job);
        return nullptr;
    }
    return job;
}

/// Hands a report to a thread.
///
/// @param upload   The report.
/// @param address  Where to.
/// @return False if it could not be.
static bool hand_over(const GameUpload* upload, const GameAddress* address) {
    if (atomic_fetch_add(&g_sending, 1) < MOST_AT_ONCE) {
        Job* job = make_job(upload, address);
        const HANDLE thread = job ? CreateThread(nullptr, 0, send_thread, job, 0, nullptr) : nullptr;
        if (thread) {
            CloseHandle(thread);
            return true;
        }
        if (job) {
            free_job(job);
        }
    }
    atomic_fetch_sub(&g_sending, 1);
    return false;
}

/// Whether the thread that asks reports an error, and the game goes on after it.
static bool game_goes_on() {
    return atomic_load(&g_reporting) == GetCurrentThreadId();
}

/// Notes whether the game goes on after this one. A crash while it reports is reported from within: hence the old value.
static int32_t report_detour(EXCEPTION_POINTERS* what) {
    const EXCEPTION_RECORD* record = what->ExceptionRecord;
    const bool goes_on = (record->ExceptionCode == GAME_WARNING || record->ExceptionCode == GAME_ERROR) &&
        !(record->ExceptionFlags & EXCEPTION_NONCONTINUABLE);
    const DWORD before = atomic_exchange(&g_reporting, goes_on ? GetCurrentThreadId() : 0);
    const int32_t result = g_real_report(what);
    atomic_store(&g_reporting, before);
    return result;
}

/// For a report that a thread will send, a session that is only there for the game to go on with: no look for a proxy.
static int32_t open_session_detour(HINTERNET* session, const wchar_t* address, const int32_t in_steps) {
    if (!game_goes_on()) {
        return g_real_open_session(session, address, in_steps);
    }
    *session = g_open(nullptr, WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    return *session ? S_OK : E_FAIL;
}

/// Hands the report to a thread, or has the game send it.
static int32_t send_detour(GameUpload* upload, const GameAddress* address) {
    if (!game_goes_on()) {
        return g_real_send(upload, address);
    }
    if (hand_over(upload, address)) {
        return S_OK;
    }
    wsmod_log("custom_server: the game found an error; its report is not sent, it is in the game's folder Errors");
    return E_FAIL;
}

/// Says that it is written: without one the game sends nothing.
static int32_t write_dump_detour(const HANDLE process, const DWORD process_id, const HANDLE file, const int32_t type,
                                 void* what) {
    if (game_goes_on() && !g_dump_errors) {
        return 1;
    }
    return g_real_write_dump(process, process_id, file, type, what);
}

/// All four or none.
void wsmod_report_sender_install(const bool dump_errors) {
    g_dump_errors = dump_errors;
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, REPORT_RVA, (void*)report_detour, (void**)&g_real_report);
    wsmod_hook_list_add(&hooks, OPEN_SESSION_RVA, (void*)open_session_detour, (void**)&g_real_open_session);
    wsmod_hook_list_add(&hooks, SEND_RVA, (void*)send_detour, (void**)&g_real_send);
    wsmod_hook_list_add(&hooks, WRITE_DUMP_RVA, (void*)write_dump_detour, (void**)&g_real_write_dump);
    if (!wsmod_game_image_matches_pattern(REPORT_RVA, REPORT_START) ||
        !wsmod_game_image_matches_pattern(WRITE_DUMP_RVA, WRITE_DUMP_START) ||
        !wsmod_game_image_matches_pattern(OPEN_SESSION_RVA, OPEN_SESSION_START) ||
        !wsmod_game_image_matches_pattern(SEND_RVA, SEND_START) || !find_functions() ||
        !wsmod_hook_list_install(&hooks, "custom_server")) {
        wsmod_log("custom_server: the code that sends reports is not the build this knows: the game stands still while "
            "it makes and sends one");
    }
}
