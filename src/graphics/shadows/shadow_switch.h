// shadow_switch - turns the shadows feature off and on while the game runs: off while wsmod\shadows_off is there
//
// The game's shadows are then as without the feature, but for the size of the map's texture (map_size), which is only
// made once. It changes between frames, so that a frame's map is drawn and read the same way. Every call is on the
// thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_SWITCH_H
#define WSMOD_SHADOW_SWITCH_H

/// Call once, from the feature's apply.
void wsmod_shadow_switch_install();

/// Call at the end of each frame: looks for the file, a few times a second, and logs a change.
void wsmod_shadow_switch_frame_end();

/// Whether the feature is off now.
///
/// @return True while the file is there.
[[nodiscard]] bool wsmod_shadow_switch_off();

#endif
