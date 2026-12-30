// shadow_switch - wsmod\shadows_off (see shadow_switch.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_switch.h"

#include "../../platform/files.h"
#include "../../platform/log.h"

#include <windows.h>

static WSModFileSwitch g_off_switch;

/// Sets the switch up.
void wsmod_shadow_switch_install() {
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\shadows_off");
}

/// Looks for the file.
void wsmod_shadow_switch_frame_end() {
    wsmod_file_switch_follow(&g_off_switch, GetTickCount64(),
                             "shadows: off (wsmod\\shadows_off is there)", "shadows: on again");
}

/// As last looked for.
bool wsmod_shadow_switch_off() {
    return g_off_switch.on;
}
