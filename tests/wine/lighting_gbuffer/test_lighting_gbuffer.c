// test_lighting_gbuffer.c - tests of `d3d11/lighting_gbuffer`: the features' changes go into the copy, a draw has it for
// itself alone, and the game's texture is only ever read
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods the module
// calls, on views and textures that are plain memory, and tells the module's listener what the game does.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/lighting_gbuffer.h"
#include "platform/log.h"

#include <string.h>

/// A stand-in texture, view, or target: its methods first, as Direct3D's.
typedef struct Thing {
    const void* methods;
    struct Thing* behind; ///< A view's texture.
    int references;
    UINT width;
    UINT samples;
    int copied_into; ///< How often it was the destination of a copy.
} Thing;

static ID3D11Texture2DVtbl g_texture_methods;
static ID3D11ShaderResourceViewVtbl g_view_methods;
static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_made[16]; ///< What the module makes.
static size_t g_made_count;
static Thing* g_bound; ///< The pixel shader's t2.
static const Thing* g_last_source; ///< Of the last copy.
static const WSModD3D11Listener* g_listener;
static int g_listened;
static int g_logged;

/// Counts.
void wsmod_log([[maybe_unused]] const char* format, ...) {
    g_logged++;
}

/// Keeps the listener.
bool wsmod_d3d11_listen([[maybe_unused]] const char* name, const WSModD3D11Listener* listener) {
    g_listener = listener;
    g_listened++;
    return true;
}

/// A new stand-in with a reference.
///
/// @param methods  Its methods.
/// @param behind   A view's texture, which it keeps; or nullptr.
/// @return It.
static Thing* make(const void* methods, Thing* behind) {
    CHECK(g_made_count < sizeof g_made / sizeof g_made[0]);
    Thing* thing = &g_made[g_made_count];
    g_made_count++;
    const Thing fresh = {.methods = methods, .behind = behind, .references = 1};
    *thing = fresh;
    if (behind) {
        behind->references++;
    }
    return thing;
}

// the methods: what Direct3D's do, as far as the module can tell

static ULONG STDMETHODCALLTYPE texture_add_ref(ID3D11Texture2D* texture) {
    Thing* made = (Thing*)texture;
    made->references++;
    return (ULONG)made->references;
}

static ULONG STDMETHODCALLTYPE texture_release(ID3D11Texture2D* texture) {
    CHECK(((Thing*)texture)->references > 0);
    Thing* made = (Thing*)texture;
    made->references--;
    return (ULONG)made->references;
}

static void STDMETHODCALLTYPE texture_type([[maybe_unused]] ID3D11Texture2D* texture, D3D11_RESOURCE_DIMENSION* type) {
    *type = D3D11_RESOURCE_DIMENSION_TEXTURE2D;
}

static void STDMETHODCALLTYPE texture_desc(ID3D11Texture2D* texture, D3D11_TEXTURE2D_DESC* desc) {
    const D3D11_TEXTURE2D_DESC what = {
            .Width = ((Thing*)texture)->width, .Height = 50, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = {.Count = ((Thing*)texture)->samples},
        };
    *desc = what;
}

static ULONG STDMETHODCALLTYPE view_add_ref(ID3D11ShaderResourceView* view) {
    Thing* made = (Thing*)view;
    made->references++;
    return (ULONG)made->references;
}

static ULONG STDMETHODCALLTYPE view_release(ID3D11ShaderResourceView* view) {
    CHECK(((Thing*)view)->references > 0);
    Thing* made = (Thing*)view;
    made->references--;
    return (ULONG)made->references;
}

static void STDMETHODCALLTYPE view_resource(ID3D11ShaderResourceView* view, ID3D11Resource** resource) {
    Thing* behind = ((Thing*)view)->behind;
    behind->references++;
    *resource = (ID3D11Resource*)behind;
}

static void STDMETHODCALLTYPE view_desc([[maybe_unused]] ID3D11ShaderResourceView* view,
                                        D3D11_SHADER_RESOURCE_VIEW_DESC* desc) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC what = {
            .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
        };
    *desc = what;
}

