// stand_in_switch.c - the off switch the test turns (see stand_in_switch.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_in_switch.h"

#include "platform/files.h"

static bool g_there; ///< The file.
static const char* g_path = "";

/// Keeps it for the next look.
void stand_in_switch_put(const bool there) {
    g_there = there;
}

/// As it was given.
const char* stand_in_switch_path() {
    return g_path;
}

/// Notes the path.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, const char* relative) {
    g_path = relative;
    return true;
}

/// As the test says.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_there;
    file_switch->on = g_there;
    return changed;
}
