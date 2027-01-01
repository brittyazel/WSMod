// hdr_output.c - see hdr_output.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_output.h"

#include "hdr_capture.h"
#include "hdr_display.h"
#include "hdr_look.h"
#include "hdr_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/game/image.h"
#include "../../platform/game/window_layout.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <dxgi1_6.h>

#include <stdint.h>
#include <string.h>

/// FUN_14029dec0: makes what the game draws a window's frame into, where it is not there yet: the texture, its view,
/// and the depth.
///
/// @param window  The renderer's object for the window.
/// @return An HRESULT.
typedef uint64_t MakeBuffers(uint8_t* window);
static constexpr uint32_t MAKE_BUFFERS_RVA = 0x29dec0;
static constexpr uint8_t MAKE_BUFFERS_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, // mov [rsp + 0x10], rbx
        0x48, 0x89, 0x74, 0x24, 0x18, // mov [rsp + 0x18], rsi
        0x48, 0x89, 0x7c, 0x24, 0x20, // mov [rsp + 0x20], rdi
        0x55, 0x41, 0x56, 0x41, 0x57, // push rbp, r14, r15
        0x48, 0x8b, 0xec, // mov rbp, rsp
        0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, // sub rsp, 0x80
    };

/// FUN_1402ad410: copies a rectangle from one of the pictures a copier was given into another.
///
/// @param copier  Its first field is the renderer; from the second on, three fields for each picture: what kind it is
///                (0: a window's frame), and its object (for a window nullptr is the renderer's own).
/// @param from    Which of the copier's pictures, 0 to 3.
/// @param to      The picture copied into, as the copier has them.
typedef void CopyPicture(uint64_t* copier, uint32_t from, int32_t* to);
static constexpr uint32_t COPY_PICTURE_RVA = 0x2ad410;
static constexpr uint8_t COPY_PICTURE_BYTES[] = {
        0x41, 0x54, 0x41, 0x57, // push r12, r15    (from the sixth byte on)
        0x48, 0x8d, 0x6c, 0x24, 0xf8, // lea rbp, [rsp - 8]
        0x48, 0x81, 0xec, 0x08, 0x01, 0x00, 0x00, // sub rsp, 0x108
    };
static constexpr uint32_t COPY_PICTURE_BYTES_AT = 5;
static constexpr uint32_t COPIER_PICTURES = 4;
/// Where the renderer has the window it draws to.
static constexpr size_t RENDERER_WINDOW = 0x2188;

static MakeBuffers make_buffers_detour;
static MakeBuffers* g_real_make_buffers;
static CopyPicture copy_picture_detour;
static CopyPicture* g_real_copy_picture;

/// How often the monitor is looked at, in milliseconds.
static constexpr uint64_t LOOK_INTERVAL_MS = 1000;
/// The pixel shader's one slot of each kind.
static const WSModD3D11PassSlots SHOW_SLOTS = {.constants = {0, 1}, .textures = {0, 1}};

static ID3D11Device* g_device; ///< nullptr: nothing is done.
static ID3D11DeviceContext* g_context;
static ID3D11DeviceContext1* g_context1;

/// What frames are drawn with.
static struct {
    WSModD3D11Fullscreen fullscreen;
    ID3D11PixelShader* show;
    ID3D11Buffer* look; ///< A WSModHdrLook, for the monitor,
    ID3D11Buffer* plain; ///< and for a picture without HDR.
} g_objects;

/// The window whose frames go through a picture of ours. Kept to compare, not with references, but for the view.
static struct {
    IDXGISwapChain* swap_chain; ///< nullptr: there is none.
    ID3D11Texture2D* picture; ///< What the game draws into.
    ID3D11ShaderResourceView* view; ///< To read it.
    ID3D11Texture2D* copy; ///< The same in 8 bits, for the game to copy from; made when it first does.
    ID3D11RenderTargetView* copy_target;
    HWND window;
    UINT width;
    UINT height;
} g_shown;

