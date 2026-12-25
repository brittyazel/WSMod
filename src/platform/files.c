// files.c - reading and creating text files in the installation folder
//
// Builds paths next to the game exe, reads small text files, lists a folder's files, tests for existence, creates a
// new file without ever overwriting an existing one, and looks for the file switches' files.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "files.h"

#include "game/image.h"
#include "log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static_assert(WSMOD_MAX_PATH == MAX_PATH, "WSMOD_MAX_PATH must match Windows' MAX_PATH");

static constexpr unsigned MAX_TEXT_BYTES = 1u << 20;

/// Gets the exe's folder and joins the relative path to it.
bool wsmod_files_install_path(const char* relative, char* out, const size_t out_size) {
    char folder[MAX_PATH];
    if (!wsmod_game_image_directory(folder, sizeof folder)) {
        return false;
    }
    const int n = snprintf(out, out_size, "%s\\%s", folder, relative);
    return n > 0 && (size_t)n < out_size;
}

/// Enumerates the folder with FindFirstFile and copies the names of the plain files, skipping folders.
size_t wsmod_files_list(const char* folder, const char* pattern, char (*names)[WSMOD_MAX_PATH], const size_t max) {
    char search[MAX_PATH];
    WIN32_FIND_DATAA found;
    size_t count = 0;

    const int n = snprintf(search, sizeof search, "%s\\%s", folder, pattern);
    if (n < 0 || (size_t)n >= sizeof search) {
        return 0;
    }
    HANDLE find = FindFirstFileA(search, &found);
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        if (count < max && !(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            strcpy(names[count++], found.cFileName);
        }
    }
    while (FindNextFileA(find, &found));
    FindClose(find);
    return count;
}

/// Reads the whole file into a malloc'd, NUL-terminated string.
char* wsmod_files_read_text(const char* path) {
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return nullptr;
    }

    // refuse huge files: the loader only ever reads small text configs
    const DWORD size = GetFileSize(file, nullptr);
    DWORD got = 0;
    char* text = (size != INVALID_FILE_SIZE && size <= MAX_TEXT_BYTES) ? malloc((size_t)size + 1) : nullptr;
    if (text && ReadFile(file, text, size, &got, nullptr) && got == size) {
        text[size] = '\0';
        // a UTF-8 byte order mark (Notepad's "UTF-8 with BOM") is not part of the text
        if (size >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
            memmove(text, text + 3, (size_t)size - 3 + 1);
        }
    }
    else {
        free(text);
        text = nullptr;
    }
    CloseHandle(file);
    return text;
}

/// Checks whether Windows reports file attributes for the path.
bool wsmod_files_exists(const char* path) {
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

/// Creates the parent folder if needed, then creates the file with CREATE_NEW and writes the text.
bool wsmod_files_create_text(const char* path, const char* text) {
    char folder[MAX_PATH];
    const char* slash = strrchr(path, '\\');
    if (slash && (size_t)(slash - path) < sizeof folder) {
        memcpy(folder, path, (size_t)(slash - path));
        folder[slash - path] = '\0';
        CreateDirectoryA(folder, nullptr); // fine if it already exists
    }

    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    const DWORD length = (DWORD)strlen(text);
    DWORD written = 0;
    const bool ok = WriteFile(file, text, length, &written, nullptr) && written == length;
    CloseHandle(file);
    return ok;
}

/// MoveFileExA without MOVEFILE_REPLACE_EXISTING, so an existing `to` makes it fail.
bool wsmod_files_rename(const char* from, const char* to) {
    return MoveFileExA(from, to, 0) != 0;
}

/// Resets the timing and `on`, and builds the full path with wsmod_files_install_path; the path is left empty if that
/// fails.
bool wsmod_file_switch_init(WSModFileSwitch* file_switch, const char* relative, const uint64_t interval_ms) {
    file_switch->interval_ms = interval_ms;
    file_switch->next_ms = 0;
    file_switch->on = false;
    if (!wsmod_files_install_path(relative, file_switch->path, sizeof file_switch->path)) {
        file_switch->path[0] = '\0';
        return false;
    }
    return true;
}

/// Tells whether it is time to look for the file, and it can be looked for; if so, the next time is set.
///
/// @param file_switch  The switch.
/// @param now_ms       The time now, in milliseconds.
/// @return True if the path is set and its interval has passed.
static bool time_to_look(WSModFileSwitch* file_switch, const uint64_t now_ms) {
    if (file_switch->path[0] == '\0' || now_ms < file_switch->next_ms) {
        return false;
    }
    file_switch->next_ms = now_ms + file_switch->interval_ms;
    return true;
}

/// When time_to_look allows, tests whether the file exists and compares that with `on`.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, const uint64_t now_ms) {
    if (!time_to_look(file_switch, now_ms)) {
        return false;
    }
    const bool there = wsmod_files_exists(file_switch->path);
    if (there == file_switch->on) {
        return false;
    }
    file_switch->on = there;
    return true;
}

