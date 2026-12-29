// test_d3d11_hooks.c - tests of `platform/d3d11/hooks`: what listeners are told of the game's devices
//
// A Windows program, run under Wine by run_wine_test.sh. It is the game and Direct3D at once: it exports a
// D3D11CreateDevice that hands out stand-in devices, whose methods only count their calls, so no graphics card or
// display is needed. wsmod_game_directx_path names this program as d3d11.dll, so the hooks go into it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/d3d11/hooks.h"
#include "platform/game/dxvk_load.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// A stand-in device or context: only a vtable, of which the hooks use a few entries.
typedef struct {
    ID3D11DeviceVtbl* vtable;
} Device;

typedef struct {
    ID3D11DeviceContextVtbl* vtable;
} Context;

static ID3D11DeviceVtbl g_device_vtable;
static ID3D11DeviceContextVtbl g_context_vtable;
static Device g_devices[3] = {{&g_device_vtable}, {&g_device_vtable}, {&g_device_vtable}};
static Context g_the_context = {&g_context_vtable}; // every device's: a new one can get the freed one's address
static int g_shader_object; // stands for a shader or a texture

// what the stand-ins were asked for
static size_t g_next_device;
static HRESULT g_create_result = S_OK;
static volatile int g_drawn;
static volatile int g_targets_set;
static UINT g_texture_width;

// what the listener was told
static ID3D11Predicate* g_predicate; // the context's
static BOOL g_predicate_value;
static int g_drawn_under_it; // draws that reached Direct3D with it set, to the value it was given
static int g_told_under_it; // times a listener was told of a draw with it still set
static int g_told_made;
static int g_told_lost;
static int g_told_draws;
static int g_told_targets;
static int g_told_shaders;
static char g_told_code[16]; // the shader it was told of last
static char g_made_from[16]; // what Direct3D made the last from
static int g_told_textures;
static char g_last_log[512];

/// Keeps the last line logged.
void wsmod_log(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(g_last_log, sizeof g_last_log, format, arguments);
    va_end(arguments);
}

/// This program's own path: it exports D3D11CreateDevice.
bool wsmod_game_directx_path([[maybe_unused]] const wchar_t* name, wchar_t* out, const size_t size) {
    const DWORD length = GetModuleFileNameW(nullptr, out, (DWORD)size);
    return length > 0 && length < size;
}

static constexpr uint32_t SHOW_FRAME_RVA = 0x29e260;
static int g_shown;
static int g_told_present;
static IDXGISwapChain* g_told_chain;
static int g_shown_when_told; // frames shown before the listener was told of the last

/// The game's function that shows a frame.
///
/// @param window  The window's object.
[[gnu::noinline]] static void show_frame([[maybe_unused]] uint8_t* window) {
    g_shown = g_shown + 1;
    __asm__ volatile("" ::: "memory");
}

/// The game's code: only the function that shows a frame is asked for.
bool wsmod_game_image_matches(const uint32_t rva, [[maybe_unused]] const void* bytes, const size_t size) {
    CHECK(rva == SHOW_FRAME_RVA && size >= 16);
    return true;
}

/// Where it is in this program.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    return rva == SHOW_FRAME_RVA ? (void*)show_frame : nullptr;
}

/// This program is the game.
bool wsmod_game_image_contains(const void* address) {
    HMODULE module = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              address, &module) && module == GetModuleHandleW(nullptr);
}

/// Direct3D's D3D11CreateDevice: the next stand-in device, or g_create_result's failure.
///
/// @return g_create_result.
__declspec(dllexport) HRESULT WINAPI D3D11CreateDevice([[maybe_unused]] IDXGIAdapter* adapter,
                                                       [[maybe_unused]] const D3D_DRIVER_TYPE driver_type,
                                                       [[maybe_unused]] const HMODULE software,
                                                       [[maybe_unused]] const UINT flags,
                                                       [[maybe_unused]] const D3D_FEATURE_LEVEL* levels,
                                                       [[maybe_unused]] const UINT level_count,
                                                       [[maybe_unused]] const UINT sdk_version, ID3D11Device** device,
                                                       [[maybe_unused]] D3D_FEATURE_LEVEL* level,
                                                       ID3D11DeviceContext** context) {
    if (SUCCEEDED(g_create_result) && device) {
        *device = (ID3D11Device*)&g_devices[g_next_device++];
        *context = (ID3D11DeviceContext*)&g_the_context;
    }
    return g_create_result;
}

// the stand-ins' methods, each a function of its own (the hooks go into the functions)

static void STDMETHODCALLTYPE get_context([[maybe_unused]] ID3D11Device* device, ID3D11DeviceContext** context) {
    *context = (ID3D11DeviceContext*)&g_the_context;
}

