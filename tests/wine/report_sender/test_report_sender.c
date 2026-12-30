// test_report_sender.c - tests of `custom_server`'s `report_sender`: an error's report is sent by a thread, a crash's by
// the game
//
// A Windows program, run under Wine by run_wine_test.sh. It does what the game does as it reports, with winhttp itself,
// and has a server of its own that takes its time to answer.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "features/custom_server/report_sender.h"
#include "features/custom_server/request_limit.h"
#include "platform/clock.h"
#include "platform/dll.h"
#include "platform/game/image.h"
#include "platform/hook.h"

#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static constexpr uint32_t REPORT_RVA = 0x192440;
static constexpr uint32_t OPEN_SESSION_RVA = 0x1c37f0;
static constexpr uint32_t SEND_RVA = 0x1c4540;
static constexpr uint32_t WRITE_DUMP_RVA = 0x191340;
static constexpr DWORD ANSWER_AFTER_MS = 700;
static constexpr int BODY = 100000; ///< More than one piece.
#define BOUNDARY "00001234_MultipartBoundary_00005678"

typedef struct {
    HINTERNET connection;
    HINTERNET request;
    HANDLE file;
    char boundary[64];
} Upload;

typedef struct {
    const wchar_t* text;
    URL_COMPONENTS parts;
} Address;

typedef int32_t Report(EXCEPTION_POINTERS* what);
typedef int32_t OpenSession(HINTERNET* session, const wchar_t* address, int32_t in_steps);
typedef int32_t Send(Upload* upload, const Address* address);
typedef int32_t WriteDump(HANDLE process, DWORD process_id, HANDLE file, int32_t type, void* what);
static Report* g_report; ///< What the game runs now.
static WriteDump* g_write_dump;
static OpenSession* g_open_session;
static Send* g_send;

static bool g_known = true; ///< The game's code is the build's.
static bool g_limited = true; ///< Requests can be given limits.
static INTERNET_PORT g_port; ///< The server's.
static char g_got[BODY + 4096]; ///< What it was sent last.
static atomic_int g_got_size;
static atomic_int g_answers; ///< How many it gave.
static atomic_int g_games_sessions; ///< How many the game opened, on its own thread.
static atomic_int g_threads_sessions; ///< And on others.
static int g_dumps; ///< How many the game wrote.
static int g_games_sends; ///< How many reports the game sent.
static int32_t g_sent; ///< What it was told of the last.
static DWORD g_game_thread;
static wchar_t g_file[MAX_PATH]; ///< The last report's.
static EXCEPTION_POINTERS* g_crash_within; ///< Comes up while the game reports.

bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known;
}

void* wsmod_dll_system_export(const wchar_t* module, const char* name) {
    return (void*)GetProcAddress(LoadLibraryW(module), name);
}

bool wsmod_request_limit_give(void* request) {
    return request && g_limited;
}

/// The game's own: opens a session.
static int32_t games_open_session(HINTERNET* session, const wchar_t* address, const int32_t in_steps) {
    CHECK(wcsstr(address, L"/errors.php") && in_steps == 0);
    atomic_fetch_add(GetCurrentThreadId() == g_game_thread ? &g_games_sessions : &g_threads_sessions, 1);
    *session = WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    return *session ? S_OK : E_FAIL;
}

/// The game's own: sends a report. Here it is only counted.
static int32_t games_send(Upload* upload, [[maybe_unused]] const Address* address) {
    CHECK(upload->connection && GetCurrentThreadId() == g_game_thread);
    g_games_sends++;
    return S_OK;
}

/// The game's own: writes a dump. Here it is only counted.
static int32_t games_write_dump(const HANDLE process, const DWORD process_id, const HANDLE file, const int32_t type,
                                void* what) {
    CHECK(process == GetCurrentProcess() && process_id == 11 && file == &g_dumps && type == 2 && what == &g_port);
    g_dumps++;
    return 7;
}