static WSModHdrDisplay g_display; ///< The monitor, when it was last looked at.
static WSModHdrLook g_look; ///< What frames are shown with now.
static uint64_t g_looked_ms;
static bool g_in_front;
static bool g_hdr; ///< The swap chain's color space is HDR10's.
static bool g_settled; ///< That and g_look are what this swap chain has.
static bool g_refused; ///< HDR10 was refused for it.
static DWORD g_thread; ///< The one that renders.
/// What the game had its swap chain made with: what it copies its frame into has that format.
static DXGI_FORMAT g_games_format;

/// Reads a pointer from one of the game's objects.
///
/// @param object  The object.
/// @param at      Where in it.
/// @return The pointer.
static void* pointer_at(const uint8_t* object, const size_t at) {
    void* value;
    memcpy(&value, object + at, sizeof value);
    return value;
}

/// Writes a pointer into one of the game's objects.
///
/// @param object  The object.
/// @param at      Where in it.
/// @param value   The pointer.
static void set_pointer_at(uint8_t* object, const size_t at, const void* value) {
    memcpy(object + at, &value, sizeof value);
}

/// Forgets the window's picture.
static void drop_shown() {
    WSMOD_RELEASE(g_shown.view);
    WSMOD_RELEASE(g_shown.copy);
    WSMOD_RELEASE(g_shown.copy_target);
    memset(&g_shown, 0, sizeof g_shown);
}

/// Makes the picture the game draws into, and keeps our view of it.
///
/// @param width   Its width, in pixels.
/// @param height  Its height.
/// @param target  Receives the game's view.
/// @return The texture, both with a reference for the game; nullptr if it cannot be made.
static ID3D11Texture2D* make_picture(const UINT width, const UINT height, ID3D11RenderTargetView** target) {
    *target = nullptr;
    if (!wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R16G16B16A16_FLOAT, width, height, target, &g_shown.view)) {
        WSMOD_RELEASE_CLEAR(*target);
        drop_shown();
        return nullptr;
    }
    return wsmod_d3d11_view_texture((ID3D11View*)*target, nullptr);
}

/// Has a window's swap chain made with 10 bits a color, and gives the game a picture of ours in place of its buffer. If
/// anything fails the window is as it was.
///
/// @param window      The renderer's object for the window, without a texture to draw into.
/// @param swap_chain  Its swap chain, whose buffers nothing uses.
static void take_over(uint8_t* window, IDXGISwapChain* swap_chain) {
    drop_shown();
    g_hdr = false;
    g_settled = false;
    g_refused = false;
    DXGI_SWAP_CHAIN_DESC desc;
    if (FAILED(IDXGISwapChain_GetDesc(swap_chain, &desc))) {
        return;
    }
    if (desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL && desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_DISCARD) {
        wsmod_log("lighting: no HDR in exclusive full screen: play in a window or borderless for it");
        return;
    }
    if (desc.BufferDesc.Format != DXGI_FORMAT_R10G10B10A2_UNORM) { // else it was resized as it was: with our format
        g_games_format = desc.BufferDesc.Format;
    }
    const UINT width = desc.BufferDesc.Width;
    const UINT height = desc.BufferDesc.Height;
    HRESULT hr = IDXGISwapChain_ResizeBuffers(swap_chain, 0, width, height, DXGI_FORMAT_R10G10B10A2_UNORM, desc.Flags);
    if (FAILED(hr)) {
        wsmod_log("lighting: no HDR: the swap chain cannot have 10 bits a color (0x%08lx)", (unsigned long)hr);
        return;
    }
    ID3D11RenderTargetView* target;
    ID3D11Texture2D* picture = make_picture(width, height, &target);
    if (!picture) {
        hr = IDXGISwapChain_ResizeBuffers(swap_chain, 0, width, height, g_games_format, desc.Flags);
        wsmod_log("lighting: no HDR: the picture for it could not be made (the swap chain is as it was: 0x%08lx)",
                  (unsigned long)hr);
        return;
    }
    set_pointer_at(window, WSMOD_WINDOW_PICTURE, picture);
    set_pointer_at(window, WSMOD_WINDOW_PICTURE_TARGET, target);
    g_shown.swap_chain = swap_chain;
    g_shown.picture = picture;
    g_shown.window = desc.OutputWindow;
    g_shown.width = width;
    g_shown.height = height;
    g_looked_ms = 0; // look at the monitor before the next frame
    wsmod_log("lighting: the game draws its frame into a 16-bit float picture, %ux%u", width, height);
}

