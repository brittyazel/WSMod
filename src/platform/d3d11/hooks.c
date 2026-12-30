// hooks.c - the listeners, and the hook on the making of the game's device (see hooks.h)
//
// What each of the other hooks does is in a file of its own in hooks/: create_hooks, draw_hooks, recorded_hooks,
// call_hooks, and frame_hook. What they share is in hooks/hook_state.h.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hooks.h"

#include "hooks/call_hooks.h"
#include "hooks/create_hooks.h"
#include "hooks/draw_hooks.h"
#include "hooks/frame_hook.h"
#include "hooks/hook_state.h"

#include "../com.h"
#include "../files.h"
#include "../game/dxvk_load.h"
#include "../game/image.h"
#include "../hook.h"
#include "../log.h"

/// d3d11!D3D11CreateDevice: makes the device and its immediate context.
typedef HRESULT WINAPI CreateDevice(IDXGIAdapter* adapter, D3D_DRIVER_TYPE driver_type, HMODULE software, UINT flags,
                                    const D3D_FEATURE_LEVEL* levels, UINT level_count, UINT sdk_version,
                                    ID3D11Device** device, D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context);

static CreateDevice create_device_detour;
static CreateDevice* g_real_create_device;

WSModD3D11HookState wsmod_d3d11_hook_state;
static bool g_create_device_hooked;
static bool g_device_hooked;

/// Hooks a function of the DirectX DLL the game loads: by its full path, since by name alone another tool's in the game
/// folder would be found first.
///
/// @param module    The DLL's name.
/// @param function  The function's name.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline.
/// @return False if it cannot be hooked (logged).
static bool hook_directx(const wchar_t* module, const char* function, void* detour, void** original) {
    wchar_t path[WSMOD_MAX_PATH];
    if (!wsmod_game_directx_path(module, path, WSMOD_MAX_PATH)) {
        wsmod_log("d3d11: could not tell where the game loads %ls from", module);
        return false;
    }
    return wsmod_hook_install_api(path, function, detour, original);
}

/// The game made another device in place of its first (FUN_140276df0, build 16042: after a display error, or when its
/// window moved to a monitor of another graphics card). What the listeners made belongs to the first one and cannot be
/// used with the new one, so each is told its device is gone, and from then on none is told anything: the new device's
/// draws, shaders, and textures are the game's own. The old context's address is forgotten first, as the new one could
/// get the same.
static void device_replaced() {
    if (!atomic_exchange(&wsmod_d3d11_hook_state.context, nullptr)) {
        return; // the listeners were never told of a device, or are done with it already
    }
    const size_t count = atomic_exchange(&wsmod_d3d11_hook_state.count, 0);
    for (size_t i = 0; i < count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->device_lost) {
            listener->device_lost();
        }
    }
    wsmod_log("d3d11: the game made a new Direct3D device (after a display error, or its window moved to a monitor of "
        "another graphics card): WSMod's graphics features are off until the game is started again");
}

/// Replacement for D3D11CreateDevice: makes the device, and for the game's first one (called from the game's image),
/// hooks the device's and the immediate context's methods (Dispatch, the clears, and the copies too if a listener asks)
/// and, if all of the first were hooked, tells each listener's device_made. A later one of the game's replaces the
/// first (device_replaced).
///
/// @param adapter      Passed through.
/// @param driver_type  Passed through.
/// @param software     Passed through.
/// @param flags        Passed through.
/// @param levels       Passed through.
/// @param level_count  Passed through.
/// @param sdk_version  Passed through.
/// @param device       Receives the device; nullptr when the caller only asks
///                     what the hardware supports.
/// @param level        Receives the feature level made.
/// @param context      Receives the immediate context.
/// @return What the real D3D11CreateDevice returned.
static HRESULT WINAPI create_device_detour(IDXGIAdapter* adapter, const D3D_DRIVER_TYPE driver_type,
                                           const HMODULE software, const UINT flags,
                                           const D3D_FEATURE_LEVEL* levels, const UINT level_count,
                                           const UINT sdk_version, ID3D11Device** device,
                                           D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context) {
    const HRESULT hr = g_real_create_device(adapter, driver_type, software, flags, levels, level_count, sdk_version,
                                            device, level, context);
    // only the game's real devices; a call without a device pointer only asks what the hardware supports
    if (FAILED(hr) || !device || !*device || !wsmod_game_image_contains(__builtin_return_address(0))) {
        return hr;
    }
    if (g_device_hooked) {
        device_replaced();
        return hr;
    }
    g_device_hooked = true;
    ID3D11DeviceContext* immediate = nullptr;
    ID3D11Device_GetImmediateContext(*device, &immediate);
    if (!immediate) {
        return hr;
    }
    // without all of these no listener is told about the device
    if (wsmod_d3d11_create_hooks_install(*device) && wsmod_d3d11_draw_hooks_install(immediate)) {
        wsmod_d3d11_call_hooks_install(immediate);
        atomic_store(&wsmod_d3d11_hook_state.context, immediate);
        for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
            const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
            if (listener->device_made) {
                listener->device_made(*device, immediate);
            }
        }
    }
    ID3D11DeviceContext_Release(immediate); // the device keeps it
    return hr;
}

/// Hooks D3D11CreateDevice on the first call, and the game's function that shows a frame on the first that asks for
/// before_present, then adds the listener and its name to the list.
bool wsmod_d3d11_listen(const char* name, const WSModD3D11Listener* listener) {
    if (wsmod_d3d11_hook_state.count == WSMOD_D3D11_MAX_LISTENERS) {
        wsmod_log("d3d11: too many features to tell about the device; %s is not told", name);
        return false;
    }
    if (!g_create_device_hooked) {
        if (!hook_directx(L"d3d11.dll", "D3D11CreateDevice", (void*)create_device_detour,
                          (void**)&g_real_create_device)) {
            wsmod_log("d3d11: could not hook D3D11CreateDevice, %s does nothing", name);
            return false;
        }
        g_create_device_hooked = true;
    }
    if (listener->before_present) {
        wsmod_d3d11_frame_hook_install();
    }
    wsmod_d3d11_hook_state.names[wsmod_d3d11_hook_state.count] = name;
    wsmod_d3d11_hook_state.listeners[wsmod_d3d11_hook_state.count] = listener;
    wsmod_d3d11_hook_state.count++;
    return true;
}

/// Asks the context for IID_ID3D11DeviceContext1 with QueryInterface.
ID3D11DeviceContext1* wsmod_d3d11_context1(ID3D11DeviceContext* context) {
    ID3D11DeviceContext1* context1 = nullptr;
    if (FAILED(ID3D11DeviceContext_QueryInterface(context, &WSMOD_IID_ID3D11_DEVICE_CONTEXT1, (void**)&context1))) {
        return nullptr;
    }
    return context1;
}