static ULONG STDMETHODCALLTYPE release_context([[maybe_unused]] ID3D11DeviceContext* context) {
    return 1;
}

static void STDMETHODCALLTYPE get_shader([[maybe_unused]] ID3D11DeviceContext* context, ID3D11PixelShader** shader,
                                         [[maybe_unused]] ID3D11ClassInstance** instances,
                                         [[maybe_unused]] UINT* count) {
    *shader = nullptr;
}

/// Makes one of anything but "refused". The compiler must not make a copy of it for one caller: that is not hooked.
[[gnu::noipa]]
static HRESULT STDMETHODCALLTYPE create_pixel_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode,
                                                     const SIZE_T size, [[maybe_unused]] ID3D11ClassLinkage* linkage,
                                                     ID3D11PixelShader** shader) {
    snprintf(g_made_from, sizeof g_made_from, "%.*s", (int)size, (const char*)bytecode);
    if (strcmp(g_made_from, "refused") == 0) {
        return E_INVALIDARG;
    }
    *shader = (ID3D11PixelShader*)&g_shader_object;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE create_vertex_shader([[maybe_unused]] ID3D11Device* device,
                                                      [[maybe_unused]] const void* bytecode,
                                                      [[maybe_unused]] const SIZE_T size,
                                                      [[maybe_unused]] ID3D11ClassLinkage* linkage,
                                                      ID3D11VertexShader** shader) {
    *shader = (ID3D11VertexShader*)&g_shader_object;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE create_texture([[maybe_unused]] ID3D11Device* device,
                                                const D3D11_TEXTURE2D_DESC* desc,
                                                [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* initial,
                                                ID3D11Texture2D** texture) {
    g_texture_width = desc->Width;
    *texture = (ID3D11Texture2D*)&g_shader_object;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE keep_predicate([[maybe_unused]] ID3D11Predicate* predicate) {
    return 1;
}

static void STDMETHODCALLTYPE get_predication([[maybe_unused]] ID3D11DeviceContext* context,
                                              ID3D11Predicate** predicate, BOOL* value) {
    *predicate = g_predicate;
    *value = g_predicate_value;
}

static void STDMETHODCALLTYPE set_predication([[maybe_unused]] ID3D11DeviceContext* context,
                                              ID3D11Predicate* predicate, const BOOL value) {
    g_predicate = predicate;
    g_predicate_value = value;
}

static void STDMETHODCALLTYPE draw([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] const UINT count,
                                   [[maybe_unused]] const UINT first) {
    g_drawn += 1;
    g_drawn_under_it += g_predicate && g_predicate_value;
}

static void STDMETHODCALLTYPE draw_indexed([[maybe_unused]] ID3D11DeviceContext* context,
                                           [[maybe_unused]] const UINT count, [[maybe_unused]] const UINT first,
                                           [[maybe_unused]] const INT base) {
    g_drawn += 10;
}

static void STDMETHODCALLTYPE draw_instanced([[maybe_unused]] ID3D11DeviceContext* context,
                                             [[maybe_unused]] const UINT count, [[maybe_unused]] const UINT instances,
                                             [[maybe_unused]] const UINT first,
                                             [[maybe_unused]] const UINT first_instance) {
    g_drawn += 100;
}

static void STDMETHODCALLTYPE draw_indexed_instanced([[maybe_unused]] ID3D11DeviceContext* context,
                                                     [[maybe_unused]] const UINT count,
                                                     [[maybe_unused]] const UINT instances,
                                                     [[maybe_unused]] const UINT first,
                                                     [[maybe_unused]] const INT base,
                                                     [[maybe_unused]] const UINT first_instance) {
    g_drawn += 1000;
}

static void STDMETHODCALLTYPE set_targets([[maybe_unused]] ID3D11DeviceContext* context,
                                          [[maybe_unused]] const UINT count,
                                          [[maybe_unused]] ID3D11RenderTargetView* const* targets,
                                          [[maybe_unused]] ID3D11DepthStencilView* depth) {
    g_targets_set += 1;
}

static void STDMETHODCALLTYPE set_targets_and_views([[maybe_unused]] ID3D11DeviceContext* context,
                                                    [[maybe_unused]] const UINT count,
                                                    [[maybe_unused]] ID3D11RenderTargetView* const* targets,
                                                    [[maybe_unused]] ID3D11DepthStencilView* depth,
                                                    [[maybe_unused]] const UINT first_view,
                                                    [[maybe_unused]] const UINT view_count,
                                                    [[maybe_unused]] ID3D11UnorderedAccessView* const* views,
                                                    [[maybe_unused]] const UINT* counts) {
    g_targets_set += 10;
}

// the listener: counts what it is told

static void told_made([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] ID3D11DeviceContext* immediate) {
    g_told_made++;
}

static void told_lost() {
    g_told_lost++;
}

static ID3D11PixelShader* told_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    g_told_draws++;
    g_told_under_it += g_predicate != nullptr;
    return nullptr;
}

static void told_targets([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] const UINT count,
                         [[maybe_unused]] ID3D11RenderTargetView* const* targets,
                         [[maybe_unused]] ID3D11DepthStencilView* depth) {
    g_told_targets++;
}

static void told_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                        [[maybe_unused]] ID3D11PixelShader* shader) {
    g_told_shaders++;
    snprintf(g_told_code, sizeof g_told_code, "%.*s", (int)size, (const char*)bytecode);
}

/// Gives "other" for "one", and what Direct3D refuses for "two".
static void* change_shader(const void* bytecode, const SIZE_T size, SIZE_T* changed) {
    const char* other = size != 3
                            ? nullptr
                            : memcmp(bytecode, "one", 3) == 0
                            ? "other"
                            : memcmp(bytecode, "two", 3) == 0
                            ? "refused"
                            : nullptr;
    if (!other) {
        return nullptr;
    }
    *changed = strlen(other);
    void* code = malloc(*changed);
    CHECK(code != nullptr);
    return code ? memcpy(code, other, *changed) : nullptr;
}

static void told_texture([[maybe_unused]] ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                         ID3D11Texture2D* texture) {
    g_told_textures++;
    CHECK(desc->Width == 100 && texture == (ID3D11Texture2D*)&g_shader_object);
}

static void told_present(IDXGISwapChain* swap_chain) {
    g_told_present++;
    g_told_chain = swap_chain;
    g_shown_when_told = g_shown;
}

static const WSModD3D11Listener LISTENER = {
        .device_made = told_made, .device_lost = told_lost, .before_draw = told_draw,
        .before_set_targets = told_targets, .pixel_shader_made = told_shader, .texture_made = told_texture,
        .before_present = told_present,
    };
// one without device_lost, as most features are: it must not be called through a null pointer
static const WSModD3D11Listener PLAIN_LISTENER = {.before_draw = told_draw, .change_pixel_shader = change_shader};

/// Makes a device as the game does.
///
/// @param device  Receives the device; nullptr to only ask what the hardware supports.
/// @return What D3D11CreateDevice returned.
static HRESULT make_device(ID3D11Device** device) {
    // through a volatile pointer, so the compiler cannot call past the hook
    __typeof__(D3D11CreateDevice)* volatile create = D3D11CreateDevice;
    ID3D11DeviceContext* context = nullptr;
    return create(nullptr, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device, nullptr,
                  device ? &context : nullptr);
}

/// Draws, binds targets, and makes a shader and a texture on a device, each once.
///
/// @param device  The device.
static void use(ID3D11Device* device) {
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_the_context;
    ID3D11DeviceContext_Draw(context, 3, 0);
    ID3D11DeviceContext_OMSetRenderTargets(context, 0, nullptr, nullptr);
    ID3D11PixelShader* shader = nullptr;
    ID3D11Device_CreatePixelShader(device, "", 0, nullptr, &shader);
    const D3D11_TEXTURE2D_DESC desc = {.Width = 100, .Height = 100};
    ID3D11Texture2D* texture = nullptr;
    ID3D11Device_CreateTexture2D(device, &desc, nullptr, &texture);
}

/// A shader is made from what a listener gives in its place, or from the game's if Direct3D refuses that. The listeners
/// are told of the game's either way, once.
///
/// @param device  The device.
static void test_changed_shaders(ID3D11Device* device) {
    static const char* const CODES[3] = {"one", "two", "six"};
    static const char* const MADE_FROM[3] = {"other", "two", "six"};
    for (size_t i = 0; i < 3; i++) {
        const int told = g_told_shaders;
        ID3D11PixelShader* shader = nullptr;
        CHECK(SUCCEEDED(ID3D11Device_CreatePixelShader(device, CODES[i], 3, nullptr, &shader)) && shader);
        CHECK(strcmp(g_made_from, MADE_FROM[i]) == 0);
        CHECK(strcmp(g_told_code, CODES[i]) == 0 && g_told_shaders == told + 1);
    }
}

/// A draw the game makes under a predicate (the GPU may skip it): the listeners are told with it off the context, so
/// what they draw is not skipped too, and the game's own draw is made with it back.
static void test_predicate() {
    ID3D11PredicateVtbl methods = {.AddRef = keep_predicate, .Release = keep_predicate};
    ID3D11Predicate predicate = {.lpVtbl = &methods};
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_the_context;
    const int drawn = g_drawn;
    const int told = g_told_draws;
    ID3D11DeviceContext_SetPredication(context, &predicate, TRUE);
    ID3D11DeviceContext_Draw(context, 3, 0);
    CHECK(g_drawn == drawn + 1 && g_told_draws == told + 2);
    CHECK(g_told_under_it == 0 && g_drawn_under_it == 1);
    CHECK(g_predicate == &predicate && g_predicate_value);
    ID3D11DeviceContext_SetPredication(context, nullptr, FALSE);
}

/// Shows a frame as the game does.
///
/// @param swap_chain  The window's swap chain, or nullptr for a window without one.
static void show(const void* swap_chain) {
    static uint8_t window[0x100];
    memcpy(window + 0x58, &swap_chain, sizeof swap_chain);
    void (*volatile function)(uint8_t*) = show_frame; // so the compiler cannot call past the hook
    function(window);
}

/// The listener is told once of each frame, before it is shown, with the window's swap chain; not of a window without
/// one. The frame is shown either way.
static void test_frames() {
    const int shown = g_shown;
    show(&g_shader_object);
    CHECK(g_told_present == 1 && g_told_chain == (IDXGISwapChain*)&g_shader_object);
    CHECK(g_shown_when_told == shown && g_shown == shown + 1);
    show(nullptr);
    CHECK(g_told_present == 1 && g_shown == shown + 2);
}

/// The first device is told of and used; asking what the hardware supports and a device that could not be made change
/// nothing; and once the game makes another, the listeners are told their device is gone, once, and then nothing,
/// though the new context has the old one's address: the new device's draws and textures are the game's own.
static void test_devices() {
    CHECK(wsmod_hook_init());
    CHECK(wsmod_d3d11_listen("test", &LISTENER));
    CHECK(wsmod_d3d11_listen("plain", &PLAIN_LISTENER));
    // as many more as there are features and shared modules that listen: ssao, shadows, the G-buffer's copy,
    // terrain_detail, lighting, occlusion_cull, light_probe, frame_probe, time_of_day (9 with two of these)
    static const WSModD3D11Listener quiet = {};
    for (int i = 0; i < 7; i++) {
        CHECK(wsmod_d3d11_listen("quiet", &quiet));
    }

    ID3D11Device* device = nullptr;
    CHECK(make_device(&device) == S_OK && g_told_made == 1);
    use(device);
    CHECK(g_drawn == 1 && g_targets_set == 1 && g_texture_width == 100);
    CHECK(g_told_draws == 2 && g_told_targets == 1 && g_told_shaders == 1 && g_told_textures == 1);
    test_changed_shaders(device);
    g_told_shaders = 1;
    test_predicate();
    test_frames();
    g_drawn = 1;
    g_told_draws = 2;

    CHECK(make_device(nullptr) == S_OK);
    g_create_result = E_FAIL;
    ID3D11Device* none = nullptr;
    CHECK(make_device(&none) == E_FAIL);
    g_create_result = S_OK;
    CHECK(g_told_lost == 0);
    use(device);
    CHECK(g_drawn == 2 && g_told_draws == 4 && g_texture_width == 100);

    ID3D11Device* second = nullptr;
    CHECK(make_device(&second) == S_OK && second != device);
    CHECK(g_told_lost == 1 && g_told_made == 1 && strstr(g_last_log, "made a new Direct3D device"));
    use(second);
    CHECK(g_drawn == 3 && g_targets_set == 3 && g_texture_width == 100);
    CHECK(g_told_draws == 4 && g_told_targets == 2 && g_told_shaders == 2 && g_told_textures == 2);

    ID3D11Device* third = nullptr;
    g_last_log[0] = '\0'; // said once
    CHECK(make_device(&third) == S_OK && g_told_lost == 1 && g_told_made == 1 && g_last_log[0] == '\0');
    use(third);
    show(&g_shader_object);
    CHECK(g_told_present == 1); // nor of a frame
    CHECK(g_drawn == 4 && g_told_draws == 4 && g_texture_width == 100);
}

/// Fills the stand-ins' vtables and runs test_devices.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_device_vtable.GetImmediateContext = get_context;
    g_device_vtable.CreatePixelShader = create_pixel_shader;
    g_device_vtable.CreateVertexShader = create_vertex_shader;
    g_device_vtable.CreateTexture2D = create_texture;
    g_context_vtable.Release = release_context;
    g_context_vtable.PSGetShader = get_shader;
    g_context_vtable.GetPredication = get_predication;
    g_context_vtable.SetPredication = set_predication;
    g_context_vtable.Draw = draw;
    g_context_vtable.DrawIndexed = draw_indexed;
    g_context_vtable.DrawInstanced = draw_instanced;
    g_context_vtable.DrawIndexedInstanced = draw_indexed_instanced;
    g_context_vtable.OMSetRenderTargets = set_targets;
    g_context_vtable.OMSetRenderTargetsAndUnorderedAccessViews = set_targets_and_views;
    test_devices();
    return check_report();
}
