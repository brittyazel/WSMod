// test_video_memory.c - tests of `d3d11/video_memory`: the card's own memory, 0 if any step fails, and nothing kept
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the device, its DXGI side, and the adapter with
// the few methods the module calls.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/com.h"
#include "platform/d3d11/video_memory.h"

#include <dxgi.h>
#include <string.h>

/// A stand-in: its methods first, as COM's.
typedef struct {
    const void* methods;
    int references;
} Thing;

static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11DeviceVtbl g_device_methods;
static IDXGIDeviceVtbl g_dxgi_methods;
static IDXGIAdapterVtbl g_adapter_methods;
static Thing g_context = {.methods = &g_context_methods};
static Thing g_device = {.methods = &g_device_methods};
static Thing g_dxgi = {.methods = &g_dxgi_methods};
static Thing g_adapter = {.methods = &g_adapter_methods};
static int g_fails_at; ///< Which step fails: 1 to 3, or 0.

static void STDMETHODCALLTYPE get_device([[maybe_unused]] ID3D11DeviceContext* self, ID3D11Device** device) {
    g_device.references++;
    *device = (ID3D11Device*)&g_device;
}

static HRESULT STDMETHODCALLTYPE query([[maybe_unused]] ID3D11Device* self, REFIID iid, void** out) {
    static const GUID DXGI_DEVICE = {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}};
    CHECK(memcmp(iid, &DXGI_DEVICE, sizeof DXGI_DEVICE) == 0);
    if (g_fails_at == 1) {
        *out = nullptr;
        return E_NOINTERFACE;
    }
    g_dxgi.references++;
    *out = &g_dxgi;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE get_adapter([[maybe_unused]] IDXGIDevice* self, IDXGIAdapter** out) {
    if (g_fails_at == 2) {
        *out = nullptr;
        return E_FAIL;
    }
    g_adapter.references++;
    *out = (IDXGIAdapter*)&g_adapter;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE get_desc([[maybe_unused]] IDXGIAdapter* self, DXGI_ADAPTER_DESC* desc) {
    const DXGI_ADAPTER_DESC card = {
            .DedicatedVideoMemory = 6ull << 30, .DedicatedSystemMemory = 1, .SharedSystemMemory = 32ull << 30,
        };
    *desc = card;
    return g_fails_at == 3 ? E_FAIL : S_OK;
}

static ULONG STDMETHODCALLTYPE release_device([[maybe_unused]] ID3D11Device* self) {
    g_device.references--;
    return (ULONG)g_device.references;
}

static ULONG STDMETHODCALLTYPE release_dxgi([[maybe_unused]] IDXGIDevice* self) {
    g_dxgi.references--;
    return (ULONG)g_dxgi.references;
}

static ULONG STDMETHODCALLTYPE release_adapter([[maybe_unused]] IDXGIAdapter* self) {
    g_adapter.references--;
    return (ULONG)g_adapter.references;
}

/// Asks, with a step that fails.
///
/// @param step  Which; 0: none.
/// @return The answer.
static uint64_t ask(const int step) {
    g_fails_at = step;
    const uint64_t memory = wsmod_d3d11_video_memory((ID3D11DeviceContext*)&g_context);
    CHECK(g_device.references == 0 && g_dxgi.references == 0 && g_adapter.references == 0);
    return memory;
}

/// Fills the stand-ins' methods and runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_context_methods.GetDevice = get_device;
    g_device_methods.QueryInterface = query;
    g_device_methods.Release = release_device;
    g_dxgi_methods.GetAdapter = get_adapter;
    g_dxgi_methods.Release = release_dxgi;
    g_adapter_methods.GetDesc = get_desc;
    g_adapter_methods.Release = release_adapter;
    CHECK(ask(0) == 6ull << 30);
    CHECK(ask(1) == 0 && ask(2) == 0 && ask(3) == 0);
    return check_report();
}