/// When time_to_look allows and the file exists, deletes it with DeleteFileA.
bool wsmod_file_switch_triggered(WSModFileSwitch* file_switch, const uint64_t now_ms) {
    if (!time_to_look(file_switch, now_ms) || !wsmod_files_exists(file_switch->path)) {
        return false;
    }
    DeleteFileA(file_switch->path);
    return true;
}

/// Sets its switch up for the path and the times.
bool wsmod_file_text_init(WSModFileText* file, const char* relative, const uint64_t interval_ms) {
    file->text[0] = '\0';
    return wsmod_file_switch_init(&file->file, relative, interval_ms);
}

/// Reads it all each time: such a file is a few lines long.
bool wsmod_file_text_changed(WSModFileText* file, const uint64_t now_ms) {
    if (!time_to_look(&file->file, now_ms)) {
        return false;
    }
    char* read = wsmod_files_exists(file->file.path) ? wsmod_files_read_text(file->file.path) : nullptr;
    const char* now = read && strlen(read) < sizeof file->text ? read : "";
    const bool changed = strcmp(now, file->text) != 0;
    if (changed) {
        strcpy(file->text, now);
    }
    free(read);
    return changed;
}

/// What a watcher thread is given.
typedef struct {
    WSModFileSwitch* file_switch;
    uint32_t poll_ms;
    WSModFileSwitchAction* action;
    void* context;
} Watch;

/// A watcher thread: sleeps, looks, acts; for as long as the process runs.
///
/// @param parameter  Its Watch, which it keeps.
/// @return Never returns.
static DWORD WINAPI watch_thread(LPVOID parameter) {
    const Watch* watch = parameter;
    while (true) {
        Sleep(watch->poll_ms);
        if (wsmod_file_switch_triggered(watch->file_switch, GetTickCount64())) {
            watch->action(watch->context);
        }
    }
    // C23's unreachable() is not in MinGW-w64's <stddef.h>
    __builtin_unreachable();
}

/// Allocates the thread's Watch (never freed once the thread runs) and starts watch_thread on it; the thread's handle
/// is closed at once.
bool wsmod_file_switch_watch(WSModFileSwitch* file_switch, const uint32_t poll_ms, WSModFileSwitchAction* action,
                             void* context) {
    Watch* watch = malloc(sizeof *watch);
    if (!watch) {
        wsmod_log("files: no memory to watch for %s", file_switch->path);
        return false;
    }
    watch->file_switch = file_switch;
    watch->poll_ms = poll_ms;
    watch->action = action;
    watch->context = context;
    const HANDLE thread = CreateThread(nullptr, 0, watch_thread, watch, 0, nullptr);
    if (!thread) {
        wsmod_log("files: could not start the thread that watches for %s (error %lu)", file_switch->path,
                  GetLastError());
        free(watch);
        return false;
    }
    CloseHandle(thread);
    return true;
}
