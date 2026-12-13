// files.h - reading and creating text files in the install folder
//
// Declares the helpers the loader uses for its small text files next to the game exe.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FILES_H
#define WSMOD_FILES_H

#include <stddef.h>

// "<exe folder>\<relative>" into `out`. False if it does not fit.
[[nodiscard]] bool wsmod_files_install_path(const char* relative, char* out, size_t out_size);

// Whole file as a NUL-terminated string (caller frees with free()), or NULL if it cannot be
// read or is larger than 1 MiB.
[[nodiscard]] char* wsmod_files_read_text(const char* path);

// True if something exists at `path`.
[[nodiscard]] bool wsmod_files_exists(const char* path);

// Creates `path` with `text`, making its parent folder if needed (one level). Never overwrites:
// returns false if the file already exists or cannot be written.
[[nodiscard]] bool wsmod_files_create_text(const char* path, const char* text);

#endif
