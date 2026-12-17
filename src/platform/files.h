// files.h - reading and creating text files in the install folder
//
// Declares the helpers the loader uses for its small text files next to the game exe.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FILES_H
#define WSMOD_FILES_H

#include <stddef.h>

/// Size for every path buffer in the loader (Windows' MAX_PATH, checked in files.c).
constexpr int WSMOD_MAX_PATH = 260;

/// Use to build the path of a file next to the game exe from a relative name such as `wsmod\settings.ini`.
///
/// @param relative  Path relative to the folder containing the game exe.
/// @param out       Receives the full path.
/// @param out_size  Size of `out`, in bytes.
/// @return False if the result does not fit.
[[nodiscard]] bool wsmod_files_install_path(const char* relative, char* out, size_t out_size);

/// Call to read a small text file. Free the result with free(). It fails for unreadable files and files
/// larger than 1 MiB.
///
/// @param path  Full path of the file.
/// @return The contents as a NUL-terminated string without a UTF-8 byte order mark (the caller frees it with
///         free()), or nullptr if the file cannot be read or is larger than 1 MiB.
[[nodiscard]] char* wsmod_files_read_text(const char* path);

/// Call to find the files in a folder, e.g. every "*.dll" mod. Sort the names yourself if order matters.
///
/// @param folder   Full path of the folder.
/// @param pattern  File name pattern, e.g. "*.dll".
/// @param names    Receives the file names (not paths), in no particular order.
/// @param max      How many names `names` can hold.
/// @return How many names were stored; 0 if the folder is missing, which is not an error.
[[nodiscard]] size_t wsmod_files_list(const char* folder, const char* pattern, char (*names)[WSMOD_MAX_PATH],
                                      size_t max);

/// Call to test whether a file or folder is there before reading or creating it.
///
/// @param path  Full path to test.
/// @return True if a file or folder exists there.
[[nodiscard]] bool wsmod_files_exists(const char* path);

/// Call to write a new file, such as the default config on first start. It never overwrites, so check the
/// result to see whether you created it.
///
/// @param path  Full path of the file to create.
/// @param text  The contents.
/// @return False if the file already exists or cannot be written.
[[nodiscard]] bool wsmod_files_create_text(const char* path, const char* text);

#endif
