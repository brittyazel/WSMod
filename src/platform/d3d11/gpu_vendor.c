// gpu_vendor.c - the graphics card's maker, and the note for NVIDIA's (see gpu_vendor.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "gpu_vendor.h"

#include "../com.h"
#include "../log.h"

#include <dxgi.h>
#include <stdatomic.h>

/// The PCI vendor ID of NVIDIA's graphics cards.
static constexpr UINT NVIDIA_VENDOR_ID = 0x10de;

/// Whether the process runs under Wine: its ntdll exports wine_get_version, Windows' does not.
///
/// @return True under Wine.
static bool under_wine() {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll && GetProcAddress(ntdll, "wine_get_version");
}

/// Whether the device runs on an NVIDIA graphics card with NVIDIA's own Windows driver (not under Wine, where DXVK
/// stands in for D3D11): its DXGI adapter's vendor ID is NVIDIA's.
///
/// @param device  The game's device.
/// @return True for an NVIDIA adapter, on Windows itself.
static bool native_nvidia(ID3D11Device* device) {
    if (!device || under_wine()) {
        return false;
    }
    IDXGIDevice* dxgi = nullptr;
    if (FAILED(ID3D11Device_QueryInterface(device, &WSMOD_IID_IDXGI_DEVICE, (void**)&dxgi)) || !dxgi) {
        return false;
    }
    IDXGIAdapter* adapter = nullptr;
    bool nvidia = false;
    if (SUCCEEDED(IDXGIDevice_GetAdapter(dxgi, &adapter)) && adapter) {
        DXGI_ADAPTER_DESC desc;
        nvidia = SUCCEEDED(IDXGIAdapter_GetDesc(adapter, &desc)) && desc.VendorId == NVIDIA_VENDOR_ID;
        IDXGIAdapter_Release(adapter);
    }
    IDXGIDevice_Release(dxgi);
    return nvidia;
}

/// Logs the note once for the whole process, whichever feature asks first.
void wsmod_gpu_note_ghost(ID3D11Device* device, const char* feature) {
    static atomic_bool noted;
    if (atomic_load(&noted) || !native_nvidia(device) || atomic_exchange(&noted, true)) {
        return;
    }
    wsmod_log("%s: the graphics card is NVIDIA's. If the scene shows a faint, warped copy of itself (a ghost) with "
              "ssao or shadows on, run the game on DXVK or turn both off; see the README's troubleshooting", feature);
}
