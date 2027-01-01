// hdr_display - whether the monitor the game's window is on is in HDR, and how bright it is
//
// Asked of DXGI, which DXVK answers too, so the same way on Windows and under Wine, whatever the desktop is.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_HDR_DISPLAY_H
#define WSMOD_LIGHTING_HDR_DISPLAY_H

#include "hdr_look.h"

#include <windows.h>

/// Call to learn of the monitor a window is on, as it is now. On the thread that renders. It takes a few calls into the
/// system, so not in every frame.
///
/// @param window  The window.
/// @return What is known but for how bright white is; all but `wine` 0 if nothing is.
[[nodiscard]] WSModHdrDisplay wsmod_hdr_display_of(HWND window);

/// Call to learn how bright the system shows other programs' white. Windows goes through all its monitors for it: only
/// when it may be another.
///
/// @param monitor  The monitor, as wsmod_hdr_display_of gave it.
/// @return It, in nits; 0 if the system does not say.
[[nodiscard]] float wsmod_hdr_display_white(const void* monitor);

/// Call to learn whether a window has the keyboard: a player who changes the system's settings leaves the game's.
///
/// @param window  The window.
/// @return True if it has.
[[nodiscard]] bool wsmod_hdr_display_in_front(HWND window);

#endif
