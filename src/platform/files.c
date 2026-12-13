// files.c - reading and creating text files in the installation folder
//
// Builds paths next to the game exe, reads small text files, tests for existence, and creates a
// new file without ever overwriting an existing one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "files.h"

#include "game_image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static_assert(WSMOD_MAX_PATH == MAX_PATH, "WSMOD_MAX_PATH must match Windows' MAX_PATH");

constexpr unsigned MAX_TEXT_BYTES = 1u << 20;

// wsmod_files_install_path: builds "<folder of the exe>\<relative>" into `out`.
bool wsmod_files_install_path(const char* relative, char* out, size_t out_size) {
    char folder[MAX_PATH];
    if (!wsmod_game_image_directory(folder, sizeof folder)) {
        return false;
    }
    int n = snprintf(out, out_size, "%s\\%s", folder, relative);
    return n > 0 && (size_t)n < out_size;
}

// wsmod_files_list: names of the plain files in `folder` matching `pattern`, up to `max`.
size_t wsmod_files_list(const char* folder, const char* pattern, char (*names)[WSMOD_MAX_PATH], size_t max) {
    char search[MAX_PATH];
    WIN32_FIND_DATAA found;
    size_t count = 0;

    int n = snprintf(search, sizeof search, "%s\\%s", folder, pattern);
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

// wsmod_files_read_text: reads a whole file into a malloc'd NUL-terminated string (caller frees).
// Returns NULL if it cannot be opened or read, or is bigger than MAX_TEXT_BYTES.
char* wsmod_files_read_text(const char* path) {
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return nullptr;
    }

    // refuse huge files: the loader only ever reads small text configs
    DWORD size = GetFileSize(file, nullptr), got = 0;
    char* text = (size != INVALID_FILE_SIZE && size <= MAX_TEXT_BYTES) ? malloc((size_t)size + 1) : nullptr;
    if (text && ReadFile(file, text, size, &got, nullptr) && got == size) {
        text[size] = '\0';
    }
    else {
        free(text);
        text = nullptr;
    }
    CloseHandle(file);
    return text;
}

// wsmod_files_exists: true if a file or folder exists at `path`.
bool wsmod_files_exists(const char* path) {
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

// wsmod_files_create_text: creates a new file holding `text`, first making its parent folder.
// CREATE_NEW makes an existing file fail instead of being overwritten.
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

    DWORD length = (DWORD)strlen(text), written = 0;
    bool ok = WriteFile(file, text, length, &written, nullptr) && written == length;
    CloseHandle(file);
    return ok;
}