static HRESULT STDMETHODCALLTYPE make_target([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                             [[maybe_unused]] const D3D11_RENDER_TARGET_VIEW_DESC* desc,
                                             ID3D11RenderTargetView** target) {
    *target = (ID3D11RenderTargetView*)make(&g_view_methods, (Thing*)resource); // its Release and GetResource fit
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE make_view([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                           [[maybe_unused]] const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                           ID3D11ShaderResourceView** view) {
    *view = (ID3D11ShaderResourceView*)make(&g_view_methods, (Thing*)resource);
    return S_OK;
}

/// In place of d3d11/hooks'.
HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* initial,
                                      ID3D11Texture2D** texture) {
    Thing* made = make(&g_texture_methods, nullptr);
    made->width = desc->Width;
    made->samples = desc->SampleDesc.Count;
    *texture = (ID3D11Texture2D*)made;
    return S_OK;
}

static void STDMETHODCALLTYPE get_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView** views) {
    CHECK(first == 2 && count == 1);
    if (g_bound) {
        g_bound->references++;
    }
    *views = (ID3D11ShaderResourceView*)g_bound;
}

static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView* const* views) {
    CHECK(first == 2 && count == 1);
    g_bound = (Thing*)views[0];
}

static void STDMETHODCALLTYPE copy_resource([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Resource* to,
                                            ID3D11Resource* from) {
    ((Thing*)to)->copied_into++;
    g_last_source = (Thing*)from;
}

static ID3D11DeviceContext* const IMMEDIATE = (ID3D11DeviceContext*)&g_context;
static int g_put_again; ///< How often the first feature's part was asked for again.

/// As ssao's.
static void put_again(ID3D11DeviceContext* context, const WSModLightingGbuffer* gbuffer) {
    CHECK(context == IMMEDIATE && gbuffer->copy);
    g_put_again++;
}

/// The game sets one target, or none.
///
/// @param target  A view of it, or nullptr.
static void game_targets(Thing* target) {
    ID3D11RenderTargetView* const targets[1] = {(ID3D11RenderTargetView*)target};
    g_listener->before_set_targets(IMMEDIATE, 1, targets, nullptr);
}

/// The game makes a draw that no feature has a part in.
static void game_draws() {
    CHECK(!g_listener->before_draw(IMMEDIATE));
    g_listener->after_draw(IMMEDIATE);
}

/// A frame: the copy is made once for the lighting after the G-buffer and once for that after the plants, a draw has it
/// for itself alone, and the game's texture is never copied into nor left without its view.
static void test_frame(Thing* game, Thing* view) {
    for (int frame = 0; frame < 2; frame++) {
        game_targets(view);
        game_draws();
        game_targets(nullptr);
        g_bound = view;
        WSModLightingGbuffer first;
        CHECK(!g_listener->before_draw(IMMEDIATE) && wsmod_lighting_gbuffer_open(IMMEDIATE, &first));
        CHECK(first.game == (ID3D11ShaderResourceView*)view && first.width == game->width && first.height == 50);
        const Thing* copy = ((Thing*)first.copy)->behind;
        CHECK(copy != game && g_last_source == game && copy->copied_into == frame * 3 + 1);
        wsmod_lighting_gbuffer_bind(IMMEDIATE); // ssao
        CHECK(g_bound != view && g_bound->behind == copy);
        WSModLightingGbuffer second; // shadows, at the same draw: the game's view all the same, and no other copy
        CHECK(wsmod_lighting_gbuffer_open(IMMEDIATE, &second) && second.game == first.game);
        CHECK(second.version == first.version && copy->copied_into == frame * 3 + 1);
        wsmod_lighting_gbuffer_bind(IMMEDIATE);
        CHECK(g_bound->behind == copy);
        g_listener->after_draw(IMMEDIATE);
        CHECK(g_bound == view); // back after the draw

        // its second half, with the texture bound between them and nothing drawn into it
        game_targets(view);
        game_targets(nullptr);
        game_draws();
        CHECK(wsmod_lighting_gbuffer_open(IMMEDIATE, &second) && second.version == first.version);
        CHECK(second.changes == first.changes);
        // shadows has another shadow for it: a new copy, with ssao's part
        const int asked = g_put_again;
        wsmod_lighting_gbuffer_renew(IMMEDIATE, true, &second);
        CHECK(second.version != first.version && g_put_again == asked + 1 && copy->copied_into == frame * 3 + 2);
        wsmod_lighting_gbuffer_renew(IMMEDIATE, false, &second);
        CHECK(g_put_again == asked + 1);

        // the plants, recorded on other threads and played back
        game_targets(view);
        g_listener->after_played_back(IMMEDIATE);
        game_targets(nullptr);
        WSModLightingGbuffer plants;
        CHECK(wsmod_lighting_gbuffer_open(IMMEDIATE, &plants) && plants.changes != first.changes);
        CHECK(plants.version != second.version);
        ((Thing*)first.copy)->behind->copied_into = (frame + 1) * 3; // (counted from here in the next frame)
        g_listener->before_present(nullptr);
    }
    // a frame's end alone makes the copy old: no draw may read an earlier frame's
    WSModLightingGbuffer last;
    CHECK(wsmod_lighting_gbuffer_open(IMMEDIATE, &last));
    g_listener->before_present(nullptr);
    WSModLightingGbuffer next;
    CHECK(wsmod_lighting_gbuffer_open(IMMEDIATE, &next) && next.version != last.version);
    CHECK(next.changes == last.changes);
    CHECK(game->copied_into == 0 && g_bound == view);
}

/// Another texture gets a copy of its own; one that cannot be copied none, which is said once; no t2, nothing.
static void test_others() {
    static Thing other = {.methods = &g_texture_methods, .references = 1, .width = 200, .samples = 1};
    static Thing other_view = {.methods = &g_view_methods, .behind = &other, .references = 1};
    WSModLightingGbuffer before;
    CHECK(wsmod_lighting_gbuffer_open(IMMEDIATE, &before));
    WSModLightingGbuffer gbuffer;
    g_bound = &other_view;
    CHECK(wsmod_lighting_gbuffer_open(IMMEDIATE, &gbuffer) && gbuffer.width == 200 && g_last_source == &other);
    CHECK(gbuffer.changes != before.changes && gbuffer.version != before.version); // nothing worked out before holds
    static Thing smooth = {.methods = &g_texture_methods, .references = 1, .width = 100, .samples = 4};
    static Thing smooth_view = {.methods = &g_view_methods, .behind = &smooth, .references = 1};
    g_bound = &smooth_view;
    CHECK(!wsmod_lighting_gbuffer_open(IMMEDIATE, &gbuffer) && g_logged == 1);
    CHECK(!wsmod_lighting_gbuffer_open(IMMEDIATE, &gbuffer) && g_logged == 1);
    CHECK(other.references == 1); // given back for the next
    g_bound = nullptr;
    CHECK(!wsmod_lighting_gbuffer_open(IMMEDIATE, &gbuffer));
    CHECK(g_bound == nullptr && other_view.references == 1 && smooth_view.references == 1);
}

/// Fills the stand-ins' methods and runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_texture_methods.AddRef = texture_add_ref;
    g_texture_methods.Release = texture_release;
    g_texture_methods.GetType = texture_type;
    g_texture_methods.GetDesc = texture_desc;
    g_view_methods.AddRef = view_add_ref;
    g_view_methods.Release = view_release;
    g_view_methods.GetResource = view_resource;
    g_view_methods.GetDesc = view_desc;
    g_device_methods.CreateRenderTargetView = make_target;
    g_device_methods.CreateShaderResourceView = make_view;
    g_context_methods.PSGetShaderResources = get_textures;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.CopyResource = copy_resource;

    CHECK(wsmod_lighting_gbuffer_install() && wsmod_lighting_gbuffer_install() && g_listened == 1);
    wsmod_lighting_gbuffer_first(put_again);
    g_listener->device_made((ID3D11Device*)&g_device, IMMEDIATE);
    static Thing game = {.methods = &g_texture_methods, .references = 1, .width = 100, .samples = 1};
    static Thing view = {.methods = &g_view_methods, .behind = &game, .references = 1};
    test_frame(&game, &view);
    CHECK(view.references == 1); // every one taken was given back
    test_others();
    return check_report();
}