/// Replacement for FUN_14029dec0 (see MakeBuffers): puts our picture there first, which it then leaves alone.
///
/// @param window  The renderer's object for the window.
/// @return The same as the game's.
static uint64_t make_buffers_detour(uint8_t* window) {
    IDXGISwapChain* swap_chain = pointer_at(window, WSMOD_WINDOW_SWAP_CHAIN);
    if (g_device && g_objects.plain && swap_chain && !pointer_at(window, WSMOD_WINDOW_PICTURE)) {
        take_over(window, swap_chain);
    }
    return g_real_make_buffers(window);
}

/// Draws the picture into a target of its size.
///
/// @param target  The target.
/// @param look    How: g_objects.look or plain.
static void draw(ID3D11RenderTargetView* target, ID3D11Buffer* look) {
    WSModD3D11PassState state;
    wsmod_d3d11_pass_state_save(g_context, g_context1, &SHOW_SLOTS, &state);
    wsmod_d3d11_fullscreen_bind(g_context, &g_objects.fullscreen, g_shown.width, g_shown.height);
    ID3D11DeviceContext_OMSetBlendState(g_context, nullptr, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
    wsmod_d3d11_set_targets(g_context, 1, &target, nullptr); // the picture is no target any more: it can be read
    ID3D11DeviceContext_PSSetShaderResources(g_context, 0, 1, &g_shown.view);
    ID3D11DeviceContext_PSSetConstantBuffers(g_context, 0, 1, &look);
    ID3D11DeviceContext_PSSetShader(g_context, g_objects.show, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(g_context);
    wsmod_d3d11_pass_state_restore(g_context, g_context1, &state);
}

/// The picture in 8 bits, for the game to copy from.
///
/// @return It, as it is now; nullptr if it cannot be made.
static ID3D11Texture2D* picture_in_8_bits() {
    if (!g_shown.copy) {
        const D3D11_TEXTURE2D_DESC desc = {
                .Width = g_shown.width, .Height = g_shown.height, .MipLevels = 1, .ArraySize = 1,
                .Format = g_games_format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                .BindFlags = D3D11_BIND_RENDER_TARGET,
            };
        if (FAILED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &g_shown.copy))) {
            return nullptr;
        }
        if (FAILED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)g_shown.copy, nullptr,
            &g_shown.copy_target))) {
            WSMOD_RELEASE_CLEAR(g_shown.copy);
            return nullptr;
        }
        wsmod_log("lighting: the game copies its frame (a screenshot, say): it gets it in 8 bits, without HDR");
    }
    draw(g_shown.copy_target, g_objects.plain);
    return g_shown.copy;
}

/// Replacement for FUN_1402ad410 (see CopyPicture): a copy from our picture is made from one in 8 bits.
///
/// @param copier  The copier.
/// @param from    Which of its pictures is copied.
/// @param to      What it is copied into.
static void copy_picture_detour(uint64_t* copier, const uint32_t from, int32_t* to) {
    uint8_t* window = nullptr;
    if (from < COPIER_PICTURES && (int32_t)copier[from * 3 + 1] == 0) {
        window = (uint8_t*)(uintptr_t)copier[from * 3 + 2];
        if (!window) {
            window = pointer_at((const uint8_t*)(uintptr_t)copier[0], RENDERER_WINDOW);
        }
    }
    const bool ours = window && g_shown.picture && pointer_at(window, WSMOD_WINDOW_PICTURE) == g_shown.picture &&
        GetCurrentThreadId() == g_thread;
    ID3D11Texture2D* copy = ours ? picture_in_8_bits() : nullptr;
    if (!copy) {
        g_real_copy_picture(copier, from, to);
        return;
    }
    set_pointer_at(window, WSMOD_WINDOW_PICTURE, copy);
    g_real_copy_picture(copier, from, to);
    set_pointer_at(window, WSMOD_WINDOW_PICTURE, g_shown.picture);
}