/// The game's own, in short: writes a dump, opens a session, makes the file, has it sent, and closes everything.
static int32_t games_report([[maybe_unused]] EXCEPTION_POINTERS* what) {
    if (g_crash_within) {
        EXCEPTION_POINTERS* crash = g_crash_within;
        g_crash_within = nullptr;
        g_report(crash);
    }
    const int dumps = g_dumps;
    const int32_t written_dump = g_write_dump(GetCurrentProcess(), 11, &g_dumps, 2, &g_port);
    CHECK(written_dump == (g_dumps == dumps ? 1 : 7)); // else the game sends nothing
    wchar_t text[64];
    wchar_t host[] = L"127.0.0.1";
    wchar_t path[] = L"/errors.php";
    swprintf(text, 64, L"http://127.0.0.1:%d/errors.php", g_port);
    Address address = {.text = text, .parts = {.lpszHostName = host, .nPort = g_port, .lpszUrlPath = path}};
    Upload upload = {.boundary = BOUNDARY};
    HINTERNET session = nullptr;
    CHECK(g_open_session(&session, text, 0) >= 0 && session);
    upload.connection = WinHttpConnect(session, host, g_port, 0);
    CHECK(upload.connection != nullptr);
    wchar_t folder[MAX_PATH];
    GetTempPathW(MAX_PATH, folder);
    GetTempFileNameW(folder, L"ERR", 0, g_file);
    upload.file = CreateFileW(g_file, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_FLAG_DELETE_ON_CLOSE | FILE_ATTRIBUTE_TEMPORARY, nullptr);
    CHECK(upload.file != INVALID_HANDLE_VALUE);
    static char body[BODY];
    for (int i = 0; i < BODY; i++) {
        body[i] = (char)('a' + i % 23);
    }
    DWORD written;
    WriteFile(upload.file, body, BODY, &written, nullptr);
    g_sent = g_send(&upload, &address);
    CHECK(upload.request == nullptr);
    WinHttpCloseHandle(upload.connection);
    CloseHandle(upload.file);
    WinHttpCloseHandle(session);
    memset(text, 'x', sizeof text);
    memset(host, 'x', sizeof host);
    memset(path, 'x', sizeof path);
    return -1;
}

void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count++] = target;
}

bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    for (size_t i = 0; i < list->count; i++) {
        const WSModHookTarget* target = &list->targets[i];
        if (target->rva == REPORT_RVA) {
            g_report = (Report*)target->detour;
            *target->original = (void*)games_report;
        }
        else if (target->rva == OPEN_SESSION_RVA) {
            g_open_session = (OpenSession*)target->detour;
            *target->original = (void*)games_open_session;
        }
        else if (target->rva == WRITE_DUMP_RVA) {
            g_write_dump = (WriteDump*)target->detour;
            *target->original = (void*)games_write_dump;
        }
        else if (target->rva == SEND_RVA) {
            g_send = (Send*)target->detour;
            *target->original = (void*)games_send;
        }
    }
    return list->count == 4;
}

/// Takes one request, waits, and answers it.
///
/// @param from  Its connection.
static void serve(const SOCKET from) {
    static char head[4096 + BODY];
    int size = 0;
    int all = -1;
    while (all < 0 || size < all) {
        const int got = recv(from, head + size, (int)sizeof head - 1 - size, 0);
        if (got <= 0) {
            break;
        }
        size += got;
        head[size] = '\0';
        const char* end = strstr(head, "\r\n\r\n");
        const char* length = strstr(head, "Content-Length: ");
        if (all < 0 && end && length) {
            all = (int)(end + 4 - head) + atoi(length + 16);
        }
    }
    Sleep(ANSWER_AFTER_MS);
    memcpy(g_got, head, (size_t)size + 1);
    atomic_store(&g_got_size, size);
    atomic_fetch_add(&g_answers, 1);
    static const char ANSWER[] = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    send(from, ANSWER, sizeof ANSWER - 1, 0);
    closesocket(from);
}

/// The server's thread.
///
/// @param parameter  Its socket.
/// @return 0.
static DWORD WINAPI server(void* parameter) {
    const SOCKET listener = (SOCKET)(uintptr_t)parameter;
    while (true) {
        const SOCKET from = accept(listener, nullptr, nullptr);
        if (from == INVALID_SOCKET) {
            return 0;
        }
        serve(from);
    }
}

/// Starts the server.
static void start_server() {
    WSADATA data;
    CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
    const SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int size = sizeof at;
    CHECK(bind(listener, (struct sockaddr*)&at, size) == 0 && listen(listener, 8) == 0);
    CHECK(getsockname(listener, (struct sockaddr*)&at, &size) == 0);
    g_port = ntohs(at.sin_port);
    CloseHandle(CreateThread(nullptr, 0, server, (void*)(uintptr_t)listener, 0, nullptr));
}

/// Has the game report something.
///
/// @param code   What.
/// @param flags  The exception's.
/// @return How long the game stood still, in milliseconds.
static double report(const DWORD code, const DWORD flags) {
    EXCEPTION_RECORD record = {.ExceptionCode = code, .ExceptionFlags = flags};
    EXCEPTION_POINTERS what = {.ExceptionRecord = &record};
    const int64_t start = wsmod_clock_ticks();
    CHECK(g_report(&what) == -1);
    return wsmod_clock_ms(wsmod_clock_ticks() - start);
}

/// Waits for lines in the log, 15 s at most. Once they have not come, it waits no more: the test has failed.
///
/// @param count  How many there are to be, of all so far.
/// @return False if they did not come.
static bool wait_for_lines(const int count) {
    static bool missed;
    for (int i = 0; i < 1500 && !missed && stand_in_log_count() < count; i++) {
        Sleep(10);
    }
    missed = missed || stand_in_log_count() != count;
    return !missed;
}

