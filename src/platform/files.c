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

#include <stdatomic.h>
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
    const int written = snprintf(out, out_size, "%s\\%s", folder, relative);
    return written > 0 && (size_t)written < out_size;
}

/// Enumerates the folder with FindFirstFile and copies the names of the plain files, skipping folders.
size_t wsmod_files_list(const char* folder, const char* pattern, char (*names)[WSMOD_MAX_PATH], const size_t max) {
    char search[MAX_PATH];
    WIN32_FIND_DATAA found;
    size_t count = 0;

    const int written = snprintf(search, sizeof search, "%s\\%s", folder, pattern);
    if (written < 0 || (size_t)written >= sizeof search) {
        return 0;
    }
    HANDLE find = FindFirstFileA(search, &found);
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        if (count < max && !(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            strcpy(names[count], found.cFileName);
            count++;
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

/// The files in the folder `wsmod`, as they were last listed.
static constexpr char FOLDER[] = "wsmod";
static constexpr size_t MOST_LISTED = 256;

static struct {
    SRWLOCK lock; ///< Of the names; taken only for as long as they are read or listed.
    char names[MOST_LISTED][WSMOD_MAX_PATH];
    size_t count;
    _Atomic uint64_t next_ms; ///< When they are next listed.
    _Atomic uint32_t number; ///< Of the listing: it goes up by one with each.
} g_listed = {.lock = SRWLOCK_INIT};

/// Lists the folder again when an interval has passed. Another thread that does so now is not waited for.
///
/// @param now_ms  The time now, in milliseconds.
static void list_again(const uint64_t now_ms) {
    if (now_ms < atomic_load(&g_listed.next_ms) || !TryAcquireSRWLockExclusive(&g_listed.lock)) {
        return;
    }
    char folder[WSMOD_MAX_PATH];
    if (now_ms >= atomic_load(&g_listed.next_ms) && wsmod_files_install_path(FOLDER, folder, sizeof folder)) {
        g_listed.count = wsmod_files_list(folder, "*", g_listed.names, MOST_LISTED);
        atomic_store(&g_listed.next_ms, now_ms + WSMOD_FILE_LOOK_INTERVAL_MS);
        atomic_fetch_add(&g_listed.number, 1);
    }
    ReleaseSRWLockExclusive(&g_listed.lock);
}

/// Tells whether the folder has been listed since a switch was last looked up.
///
/// @param file_switch  The switch; it counts as looked up now.
/// @param now_ms       The time now, in milliseconds.
/// @return True if it is to be looked up.
static bool listed_anew(WSModFileSwitch* file_switch, const uint64_t now_ms) {
    if (file_switch->path[0] == '\0') {
        return false;
    }
    list_again(now_ms);
    const uint32_t number = atomic_load(&g_listed.number);
    if (number == file_switch->listing) {
        return false;
    }
    file_switch->listing = number;
    return true;
}

/// Looks a switch's file up in the listing.
///
/// @param file_switch  The switch; its path is set.
/// @return Whether it is there.
static bool is_listed(const WSModFileSwitch* file_switch) {
    const char* name = strrchr(file_switch->path, '\\') + 1;
    AcquireSRWLockShared(&g_listed.lock);
    bool found = false;
    for (size_t i = 0; i < g_listed.count && !found; i++) {
        found = _stricmp(g_listed.names[i], name) == 0;
    }
    const bool may_be_missing = g_listed.count == MOST_LISTED;
    ReleaseSRWLockShared(&g_listed.lock);
    return found || (may_be_missing && wsmod_files_exists(file_switch->path));
}

/// Builds the full path with wsmod_files_install_path; the path is left empty if that fails.
bool wsmod_file_switch_init(WSModFileSwitch* file_switch, const char* relative) {
    file_switch->listing = 0;
    file_switch->on = false;
    if (!wsmod_files_install_path(relative, file_switch->path, sizeof file_switch->path)) {
        file_switch->path[0] = '\0';
        return false;
    }
    return true;
}

/// Compares what the listing says with `on`.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, const uint64_t now_ms) {
    if (!listed_anew(file_switch, now_ms)) {
        return false;
    }
    const bool there = is_listed(file_switch);
    if (there == file_switch->on) {
        return false;
    }
    file_switch->on = there;
    return true;
}

/// Deletes a file that is listed with DeleteFileA.
bool wsmod_file_switch_triggered(WSModFileSwitch* file_switch, const uint64_t now_ms) {
    return listed_anew(file_switch, now_ms) && is_listed(file_switch) && DeleteFileA(file_switch->path);
}

/// Sets its switch up for the path.
bool wsmod_file_text_init(WSModFileText* file, const char* relative) {
    file->text[0] = '\0';
    return wsmod_file_switch_init(&file->file, relative);
}

/// Reads the file if it is listed, and compares.
bool wsmod_file_text_changed(WSModFileText* file, const uint64_t now_ms) {
    if (!listed_anew(&file->file, now_ms)) {
        return false;
    }
    char* read = is_listed(&file->file) ? wsmod_files_read_text(file->file.path) : nullptr;
    const char* now = read && strlen(read) < sizeof file->text ? read : "";
    const bool changed = strcmp(now, file->text) != 0;
    if (changed) {
        strcpy(file->text, now);
    }
    free(read);
    return changed;
}

/// What a thread that follows a switch is given.
typedef struct {
    WSModFileSwitch* file_switch;
    const char* when_on;
    const char* when_off;
} Followed;

/// A thread that follows a switch: sleeps and looks, for as long as the process runs.
///
/// @param parameter  Its Followed, which it keeps.
/// @return Never returns.
static DWORD WINAPI follow_thread(LPVOID parameter) {
    const Followed* followed = parameter;
    while (true) {
        Sleep(WSMOD_FILE_LOOK_INTERVAL_MS);
        wsmod_file_switch_follow(followed->file_switch, GetTickCount64(), followed->when_on, followed->when_off);
    }
    // C23's unreachable() is not in MinGW-w64's <stddef.h>
    __builtin_unreachable();
}

/// Allocates the thread's Followed (never freed once the thread runs). The first look is not logged: the feature says
/// at its start how the switch is.
bool wsmod_file_switch_follow_alone(WSModFileSwitch* file_switch, const char* relative, const char* when_on,
                                    const char* when_off) {
    if (!wsmod_file_switch_init(file_switch, relative)) {
        wsmod_log("files: no switch %s (the path could not be made)", relative);
        return false;
    }
    (void)wsmod_file_switch_changed(file_switch, GetTickCount64());
    Followed* followed = malloc(sizeof *followed);
    if (!followed) {
        wsmod_log("files: no memory to follow %s", relative);
        return false;
    }
    followed->file_switch = file_switch;
    followed->when_on = when_on;
    followed->when_off = when_off;
    const HANDLE thread = CreateThread(nullptr, 0, follow_thread, followed, 0, nullptr);
    if (!thread) {
        wsmod_log("files: could not start the thread that follows %s (error %lu)", relative, GetLastError());
        free(followed);
        return false;
    }
    CloseHandle(thread);
    return true;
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
        const char* path = watch->file_switch->path; // not from the listing: a stuck thread may hold its lock
        if (path[0] != '\0' && wsmod_files_exists(path) && DeleteFileA(path)) {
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
