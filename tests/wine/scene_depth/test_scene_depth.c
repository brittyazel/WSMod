// test_scene_depth.c - tests of `occlusion_cull`'s `scene_depth`: which depth buffer is taken, also where none is bound
// before it is wanted, and that every reference is given back
//
// A Windows program, run under Wine by run_wine_test.sh. Its textures only have a description and a reference count,
// and its views are the addresses of what they show.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/occlusion_cull/scene_depth.h"
#include "platform/d3d11/textures.h"
#include "platform/log.h"

#include <stdint.h>

/// A stand-in for a texture.
typedef struct {
    ID3D11Texture2D com; ///< First: the texture is this.
    D3D11_TEXTURE2D_DESC desc;
    ULONG references;
} Texture;

static unsigned g_logged;

/// Counts the lines.
void wsmod_log([[maybe_unused]] const char* format, ...) {
    g_logged++;
}

/// IUnknown's: takes a reference.
///
/// @param com  The texture.
/// @return The count.
static ULONG STDMETHODCALLTYPE add_reference(ID3D11Texture2D* com) {
    return ++((Texture*)com)->references;
}

/// IUnknown's: gives one back.
///
/// @param com  The texture.
/// @return The count.
static ULONG STDMETHODCALLTYPE release(ID3D11Texture2D* com) {
    CHECK(((Texture*)com)->references > 0);
    return --((Texture*)com)->references;
}

static ID3D11Texture2DVtbl g_methods = {.AddRef = add_reference, .Release = release};

/// A view here is the address of its texture.
ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
    Texture* texture = (Texture*)view;
    *desc = texture->desc;
    add_reference(&texture->com);
    return &texture->com;
}

/// Makes a texture.
///
/// @param width   Its width.
/// @param height  Its height.
/// @param flags   What it can be bound as.
/// @return It, with no references.
static Texture texture(const UINT width, const UINT height, const UINT flags) {
    const Texture made = {
            .com = {.lpVtbl = &g_methods},
            .desc = {.Width = width, .Height = height, .SampleDesc = {.Count = 1}, .BindFlags = flags},
        };
    return made;
}

/// The game binds a depth buffer with a target.
///
/// @param depth   The depth buffer.
/// @param target  The target, or nullptr.
static void game_binds(Texture* depth, Texture* target) {
    wsmod_scene_depth_bound((ID3D11DepthStencilView*)depth, (ID3D11RenderTargetView*)target);
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    constexpr UINT DEPTH = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    Texture target = texture(3440, 1440, D3D11_BIND_RENDER_TARGET);
    Texture small_target = texture(860, 360, D3D11_BIND_RENDER_TARGET);
    Texture scene = texture(3440, 1440, DEPTH);
    Texture small = texture(860, 360, DEPTH);
    Texture shadow_map = texture(4096, 4096, DEPTH);
    Texture unreadable = texture(3440, 1440, D3D11_BIND_DEPTH_STENCIL);
    Texture other = texture(3440, 1440, DEPTH);

    // bound in time: the largest with a target of its own size
    wsmod_scene_depth_frame_starts(1000);
    CHECK(wsmod_scene_depth_texture() == nullptr);
    game_binds(&shadow_map, nullptr);
    game_binds(&shadow_map, &target);
    game_binds(&unreadable, &target);
    CHECK(wsmod_scene_depth_texture() == nullptr);
    game_binds(&small, &small_target);
    CHECK(wsmod_scene_depth_texture() == &small.com);
    game_binds(&scene, &target);
    game_binds(&scene, &target);
    game_binds(&other, &target); // no larger: the first one stays
    CHECK(wsmod_scene_depth_texture() == &scene.com);
    wsmod_scene_depth_frame_ends();
    CHECK(g_logged == 0);

    // every draw recorded: bound only after it was wanted, frame after frame
    for (uint64_t now_ms = 1007; now_ms < 1050; now_ms += 7) {
        wsmod_scene_depth_frame_starts(now_ms);
        CHECK(wsmod_scene_depth_texture() == &scene.com);
        game_binds(&scene, &target);
        wsmod_scene_depth_frame_ends();
    }
    CHECK(g_logged == 1);

    // this frame's comes before the last one's
    wsmod_scene_depth_frame_starts(1060);
    game_binds(&other, &target);
    CHECK(wsmod_scene_depth_texture() == &other.com);
    wsmod_scene_depth_frame_ends();
    CHECK(scene.references == 0);

    // a render without any, then one after a loading screen: nothing old is taken
    wsmod_scene_depth_frame_starts(1070);
    wsmod_scene_depth_frame_ends();
    wsmod_scene_depth_frame_starts(1080);
    CHECK(wsmod_scene_depth_texture() == nullptr);
    game_binds(&scene, &target);
    wsmod_scene_depth_frame_ends();
    wsmod_scene_depth_frame_starts(5000);
    CHECK(wsmod_scene_depth_texture() == nullptr);
    CHECK(scene.references == 0);

    game_binds(&scene, &target);
    wsmod_scene_depth_frame_ends();
    wsmod_scene_depth_frame_starts(5010);
    game_binds(&other, &target);
    wsmod_scene_depth_forget(); // the device is lost
    CHECK(wsmod_scene_depth_texture() == nullptr);
    CHECK(scene.references == 0 && small.references == 0 && shadow_map.references == 0 &&
        unreadable.references == 0 && other.references == 0 && target.references == 0 && small_target.references == 0);
    return check_report();
}
