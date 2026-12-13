// files.h - reading and creating text files in the install folder
//
// Declares the helpers the loader uses for its small text files next to the game exe.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FILES_H
#define WSMOD_FILES_H

#include <stddef.h>

// Size for every path buffer in the loader (Windows' MAX_PATH, checked in files.c).
constexpr int WSMOD_MAX_PATH = 260;

// "<exe folder>\<relative>" into `out`. False if it does not fit.
[[nodiscard]] bool wsmod_files_install_path(const char* relative, char* out, size_t out_size);

// Whole file as a NUL-terminated string (caller frees with free()), or NULL if it cannot be
// read or is larger than 1 MiB.
[[nodiscard]] char* wsmod_files_read_text(const char* path);

// Names (not paths) of the files in `folder` that match `pattern` (e.g. "*.dll"), in no particular
// order, into names[0 .. max). Folders are skipped. Returns how many were stored; 0 if the folder is
// missing, which is not an error.
[[nodiscard]] size_t wsmod_files_list(const char* folder, const char* pattern, char (*names)[WSMOD_MAX_PATH],
                                      size_t max);

// True if something exists at `path`.
[[nodiscard]] bool wsmod_files_exists(const char* path);

// Creates `path` with `text`, making its parent folder if needed (one level). Never overwrites:
// returns false if the file already exists or cannot be written.
[[nodiscard]] bool wsmod_files_create_text(const char* path, const char* text);

#endif
