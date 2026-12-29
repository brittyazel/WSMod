// options - the asset_names feature's settings: the [asset_names] section. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ASSET_NAMES_OPTIONS_H
#define WSMOD_ASSET_NAMES_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The keys of the [asset_names] section, ending with a nullptr.
extern const char* const WSMOD_ASSET_NAMES_KEYS[];

/// The settings read from the [asset_names] section.
typedef struct {
    bool debug_log_missing; ///< Log each file the game asks for that is nowhere, once.
} WSModAssetNamesOptions;

/// The comment written above the [asset_names] line in a new settings.ini.
#define WSMOD_ASSET_NAMES_DESCRIPTION \
    "# On by default. The game asks for some of its files by a wrong name (a misspelled folder, a letter lost),\n" \
    "# does not find them, and goes without: a weapon has no texture, an effect does not show, and for the picture\n" \
    "# shown when the connection is lost it writes an error report. This gives it the file that was meant.\n"

/// The text of the [asset_names] section for a new settings.ini: only `enabled`.
#define WSMOD_ASSET_NAMES_DEFAULT_SETTINGS ""

/// The section of diagnostics.ini.
#define WSMOD_ASSET_NAMES_DIAGNOSTICS_SETTINGS \
    "# yes = log each file the game asks for that is not there under any name known, once\n" \
    "debug_log_missing = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [asset_names] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_asset_names_options_read(const WSModIniSection* section, WSModAssetNamesOptions* out,
                                                  char* err, size_t err_size);

#endif
