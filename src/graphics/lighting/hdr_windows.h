// hdr_windows - what Windows itself says of a monitor: whether HDR is on, and how bright it shows white
//
// Only for Windows: what Wine says here is not what the desktop has, so it is not asked. Windows goes through all its
// monitors for it, so this is for when something may have changed, not for every frame.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_HDR_WINDOWS_H
#define WSMOD_LIGHTING_HDR_WINDOWS_H

#include "hdr_look.h"

#include <windows.h>

typedef BOOL WINAPI MonitorInfo(HMONITOR monitor, LPMONITORINFO info);
typedef LONG WINAPI DisplaySizes(UINT32 flags, UINT32* paths, UINT32* modes);
typedef LONG WINAPI DisplayPaths(UINT32 flags, UINT32* path_count, DISPLAYCONFIG_PATH_INFO* paths, UINT32* mode_count,
                                 DISPLAYCONFIG_MODE_INFO* modes, DISPLAYCONFIG_TOPOLOGY_ID* topology);
typedef LONG WINAPI DisplayInfo(DISPLAYCONFIG_DEVICE_INFO_HEADER* request);

/// The functions of user32 it takes; each nullptr if that does not have it. (hdr_display looks them up; a test has its
/// own.)
typedef struct {
    MonitorInfo* monitor_info; ///< GetMonitorInfoW
    DisplaySizes* sizes; ///< GetDisplayConfigBufferSizes
    DisplayPaths* paths; ///< QueryDisplayConfig
    DisplayInfo* info; ///< DisplayConfigGetDeviceInfo
} WSModHdrWindowsCalls;

/// What Windows says.
typedef struct {
    WSModHdrSwitch hdr;
    float white_nits; ///< How bright it shows other programs' white; 0: it does not say.
} WSModHdrWindows;

/// Call to ask Windows about a monitor.
///
/// @param calls    Its functions.
/// @param monitor  The monitor.
/// @return It; all unknown if it does not say.
[[nodiscard]] WSModHdrWindows wsmod_hdr_windows_ask(const WSModHdrWindowsCalls* calls, HMONITOR monitor);

#endif
