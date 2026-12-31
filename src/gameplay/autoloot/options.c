// options.c - reading the [autoloot] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

const char* const WSMOD_AUTOLOOT_KEYS[] = {"in_groups", nullptr};

/// Starts from the default and reads the key over it if it is set.
bool wsmod_autoloot_options_read(const WSModIniSection* section, WSModAutolootOptions* out, char* err,
                                 const size_t err_size) {
    out->in_groups = false;
    return wsmod_ini_section_flag(section, "in_groups", &out->in_groups, err, err_size);
}
