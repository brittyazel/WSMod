// log.c - wsmod.log
//
// Appends timestamped lines to wsmod.log next to the game exe. Logging never affects the game.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "log.h"

#include "game_image.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Full path of wsmod.log; empty means logging is off.
static char g_log_path[MAX_PATH];

/// Chooses the log file (<exe folder>\wsmod.log). Call once, early.
void wsmod_log_init() {
    // If the folder is unknown, logging stays off.
    if (!wsmod_game_image_directory(g_log_path, sizeof g_log_path)) {
        g_log_path[0] = '\0';
        return;
    }
    strncat(g_log_path, "\\wsmod.log", sizeof g_log_path - strlen(g_log_path) - 1);
}

/// Appends one line to the log. Never fails the caller: if the file cannot be written, the line is
/// dropped.
void wsmod_log(const char* format, ...) {
    // Each line is "date time [thread] message". The file is opened per call so every line is on disk even
    // if the game crashes next.
    char line[1024]; // one log line is built here, then written in a single call
    SYSTEMTIME now;
    GetLocalTime(&now);
    int n = snprintf(line, sizeof line, "%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu] ",
                     now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
                     now.wMilliseconds, GetCurrentThreadId());
    va_list args;

    if (g_log_path[0] == '\0') {
        return;
    }

    // append the caller's message after the timestamp, leaving room for the newline
    va_start(args, format);
    n += vsnprintf(line + n, sizeof line - 2 - (size_t)n, format, args);
    va_end(args);
    if (n > (int)sizeof line - 2) {
        n = (int)sizeof line - 2; // message was too long: keep the cut-off text
    }
    line[n++] = '\n';

    // Open per call so every line is on disk even if the game crashes next.
    HANDLE file = CreateFileA(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD written;
    WriteFile(file, line, (DWORD)n, &written, nullptr);
    CloseHandle(file);
}
