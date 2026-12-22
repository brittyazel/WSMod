// probe - a stand-in for the game used by the agent's Wine tests (run_agent_test.sh, run_launcher_test.sh)
//
// It imports VERSION.dll statically (like WildStar64.exe), so WSMod's test DLL loads and, from its wsmod/mods, the
// agent. It says that its own code ran (the agent ends a run it refuses before that), prints the command line the way
// the game reads it, says whether the test account's variables are still in its environment, opens the connections
// PROBE_CONNECT and PROBE_CONNECT_EX name (an IPv4 address and port, with connect and with ConnectEx, so the agent's
// connection guard can be checked), and stays running for PROBE_SLEEP_MS milliseconds if that is set (so a run's time
// limit can run out while it runs).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>

/// Reads "a.b.c.d:port" into a socket address.
///
/// @param text     The address and port.
/// @param address  Receives the socket address.
/// @return False if the text is not an IPv4 address and port.
static bool read_target(const char* text, struct sockaddr_in* address) {
    char host[64];
    const char* colon = strrchr(text, ':');
    if (!colon || (size_t)(colon - text) >= sizeof host) {
        return false;
    }
    memcpy(host, text, (size_t)(colon - text));
    host[colon - text] = '\0';
    memset(address, 0, sizeof *address);
    address->sin_family = AF_INET;
    address->sin_port = htons((u_short)strtoul(colon + 1, nullptr, 10));
    return InetPtonA(AF_INET, host, &address->sin_addr) == 1;
}

/// Opens a TCP connection to "a.b.c.d:port" with connect and prints "connect=ok" or "connect=error <code>".
///
/// @param text  The address and port.
static void try_connect(const char* text) {
    struct sockaddr_in address;
    const SOCKET connection = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (!read_target(text, &address) || connection == INVALID_SOCKET) {
        printf("connect=bad\n");
        return;
    }
    if (connect(connection, (const struct sockaddr*)&address, sizeof address) == 0) {
        printf("connect=ok\n");
    }
    else {
        printf("connect=error %d\n", WSAGetLastError());
    }
    closesocket(connection);
}

/// Opens a TCP connection to "a.b.c.d:port" with ConnectEx (taken from WSAIoctl, as programs get it) and prints
/// "connect_ex=ok" or "connect_ex=error <code>".
///
/// @param text  The address and port.
static void try_connect_ex(const char* text) {
    struct sockaddr_in address;
    const SOCKET connection = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (!read_target(text, &address) || connection == INVALID_SOCKET) {
        printf("connect_ex=bad\n");
        return;
    }
    GUID id = WSAID_CONNECTEX;
    LPFN_CONNECTEX connect_ex = nullptr;
    DWORD returned = 0;
    struct sockaddr_in local = {.sin_family = AF_INET};
    if (WSAIoctl(connection, SIO_GET_EXTENSION_FUNCTION_POINTER, &id, sizeof id, &connect_ex, sizeof connect_ex,
                 &returned, nullptr, nullptr) != 0 ||
        bind(connection, (const struct sockaddr*)&local, sizeof local) != 0) {
        printf("connect_ex=bad\n");
        closesocket(connection);
        return;
    }
    OVERLAPPED overlapped = {};
    overlapped.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    DWORD sent = 0;
    bool connected = connect_ex(connection, (const struct sockaddr*)&address, sizeof address, nullptr, 0, &sent,
                                &overlapped);
    int error = connected ? 0 : WSAGetLastError();
    if (!connected && error == ERROR_IO_PENDING) {
        DWORD flags = 0;
        WaitForSingleObject(overlapped.hEvent, 5000);
        connected = WSAGetOverlappedResult(connection, &overlapped, &sent, FALSE, &flags);
        error = connected ? 0 : WSAGetLastError();
    }
    if (connected) {
        printf("connect_ex=ok\n");
    }
    else {
        printf("connect_ex=error %d\n", error);
    }
    CloseHandle(overlapped.hEvent);
    closesocket(connection);
}

/// Calls GetFileVersionInfoSizeW, which goes through the proxy; says its own code ran; prints the command line the way
/// the game reads it: argv[0] is its first word; then whether the test account's variables are still set; then opens
/// the connections PROBE_CONNECT and PROBE_CONNECT_EX name; then sleeps for PROBE_SLEEP_MS milliseconds, if that is
/// set.
///
/// @return 0.
int main() {
    DWORD handle;
    GetFileVersionInfoSizeW(L"C:\\windows\\system32\\kernel32.dll", &handle); // goes through the proxy

    printf("main_ran\n");

    // read the command line the way WildStar64.exe does: argv[0] is the first word, not a program name
    int argc = 0;
    const LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    printf("argv0=%ls\nargv1=%ls\n", argc > 0 ? argv[0] : L"", argc > 1 ? argv[1] : L"");
    printf("args=");
    for (int i = 0; i < argc; i++) {
        printf("%s%ls", i ? " " : "", argv[i]);
    }
    printf("\n");

    // the agent takes these out of the process's environment block, which is what a program the game starts
    // inherits (the C runtime's getenv may still show its own copy, made when its DLL loaded, before the run began)
    char value[8];
    const bool account_left = GetEnvironmentVariableA("WSMOD_TEST_ACCOUNT", value, sizeof value) != 0 ||
            GetEnvironmentVariableA("WSMOD_TEST_PASSWORD", value, sizeof value) != 0;
    printf("account_env=%s\n", account_left ? "present" : "absent");
    fflush(stdout);

    const char* connect_target = getenv("PROBE_CONNECT");
    const char* connect_ex_target = getenv("PROBE_CONNECT_EX");
    if (connect_target || connect_ex_target) {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
        if (connect_target) {
            try_connect(connect_target);
        }
        if (connect_ex_target) {
            try_connect_ex(connect_ex_target);
        }
        fflush(stdout);
    }

    const char* sleep_ms = getenv("PROBE_SLEEP_MS");
    if (sleep_ms) {
        Sleep((DWORD)strtoul(sleep_ms, nullptr, 10));
    }
    return 0;
}
