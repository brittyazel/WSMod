// hdr_windows.c - see hdr_windows.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_windows.h"

#include <wchar.h>

/// The most monitors looked through for the one that is meant.
static constexpr UINT32 MOST_PATHS = 16;

/// DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL's number and answer, which older headers do not have.
static constexpr int GET_WHITE = 11;

typedef struct {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    ULONG level; ///< 1000 is 80 nits.
} WhiteLevel;

/// DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2's number and answer (Windows 11 24H2), the same.
static constexpr int GET_COLOR_2 = 15;
static constexpr UINT32 COLOR_MODE_HDR = 2;

typedef struct {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    UINT32 flags;
    DISPLAYCONFIG_COLOR_ENCODING encoding;
    UINT32 bits_a_color;
    UINT32 mode; ///< 0: ordinary, 1: a wide gamut without HDR.
} ColorInfo2;

static_assert(sizeof(ColorInfo2) == 36);

/// How often the monitors are asked for anew if they change meanwhile.
static constexpr int TRIES = 3;

/// Whether a monitor shows HDR. Windows 11 may manage the colors of a monitor that does not ("automatic color
/// management"): a newer Windows tells that apart by itself, and for an older one both of its flags are needed.
///
/// @param calls   Windows' functions.
/// @param target  The monitor, as Windows' display settings name it.
/// @return It.
static WSModHdrSwitch switch_of(const WSModHdrWindowsCalls* calls, const DISPLAYCONFIG_PATH_TARGET_INFO* target) {
    ColorInfo2 newer = {};
    newer.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)GET_COLOR_2;
    newer.header.size = sizeof newer;
    newer.header.adapterId = target->adapterId;
    newer.header.id = target->id;
    if (calls->info(&newer.header) == ERROR_SUCCESS) {
        return newer.mode == COLOR_MODE_HDR ? WSMOD_HDR_SWITCH_ON : WSMOD_HDR_SWITCH_OFF;
    }
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO color = {};
    color.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
    color.header.size = sizeof color;
    color.header.adapterId = target->adapterId;
    color.header.id = target->id;
    if (calls->info(&color.header) != ERROR_SUCCESS) {
        return WSMOD_HDR_SWITCH_UNKNOWN;
    }
    return color.advancedColorEnabled && !color.wideColorEnforced ? WSMOD_HDR_SWITCH_ON : WSMOD_HDR_SWITCH_OFF;
}

/// The slider in Windows' display settings, which Windows before 1709 does not say.
///
/// @param calls   Windows' functions.
/// @param target  The monitor, as Windows' display settings name it.
/// @return It, in nits; 0 if it is not known.
static float white_of(const WSModHdrWindowsCalls* calls, const DISPLAYCONFIG_PATH_TARGET_INFO* target) {
    WhiteLevel white = {};
    white.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)GET_WHITE;
    white.header.size = sizeof white;
    white.header.adapterId = target->adapterId;
    white.header.id = target->id;
    return calls->info(&white.header) == ERROR_SUCCESS ? (float)white.level * 80.0f / 1000.0f : 0.0f;
}

/// Finds the monitor among those in use by the name Windows has for it, then asks about that one.
WSModHdrWindows wsmod_hdr_windows_ask(const WSModHdrWindowsCalls* calls, const HMONITOR monitor) {
    const WSModHdrWindows unknown = {};
    MONITORINFOEXW named = {};
    named.cbSize = sizeof named;
    if (!calls->monitor_info || !calls->sizes || !calls->paths || !calls->info ||
        !calls->monitor_info(monitor, (LPMONITORINFO)&named)) {
        return unknown;
    }
    UINT32 path_count = 0;
    UINT32 mode_count = 0;
    static DISPLAYCONFIG_PATH_INFO paths[MOST_PATHS]; // 3 KB with the modes: not for the game's stack
    static DISPLAYCONFIG_MODE_INFO modes[MOST_PATHS * 2];
    LONG result = ERROR_INSUFFICIENT_BUFFER; // what Windows says if a monitor came between the two calls
    for (int i = 0; i < TRIES && result == ERROR_INSUFFICIENT_BUFFER; i++) {
        if (calls->sizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS ||
            path_count > MOST_PATHS || mode_count > MOST_PATHS * 2) {
            return unknown;
        }
        result = calls->paths(QDC_ONLY_ACTIVE_PATHS, &path_count, paths, &mode_count, modes, nullptr);
    }
    if (result != ERROR_SUCCESS) {
        return unknown;
    }
    for (UINT32 i = 0; i < path_count; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof source;
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;
        if (calls->info(&source.header) == ERROR_SUCCESS && wcscmp(source.viewGdiDeviceName, named.szDevice) == 0) {
            const DISPLAYCONFIG_PATH_TARGET_INFO* target = &paths[i].targetInfo;
            const WSModHdrWindows says = {.hdr = switch_of(calls, target), .white_nits = white_of(calls, target)};
            return says;
        }
    }
    return unknown;
}
