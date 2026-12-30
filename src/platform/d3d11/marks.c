// marks.c - marks on the game's shaders, read through a one-entry cache (see marks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "marks.h"

#include "../com.h"

#include <string.h>

/// SetPrivateData with a copy of the bytes.
bool wsmod_d3d11_mark_set(ID3D11DeviceChild* object, const GUID* guid, const void* value, const UINT size) {
    return SUCCEEDED(ID3D11DeviceChild_SetPrivateData(object, guid, size, value));
}

/// SetPrivateDataInterface, which takes a reference.
bool wsmod_d3d11_mark_set_interface(ID3D11DeviceChild* object, const GUID* guid, IUnknown* value) {
    return SUCCEEDED(ID3D11DeviceChild_SetPrivateDataInterface(object, guid, value));
}

/// Reads a mark wsmod_d3d11_mark_set noted: into a buffer of its own, copied out only if the mark is there with exactly
/// `size` bytes.
///
/// @param object  The object. May be nullptr.
/// @param guid    The mark's GUID.
/// @param value   Receives the mark; left as it was if there is none.
/// @param size    The mark's size in bytes.
/// @return True if the object has the mark.
static bool mark_get(ID3D11DeviceChild* object, const GUID* guid, void* value, const UINT size) {
    if (!object || size > WSMOD_D3D11_MARK_MAX_BYTES) {
        return false;
    }
    unsigned char read[WSMOD_D3D11_MARK_MAX_BYTES];
    UINT read_size = size;
    if (FAILED(ID3D11DeviceChild_GetPrivateData(object, guid, &read_size, read)) || read_size != size) {
        return false;
    }
    memcpy(value, read, size);
    return true;
}

/// GetPrivateData of an interface mark adds a reference to it: given back at once, as the object holds one.
IUnknown* wsmod_d3d11_mark_interface(ID3D11DeviceChild* object, const GUID* guid) {
    IUnknown* value = nullptr;
    if (!mark_get(object, guid, &value, sizeof value)) {
        return nullptr;
    }
    WSMOD_RELEASE(value);
    return value;
}

/// Makes `object` the cache's last, with a reference, and keeps what was read from it.
///
/// @param cache   The cache.
/// @param object  The object, not nullptr.
/// @param found   Whether it has the mark.
/// @param value   The mark's bytes (when found).
/// @param size    Their size, at most WSMOD_D3D11_MARK_MAX_BYTES.
static void keep(WSModD3D11MarkCache* cache, ID3D11DeviceChild* object, const bool found, const void* value,
                 const UINT size) {
    WSMOD_RELEASE(cache->last);
    ID3D11DeviceChild_AddRef(object);
    cache->last = object;
    cache->found = found;
    if (found) {
        memcpy(cache->value, value, size);
    }
}

/// Call to read a mark wsmod_d3d11_mark_set noted, through a cache: the object asked about last is answered from it.
///
/// @param cache   The cache, for the thread asking.
/// @param object  The object. May be nullptr: no mark.
/// @param guid    The mark's GUID (the same at every call with this cache).
/// @param value   Receives the mark; left as it was if there is none.
/// @param size    The mark's size in bytes, at most WSMOD_D3D11_MARK_MAX_BYTES (the same at every call).
/// @return True if the object has the mark.
static bool mark_cached(WSModD3D11MarkCache* cache, ID3D11DeviceChild* object, const GUID* guid, void* value,
                             const UINT size) {
    if (!object || size > WSMOD_D3D11_MARK_MAX_BYTES) {
        return false;
    }
    if (object != cache->last) {
        unsigned char read[WSMOD_D3D11_MARK_MAX_BYTES];
        const bool found = mark_get(object, guid, read, size);
        keep(cache, object, found, read, size);
    }
    if (cache->found) {
        memcpy(value, cache->value, size);
    }
    return cache->found;
}

/// The context keeps the shader, and the cache holds a reference of its own.
bool wsmod_d3d11_mark_drawn(WSModD3D11MarkCache* cache, ID3D11DeviceContext* context, const GUID* guid, void* value,
                            const UINT size) {
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(context, &bound, nullptr, nullptr);
    const bool found = mark_cached(cache, (ID3D11DeviceChild*)bound, guid, value, size);
    WSMOD_RELEASE(bound);
    return found;
}

/// The cache's interface for the last object; otherwise read, and kept (without a reference: the object holds one,
/// and the cache holds the object).
IUnknown* wsmod_d3d11_mark_interface_cached(WSModD3D11MarkCache* cache, ID3D11DeviceChild* object, const GUID* guid) {
    if (!object) {
        return nullptr;
    }
    if (object != cache->last) {
        IUnknown* read = wsmod_d3d11_mark_interface(object, guid);
        keep(cache, object, read != nullptr, &read, sizeof read);
    }
    IUnknown* value = nullptr;
    if (cache->found) {
        memcpy(&value, cache->value, sizeof value);
    }
    return value;
}
