// test_hdr_output.c - test of `lighting`'s `hdr_output`: what the game draws into, and how frames are shown
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D, for the swap chain, for the monitor
// (hdr_display), and for the game's two functions with the little that is asked of them. What the shader makes of a
// picture is not tested here.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "graphics/lighting/hdr_display.h"
#include "graphics/lighting/hdr_output.h"
#include "platform/com.h"
#include "platform/d3d11/constants.h"
#include "platform/d3d11/fullscreen.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/pass_state.h"
#include "platform/d3d11/textures.h"
#include "platform/game/image.h"
#include "platform/game/window_layout.h"
#include "platform/hook.h"

#include <dxgi1_6.h>

#include <math.h>
#include <string.h>

/// A stand-in object: its methods first, as Direct3D's.
typedef struct {
    const void* methods;
    int references;
    DXGI_FORMAT format;
} Thing;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11Texture2DVtbl g_thing_methods; ///< AddRef and Release are where every object has them.
static IDXGISwapChain4Vtbl g_chain_methods;
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_chain = {.methods = &g_chain_methods, .references = 1};
static Thing g_things[256];
static size_t g_thing_count;

// the swap chain
static DXGI_SWAP_EFFECT g_effect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
static DXGI_FORMAT g_format = DXGI_FORMAT_R8G8B8A8_UNORM;
static UINT g_width = 640;
static bool g_takes_hdr = true; ///< It can be shown in HDR10.
static DXGI_COLOR_SPACE_TYPE g_space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
static UINT g_said_peak; ///< How bright it was told frames are; 0: not told.

// the monitor
static WSModHdrDisplay g_monitor = {.hdr = true, .wine = false, .peak_nits = 1000.0f};
static float g_white = 240.0f;
static int g_white_asked;
static bool g_in_front = true;

static bool g_no_room; ///< The picture cannot be made.
static float g_look[4]; ///< What was written for the monitor last.
static ID3D11Buffer* g_buffers[2]; ///< For the monitor, and for a picture without HDR.
static size_t g_buffer_count;
static const ID3D11Buffer* g_drawn_with; ///< Which of them the last draw had.
static const Thing* g_target;
static int g_draws;

/// The game's function that makes a window's buffers.
typedef uint64_t MakeBuffers(uint8_t* window);
/// And the one that copies pictures.
typedef void CopyPicture(uint64_t* copier, uint32_t from, int32_t* to);
static MakeBuffers* g_make_buffers; ///< WSMod's,
static CopyPicture* g_copy_picture;
static const Thing* g_copied; ///< What the game's copied from.
alignas(8) static uint8_t g_window[0x100];

/// A new stand-in.
///
/// @param format  A texture's.
/// @return It, with a reference.
static Thing* make(const DXGI_FORMAT format) {
    Thing* thing = &g_things[g_thing_count];
    g_thing_count++;
    thing->methods = &g_thing_methods;
    thing->references = 1;
    thing->format = format;
    return thing;
}

/// Gives a reference back.
static ULONG STDMETHODCALLTYPE release(ID3D11Texture2D* object) {
    Thing* thing = (Thing*)object;
    CHECK(thing->references > 0);
    thing->references--;
    return (ULONG)thing->references;
}

/// As the swap chain is now.
static HRESULT STDMETHODCALLTYPE get_desc([[maybe_unused]] IDXGISwapChain4* chain, DXGI_SWAP_CHAIN_DESC* desc) {
    memset(desc, 0, sizeof *desc);
    desc->BufferDesc.Width = g_width;
    desc->BufferDesc.Height = 360;
    desc->BufferDesc.Format = g_format;
    desc->SwapEffect = g_effect;
    return S_OK;
}

/// Takes the format and the size.
static HRESULT STDMETHODCALLTYPE resize([[maybe_unused]] IDXGISwapChain4* chain, [[maybe_unused]] UINT count,
                                        const UINT width, [[maybe_unused]] UINT height, const DXGI_FORMAT format,
                                        [[maybe_unused]] UINT flags) {
    g_width = width;
    g_format = format;
    return S_OK;
}

/// Its newest interface is the same object.
static HRESULT STDMETHODCALLTYPE query_chain(IDXGISwapChain4* chain, [[maybe_unused]] REFIID id, void** out) {
    ((Thing*)chain)->references++;
    *out = chain;
    return S_OK;
}

/// HDR10 only where it can be shown.
static HRESULT STDMETHODCALLTYPE check_space([[maybe_unused]] IDXGISwapChain4* chain, const DXGI_COLOR_SPACE_TYPE space,
                                             UINT* support) {
    *support = space == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709 || g_takes_hdr ? 1 : 0;
    return S_OK;
}

