// test_d3d11_hooks.c - tests of `platform/d3d11/hooks`: what listeners are told of the game's devices
//
// A Windows program, run under Wine by run_wine_test.sh. It is the game and Direct3D at once: it exports a
// D3D11CreateDevice that hands out stand-in devices, whose methods only count their calls, so no graphics card or
// display is needed. wsmod_game_directx_path names this program as d3d11.dll, so the hooks go into it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "platform/d3d11/hooks.h"
#include "platform/game/dxvk_load.h"
#include "platform/game/image.h"
#include "platform/hook.h"

#include <windows.h>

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

// what the follower, a listener with all the other callbacks, was told: a letter and a number for each, in their order
static char g_events[128];
static ID3D11PixelShader* g_instead; ///< What it gives to draw with.
static bool g_allows_recording = true;
static bool g_leaves_out_clears;
static bool g_called_by_game = true; ///< Whether the calls are the game's code's.

/// A stand-in pixel shader: its references are counted.
typedef struct {
    ID3D11PixelShaderVtbl* vtable;
    int references;
} Shader;

static ID3D11PixelShaderVtbl g_shader_vtable;
static Shader g_games_shader = {&g_shader_vtable, 1};
static Shader g_other_shader = {&g_shader_vtable, 1};
static ID3D11PixelShader* g_bound; ///< The context's pixel shader.
static ID3D11PixelShader* g_drawn_with; ///< What it was at the last draw.

// the deferred contexts: one has draw calls of its own, the other the immediate context's
static ID3D11DeviceContextVtbl g_deferred_vtable;
static ID3D11DeviceContextVtbl g_sharing_vtable;
static Context g_deferred = {&g_deferred_vtable};
static Context g_sharing = {&g_sharing_vtable};
static volatile int g_recorded; ///< What the first drew.
static volatile int g_called; ///< The other calls that reached Direct3D.

/// Notes something the follower was told.
///
/// @param letter  What.
/// @param number  Which.
static void note(const char letter, const int number) {
    const size_t used = strlen(g_events);
    snprintf(g_events + used, sizeof g_events - used, "%c%d", letter, number);
}