/// The whole report arrives, its last line too, while the game goes on.
static void test_error() {
    const double ms = report(0xcfff0001, 0);
    CHECK(ms < ANSWER_AFTER_MS / 2 && g_sent == S_OK && atomic_load(&g_answers) == 0);
    CHECK(GetFileAttributesW(g_file) != INVALID_FILE_ATTRIBUTES); // still being sent
    CHECK(wait_for_lines(1) && strstr(stand_in_log_last(), "answer 200"));
    CHECK(atomic_load(&g_answers) == 1 && atomic_load(&g_games_sessions) == 0 &&
        atomic_load(&g_threads_sessions) == 1 && g_games_sends == 0 && g_dumps == 0);
    CHECK(strncmp(g_got, "POST /errors.php HTTP/1.1\r\n", 27) == 0);
    CHECK(strstr(g_got, "Content-Type: multipart/form-data; boundary=\"" BOUNDARY "\"\r\n"));
    static const char LAST[] = "\r\n--" BOUNDARY "--\r\n";
    const char* body = strstr(g_got, "\r\n\r\n");
    CHECK(body && atomic_load(&g_got_size) - (int)(body + 4 - g_got) == BODY + (int)sizeof LAST - 1);
    bool same = body != nullptr;
    for (int i = 0; same && i < BODY; i++) {
        same = body[4 + i] == (char)('a' + i % 23);
    }
    CHECK(same && strcmp(body + 4 + BODY, LAST) == 0);
    Sleep(50);
    CHECK(GetFileAttributesW(g_file) == INVALID_FILE_ATTRIBUTES);
}

/// What ends the game is sent by the game, which waits for it.
static void test_crashes() {
    const struct {
        DWORD code;
        DWORD flags;
    } crashes[] = {{0xc0000005, 0}, {0xcfff0002, 0}, {0xcfff0003, 0}, {0xcfff0001, EXCEPTION_NONCONTINUABLE}};
    for (int i = 0; i < 4; i++) {
        report(crashes[i].code, crashes[i].flags);
        CHECK(g_games_sends == i + 1 && atomic_load(&g_games_sessions) == i + 1 && g_dumps == i + 1);
    }
    CHECK(stand_in_log_count() == 1);

    // a crash while an error is reported, and the error's report goes on after it
    EXCEPTION_RECORD record = {.ExceptionCode = 0xc0000005};
    EXCEPTION_POINTERS crash = {.ExceptionRecord = &record};
    g_crash_within = &crash;
    report(0xcfff0000, 0);
    CHECK(g_games_sends == 5 && g_dumps == 5 && wait_for_lines(2) && strstr(stand_in_log_last(), "answer 200"));
}

/// Four at once at the most; the game is told of the rest, and holds off.
static void test_many() {
    for (int i = 0; i < 4; i++) {
        report(0xcfff0001, 0);
        CHECK(g_sent == S_OK);
    }
    report(0xcfff0001, 0);
    CHECK(g_sent < 0 && strstr(stand_in_log_last(), "is not sent"));
    CHECK(wait_for_lines(7) && atomic_load(&g_answers) == 6 && g_games_sends == 5);
    Sleep(50);
    report(0xcfff0001, 0); // there is room again
    CHECK(g_sent == S_OK && wait_for_lines(8) && atomic_load(&g_answers) == 7);
}

/// No server, or a request without limits: told in the log, and the next one works.
static void test_failures() {
    const INTERNET_PORT port = g_port;
    g_port = 1;
    CHECK(report(0xcfff0001, 0) < ANSWER_AFTER_MS / 2 && g_sent == S_OK);
    CHECK(wait_for_lines(9) && strstr(stand_in_log_last(), "could not be sent"));
    g_port = port;
    g_limited = false;
    report(0xcfff0001, 0);
    CHECK(wait_for_lines(10) && strstr(stand_in_log_last(), "could not be sent") && atomic_load(&g_answers) == 7);
    g_limited = true;
}

/// With debug_dump_errors an error's report has its dump, and is sent as the others are.
static void test_dumped_errors() {
    CHECK(g_dumps == 5);
    wsmod_report_sender_install(true);
    report(0xcfff0001, 0);
    CHECK(g_dumps == 6 && g_games_sends == 5 && wait_for_lines(11) && strstr(stand_in_log_last(), "answer 200"));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_game_thread = GetCurrentThreadId();
    start_server();
    g_known = false;
    wsmod_report_sender_install(false);
    CHECK(!g_report && stand_in_log_count() == 1);
    stand_in_log_clear();
    g_known = true;
    wsmod_report_sender_install(false);
    CHECK(g_report && g_open_session && g_send && g_write_dump && stand_in_log_count() == 0);
    test_error();
    test_crashes();
    test_many();
    test_failures();
    test_dumped_errors();
    return check_report();
}
