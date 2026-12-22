// game_renderer.c - the game's renderer: finding it, its lock, readiness and the off switch (see game_renderer.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_renderer.h"

#include "recorders.h"
#include "renderer_copy.h"
#include "router.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/log.h"

#include <windows.h>

#include <string.h>

/// The pointer to the renderer object (PTR_140c65670); its vtable is WSMOD_RENDERER_VTABLE_RVA (renderer_copy.h).
static constexpr uint32_t RENDERER_POINTER_RVA = 0xc65670;
/// The game's lock acquire (FUN_14003d8f0) and release (FUN_14003d880), which the renderer takes around its calls
/// on the immediate context.
static constexpr uint32_t LOCK_RVA = 0x3d8f0;
static constexpr uint8_t LOCK_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9,
    };
static constexpr uint32_t UNLOCK_RVA = 0x3d880;
static constexpr uint8_t UNLOCK_BYTES[] = {
        0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x19, 0x48, 0x8b, 0x43, 0x08, 0x48, 0x83, 0xf8,
    };
/// The renderer's default vertex shader (+0x2008), which its shader flush loads from disk the first time it needs
/// it.
static constexpr size_t RENDERER_DEFAULT_VS = 0x2008;
/// The file whose presence turns the feature off while the game runs, and how often it is looked for.
#define OFF_SWITCH_PATH "wsmod\\parallel_draws_off"
static constexpr uint64_t OFF_SWITCH_CHECK_MS = 1000;

/// FUN_14003d8f0: takes the lock `lock`, noting it in `holder` for the release. Returns `holder`.
typedef void* LockAcquire(void** holder, void* lock);
/// FUN_14003d880: releases the lock noted in `holder`.
typedef void LockRelease(void** holder);

static LockAcquire* g_lock;
static LockRelease* g_unlock;
static uint8_t* const* g_renderer_pointer;
static void* const* g_renderer_vtable;
static uint32_t g_threads;

/// Made on the first frame that finds the renderer; g_broken stops trying after a failure.
static WSModRouter* g_router;
/// The device the copies' deferred contexts were made on. The game makes a new one when its window moves to a
/// monitor of another adapter (the renderer's slot 5, between frames); the copies cannot draw for that one.
static ID3D11Device* g_device;
static bool g_ready;
static bool g_broken;

static WSModFileSwitch g_off_switch;

/// Checks the bytes of the game's lock acquire and release.
bool wsmod_game_renderer_known() {
    return wsmod_game_image_matches(LOCK_RVA, LOCK_BYTES, sizeof LOCK_BYTES) &&
        wsmod_game_image_matches(UNLOCK_RVA, UNLOCK_BYTES, sizeof UNLOCK_BYTES);
}

/// Resolves the game's addresses, keeps `threads` for get_ready, reserves the router's TLS slot and sets up the off
/// switch.
void wsmod_game_renderer_install(const uint32_t threads) {
    g_lock = (LockAcquire*)wsmod_game_image_rva_to_ptr(LOCK_RVA, 1);
    g_unlock = (LockRelease*)wsmod_game_image_rva_to_ptr(UNLOCK_RVA, 1);
    g_renderer_pointer = (uint8_t* const*)wsmod_game_image_rva_to_ptr(RENDERER_POINTER_RVA, sizeof(void*));
    g_renderer_vtable = (void* const*)wsmod_game_image_rva_to_ptr(WSMOD_RENDERER_VTABLE_RVA, sizeof(void*));
    g_threads = threads;
    wsmod_router_reserve();
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH, OFF_SWITCH_CHECK_MS); // else: never off
}

/// Whether the device supports what the copies do with their constants: binding them at offsets, and mapping a
/// dynamic constant buffer with NO_OVERWRITE (on their deferred contexts). The game's renderer binds at offsets only
/// when it found the first, but Windows refuses a NO_OVERWRITE map without the second, where DXVK allows it. Logs both,
/// and whether the driver records command lists itself (when not, Windows' runtime plays them back through the
/// immediate context's methods: see d3d11/hooks).
///
/// @param device        The game's device.
/// @param driver_lists  Receives whether the driver records command lists (true when the device does not say).
/// @return False if either is missing (logged; the game draws as before).
static bool constants_supported(ID3D11Device* device, bool* driver_lists) {
    D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
    const HRESULT got = ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_D3D11_OPTIONS, &options,
                                                         sizeof options);
    D3D11_FEATURE_DATA_THREADING threading = {};
    const bool threading_known = SUCCEEDED(ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_THREADING,
        &threading, sizeof threading));
    wsmod_log("parallel_draws: the device binds constants at offsets: %s; maps them with NO_OVERWRITE: %s; records "
              "command lists in its driver: %s", SUCCEEDED(got) && options.ConstantBufferOffsetting ? "yes" : "no",
              SUCCEEDED(got) && options.MapNoOverwriteOnDynamicConstantBuffer ? "yes" : "no",
              threading_known ? (threading.DriverCommandLists ? "yes" : "no (the runtime does)") : "unknown");
    *driver_lists = !threading_known || threading.DriverCommandLists;
    if (FAILED(got) || !options.ConstantBufferOffsetting || !options.MapNoOverwriteOnDynamicConstantBuffer) {
        wsmod_log("parallel_draws: the device cannot give recorded draws their constants as the copies do, the game "
            "draws as before");
        return false;
    }
    return true;
}

