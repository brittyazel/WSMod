// hdr_display.c - see hdr_display.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_display.h"

#include "../../platform/com.h"
#include "../../platform/game/dxvk_load.h"

#define COBJMACROS
#include <dxgi1_6.h>

#include <wchar.h>

// user32's functions are looked up: the DLL itself asks for none of them, as it is loaded before the game's own
typedef HMONITOR WINAPI MonitorOfWindow(HWND window, DWORD otherwise);
typedef BOOL WINAPI MonitorInfo(HMONITOR monitor, LPMONITORINFO info);
typedef HWND WINAPI WindowInFront();
typedef LONG WINAPI DisplaySizes(UINT32 flags, UINT32* paths, UINT32* modes);
typedef LONG WINAPI DisplayPaths(UINT32 flags, UINT32* path_count, DISPLAYCONFIG_PATH_INFO* paths, UINT32* mode_count,
                                 DISPLAYCONFIG_MODE_INFO* modes, DISPLAYCONFIG_TOPOLOGY_ID* topology);
typedef LONG WINAPI DisplayInfo(DISPLAYCONFIG_DEVICE_INFO_HEADER* request);
typedef HRESULT WINAPI MakeFactory(REFIID id, void** factory);

/// user32's functions; each nullptr if it is not there.
static struct {
    bool looked;
    bool wine; ///< ntdll has the function only Wine's has.
    MonitorOfWindow* monitor_of;
    MonitorInfo* monitor_info;
    WindowInFront* in_front;
    DisplaySizes* sizes;
    DisplayPaths* paths;
    DisplayInfo* info;
} g_system;

/// The most monitors looked through for how bright white is.
static constexpr UINT32 MOST_PATHS = 16;

/// DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL's number and answer, which older headers do not have.
static constexpr int GET_WHITE = 11;
typedef struct {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    ULONG level; ///< 1000 is 80 nits.
} WhiteLevel;

static IDXGIFactory1* g_factory; ///< What the outputs are asked of, as long as it is current.

/// Looks the functions up, the first time.
static void look_up() {
    if (g_system.looked) {
        return;
    }
    g_system.looked = true;
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    g_system.wine = ntdll && GetProcAddress(ntdll, "wine_get_version");
    const HMODULE user32 = GetModuleHandleW(L"user32.dll"); // the game has it loaded
    if (!user32) {
        return;
    }
    g_system.monitor_of = (MonitorOfWindow*)(void*)GetProcAddress(user32, "MonitorFromWindow");
    g_system.monitor_info = (MonitorInfo*)(void*)GetProcAddress(user32, "GetMonitorInfoW");
    g_system.in_front = (WindowInFront*)(void*)GetProcAddress(user32, "GetForegroundWindow");
    g_system.sizes = (DisplaySizes*)(void*)GetProcAddress(user32, "GetDisplayConfigBufferSizes");
    g_system.paths = (DisplayPaths*)(void*)GetProcAddress(user32, "QueryDisplayConfig");
    g_system.info = (DisplayInfo*)(void*)GetProcAddress(user32, "DisplayConfigGetDeviceInfo");
}