/// Takes it.
static HRESULT STDMETHODCALLTYPE set_space([[maybe_unused]] IDXGISwapChain4* chain, const DXGI_COLOR_SPACE_TYPE space) {
    g_space = space;
    return S_OK;
}

/// Notes the brightest.
static HRESULT STDMETHODCALLTYPE set_about([[maybe_unused]] IDXGISwapChain4* chain,
                                           [[maybe_unused]] DXGI_HDR_METADATA_TYPE type,
                                           [[maybe_unused]] UINT size, void* about) {
    g_said_peak = about ? ((const DXGI_HDR_METADATA_HDR10*)about)->MaxMasteringLuminance : 0;
    return S_OK;
}

/// A reference to one of its buffers.
static HRESULT STDMETHODCALLTYPE get_buffer([[maybe_unused]] IDXGISwapChain4* chain, [[maybe_unused]] UINT which,
                                            [[maybe_unused]] REFIID id, void** out) {
    *out = make(g_format);
    return S_OK;
}

/// A view of a texture: of its format.
static HRESULT STDMETHODCALLTYPE create_target([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                               [[maybe_unused]] const D3D11_RENDER_TARGET_VIEW_DESC* desc,
                                               ID3D11RenderTargetView** view) {
    *view = (ID3D11RenderTargetView*)make(((Thing*)resource)->format);
    return S_OK;
}

/// Not looked at.
static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                           [[maybe_unused]] UINT count,
                                           [[maybe_unused]] ID3D11ShaderResourceView* const* views) {}

/// Notes the buffer.
static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                            [[maybe_unused]] UINT count, ID3D11Buffer* const* buffers) {
    g_drawn_with = buffers[0];
}

/// Not looked at.
static void STDMETHODCALLTYPE set_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                         [[maybe_unused]] ID3D11PixelShader* shader,
                                         [[maybe_unused]] ID3D11ClassInstance* const* classes,
                                         [[maybe_unused]] UINT count) {}

/// Not looked at.
static void STDMETHODCALLTYPE set_blend([[maybe_unused]] ID3D11DeviceContext* context,
                                        [[maybe_unused]] ID3D11BlendState* state,
                                        [[maybe_unused]] const FLOAT factor[4], [[maybe_unused]] UINT mask) {}

// what hdr_output has of WSMod's own

bool wsmod_game_image_matches([[maybe_unused]] uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] size_t size) {
    return true;
}

/// There is none: no file of debug_tune's is looked for.
bool wsmod_game_image_directory([[maybe_unused]] char* buffer, [[maybe_unused]] size_t size) {
    return false;
}

/// The game's: a buffer of the swap chain's, where there is nothing yet.
static uint64_t real_make_buffers(uint8_t* window) {
    Thing* picture;
    memcpy(&picture, window + WSMOD_WINDOW_PICTURE, sizeof picture);
    if (!picture) {
        picture = make(g_format);
        Thing* view = make(g_format);
        memcpy(window + WSMOD_WINDOW_PICTURE, &picture, sizeof picture);
        memcpy(window + WSMOD_WINDOW_PICTURE_TARGET, &view, sizeof view);
    }
    return 7;
}

/// The game's: notes what it copies from.
static void real_copy_picture([[maybe_unused]] uint64_t* copier, [[maybe_unused]] uint32_t from,
                              [[maybe_unused]] int32_t* to) {
    memcpy(&g_copied, g_window + WSMOD_WINDOW_PICTURE, sizeof g_copied);
}

bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    if (rva == 0x29dec0) {
        g_make_buffers = (MakeBuffers*)detour;
        *original = (void*)real_make_buffers;
    }
    else {
        CHECK(rva == 0x2ad410);
        g_copy_picture = (CopyPicture*)detour;
        *original = (void*)real_copy_picture;
    }
    return true;
}

WSModHdrDisplay wsmod_hdr_display_of([[maybe_unused]] HWND window) {
    return g_monitor;
}

float wsmod_hdr_display_white([[maybe_unused]] const void* monitor) {
    g_white_asked++;
    return g_white;
}

bool wsmod_hdr_display_in_front([[maybe_unused]] HWND window) {
    return g_in_front;
}

bool wsmod_d3d11_fullscreen_make([[maybe_unused]] ID3D11Device* device,
                                 [[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {
    return true;
}

void wsmod_d3d11_fullscreen_bind([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] const WSModD3D11Fullscreen* fullscreen, const UINT width,
                                 [[maybe_unused]] UINT height) {
    CHECK(width == g_width);
}

void wsmod_d3d11_fullscreen_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    g_draws++;
}

void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT count,
                             ID3D11RenderTargetView* const* targets, [[maybe_unused]] ID3D11DepthStencilView* depth) {
    g_target = (const Thing*)targets[0];
}

HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const void* bytecode,
                                        [[maybe_unused]] SIZE_T size, ID3D11PixelShader** shader) {
    *shader = (ID3D11PixelShader*)make(DXGI_FORMAT_UNKNOWN);
    return S_OK;
}

HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* initial,
                                      ID3D11Texture2D** texture) {
    *texture = (ID3D11Texture2D*)make(desc->Format);
    return S_OK;
}

ID3D11DeviceContext1* wsmod_d3d11_context1([[maybe_unused]] ID3D11DeviceContext* context) {
    return nullptr;
}

void wsmod_d3d11_pass_state_save([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] ID3D11DeviceContext1* c1,
                                 [[maybe_unused]] const WSModD3D11PassSlots* slots,
                                 [[maybe_unused]] WSModD3D11PassState* state) {}

void wsmod_d3d11_pass_state_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                    [[maybe_unused]] ID3D11DeviceContext1* c1,
                                    [[maybe_unused]] WSModD3D11PassState* state) {}

bool wsmod_d3d11_make_drawn([[maybe_unused]] ID3D11Device* device, const DXGI_FORMAT format,
                            [[maybe_unused]] UINT width, [[maybe_unused]] UINT height, ID3D11RenderTargetView** target,
                            ID3D11ShaderResourceView** view) {
    if (g_no_room) {
        return false;
    }
    *target = (ID3D11RenderTargetView*)make(format);
    *view = (ID3D11ShaderResourceView*)make(format);
    return true;
}

ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, [[maybe_unused]] D3D11_TEXTURE2D_DESC* desc) {
    return (ID3D11Texture2D*)make(((Thing*)view)->format);
}

HRESULT wsmod_d3d11_constants_make([[maybe_unused]] ID3D11Device* device, const size_t size, ID3D11Buffer** buffer) {
    CHECK(size == sizeof g_look);
    *buffer = (ID3D11Buffer*)make(DXGI_FORMAT_UNKNOWN);
    g_buffers[g_buffer_count] = *buffer;
    g_buffer_count++;
    return S_OK;
}

