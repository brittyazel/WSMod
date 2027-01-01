// com - small helpers for the COM objects WSMod uses from C (Direct3D 11's)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_COM_H
#define WSMOD_COM_H

#include <windows.h>

/// Gives back a reference to a COM object, if `object` is not nullptr. The pointer itself is left as it was: code
/// that keeps it only to compare against (its identity) may.
#define WSMOD_RELEASE(object) \
    do { \
        if (object) { \
            (object)->lpVtbl->Release(object); \
        } \
    } while (0)

/// Gives back a reference to a COM object, if `object` (a variable or a field) is not nullptr, and sets it to nullptr.
#define WSMOD_RELEASE_CLEAR(object) \
    do { \
        if (object) { \
            (object)->lpVtbl->Release(object); \
            (object) = nullptr; \
        } \
    } while (0)

/// IID_ID3D11DeviceContext1, written out so the loader needs no GUID library.
extern const GUID WSMOD_IID_ID3D11_DEVICE_CONTEXT1;
/// IID_ID3D11Texture2D, written out the same way.
extern const GUID WSMOD_IID_ID3D11_TEXTURE2D;
/// IID_IDXGISwapChain4.
extern const GUID WSMOD_IID_DXGI_SWAP_CHAIN4;
/// IID_IDXGIFactory1.
extern const GUID WSMOD_IID_DXGI_FACTORY1;
/// IID_IDXGIOutput6.
extern const GUID WSMOD_IID_DXGI_OUTPUT6;
/// IID_IDXGIDevice.
extern const GUID WSMOD_IID_DXGI_DEVICE;

#endif