/// Tells the system how bright frames can be, so that it need not hold them down further.
///
/// @param swap_chain  The swap chain.
/// @param peak_nits   The brightest.
static void say_brightest(IDXGISwapChain4* swap_chain, const float peak_nits) {
    DXGI_HDR_METADATA_HDR10 about = {
            // BT.709's colors and D65's white, in steps of 0.00002
            .RedPrimary = {32000, 16500}, .GreenPrimary = {15000, 30000}, .BluePrimary = {7500, 3000},
            .WhitePoint = {15635, 16450}, .MaxMasteringLuminance = (UINT)peak_nits, .MinMasteringLuminance = 1,
            .MaxContentLightLevel = (UINT16)peak_nits, .MaxFrameAverageLightLevel = 0,
        };
    (void)IDXGISwapChain4_SetHDRMetaData(swap_chain, DXGI_HDR_METADATA_TYPE_HDR10, sizeof about, &about);
}

/// Has the swap chain take HDR10, or what it took before.
///
/// @param hdr   Which.
/// @param look  How frames are shown, for HDR.
/// @return False if it cannot.
static bool set_space(const bool hdr, const WSModHdrLook* look) {
    const DXGI_COLOR_SPACE_TYPE space = hdr
                                            ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020
                                            : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    IDXGISwapChain4* swap_chain = nullptr;
    if (FAILED(IDXGISwapChain_QueryInterface(g_shown.swap_chain, &WSMOD_IID_DXGI_SWAP_CHAIN4, (void**)&swap_chain))) {
        return false; // before Windows 10 1703
    }
    UINT support = 0;
    const bool set = SUCCEEDED(IDXGISwapChain4_CheckColorSpaceSupport(swap_chain, space, &support)) &&
        (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) != 0 &&
        SUCCEEDED(IDXGISwapChain4_SetColorSpace1(swap_chain, space));
    if (set && hdr) {
        say_brightest(swap_chain, look->white_nits * (look->room + 1.0f));
    }
    else if (set) {
        (void)IDXGISwapChain4_SetHDRMetaData(swap_chain, DXGI_HDR_METADATA_TYPE_NONE, 0, nullptr);
    }
    WSMOD_RELEASE(swap_chain);
    return set;
}

/// Looks at the monitor now and then, and when the player comes back to the game, who may have changed the system's
/// settings meanwhile.
///
/// @param ask_white  How bright the system's white is matters.
static void look_at_display(const bool ask_white) {
    const uint64_t now_ms = GetTickCount64();
    const bool in_front = wsmod_hdr_display_in_front(g_shown.window);
    const bool came_back = in_front && !g_in_front;
    g_in_front = in_front;
    if (g_looked_ms != 0 && !came_back && now_ms - g_looked_ms < LOOK_INTERVAL_MS) {
        return;
    }
    g_looked_ms = now_ms;
    WSModHdrDisplay display = wsmod_hdr_display_of(g_shown.window);
    if (ask_white && display.hdr) {
        const bool another = came_back || !g_display.hdr || display.monitor != g_display.monitor || !g_settled;
        display.white_nits = another ? wsmod_hdr_display_white(display.monitor) : g_display.white_nits;
    }
    if (display.hdr != g_display.hdr) {
        g_refused = false;
    }
    g_display = display;
}

/// Settles how the next frame is shown: the swap chain's color space and the shader's constants.
///
/// @param options  The settings.
/// @param off      Without HDR.
static void settle(const WSModLightingOptions* options, const bool off) {
    look_at_display(options->hdr_paper_white_nits == 0);
    WSModHdrLook look = {};
    if (!off && !g_refused) {
        look = wsmod_hdr_look(&g_display, options);
    }
    bool hdr = look.white_nits > 0.0f;
    if (g_settled && memcmp(&look, &g_look, sizeof look) == 0) {
        return;
    }
    if (!set_space(hdr, &look) && hdr) {
        g_refused = true;
        wsmod_log("lighting: no HDR: the monitor is said to be in HDR, but the swap chain cannot show HDR10");
        const WSModHdrLook without = {};
        look = without;
        hdr = false;
        (void)set_space(false, &look); // the one it had may be HDR10's
    }
    if (!wsmod_d3d11_constants_write(g_context, g_objects.look, &look, sizeof look)) {
        return;
    }
    g_hdr = hdr;
    g_look = look;
    g_settled = true;
    if (!hdr) {
        wsmod_log("lighting: frames are shown without HDR (%s)",
                  off ? "switched off" : "the monitor is not in HDR, or it cannot be shown");
        return;
    }
    wsmod_log("lighting: frames are shown in HDR10: white %.0f nits (%s), up to %.0f nits (the monitor says %.0f), "
              "%s", (double)look.white_nits,
              options->hdr_paper_white_nits > 0 ? "set" : g_display.white_nits > 0.0f ? "the system's" : "the standard's",
              (double)(look.white_nits * (look.room + 1.0f)), (double)g_display.peak_nits,
              g_display.wine ? "Wine" : "Windows");
}