bool wsmod_d3d11_constants_write([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Buffer* buffer, const void* data,
                                 const size_t size) {
    if (buffer == g_buffers[0]) {
        memcpy(g_look, data, size);
    }
    return true;
}

/// What the game draws into now.
///
/// @return It.
static const Thing* picture() {
    const Thing* thing;
    memcpy(&thing, g_window + WSMOD_WINDOW_PICTURE, sizeof thing);
    return thing;
}

/// Has the game make its buffers anew, as when its window's size changes: with its own format.
///
/// @param width  The new size.
static void remake(const UINT width) {
    memset(g_window + WSMOD_WINDOW_PICTURE, 0, 2 * sizeof(void*));
    g_width = width;
    g_format = DXGI_FORMAT_R8G8B8A8_UNORM;
    CHECK(g_make_buffers(g_window) == 7);
}

/// Shows a frame.
///
/// @param options  The settings.
/// @param off      The off switch.
/// @return How bright frames are shown.
static float show(const WSModLightingOptions* options, const bool off) {
    const int before = g_draws;
    wsmod_hdr_output_show((IDXGISwapChain*)&g_chain, options, off);
    CHECK(g_draws == before + 1 && g_target->format == DXGI_FORMAT_R10G10B10A2_UNORM);
    const bool hdr = g_space == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    CHECK(g_drawn_with == g_buffers[hdr ? 0 : 1]); // never the one way of showing it in the other's color space
    CHECK(hdr == (wsmod_hdr_output_brightest() > 1.0f));
    return wsmod_hdr_output_brightest();
}

/// The game draws into a float picture of ours, and the swap chain has 10 bits; but not in exclusive full screen, nor
/// when there is no room: then all is the game's.
static void test_taken_over() {
    remake(640);
    CHECK(picture()->format == DXGI_FORMAT_R16G16B16A16_FLOAT && g_format == DXGI_FORMAT_R10G10B10A2_UNORM);
    g_effect = DXGI_SWAP_EFFECT_DISCARD;
    stand_in_log_clear();
    remake(640);
    CHECK(picture()->format == DXGI_FORMAT_R8G8B8A8_UNORM && g_format == DXGI_FORMAT_R8G8B8A8_UNORM);
    CHECK(strstr(stand_in_log_last(), "exclusive") && wsmod_hdr_output_brightest() == 1.0f);
    const int before = g_draws;
    const WSModLightingOptions options = {.hdr_highlights_percent = 100};
    wsmod_hdr_output_show((IDXGISwapChain*)&g_chain, &options, false);
    CHECK(g_draws == before);
    g_effect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    g_no_room = true;
    remake(640);
    CHECK(picture()->format == DXGI_FORMAT_R8G8B8A8_UNORM && g_format == DXGI_FORMAT_R8G8B8A8_UNORM);
    g_no_room = false;
}

/// Shown in HDR10 as bright as it is set, without with the off switch, and so again when the window's size changes.
static void test_shown() {
    const WSModLightingOptions options = {
            .hdr_highlights_percent = 100, .hdr_paper_white_nits = 200, .hdr_peak_nits = 450,
        };
    remake(800);
    CHECK(fabsf(show(&options, false) - 2.25f) < 0.001f && g_look[0] == 200.0f && g_said_peak == 450);
    CHECK(show(&options, true) == 1.0f && g_said_peak == 0);
    CHECK(show(&options, false) > 2.0f);
    remake(1024);
    CHECK(show(&options, false) > 2.0f && g_said_peak == 450);
    CHECK(g_white_asked == 0); // it is set: nobody needs the system's
}

/// A monitor that is said to be in HDR, but cannot be shown it (DXVK on X11), is shown frames without; it is not tried
/// again in every frame.
static void test_refused() {
    const WSModLightingOptions options = {.hdr_highlights_percent = 100, .hdr_peak_nits = 450};
    g_takes_hdr = false;
    remake(640);
    stand_in_log_clear();
    for (int i = 0; i < 5; i++) {
        CHECK(show(&options, false) == 1.0f);
    }
    CHECK(stand_in_log_count() == 2);
    g_takes_hdr = true;
}

/// The system's white is asked for with auto alone: once, and when the player comes back to the game, who may have
/// changed it.
static void test_white() {
    const WSModLightingOptions options = {.hdr_highlights_percent = 100, .hdr_peak_nits = 480};
    remake(640);
    g_white_asked = 0;
    CHECK(fabsf(show(&options, false) - 2.0f) < 0.001f && g_look[0] == 240.0f && g_white_asked == 1);
    g_white = 160.0f;
    Sleep(1100); // the monitor is looked at again
    CHECK(fabsf(show(&options, false) - 2.0f) < 0.001f && g_white_asked == 1);
    g_in_front = false;
    (void)show(&options, false);
    g_in_front = true;
    CHECK(fabsf(show(&options, false) - 3.0f) < 0.001f && g_white_asked == 2);
    g_monitor.hdr = false;
    Sleep(1100);
    CHECK(show(&options, false) == 1.0f);
    g_monitor.hdr = true;
}

/// A copy the game makes of its frame is made from one in the format it asked its swap chain for; another picture's is
/// not touched.
static void test_copied() {
    const WSModLightingOptions options = {
            .hdr_highlights_percent = 100, .hdr_paper_white_nits = 200, .hdr_peak_nits = 450,
        };
    remake(640);
    (void)show(&options, false);
    const Thing* ours = picture();
    uint64_t copier[16] = {[2] = (uint64_t)(uintptr_t)g_window};
    int32_t to[6] = {};
    g_copy_picture(copier, 0, to);
    CHECK(g_copied->format == DXGI_FORMAT_R8G8B8A8_UNORM && picture() == ours);
    CHECK(g_drawn_with == g_buffers[1] && g_target->format == DXGI_FORMAT_R8G8B8A8_UNORM);
    copier[1] = 1;
    g_copy_picture(copier, 0, to);
    CHECK(g_copied == ours);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_thing_methods.Release = release;
    g_device_methods.CreateRenderTargetView = create_target;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.PSSetConstantBuffers = set_constants;
    g_context_methods.PSSetShader = set_shader;
    g_context_methods.OMSetBlendState = set_blend;
    g_chain_methods.QueryInterface = query_chain;
    g_chain_methods.Release = (void*)release;
    g_chain_methods.GetBuffer = get_buffer;
    g_chain_methods.GetDesc = get_desc;
    g_chain_methods.ResizeBuffers = resize;
    g_chain_methods.CheckColorSpaceSupport = check_space;
    g_chain_methods.SetColorSpace1 = set_space;
    g_chain_methods.SetHDRMetaData = set_about;
    const void* chain = &g_chain;
    memcpy(g_window + WSMOD_WINDOW_SWAP_CHAIN, &chain, sizeof chain);

    CHECK(wsmod_hdr_output_install());
    wsmod_hdr_output_device_made((ID3D11Device*)&g_device, (ID3D11DeviceContext*)&g_context);
    test_taken_over();
    test_shown();
    test_refused();
    test_white();
    test_copied();
    wsmod_hdr_output_device_lost();
    remake(640);
    CHECK(picture()->format == DXGI_FORMAT_R8G8B8A8_UNORM && g_chain.references == 1);
    return check_report();
}
