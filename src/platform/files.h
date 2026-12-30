// files.h - reading and creating text files in the install folder
//
// Declares the helpers the loader uses for its small text files next to the game exe, and the file switches: files
// whose presence turns something on or asks for something.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FILES_H
#define WSMOD_FILES_H

#include "log.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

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

/// Call to give a file a new name, such as keeping an old settings file as a backup. It never replaces a file that
/// is already there.
///
/// @param from  Full path of the file.
/// @param to    Full path it gets; nothing may be there yet.
/// @return False if `from` is missing, something is already at `to`, or the rename fails.
[[nodiscard]] bool wsmod_files_rename(const char* from, const char* to);

/// How often the switches' files and the small text files below are looked for, in milliseconds.
constexpr uint32_t WSMOD_FILE_LOOK_INTERVAL_MS = 250;

/// A file in the folder `wsmod` that turns something on while it is there, or asks for something once when it appears.
/// The folder is listed once an interval for all of them: looking for each by itself costs a call into the file system,
/// 50 us under Wine for one that is not there.
typedef struct {
    char path[WSMOD_MAX_PATH]; ///< Empty if the path could not be made: then it is never there.
    uint32_t listing; ///< The listing it was last looked up in; 0: none yet.
    atomic_bool on; ///< It was there when last looked for (wsmod_file_switch_changed). Any thread may read it.
} WSModFileSwitch;

/// Call once to set a switch up.
///
/// @param file_switch  The switch.
/// @param relative     The file, relative to the game's folder: `wsmod\parallel_draws_off`, say. It must be in `wsmod`.
/// @return False if the path cannot be made (the switch then never turns on).
[[nodiscard]] bool wsmod_file_switch_init(WSModFileSwitch* file_switch, const char* relative);

/// Call as often as you like, from one thread for each switch, for one that is on while its file is there: looks it up
/// when the folder has been listed again, and updates `on`.
///
/// @param file_switch  The switch.
/// @param now_ms       The time now, in milliseconds (GetTickCount64).
/// @return True when `on` changed.
[[nodiscard]] bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, uint64_t now_ms);

/// Call in place of wsmod_file_switch_changed for a switch whose coming and going is to be logged.
///
/// @param file_switch  The switch.
/// @param now_ms       The time now, in milliseconds (GetTickCount64).
/// @param when_on      The line for the log when its file came.
/// @param when_off     And when it went.
/// @return True when `on` changed.
static inline bool wsmod_file_switch_follow(WSModFileSwitch* file_switch, const uint64_t now_ms, const char* when_on,
                                            const char* when_off) {
    const bool changed = wsmod_file_switch_changed(file_switch, now_ms);
    if (changed) {
        wsmod_log("%s", file_switch->on ? when_on : when_off);
    }
    return changed;
}

/// Call once, in place of wsmod_file_switch_init, for a switch that nothing of the feature's own looks at often enough:
/// sets it up, looks at it for the first time, and has a thread of its own follow it as long as the process runs.
///
/// @param file_switch  The switch; it must live as long as the process (a static one).
/// @param relative     The file, as for wsmod_file_switch_init.
/// @param when_on      The line for the log when its file came; it must live as long too.
/// @param when_off     And when it went.
/// @return False if the path cannot be made or the thread cannot be started (logged): the switch then never changes.
bool wsmod_file_switch_follow_alone(WSModFileSwitch* file_switch, const char* relative, const char* when_on,
                                    const char* when_off);

/// Call the same way for a switch that asks for something once each time its file appears: when it is there, deletes
/// it.
///
/// @param file_switch  The switch.
/// @param now_ms       The time now, in milliseconds (GetTickCount64).
/// @return True when the file was there (and has been deleted).
[[nodiscard]] bool wsmod_file_switch_triggered(WSModFileSwitch* file_switch, uint64_t now_ms);

/// The most of a file's text that is kept, with its end.
#define WSMOD_FILE_TEXT_SIZE 1024

/// A small text file in the folder `wsmod` that is read while the game runs, to try values.
typedef struct {
    WSModFileSwitch file; ///< `on` is not used.
    char text[WSMOD_FILE_TEXT_SIZE]; ///< What was in it when last read; empty if it is not there, or too long.
} WSModFileText;

/// Call once to set one up. Its text is empty at first.
///
/// @param file      The file.
/// @param relative  Its path, relative to the game's folder; it must be in `wsmod`.
/// @return False if the path cannot be made (it is then never there).
[[nodiscard]] bool wsmod_file_text_init(WSModFileText* file, const char* relative);

/// Call as often as you like, from one thread for each file: reads it when the folder has been listed again.
///
/// @param file    The file.
/// @param now_ms  The time now, in milliseconds (GetTickCount64).
/// @return True when `text` is another than it was.
[[nodiscard]] bool wsmod_file_text_changed(WSModFileText* file, uint64_t now_ms);

/// What a watched switch does each time its file appears: called on the watcher's own thread.
///
/// @param context  What was passed to wsmod_file_switch_watch.
typedef void WSModFileSwitchAction(void* context);

/// Call once to watch a switch that asks for something on a thread of its own, so that it is seen even while the
/// game's threads are busy or stuck: every `poll_ms` it looks for the file itself, not in the listing, and each
/// time it is there, deletes it and calls `action`. The watcher runs as long as the process.
///
/// @param file_switch  The switch, set up with wsmod_file_switch_init; it must live as long as the process (a static
///                     one). Only the watcher uses it from then on.
/// @param poll_ms      How long the watcher sleeps between looks.
/// @param action       What to do when the file is there.
/// @param context      Passed to `action`.
/// @return False if the thread cannot be started (the reason is logged).
[[nodiscard]] bool wsmod_file_switch_watch(WSModFileSwitch* file_switch, uint32_t poll_ms,
                                           WSModFileSwitchAction* action, void* context);

#endif
