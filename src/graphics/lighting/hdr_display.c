// hdr_display.c - see hdr_display.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_display.h"

#include "hdr_windows.h"

#include "../../platform/com.h"
#include "../../platform/game/dxvk_load.h"

#define COBJMACROS
#include <dxgi1_6.h>

// user32's functions are looked up: the DLL itself asks for none of them, as it is loaded before the game's own
typedef HMONITOR WINAPI MonitorOfWindow(HWND window, DWORD otherwise);
typedef HWND WINAPI WindowInFront();
typedef HRESULT WINAPI MakeFactory(REFIID id, void** factory);

/// user32's functions; each nullptr if it is not there.
static struct {
    bool looked;
    bool wine; ///< ntdll has the function only Wine's has.
    MonitorOfWindow* monitor_of;
    WindowInFront* in_front;
    WSModHdrWindowsCalls windows;
} g_system;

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
    g_system.windows.monitor_info = (MonitorInfo*)(void*)GetProcAddress(user32, "GetMonitorInfoW");
    g_system.in_front = (WindowInFront*)(void*)GetProcAddress(user32, "GetForegroundWindow");
    g_system.windows.sizes = (DisplaySizes*)(void*)GetProcAddress(user32, "GetDisplayConfigBufferSizes");
    g_system.windows.paths = (DisplayPaths*)(void*)GetProcAddress(user32, "QueryDisplayConfig");
    g_system.windows.info = (DisplayInfo*)(void*)GetProcAddress(user32, "DisplayConfigGetDeviceInfo");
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

/// Asks DXGI about a monitor. Through every adapter's outputs: on a laptop it may be on another than the game draws
/// with.
///
/// @param monitor  The monitor.
/// @param display  Receives what DXGI says.
static void ask_dxgi(const HMONITOR monitor, WSModHdrDisplay* display) {
    if (!have_factory()) {
        return;
    }
    bool found = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; !found && SUCCEEDED(IDXGIFactory1_EnumAdapters1(g_factory, i, &adapter)); i++) {
        IDXGIOutput* output = nullptr;
        for (UINT k = 0; !found && SUCCEEDED(IDXGIAdapter1_EnumOutputs(adapter, k, &output)); k++) {
            found = output_is(output, monitor, display);
            WSMOD_RELEASE_CLEAR(output);
        }
        WSMOD_RELEASE_CLEAR(adapter);
    }
}

/// DXGI each time, Windows itself only if it may say something else.
WSModHdrDisplay wsmod_hdr_display_of(HWND window, const WSModHdrDisplay* last) {
    look_up();
    WSModHdrDisplay display = {.wine = g_system.wine};
    const HMONITOR monitor = g_system.monitor_of ? g_system.monitor_of(window, MONITOR_DEFAULTTONEAREST) : nullptr;
    if (!monitor) {
        return display;
    }
    display.monitor = monitor;
    ask_dxgi(monitor, &display);
    if (last && last->monitor == display.monitor && last->hdr == display.hdr) {
        display.windows = last->windows;
        display.white_nits = last->white_nits;
    }
    else if (!display.wine) {
        const WSModHdrWindows says = wsmod_hdr_windows_ask(&g_system.windows, monitor);
        display.windows = says.hdr;
        display.white_nits = says.white_nits;
    }
    return display;
}

/// Without the function it always is.
bool wsmod_hdr_display_in_front(HWND window) {
    look_up();
    return !g_system.in_front || g_system.in_front() == window;
}
