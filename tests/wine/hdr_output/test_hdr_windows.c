// test_hdr_windows.c - what Windows says of its monitors (src/graphics/lighting/hdr_windows.c), on stand-ins
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "test_hdr_windows.h"

#include "support/check.h"
#include "graphics/lighting/hdr_windows.h"

#include <math.h>
#include <string.h>
#include <wchar.h>

/// Two monitors: the second is the one asked about.
enum { OTHER, MINE, MONITORS };

static const HMONITOR MONITOR = (HMONITOR)0x1234;

static UINT32 g_count = MONITORS; ///< How many monitors there are.
static int g_changes; ///< How often they change between the two calls.
static bool g_newer; ///< Windows knows the newer question (11 24H2),
static UINT32 g_mode; ///< and answers this: 0 ordinary, 1 a wide gamut, 2 HDR.
static bool g_older; ///< It knows the older one,
static bool g_enabled; ///< and answers these two.
static bool g_wide;
static ULONG g_level; ///< How bright white is, 1000 being 80 nits; 0: it does not know that question.

/// The one asked about has the second name.
static BOOL WINAPI monitor_info(const HMONITOR monitor, LPMONITORINFO info) {
    CHECK(monitor == MONITOR && info->cbSize == sizeof(MONITORINFOEXW));
    wcscpy(((MONITORINFOEXW*)info)->szDevice, L"\\\\.\\DISPLAY2");
    return TRUE;
}

/// As many as there are.
static LONG WINAPI sizes(const UINT32 flags, UINT32* paths, UINT32* modes) {
    CHECK(flags == QDC_ONLY_ACTIVE_PATHS);
    *paths = g_count;
    *modes = g_count;
    return ERROR_SUCCESS;
}

/// Each with a number of its own.
static LONG WINAPI paths(const UINT32 flags, UINT32* path_count, DISPLAYCONFIG_PATH_INFO* all,
                         [[maybe_unused]] UINT32* mode_count, [[maybe_unused]] DISPLAYCONFIG_MODE_INFO* modes,
                         [[maybe_unused]] DISPLAYCONFIG_TOPOLOGY_ID* topology) {
    CHECK(flags == QDC_ONLY_ACTIVE_PATHS);
    if (g_changes > 0) {
        g_changes--;
        return ERROR_INSUFFICIENT_BUFFER;
    }
    memset(all, 0, *path_count * sizeof all[0]);
    for (UINT32 i = 0; i < *path_count; i++) {
        all[i].sourceInfo.id = i;
        all[i].targetInfo.id = 100 + i;
    }
    return ERROR_SUCCESS;
}

/// The other monitor says the opposite of all that is asked of this one.
static LONG WINAPI info(DISPLAYCONFIG_DEVICE_INFO_HEADER* request) {
    if (request->type == DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME* source = (DISPLAYCONFIG_SOURCE_DEVICE_NAME*)request;
        CHECK(request->size == sizeof *source);
        wcscpy(source->viewGdiDeviceName, request->id == MINE ? L"\\\\.\\DISPLAY2" : L"\\\\.\\DISPLAY1");
        return ERROR_SUCCESS;
    }
    CHECK(request->id == 100 + MINE); // nobody asks about the other
    UINT32* answer = (UINT32*)(request + 1);
    switch ((int)request->type) {
    case 15:
        CHECK(request->size == sizeof *request + 4 * sizeof(UINT32));
        answer[3] = g_mode;
        return g_newer ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
    case 9:
        CHECK(request->size == sizeof(DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO));
        answer[0] = 1 | (g_enabled ? 2 : 0) | (g_wide ? 4 : 0);
        return g_older ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
    case 11:
        answer[0] = g_level;
        return g_level > 0 ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
    default:
        CHECK(false);
        return ERROR_INVALID_PARAMETER;
    }
}

/// Every Windows, every setting.
void test_hdr_windows() {
    static const WSModHdrWindowsCalls CALLS = {
            .monitor_info = monitor_info, .sizes = sizes, .paths = paths, .info = info,
        };
    static const struct {
        bool newer;
        UINT32 mode;
        bool older;
        bool enabled;
        bool wide;
        WSModHdrSwitch said;
    } CASES[] = {
            {true, 2, true, true, false, WSMOD_HDR_SWITCH_ON},
            {true, 0, true, false, false, WSMOD_HDR_SWITCH_OFF},
            {true, 1, true, true, false, WSMOD_HDR_SWITCH_OFF}, // colors managed: the older answer would mislead
            {false, 0, true, true, false, WSMOD_HDR_SWITCH_ON},
            {false, 0, true, false, false, WSMOD_HDR_SWITCH_OFF},
            {false, 0, true, true, true, WSMOD_HDR_SWITCH_OFF}, // the same on an older Windows
            {false, 2, false, true, false, WSMOD_HDR_SWITCH_UNKNOWN},
        };
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
        g_newer = CASES[i].newer;
        g_mode = CASES[i].mode;
        g_older = CASES[i].older;
        g_enabled = CASES[i].enabled;
        g_wide = CASES[i].wide;
        CHECK(wsmod_hdr_windows_ask(&CALLS, MONITOR).hdr == CASES[i].said);
    }
    g_newer = true;
    g_mode = 2;
    g_level = 2500;
    CHECK(fabsf(wsmod_hdr_windows_ask(&CALLS, MONITOR).white_nits - 200.0f) < 0.01f);
    g_level = 0;
    CHECK(wsmod_hdr_windows_ask(&CALLS, MONITOR).white_nits == 0.0f);
    g_changes = 2; // a monitor comes while it asks: again
    CHECK(wsmod_hdr_windows_ask(&CALLS, MONITOR).hdr == WSMOD_HDR_SWITCH_ON);
    g_changes = 100; // but not for ever
    CHECK(wsmod_hdr_windows_ask(&CALLS, MONITOR).hdr == WSMOD_HDR_SWITCH_UNKNOWN);
    g_changes = 0;
    g_count = 1; // the monitor is not among them
    CHECK(wsmod_hdr_windows_ask(&CALLS, MONITOR).hdr == WSMOD_HDR_SWITCH_UNKNOWN);
    g_count = 17; // more than there is room for
    CHECK(wsmod_hdr_windows_ask(&CALLS, MONITOR).hdr == WSMOD_HDR_SWITCH_UNKNOWN);
    const WSModHdrWindowsCalls none = {}; // a user32 without them
    CHECK(wsmod_hdr_windows_ask(&none, MONITOR).hdr == WSMOD_HDR_SWITCH_UNKNOWN);
}
