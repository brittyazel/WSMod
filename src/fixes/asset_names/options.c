// options.c - reading the [asset_names] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_ASSET_NAMES_KEYS[] = {"debug_log_missing", nullptr};

/// Starts from the default.
bool wsmod_asset_names_options_read(const WSModIniSection* section, WSModAssetNamesOptions* out, char* err,
                                    const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_ini_section_flag(section, "debug_log_missing", &out->debug_log_missing, err, err_size);
}
