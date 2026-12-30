// stand_in_switch - an off switch for the tests of features that have one: the test says whether its file is there
//
// Linked, it takes the place of wsmod_file_switch_init and wsmod_file_switch_changed. All switches of a program are
// one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STAND_IN_SWITCH_H
#define WSMOD_STAND_IN_SWITCH_H

/// Call to put the switch's file there, or to take it away. The feature sees it the next time it looks.
///
/// @param there  Which.
void stand_in_switch_put(bool there);

/// Call to check which file the feature looks for.
///
/// @return The path it set its last switch up with; empty if it has set none up.
[[nodiscard]] const char* stand_in_switch_path();

#endif