/// The first time the renderer is there: checks its vtable, that it binds constants at offsets and that the device
/// supports what the copies do, then makes the router and the recorders, and installs the router. After a failure it
/// does not try again.
///
/// @return Whether the draws can be recorded.
static bool get_ready() {
    if (g_ready || g_broken) {
        return g_ready;
    }
    uint8_t* renderer = *g_renderer_pointer;
    if (!renderer) {
        return false; // not made yet: try again next frame
    }
    g_broken = true; // unless everything below works
    void* const* vtable;
    memcpy(&vtable, renderer, sizeof vtable);
    if (vtable != g_renderer_vtable) {
        wsmod_log("parallel_draws: the renderer is not the D3D11 one this knows, the game draws as before");
        return false;
    }
    int32_t offsets;
    memcpy(&offsets, renderer + WSMOD_RENDERER_CBUFFER_OFFSETS, sizeof offsets);
    if (offsets == 0) {
        wsmod_log("parallel_draws: the renderer does not bind constants at offsets, the game draws as before");
        return false;
    }
    ID3D11Device* device;
    memcpy(&device, renderer + WSMOD_RENDERER_DEVICE, sizeof device);
    g_device = device;
    bool driver_lists;
    if (!constants_supported(device, &driver_lists)) {
        return false;
    }
    g_router = wsmod_router_create(renderer, vtable, WSMOD_RENDERER_SLOTS, wsmod_renderer_copy_replacements(),
                                   wsmod_renderer_copy_game_only());
    if (!g_router || !wsmod_recorders_make(device, g_router, g_threads, driver_lists)) {
        wsmod_log("parallel_draws: could not make the renderer's copy, the game draws as before");
        return false;
    }
    if (!wsmod_router_install(g_router, renderer)) {
        wsmod_log("parallel_draws: the renderer's vtable changed under it, the game draws as before");
        return false;
    }
    if (driver_lists) {
        wsmod_log("parallel_draws: the terrain's and the main scene's models' draws are recorded into command lists "
                  "by the main thread and %zu other threads, and played back", wsmod_recorders_count() - 1);
    }
    else {
        wsmod_log("parallel_draws: the terrain's and the main scene's models' draws are recorded into command lists "
                  "by %zu threads, and the main thread plays each back as soon as it is recorded (the driver does not "
                  "record command lists, so playing them back costs the main thread what recording them does)",
                  wsmod_recorders_count() - 1);
    }
    g_broken = false;
    g_ready = true;
    return true;
}

/// Whether the off switch is set, looked for once a second; puts the renderer's own vtable back while it is, and the
/// router's when it goes. If the vtable is not what it should be, gives up for good.
///
/// @return True while switched off, or after giving up.
static bool switched_off() {
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        const bool off = g_off_switch.on;
        uint8_t* renderer = *g_renderer_pointer;
        const bool swapped = off
                                 ? wsmod_router_uninstall(g_router, renderer)
                                 : wsmod_router_install(g_router, renderer);
        if (!swapped) {
            wsmod_log("parallel_draws: the renderer's vtable is not what it was, from now on the game draws as before");
            g_ready = false;
            g_broken = true;
            return true;
        }
        wsmod_log("parallel_draws: %s", off ? "off (wsmod\\parallel_draws_off is there)" : "on again");
    }
    return g_off_switch.on;
}

/// Whether the renderer still draws on the device the copies were made for; gives up for good if not.
///
/// @return True if it is the same device.
static bool same_device() {
    ID3D11Device* device;
    memcpy(&device, *g_renderer_pointer + WSMOD_RENDERER_DEVICE, sizeof device);
    if (device != g_device) {
        wsmod_game_renderer_give_up("the game made a new D3D11 device (its window moved to another adapter's "
            "monitor)");
        return false;
    }
    return true;
}

/// get_ready, then checks the off switch and the device.
bool wsmod_game_renderer_frame() {
    if (!get_ready()) {
        return false;
    }
    return !switched_off() && g_ready && same_device();
}

/// Ready, the off switch not set, and the same device.
bool wsmod_game_renderer_recording() {
    return g_ready && !g_off_switch.on && same_device();
}

/// Reads the game's pointer to the renderer (PTR_140c65670).
uint8_t* wsmod_game_renderer_object() {
    return g_renderer_pointer ? *g_renderer_pointer : nullptr;
}

/// Reads the renderer's immediate context field.
ID3D11DeviceContext* wsmod_game_renderer_context() {
    const uint8_t* renderer = wsmod_game_renderer_object();
    if (!renderer) {
        return nullptr;
    }
    ID3D11DeviceContext* context;
    memcpy(&context, renderer + WSMOD_RENDERER_CONTEXT, sizeof context);
    return context;
}

/// Whether the renderer's default vertex shader field is set.
bool wsmod_game_renderer_shaders_loaded() {
    void* default_vs;
    memcpy(&default_vs, *g_renderer_pointer + RENDERER_DEFAULT_VS, sizeof default_vs);
    return default_vs != nullptr;
}

/// Calls the game's lock acquire on the renderer's lock.
void wsmod_game_renderer_lock(void** holder) {
    *holder = nullptr;
    g_lock(holder, *g_renderer_pointer + WSMOD_RENDERER_LOCK);
}

/// Calls the game's lock release.
void wsmod_game_renderer_unlock(void** holder) {
    g_unlock(holder);
}

/// Logs why, uninstalls the router and marks the feature broken.
void wsmod_game_renderer_give_up(const char* why) {
    wsmod_log("parallel_draws: %s, from now on the game draws as before", why);
    (void)wsmod_router_uninstall(g_router, *g_renderer_pointer);
    g_ready = false;
    g_broken = true;
}