/// Checks what the follower was told since the last time, and forgets it.
///
/// @param expected  The notes.
/// @return True if it was that.
static bool was_told(const char* expected) {
    const bool same = strcmp(g_events, expected) == 0;
    if (!same) {
        printf("told \"%s\", not \"%s\"\n", g_events, expected);
    }
    g_events[0] = '\0';
    return same;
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
static const ID3D11Texture2D* g_told_picture; // what the frame was drawn into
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

/// This program is the game, unless g_called_by_game says otherwise.
bool wsmod_game_image_contains(const void* address) {
    if (!g_called_by_game) {
        return false;
    }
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
        *device = (ID3D11Device*)&g_devices[g_next_device];
        g_next_device++;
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
    *shader = g_bound;
    if (g_bound) {
        ID3D11PixelShader_AddRef(g_bound);
    }
}

/// Binds it.
static void STDMETHODCALLTYPE set_shader([[maybe_unused]] ID3D11DeviceContext* context, ID3D11PixelShader* shader,
                                         [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                         [[maybe_unused]] const UINT count) {
    g_bound = shader;
}

/// Counts a reference.
static ULONG STDMETHODCALLTYPE keep_shader(ID3D11PixelShader* shader) {
    Shader* kept = (Shader*)shader;
    kept->references++;
    return (ULONG)kept->references;
}

/// Counts one less.
static ULONG STDMETHODCALLTYPE release_shader(ID3D11PixelShader* shader) {
    Shader* released = (Shader*)shader;
    released->references--;
    return (ULONG)released->references;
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

/// Makes one of anything; noipa for the reason create_pixel_shader is.
[[gnu::noipa]]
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
    g_drawn_with = g_bound;
    if (g_predicate && g_predicate_value) {
        g_drawn_under_it++;
    }
}

static void STDMETHODCALLTYPE draw_indexed([[maybe_unused]] ID3D11DeviceContext* context,
                                           [[maybe_unused]] const UINT count, [[maybe_unused]] const UINT first,
                                           [[maybe_unused]] const INT base) {
    g_drawn += 10;
    g_drawn_with = g_bound;
}

static void STDMETHODCALLTYPE draw_instanced([[maybe_unused]] ID3D11DeviceContext* context,
                                             [[maybe_unused]] const UINT count, [[maybe_unused]] const UINT instances,
                                             [[maybe_unused]] const UINT first,
                                             [[maybe_unused]] const UINT first_instance) {
    g_drawn += 100;
    g_drawn_with = g_bound;
}

static void STDMETHODCALLTYPE draw_indexed_instanced([[maybe_unused]] ID3D11DeviceContext* context,
                                                     [[maybe_unused]] const UINT count,
                                                     [[maybe_unused]] const UINT instances,
                                                     [[maybe_unused]] const UINT first,
                                                     [[maybe_unused]] const INT base,
                                                     [[maybe_unused]] const UINT first_instance) {
    g_drawn += 1000;
    g_drawn_with = g_bound;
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

/// The deferred context's own Draw. Each of these adds another number, so that the compiler does not make them one, and
/// is noipa for the reason create_pixel_shader is.
[[gnu::noipa]]
static void STDMETHODCALLTYPE record_draw([[maybe_unused]] ID3D11DeviceContext* context,
                                          [[maybe_unused]] const UINT count, [[maybe_unused]] const UINT first) {
    g_recorded += 2;
    g_drawn_with = g_bound;
}

/// Its DrawIndexed.
[[gnu::noipa]]
static void STDMETHODCALLTYPE record_indexed([[maybe_unused]] ID3D11DeviceContext* context,
                                             [[maybe_unused]] const UINT count, [[maybe_unused]] const UINT first,
                                             [[maybe_unused]] const INT base) {
    g_recorded += 20;
    g_drawn_with = g_bound;
}

/// Its DrawInstanced.
[[gnu::noipa]]
static void STDMETHODCALLTYPE record_instanced([[maybe_unused]] ID3D11DeviceContext* context,
                                               [[maybe_unused]] const UINT count,
                                               [[maybe_unused]] const UINT instances,
                                               [[maybe_unused]] const UINT first,
                                               [[maybe_unused]] const UINT first_instance) {
    g_recorded += 200;
    g_drawn_with = g_bound;
}

/// Its DrawIndexedInstanced.
[[gnu::noipa]]
static void STDMETHODCALLTYPE record_indexed_instanced([[maybe_unused]] ID3D11DeviceContext* context,
                                                       [[maybe_unused]] const UINT count,
                                                       [[maybe_unused]] const UINT instances,
                                                       [[maybe_unused]] const UINT first,
                                                       [[maybe_unused]] const INT base,
                                                       [[maybe_unused]] const UINT first_instance) {
    g_recorded += 2000;
    g_drawn_with = g_bound;
}

/// Dispatch.
[[gnu::noipa]]
static void STDMETHODCALLTYPE dispatch([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] const UINT x,
                                       [[maybe_unused]] const UINT y, [[maybe_unused]] const UINT z) {
    g_called += 1;
}

/// ClearRenderTargetView.
[[gnu::noipa]]
static void STDMETHODCALLTYPE clear_target([[maybe_unused]] ID3D11DeviceContext* context,
                                           [[maybe_unused]] ID3D11RenderTargetView* target,
                                           [[maybe_unused]] const FLOAT color[4]) {
    g_called += 10;
}

/// ClearDepthStencilView.
[[gnu::noipa]]
static void STDMETHODCALLTYPE clear_depth([[maybe_unused]] ID3D11DeviceContext* context,
                                          [[maybe_unused]] ID3D11DepthStencilView* target,
                                          [[maybe_unused]] const UINT flags, [[maybe_unused]] const FLOAT depth,
                                          [[maybe_unused]] const UINT8 stencil) {
    g_called += 100;
}

/// CopyResource.
[[gnu::noipa]]
static void STDMETHODCALLTYPE copy_resource([[maybe_unused]] ID3D11DeviceContext* context,
                                            [[maybe_unused]] ID3D11Resource* to,
                                            [[maybe_unused]] ID3D11Resource* from) {
    g_called += 1000;
}

/// CopySubresourceRegion.
[[gnu::noipa]]
static void STDMETHODCALLTYPE copy_region([[maybe_unused]] ID3D11DeviceContext* context,
                                          [[maybe_unused]] ID3D11Resource* to, [[maybe_unused]] const UINT to_sub,
                                          [[maybe_unused]] const UINT x, [[maybe_unused]] const UINT y,
                                          [[maybe_unused]] const UINT z, [[maybe_unused]] ID3D11Resource* from,
                                          [[maybe_unused]] const UINT from_sub,
                                          [[maybe_unused]] const D3D11_BOX* box) {
    g_called += 10000;
}

/// ResolveSubresource.
[[gnu::noipa]]
static void STDMETHODCALLTYPE resolve([[maybe_unused]] ID3D11DeviceContext* context,
                                      [[maybe_unused]] ID3D11Resource* to, [[maybe_unused]] const UINT to_sub,
                                      [[maybe_unused]] ID3D11Resource* from, [[maybe_unused]] const UINT from_sub,
                                      [[maybe_unused]] const DXGI_FORMAT format) {
    g_called += 100000;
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
    if (g_predicate != nullptr) {
        g_told_under_it++;
    }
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
    const char* other;
    if (size == 3 && memcmp(bytecode, "one", 3) == 0) {
        other = "other";
    }
    else if (size == 3 && memcmp(bytecode, "two", 3) == 0) {
        other = "refused";
    }
    else {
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
    g_told_picture = wsmod_d3d11_frame_picture();
    g_shown_when_told = g_shown;
}

static const WSModD3D11Listener LISTENER = {
        .device_made = told_made, .device_lost = told_lost, .before_draw = told_draw,
        .before_set_targets = told_targets, .pixel_shader_made = told_shader, .texture_made = told_texture,
        .before_present = told_present,
    };
// one without device_lost, as most features are: it must not be called through a null pointer
static const WSModD3D11Listener PLAIN_LISTENER = {.before_draw = told_draw, .change_pixel_shader = change_shader};

// the follower: notes what it is told

/// A draw: its kind.
static ID3D11PixelShader* follow_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    note('d', wsmod_d3d11_current_draw()->kind);
    return g_instead;
}

/// The same draw is done.
static void follow_after([[maybe_unused]] ID3D11DeviceContext* context) {
    note('a', wsmod_d3d11_current_draw()->kind);
}

/// Targets: how many.
static void follow_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                           [[maybe_unused]] ID3D11RenderTargetView* const* targets,
                           [[maybe_unused]] ID3D11DepthStencilView* depth) {
    note('t', (int)count);
}

/// A dispatch: its groups in x.
static void follow_dispatch([[maybe_unused]] ID3D11DeviceContext* context, const UINT x, [[maybe_unused]] const UINT y,
                            [[maybe_unused]] const UINT z) {
    note('D', (int)x);
}

/// A clear of a target.
static void follow_clear([[maybe_unused]] ID3D11DeviceContext* context,
                         [[maybe_unused]] ID3D11RenderTargetView* target, const FLOAT color[4]) {
    note('C', (int)color[0]);
}

/// A clear of a depth buffer: its stencil value.
static void follow_clear_depth([[maybe_unused]] ID3D11DeviceContext* context,
                               [[maybe_unused]] ID3D11DepthStencilView* target, [[maybe_unused]] const UINT flags,
                               [[maybe_unused]] const FLOAT depth, const UINT8 stencil) {
    note('Z', stencil);
}

/// Whether to leave such a clear out.
static bool follow_leave_out([[maybe_unused]] ID3D11DeviceContext* context,
                             [[maybe_unused]] ID3D11DepthStencilView* target) {
    return g_leaves_out_clears;
}

/// A copy: which call.
static void follow_copy([[maybe_unused]] ID3D11DeviceContext* context, const WSModD3D11CopyKind kind,
                        [[maybe_unused]] ID3D11Resource* to, [[maybe_unused]] ID3D11Resource* from) {
    note('c', kind);
}

/// Whether draws may be recorded.
static bool follow_allowed([[maybe_unused]] ID3D11DeviceContext* immediate) {
    return g_allows_recording;
}

/// A recording begins: its state is a number, 1 for the context with calls of its own and 2 for the other.
static void* follow_begin([[maybe_unused]] ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred) {
    static int numbers[3] = {0, 1, 2};
    return &numbers[deferred == (ID3D11DeviceContext*)&g_deferred ? 1 : 2];
}

/// It is over: its number.
static void follow_end([[maybe_unused]] ID3D11DeviceContext* immediate, void* session) {
    note('e', session ? *(const int*)session : 0);
}

/// A recorded draw: the number of its recording, then its kind.
static ID3D11PixelShader* follow_recorded([[maybe_unused]] ID3D11DeviceContext* context, void* session,
                                          const WSModD3D11Draw* draw) {
    note('r', session ? *(const int*)session : 0);
    note('k', draw->kind);
    return g_instead;
}

/// A playback begins.
static void follow_before_played([[maybe_unused]] ID3D11DeviceContext* immediate) {
    note('<', 0);
}

/// And ends.
static void follow_after_played([[maybe_unused]] ID3D11DeviceContext* immediate) {
    note('>', 0);
}

/// A vertex shader: its bytecode's size.
static void follow_vertex_shader([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const void* bytecode,
                                 const SIZE_T size, ID3D11VertexShader* shader) {
    CHECK(shader == (ID3D11VertexShader*)&g_shader_object);
    note('v', (int)size);
}

static const WSModD3D11Listener FOLLOWER = {
        .before_draw = follow_draw, .after_draw = follow_after, .before_set_targets = follow_targets,
        .before_dispatch = follow_dispatch, .before_clear_target = follow_clear,
        .before_clear_depth = follow_clear_depth, .leave_out_clear_depth = follow_leave_out,
        .before_copy = follow_copy, .recording_allowed = follow_allowed, .recording_begin = follow_begin,
        .recording_end = follow_end, .before_recorded_draw = follow_recorded,
        .before_played_back = follow_before_played, .after_played_back = follow_after_played,
        .vertex_shader_made = follow_vertex_shader,
    };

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

/// The follower is told of a vertex shader the game makes, not of one that a feature makes.
///
/// @param device  The device.
static void test_vertex_shaders(ID3D11Device* device) {
    g_events[0] = '\0';
    ID3D11VertexShader* shader = nullptr;
    CHECK(SUCCEEDED(ID3D11Device_CreateVertexShader(device, "four", 4, nullptr, &shader)) && shader);
    CHECK(was_told("v4"));
    CHECK(SUCCEEDED(wsmod_d3d11_create_vertex_shader(device, "four", 4, &shader)));
    CHECK(was_told(""));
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

/// Makes each of the four draw calls once.
///
/// @param context  On this context.
static void draw_all(ID3D11DeviceContext* context) {
    ID3D11DeviceContext_Draw(context, 3, 1);
    ID3D11DeviceContext_DrawIndexed(context, 3, 1, 2);
    ID3D11DeviceContext_DrawInstanced(context, 3, 4, 1, 5);
    ID3D11DeviceContext_DrawIndexedInstanced(context, 3, 4, 1, 2, 5);
}

/// The follower is told before and after each kind of draw, with its arguments, and of both calls that bind targets. A
/// shader it gives is bound for that draw alone. What a feature draws and binds itself is told to nobody.
static void test_draws() {
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_the_context;
    ID3D11PixelShader* games = (ID3D11PixelShader*)&g_games_shader;
    int drawn = g_drawn;
    g_bound = games;
    g_events[0] = '\0';
    draw_all(context);
    CHECK(g_drawn == drawn + 1111 && was_told("d0a0d1a1d2a2d3a3") && g_drawn_with == games);
    const WSModD3D11Draw* last = wsmod_d3d11_current_draw();
    CHECK(last->count == 3 && last->instances == 4 && last->first == 1 && last->base == 2 && last->first_instance == 5);

    g_instead = (ID3D11PixelShader*)&g_other_shader;
    drawn = g_drawn;
    draw_all(context);
    CHECK(g_drawn == drawn + 1111 && was_told("d0a0d1a1d2a2d3a3"));
    CHECK(g_drawn_with == g_instead && g_bound == games && g_games_shader.references == 1);
    g_instead = nullptr;

    const int set = g_targets_set;
    ID3D11DeviceContext_OMSetRenderTargets(context, 2, nullptr, nullptr);
    ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(context, 3, nullptr, nullptr, 0, 0, nullptr, nullptr);
    CHECK(g_targets_set == set + 11 && was_told("t2t3"));

    drawn = g_drawn;
    wsmod_d3d11_draw(context, 3, 0);
    wsmod_d3d11_draw_indexed_instanced(context, 3, 1);
    wsmod_d3d11_set_targets(context, 1, nullptr, nullptr);
    CHECK(g_drawn == drawn + 1001 && g_targets_set == set + 12 && was_told(""));
}

/// The follower is told of the game's dispatches, clears, and copies, not of WSMod's own. A depth clear can be left
/// out, whoever makes it.
static void test_calls() {
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_the_context;
    static const FLOAT color[4] = {7.0f};
    CHECK(wsmod_d3d11_clear_depth_hooked());
    for (int round = 0; round < 2; round++) {
        g_called_by_game = round == 0;
        g_called = 0;
        ID3D11DeviceContext_Dispatch(context, 4, 1, 1);
        ID3D11DeviceContext_ClearRenderTargetView(context, nullptr, color);
        ID3D11DeviceContext_ClearDepthStencilView(context, nullptr, D3D11_CLEAR_DEPTH, 1.0f, 9);
        ID3D11DeviceContext_CopyResource(context, nullptr, nullptr);
        ID3D11DeviceContext_CopySubresourceRegion(context, nullptr, 0, 0, 0, 0, nullptr, 0, nullptr);
        ID3D11DeviceContext_ResolveSubresource(context, nullptr, 0, nullptr, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
        CHECK(g_called == 111111 && was_told(g_called_by_game ? "D4C7Z9c0c1c2" : ""));
        g_leaves_out_clears = true;
        ID3D11DeviceContext_ClearDepthStencilView(context, nullptr, D3D11_CLEAR_DEPTH, 1.0f, 9);
        CHECK(g_called == 111111 && was_told(""));
        g_leaves_out_clears = false;
    }
    g_called_by_game = true;
}

/// While command lists are played back nothing on the immediate context is told; before and after it is.
static void test_playback() {
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_the_context;
    const int drawn = g_drawn;
    wsmod_d3d11_playing_back(context);
    CHECK(was_told("<0"));
    draw_all(context);
    ID3D11DeviceContext_OMSetRenderTargets(context, 2, nullptr, nullptr);
    ID3D11DeviceContext_Dispatch(context, 4, 1, 1);
    ID3D11DeviceContext_CopyResource(context, nullptr, nullptr);
    CHECK(g_drawn == drawn + 1111 && was_told(""));
    wsmod_d3d11_played_back(context);
    CHECK(was_told(">0"));
    ID3D11DeviceContext_Draw(context, 3, 0);
    CHECK(was_told("d0a0"));
}

/// Draws on a deferred context are told once it is watched, each with the state of its own recording, whether the
/// context has draw calls of its own or the immediate context's.
static void test_recorded_draws() {
    ID3D11DeviceContext* immediate = (ID3D11DeviceContext*)&g_the_context;
    ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)&g_deferred;
    ID3D11DeviceContext* sharing = (ID3D11DeviceContext*)&g_sharing;
    ID3D11PixelShader* games = (ID3D11PixelShader*)&g_games_shader;
    draw_all(sharing);
    CHECK(was_told("")); // nobody watches it yet
    CHECK(wsmod_d3d11_watch_deferred(deferred) && wsmod_d3d11_watch_deferred(sharing));

    CHECK(wsmod_d3d11_recording_allowed(immediate));
    g_allows_recording = false;
    CHECK(!wsmod_d3d11_recording_allowed(immediate));
    g_allows_recording = true;

    wsmod_d3d11_recording_begin(immediate, deferred);
    wsmod_d3d11_recording_begin(immediate, sharing);
    const int drawn = g_drawn;
    g_recorded = 0;
    draw_all(deferred);
    CHECK(g_recorded == 2222 && g_drawn == drawn && was_told("r1k0r1k1r1k2r1k3"));
    draw_all(sharing);
    CHECK(g_recorded == 2222 && g_drawn == drawn + 1111 && was_told("r2k0r2k1r2k2r2k3"));

    g_instead = (ID3D11PixelShader*)&g_other_shader;
    draw_all(deferred);
    CHECK(g_recorded == 4444 && g_drawn_with == g_instead && g_bound == games);
    draw_all(sharing);
    CHECK(g_drawn_with == g_instead && g_bound == games && g_games_shader.references == 1);
    g_instead = nullptr;
    CHECK(was_told("r1k0r1k1r1k2r1k3r2k0r2k1r2k2r2k3"));

    wsmod_d3d11_recording_end(immediate, deferred);
    wsmod_d3d11_recording_end(immediate, sharing);
    CHECK(was_told("e1e2"));
    wsmod_d3d11_recording_end(immediate, deferred);
    CHECK(was_told("e0")); // its state is gone
}

/// Shows a frame as the game does.
///
/// @param swap_chain  The window's swap chain, or nullptr for a window without one.
static void show(const void* swap_chain) {
    static uint8_t window[0x100];
    memcpy(window + 0x58, &swap_chain, sizeof swap_chain);
    const void* picture = &g_shown;
    memcpy(window + 0x68, &picture, sizeof picture);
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
    CHECK((const void*)g_told_picture == (const void*)&g_shown);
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
    // terrain_detail, lighting, occlusion_cull, light_probe, frame_probe, time_of_day (9 with three of these)
    static const WSModD3D11Listener quiet = {};
    for (int i = 0; i < 6; i++) {
        CHECK(wsmod_d3d11_listen("quiet", &quiet));
    }
    CHECK(wsmod_d3d11_listen("follower", &FOLLOWER));

    ID3D11Device* device = nullptr;
    CHECK(make_device(&device) == S_OK && g_told_made == 1);
    use(device);
    CHECK(g_drawn == 1 && g_targets_set == 1 && g_texture_width == 100);
    CHECK(g_told_draws == 2 && g_told_targets == 1 && g_told_shaders == 1 && g_told_textures == 1);
    test_changed_shaders(device);
    test_vertex_shaders(device);
    g_told_shaders = 1;
    test_predicate();
    test_frames();
    test_draws();
    test_calls();
    test_playback();
    test_recorded_draws();
    g_drawn = 1;
    g_told_draws = 2;
    g_targets_set = 1;
    g_told_targets = 1;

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
    CHECK(g_told_lost == 1 && g_told_made == 1 && strstr(stand_in_log_last(), "made a new Direct3D device"));
    use(second);
    CHECK(g_drawn == 3 && g_targets_set == 3 && g_texture_width == 100);
    CHECK(g_told_draws == 4 && g_told_targets == 2 && g_told_shaders == 2 && g_told_textures == 2);

    ID3D11Device* third = nullptr;
    stand_in_log_clear(); // said once
    CHECK(make_device(&third) == S_OK && g_told_lost == 1 && g_told_made == 1 && stand_in_log_count() == 0);
    use(third);
    CHECK(g_drawn == 4 && g_told_draws == 4 && g_texture_width == 100);
    show(&g_shader_object);
    CHECK(g_told_present == 1); // nor of a frame
    g_events[0] = '\0';
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_the_context;
    ID3D11DeviceContext_Dispatch(context, 4, 1, 1);
    draw_all((ID3D11DeviceContext*)&g_deferred);
    CHECK(was_told("")); // nor of any other call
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
    g_context_vtable.PSSetShader = set_shader;
    g_context_vtable.GetPredication = get_predication;
    g_context_vtable.SetPredication = set_predication;
    g_context_vtable.Draw = draw;
    g_context_vtable.DrawIndexed = draw_indexed;
    g_context_vtable.DrawInstanced = draw_instanced;
    g_context_vtable.DrawIndexedInstanced = draw_indexed_instanced;
    g_context_vtable.OMSetRenderTargets = set_targets;
    g_context_vtable.OMSetRenderTargetsAndUnorderedAccessViews = set_targets_and_views;
    g_context_vtable.Dispatch = dispatch;
    g_context_vtable.ClearRenderTargetView = clear_target;
    g_context_vtable.ClearDepthStencilView = clear_depth;
    g_context_vtable.CopyResource = copy_resource;
    g_context_vtable.CopySubresourceRegion = copy_region;
    g_context_vtable.ResolveSubresource = resolve;
    g_sharing_vtable = g_context_vtable;
    g_deferred_vtable = g_context_vtable;
    g_deferred_vtable.Draw = record_draw;
    g_deferred_vtable.DrawIndexed = record_indexed;
    g_deferred_vtable.DrawInstanced = record_instanced;
    g_deferred_vtable.DrawIndexedInstanced = record_indexed_instanced;
    g_shader_vtable.AddRef = keep_shader;
    g_shader_vtable.Release = release_shader;
    test_devices();
    return check_report();
}
