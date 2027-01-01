// frame_hook.c - telling the listeners that a frame is done (see frame_hook.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "frame_hook.h"

#include "hook_state.h"

#include "../../game/image.h"
#include "../../game/window_layout.h"
#include "../../hook.h"
#include "../../log.h"

#include <dxgi.h>

#include <string.h>

/// FUN_14029e260: shows a window's finished frame, with IDXGISwapChain::Present, if it has a swap chain. (The
/// other call of Present found, in FUN_14029e3d0, shows nothing: it asks whether a hidden window still is.)
///
/// @param window  The renderer's object for the window.
typedef void ShowFrame(uint8_t* window);
static constexpr uint32_t SHOW_FRAME_RVA = 0x29e260;
static constexpr uint8_t SHOW_FRAME_BYTES[] = {
        0x40, 0x53, // push rbx
        0x48, 0x83, 0xec, 0x20, // sub rsp, 0x20
        0x48, 0x8b, 0xd9, // mov rbx, rcx
        0x48, 0x8b, 0x49, 0x58, // mov rcx, [rcx + 0x58]    (the swap chain)
        0x48, 0x85, 0xc9, // test rcx, rcx
        0x74, 0x59, // je out
        0x48, 0x8b, 0x01, // mov rax, [rcx]
        0x8b, 0x93, 0x94, 0x00, 0x00, 0x00, // mov edx, [rbx + 0x94]    (the sync interval)
        0x45, 0x33, 0xc0, // xor r8d, r8d
        0xff, 0x50, 0x40, // call [rax + 0x40]    (Present)
    };

static ShowFrame show_frame_detour;
static ShowFrame* g_real_show_frame;
static bool g_tried; ///< Hooking it was.
static ID3D11Texture2D* g_picture; ///< What the frame being shown was drawn into.

/// Replacement for FUN_14029e260 (see ShowFrame): tells each listener's before_present, then shows the frame.
///
/// @param window  The renderer's object for the window.
static void show_frame_detour(uint8_t* window) {
    IDXGISwapChain* swap_chain;
    memcpy(&swap_chain, window + WSMOD_WINDOW_SWAP_CHAIN, sizeof swap_chain);
    memcpy(&g_picture, window + WSMOD_WINDOW_PICTURE, sizeof g_picture);
    for (size_t i = 0; swap_chain && i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->before_present) {
            listener->before_present(swap_chain);
        }
    }
    g_real_show_frame(window);
}

/// As the window's object has it.
ID3D11Texture2D* wsmod_d3d11_frame_picture() {
    return g_picture;
}

/// Checks its bytes first.
void wsmod_d3d11_frame_hook_install() {
    if (g_tried) {
        return;
    }
    g_tried = true;
    if (!wsmod_game_image_matches(SHOW_FRAME_RVA, SHOW_FRAME_BYTES, sizeof SHOW_FRAME_BYTES)) {
        wsmod_log("d3d11: the code that shows a frame is not the build this knows; no feature is told about frames");
        return;
    }
    if (!wsmod_hook_install(SHOW_FRAME_RVA, (void*)show_frame_detour, (void**)&g_real_show_frame)) {
        wsmod_log("d3d11: could not hook the code that shows a frame; no feature is told about frames");
    }
}
