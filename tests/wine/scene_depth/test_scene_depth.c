// test_scene_depth.c - tests of `occlusion_cull`'s `scene_depth`: the way from the game's image to the depth buffer its
// renderer has set, and that nothing is taken where a step is missing
//
// A Windows program, run under Wine by run_wine_test.sh. The image, the renderer, and its depth target are plain
// memory, and a view is the address of what it shows.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/occlusion_cull/scene_depth.h"
#include "platform/d3d11/textures.h"
#include "platform/game/image.h"

#include <stdint.h>
#include <string.h>

static const uint8_t* g_renderer; ///< What the image holds at PTR_140c65670.
static bool g_has_image = true;
static uint8_t g_renderer_memory[0x21e0];
static uint8_t g_targets[2][0x40]; ///< The nodes of two depth targets.
static int g_scene; ///< Stand-ins for the textures.
static int g_portrait;

/// The one place of the image that is asked for.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    CHECK(rva == 0xc65670 && length == sizeof g_renderer);
    return g_has_image ? (void*)&g_renderer : nullptr;
}

/// A view here is the address of its texture.
ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, [[maybe_unused]] D3D11_TEXTURE2D_DESC* desc) {
    return (ID3D11Texture2D*)view;
}

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put_pointer(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    put_pointer(g_targets[0] + 0x20, &g_scene);
    put_pointer(g_targets[1] + 0x20, &g_portrait);
    CHECK(!wsmod_scene_depth_now()); // no renderer yet
    g_renderer = g_renderer_memory;
    CHECK(!wsmod_scene_depth_now()); // nothing set
    put_pointer(g_renderer_memory + 0x2198, g_targets[0]);
    CHECK(wsmod_scene_depth_now() == (ID3D11Texture2D*)&g_scene);
    put_pointer(g_renderer_memory + 0x2198, g_targets[1]); // the one set now, whatever was before
    CHECK(wsmod_scene_depth_now() == (ID3D11Texture2D*)&g_portrait);
    put_pointer(g_targets[1] + 0x20, nullptr); // drawing without depth
    CHECK(!wsmod_scene_depth_now());
    g_has_image = false;
    CHECK(!wsmod_scene_depth_now());
    return check_report();
}
