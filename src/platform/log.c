// log.c - wsmod.log
//
// Appends timestamped lines to wsmod.log next to the game exe. Logging never affects the game. A log that has grown
// large is kept as wsmod.old.log when the game starts, in place of the one before, and a new one begun.
//
// The file is opened once and kept open: opening and closing it for every line cost about 15 times as much per line
// under Wine (around 55 us against 3 us), which added up in the bursts the diagnostics write at login. Each line is
// still one WriteFile, so it is handed to the system at once and survives the game crashing. Writes are made one at a
// time under a lock: under Wine, threads appending through one shared handle at the same time lose and garble lines
// (8 threads x 2000 lines kept about a fifth of them), which separate handles, as when the file was opened per
// line, did not.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "log.h"

#include "game/image.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// wsmod.log, open for appending; INVALID_HANDLE_VALUE means logging is off. Never closed: the system closes it
// when the game exits.
static HANDLE g_log_file = INVALID_HANDLE_VALUE;

// one WriteFile at a time on g_log_file
static SRWLOCK g_write_lock = SRWLOCK_INIT;

/// How large the log may be when the game starts, in bytes: a start writes some 60 KB, so this is some 80 of them.
static constexpr uint64_t MOST_BYTES = 5 * 1024 * 1024;

/// Renames a log that has grown too large. If that cannot be, it goes on growing.
///
/// @param path    Its full path.
/// @param folder  The folder it is in.
/// @return True if it was renamed.
static bool put_away(const char* path, const char* folder) {
    WIN32_FILE_ATTRIBUTE_DATA found;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &found) ||
        ((uint64_t)found.nFileSizeHigh << 32 | found.nFileSizeLow) <= MOST_BYTES) {
        return false;
    }
    char old[MAX_PATH];
    const int length = snprintf(old, sizeof old, "%s\\wsmod.old.log", folder);
    return length > 0 && (size_t)length < sizeof old && MoveFileExA(path, old, MOVEFILE_REPLACE_EXISTING);
}

/// Opens wsmod.log in the exe's folder; if the folder is unknown or the file cannot be opened, logging stays off.
/// The sharing flags let the file be read, renamed, or deleted while the game runs, as it could when it was opened
/// per line.
void wsmod_log_init() {
    char folder[MAX_PATH];
    char path[MAX_PATH];
    if (g_log_file != INVALID_HANDLE_VALUE || !wsmod_game_image_directory(folder, sizeof folder)) {
        return;
    }
    const int length = snprintf(path, sizeof path, "%s\\wsmod.log", folder);
    if (length < 0 || (size_t)length >= sizeof path) {
        return;
    }
    const bool renamed = put_away(path, folder);
    g_log_file = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (renamed) {
        wsmod_log("log: the one before had grown large and is wsmod.old.log now");
    }
}

/// Formats a timestamped "date time [thread] message" line and appends it to wsmod.log in one write.
void wsmod_log(const char* format, ...) {
    char line[1024]; // one log line is built here, then written in a single call
    SYSTEMTIME now;
    GetLocalTime(&now);
    int used = snprintf(line, sizeof line, "%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu] ",
                        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
                        now.wMilliseconds, GetCurrentThreadId());
    va_list args;

    if (g_log_file == INVALID_HANDLE_VALUE) {
        return;
    }

    // append the caller's message after the timestamp, leaving room for the newline: a message cut short ends at
    // sizeof line - 2, where its terminator goes, and the newline takes that place
    va_start(args, format);
    const int message = vsnprintf(line + used, sizeof line - 1 - (size_t)used, format, args);
    va_end(args);
    if (message < 0) {
        used += snprintf(line + used, sizeof line - 1 - (size_t)used, "(log: bad format \"%s\")", format);
    }
    else {
        used += message;
    }
    if (used > (int)sizeof line - 2) {
        used = (int)sizeof line - 2; // message was too long: keep the cut-off text
    }
    line[used] = '\n';
    used++;

    DWORD written;
    AcquireSRWLockExclusive(&g_write_lock);
    WriteFile(g_log_file, line, (DWORD)used, &written, nullptr);
    ReleaseSRWLockExclusive(&g_write_lock);
}