/// Our picture into the swap chain's buffer, whose view is not kept: the game resizes the buffers.
void wsmod_hdr_output_show(IDXGISwapChain* swap_chain, const WSModLightingOptions* options, const bool off) {
    if (!g_device || !g_shown.swap_chain || swap_chain != g_shown.swap_chain) {
        return;
    }
    g_thread = GetCurrentThreadId();
    settle(options, off);
    if (options->debug_tune) {
        wsmod_hdr_capture_frame(g_device, g_context, g_shown.picture);
    }
    ID3D11Texture2D* buffer = nullptr;
    ID3D11RenderTargetView* target = nullptr;
    if (SUCCEEDED(IDXGISwapChain_GetBuffer(swap_chain, 0, &WSMOD_IID_ID3D11_TEXTURE2D, (void**)&buffer)) &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)buffer, nullptr, &target))) {
        draw(target, g_hdr ? g_objects.look : g_objects.plain);
    }
    WSMOD_RELEASE(target);
    WSMOD_RELEASE(buffer);
}

/// As the last frame was.
float wsmod_hdr_output_brightest() {
    return g_shown.swap_chain && g_hdr ? g_look.room + 1.0f : 1.0f;
}

/// Makes the objects; without one of them nothing is taken over.
void wsmod_hdr_output_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    const WSModHdrLook plain = {};
    const bool made = wsmod_d3d11_fullscreen_make(device, &g_objects.fullscreen) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(device, hdr_show_ps, sizeof hdr_show_ps, &g_objects.show)) &&
        SUCCEEDED(wsmod_d3d11_constants_make(device, sizeof(WSModHdrLook), &g_objects.look)) &&
        SUCCEEDED(wsmod_d3d11_constants_make(device, sizeof(WSModHdrLook), &g_objects.plain)) &&
        wsmod_d3d11_constants_write(immediate, g_objects.plain, &plain, sizeof plain);
    if (!made) {
        WSMOD_RELEASE_CLEAR(g_objects.plain);
        wsmod_log("lighting: no HDR: what frames are drawn with could not be made");
        return;
    }
    g_device = device;
    g_context = immediate;
    g_context1 = wsmod_d3d11_context1(immediate);
}

/// The window's object is made anew with the device; the picture was the old one's.
void wsmod_hdr_output_device_lost() {
    g_device = nullptr;
    g_hdr = false;
    drop_shown();
}

/// Checks the bytes of both functions first.
bool wsmod_hdr_output_install() {
    if (!wsmod_game_image_matches(MAKE_BUFFERS_RVA, MAKE_BUFFERS_BYTES, sizeof MAKE_BUFFERS_BYTES) ||
        !wsmod_game_image_matches(COPY_PICTURE_RVA + COPY_PICTURE_BYTES_AT, COPY_PICTURE_BYTES,
            sizeof COPY_PICTURE_BYTES)) {
        wsmod_log("lighting: no HDR: the code that makes the window's buffers is not the build this knows");
        return false;
    }
    return wsmod_hook_install(COPY_PICTURE_RVA, (void*)copy_picture_detour, (void**)&g_real_copy_picture) &&
        wsmod_hook_install(MAKE_BUFFERS_RVA, (void*)make_buffers_detour, (void**)&g_real_make_buffers);
}
