// hdr_display - whether the monitor the game's window is on is in HDR, and how bright it is
//
// Asked of DXGI, which DXVK answers too, so the same way on Windows and under Wine, whatever the desktop is; and on
// Windows of Windows itself as well (hdr_windows), as DXVK does not know whether HDR is on there.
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
/// @param last    What it gave before. What Windows itself says is then kept if the monitor is the same: it is slow to
///                ask. nullptr: it may have changed, ask again.
/// @return What is known.
[[nodiscard]] WSModHdrDisplay wsmod_hdr_display_of(HWND window, const WSModHdrDisplay* last);

/// Call to learn whether a window has the keyboard: a player who changes the system's settings leaves the game's.
///
/// @param window  The window.
/// @return True if it has.
[[nodiscard]] bool wsmod_hdr_display_in_front(HWND window);

#endif