/// How bright Windows shows the white of programs without HDR on a monitor: the slider in its display settings.
///
/// @param monitor  The monitor.
/// @return It, in nits; 0 if the system does not say (Wine, and Windows before 1709).
static float white_of(HMONITOR monitor) {
    MONITORINFOEXW named = {};
    named.cbSize = sizeof named;
    if (!g_system.monitor_info || !g_system.sizes || !g_system.paths || !g_system.info ||
        !g_system.monitor_info(monitor, (LPMONITORINFO)&named)) {
        return 0.0f;
    }
    UINT32 path_count = 0;
    UINT32 mode_count = 0;
    static DISPLAYCONFIG_PATH_INFO paths[MOST_PATHS]; // 3 KB with the modes: not for the game's stack
    static DISPLAYCONFIG_MODE_INFO modes[MOST_PATHS * 2];
    if (g_system.sizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS || path_count > MOST_PATHS ||
        mode_count > MOST_PATHS * 2 ||
        g_system.paths(QDC_ONLY_ACTIVE_PATHS, &path_count, paths, &mode_count, modes, nullptr) != ERROR_SUCCESS) {
        return 0.0f;
    }
    for (UINT32 i = 0; i < path_count; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof source;
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;
        if (g_system.info(&source.header) != ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName, named.szDevice) != 0) {
            continue;
        }
        WhiteLevel white = {};
        white.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)GET_WHITE;
        white.header.size = sizeof white;
        white.header.adapterId = paths[i].targetInfo.adapterId;
        white.header.id = paths[i].targetInfo.id;
        if (g_system.info(&white.header) == ERROR_SUCCESS) {
            return (float)white.level * 80.0f / 1000.0f;
        }
    }
    return 0.0f;
}

/// Makes the factory, or another when the monitors have changed: an old one goes on telling what was.
///
/// @return False if there is none.
static bool have_factory() {
    if (g_factory && IDXGIFactory1_IsCurrent(g_factory)) {
        return true;
    }
    WSMOD_RELEASE_CLEAR(g_factory);
    wchar_t path[MAX_PATH];
    const HMODULE dxgi = wsmod_game_directx_path(L"dxgi.dll", path, MAX_PATH) ? GetModuleHandleW(path) : nullptr;
    MakeFactory* const make = dxgi ? (MakeFactory*)(void*)GetProcAddress(dxgi, "CreateDXGIFactory1") : nullptr;
    return make && SUCCEEDED(make(&WSMOD_IID_DXGI_FACTORY1, (void**)&g_factory));
}

/// What DXGI says of an output, if it is the monitor's.
///
/// @param output   The output.
/// @param monitor  The monitor.
/// @param display  Receives whether it is in HDR, and its brightest.
/// @return True if it is the monitor's.
static bool output_is(IDXGIOutput* output, HMONITOR monitor, WSModHdrDisplay* display) {
    IDXGIOutput6* output6 = nullptr;
    if (FAILED(IDXGIOutput_QueryInterface(output, &WSMOD_IID_DXGI_OUTPUT6, (void**)&output6))) {
        return false; // before Windows 10 1703: no HDR
    }
    DXGI_OUTPUT_DESC1 desc;
    const bool found = SUCCEEDED(IDXGIOutput6_GetDesc1(output6, &desc)) && desc.Monitor == monitor;
    if (found) {
        display->hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        display->peak_nits = desc.MaxLuminance;
    }
    WSMOD_RELEASE(output6);
    return found;
}

/// Through every adapter's outputs: on a laptop the monitor may be on another than the game draws with.
WSModHdrDisplay wsmod_hdr_display_of(HWND window) {
    look_up();
    WSModHdrDisplay display = {.wine = g_system.wine};
    const HMONITOR monitor = g_system.monitor_of ? g_system.monitor_of(window, MONITOR_DEFAULTTONEAREST) : nullptr;
    if (!monitor || !have_factory()) {
        return display;
    }
    bool found = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; !found && SUCCEEDED(IDXGIFactory1_EnumAdapters1(g_factory, i, &adapter)); i++) {
        IDXGIOutput* output = nullptr;
        for (UINT k = 0; !found && SUCCEEDED(IDXGIAdapter1_EnumOutputs(adapter, k, &output)); k++) {
            found = output_is(output, monitor, &display);
            WSMOD_RELEASE_CLEAR(output);
        }
        WSMOD_RELEASE_CLEAR(adapter);
    }
    if (display.hdr) {
        display.white_nits = white_of(monitor);
    }
    return display;
}

/// Without the function it always is.
bool wsmod_hdr_display_in_front(HWND window) {
    look_up();
    return !g_system.in_front || g_system.in_front() == window;
}
