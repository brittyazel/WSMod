// create_hooks.c - telling the listeners what the game's device makes (see create_hooks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "create_hooks.h"

#include "hook_state.h"

#include "../../hook.h"
#include "../../log.h"

#include <stdlib.h>

/// ID3D11Device::CreatePixelShader: makes a pixel shader from its bytecode.
typedef HRESULT STDMETHODCALLTYPE CreatePixelShader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                                    ID3D11ClassLinkage* linkage, ID3D11PixelShader** shader);
/// ID3D11Device::CreateVertexShader: makes a vertex shader from its bytecode.
typedef HRESULT STDMETHODCALLTYPE CreateVertexShader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                                     ID3D11ClassLinkage* linkage, ID3D11VertexShader** shader);
/// ID3D11Device::CreateTexture2D: makes a 2D texture, from `initial` if that is not nullptr.
typedef HRESULT STDMETHODCALLTYPE CreateTexture2D(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                                  const D3D11_SUBRESOURCE_DATA* initial, ID3D11Texture2D** texture);

// declared through the types, so the compiler checks that each detour matches the function it replaces
static CreatePixelShader create_pixel_shader_detour;
static CreateVertexShader create_vertex_shader_detour;
static CreateTexture2D create_texture_2d_detour;

static CreatePixelShader* g_real_create_pixel_shader;
static CreateVertexShader* g_real_create_vertex_shader;
static CreateTexture2D* g_real_create_texture_2d;

/// Makes a pixel shader from what a listener gives in place of the game's bytecode, if one does.
///
/// @param device    The device.
/// @param bytecode  The game's bytecode.
/// @param size      Its size, in bytes.
/// @param linkage   Class linkage, passed through.
/// @param shader    Receives the shader.
/// @return What CreatePixelShader returned; a failure if there is nothing in its place.
static HRESULT make_changed_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                   ID3D11ClassLinkage* linkage, ID3D11PixelShader** shader) {
    void* other = nullptr;
    SIZE_T other_size = 0;
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count && !other; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->change_pixel_shader) {
            other = listener->change_pixel_shader(bytecode, size, &other_size);
        }
    }
    if (!other) {
        return E_FAIL;
    }
    const HRESULT hr = g_real_create_pixel_shader(device, other, other_size, linkage, shader);
    free(other);
    return hr;
}

/// Replacement for CreatePixelShader: makes the shader, then, if it was made, tells each listener's pixel_shader_made.
///
/// @param device    The device.
/// @param bytecode  The shader's bytecode.
/// @param size      Its size, in bytes.
/// @param linkage   Class linkage, passed through.
/// @param shader    Receives the shader.
/// @return What the real CreatePixelShader returned.
static HRESULT STDMETHODCALLTYPE create_pixel_shader_detour(ID3D11Device* device, const void* bytecode,
                                                            const SIZE_T size, ID3D11ClassLinkage* linkage,
                                                            ID3D11PixelShader** shader) {
    HRESULT hr = shader ? make_changed_shader(device, bytecode, size, linkage, shader) : E_FAIL;
    if (FAILED(hr)) {
        hr = g_real_create_pixel_shader(device, bytecode, size, linkage, shader);
    }
    if (FAILED(hr) || !shader || !*shader) {
        return hr;
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->pixel_shader_made) {
            listener->pixel_shader_made(device, bytecode, size, *shader);
        }
    }
    return hr;
}

/// Replacement for CreateVertexShader: makes the shader, then, if it was made, tells each listener's
/// vertex_shader_made.
///
/// @param device    The device.
/// @param bytecode  The shader's bytecode.
/// @param size      Its size, in bytes.
/// @param linkage   Class linkage, passed through.
/// @param shader    Receives the shader.
/// @return What the real CreateVertexShader returned.
static HRESULT STDMETHODCALLTYPE create_vertex_shader_detour(ID3D11Device* device, const void* bytecode,
                                                             const SIZE_T size, ID3D11ClassLinkage* linkage,
                                                             ID3D11VertexShader** shader) {
    const HRESULT hr = g_real_create_vertex_shader(device, bytecode, size, linkage, shader);
    if (FAILED(hr) || !shader || !*shader) {
        return hr;
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->vertex_shader_made) {
            listener->vertex_shader_made(device, bytecode, size, *shader);
        }
    }
    return hr;
}

/// Replacement for CreateTexture2D: once the texture is made, each listener's texture_made.
///
/// @param device   The device.
/// @param desc     The game's description of the texture.
/// @param initial  The game's data for it, or nullptr.
/// @param texture  Receives the texture.
/// @return What the real CreateTexture2D returned.
static HRESULT STDMETHODCALLTYPE create_texture_2d_detour(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                                          const D3D11_SUBRESOURCE_DATA* initial,
                                                          ID3D11Texture2D** texture) {
    const HRESULT hr = g_real_create_texture_2d(device, desc, initial, texture);
    if (FAILED(hr) || !desc || !texture || !*texture) {
        return hr;
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->texture_made) {
            listener->texture_made(device, desc, *texture);
        }
    }
    return hr;
}

/// One after the other.
bool wsmod_d3d11_create_hooks_install(const ID3D11Device* device) {
    const WSModD3D11Method methods[] = {
            {
                .target = (void*)device->lpVtbl->CreatePixelShader, .name = "ID3D11Device::CreatePixelShader",
                .detour = (void*)create_pixel_shader_detour, .original = (void**)&g_real_create_pixel_shader
            },
            {
                .target = (void*)device->lpVtbl->CreateVertexShader, .name = "ID3D11Device::CreateVertexShader",
                .detour = (void*)create_vertex_shader_detour, .original = (void**)&g_real_create_vertex_shader
            },
            {
                .target = (void*)device->lpVtbl->CreateTexture2D, .name = "ID3D11Device::CreateTexture2D",
                .detour = (void*)create_texture_2d_detour, .original = (void**)&g_real_create_texture_2d
            },
        };
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        if (!wsmod_hook_install_address(methods[i].target, methods[i].name, methods[i].detour,
                                        methods[i].original)) {
            wsmod_log("d3d11: could not hook %s; the features that change the rendering are off", methods[i].name);
            return false;
        }
    }
    return true;
}

/// Calls the original CreatePixelShader, with no class linkage.
HRESULT wsmod_d3d11_create_pixel_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    return g_real_create_pixel_shader(device, bytecode, size, nullptr, shader);
}

/// Calls the original CreateVertexShader, with no class linkage.
HRESULT wsmod_d3d11_create_vertex_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                         ID3D11VertexShader** shader) {
    return g_real_create_vertex_shader(device, bytecode, size, nullptr, shader);
}

/// Calls the original CreateTexture2D.
HRESULT wsmod_d3d11_create_texture_2d(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      const D3D11_SUBRESOURCE_DATA* initial, ID3D11Texture2D** texture) {
    return g_real_create_texture_2d(device, desc, initial, texture);
}
