// shadow_characters.c - the split of the shadow pass, and the character map's draws (see shadow_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_characters.h"

#include "close_up.h"
#include "pass_items.h"
#include "raster_states.h"
#include "shadow_cost.h"
#include "shadow_log.h"
#include "shadow_map_pass.h"

#include "../../platform/clock.h"
#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/game/character_list.h"
#include "../../platform/game/image.h"
#include "../../platform/game/pass_run.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"

#include <math.h>
#include <string.h>

static constexpr UINT CHARACTER_MAP_SIZE = 4096; ///< Texels across (32 MB).
static constexpr float CLOSE_UP_M = 26.0f; ///< How much ground it spans.
/// Along its sides what it shows fades out over this much ground. A character reaching in there is in both maps: the
/// close-up's shadow is darker under a tree (it takes sky light where the big map holds the tree above it), and would
/// end at the side in a straight line that moves with the player.
static constexpr float EDGE_M = 3.0f;
/// How far above and below the player casters keep their depth in it; past that they are flattened onto its ends.
static constexpr float DEPTH_M = 80.0f;
/// The depth bias in place of the game's 8 steps of 1.8 cm, in this map's steps of 2.4 mm.
static constexpr INT DEPTH_BIAS = 3;
/// The characters' shadows take all their share of the sky's light this near the player, and none this far from it.
static constexpr float FULL_M = 5.0f;
static constexpr float GONE_M = 8.0f;

/// The models' draw (FUN_1403283c0): the address their handler's vtable has. (Its bytes are not checked: by now they
/// may be parallel_draws' hook. An item whose handler has another address is left alone.)
static constexpr uint32_t MODEL_DRAW_RVA = 0x3283c0;
/// Where the model renderer keeps the matrix to clip space its draws use (row vectors, from view space).
static constexpr size_t RENDERER_TO_CLIP = 0x590;
/// Where the scene keeps the matrix from the world to clip space (the light's, while the shadow map is drawn), and the
/// camera's view matrix meanwhile.
static constexpr size_t SCENE_TO_CLIP = 0x5c0;
static constexpr size_t SCENE_CAMERA = 0x480;
/// Where a model keeps its place in the world. (A character's box is loose: its middle moves by over a metre while the
/// character stands still.)
static constexpr size_t MODEL_PLACE = 0x80;
static constexpr size_t CHARACTER_NEXT = 0x448;
static constexpr size_t CHARACTER_BOX_MIN = 0x100;
static constexpr size_t CHARACTER_BOX_MAX = 0x110;

static bool g_on;
static ID3D11Device* g_device;
static ID3D11DeviceContext* g_immediate;

static struct {
    bool made;
    bool broken;
    ID3D11Texture2D* texture;
    ID3D11DepthStencilView* target;
    ID3D11ShaderResourceView* view;
    bool holds; ///< The characters of the game's map as it is now are in it.
    WSModCloseUp close_up; ///< In the clip space of the game's map as it is now.
    float player[3]; ///< Where the player is, in the view space of the camera they were drawn for.
    float drawn_at[2]; ///< The top-left of the viewport the game draws its map through, as a part of its size.
} g_map;

/// The pass being split: its close-up, in its own clip space and in the game's map's, and the player.
static struct {
    WSModCloseUp close_up;
    WSModCloseUp in_map;
    float player[3];
} g_pass;

/// The matrix from the world to clip space the game's map was drawn with.
static float g_map_clip[4][4];
static bool g_map_clip_known;
/// The characters alone are being rendered, in a frame that uses the game's map again.
static bool g_alone;

static WSModPassItems g_items;

// while the characters are drawn: what is bound for them, and what the game bound last
static bool g_drawing;
static ID3D11RasterizerState* g_game_raster; ///< With a reference; nullptr for the default state.
static ID3D11RasterizerState* g_our_raster; ///< Identity only: the context keeps it.
static D3D11_VIEWPORT g_game_viewport;
static ID3D11RenderTargetView* g_game_targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]; ///< With references.
static ID3D11DepthStencilView* g_game_depth; ///< With a reference.

/// Reads a pointer.
///
/// @param at  Where it is.
/// @return It.
static const uint8_t* pointer_at(const uint8_t* at) {
    const uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Makes the character map (its depth texture, depth target and view), once.
///
/// @return False if it could not be made, now or before.
static bool have_map() {
    if (g_map.made) {
        return !g_map.broken;
    }
    g_map.made = true;
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = CHARACTER_MAP_SIZE, .Height = CHARACTER_MAP_SIZE, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_R16_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE,
        };
    const D3D11_DEPTH_STENCIL_VIEW_DESC target = {
            .Format = DXGI_FORMAT_D16_UNORM, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
        };
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
            .Format = DXGI_FORMAT_R16_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipLevels = 1},
        };
    // made without the hook: texture_making would take it for the game's shadow map and make it map_size across
    const bool made = SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &g_map.texture)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilView(g_device, (ID3D11Resource*)g_map.texture, &target,
            &g_map.target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_map.texture, &view,
            &g_map.view));
    if (!made) {
        wsmod_log("shadows: could not make the character map; the characters stay in the game's");
        g_map.broken = true;
        WSMOD_RELEASE_CLEAR(g_map.view);
        WSMOD_RELEASE_CLEAR(g_map.target);
        WSMOD_RELEASE_CLEAR(g_map.texture);
        return false;
    }
    wsmod_log("shadows: made the character map, %ux%u over %.0f m around the player: %.1f mm of ground a texel",
              CHARACTER_MAP_SIZE, CHARACTER_MAP_SIZE, (double)CLOSE_UP_M,
              1000.0 * (double)CLOSE_UP_M / (double)CHARACTER_MAP_SIZE);
    return true;
}

/// Places the close-up around the player, and lists the characters in it as the models wanted from the pass.
///
/// @param scene    The world's scene, while its shadow map is drawn.
/// @param to_clip  Receives its matrix from the world to the map's clip space.
/// @return False if there is no player or its place cannot be used: nothing is taken out of the pass.
static bool find_characters(const uint8_t* scene, float to_clip[4][4]) {
    g_items.model_count = 0;
    const uint8_t* player = wsmod_scene_view_player();
    const uint8_t* body = player ? pointer_at(player + WSMOD_CHARACTER_MODEL) : nullptr;
    if (!body) {
        return false;
    }
    float at[3];
    memcpy(at, body + MODEL_PLACE, sizeof at);
    memcpy(to_clip, scene + SCENE_TO_CLIP, 16 * sizeof(float));
    if (!wsmod_close_up_place(to_clip, at, CLOSE_UP_M, DEPTH_M, CHARACTER_MAP_SIZE, &g_pass.close_up)) {
        return false;
    }
    g_pass.in_map = g_pass.close_up;
    if (g_alone && !wsmod_close_up_rebase(&g_pass.in_map, to_clip, g_map_clip)) {
        return false;
    }
    float camera[4][4];
    memcpy(camera, scene + SCENE_CAMERA, sizeof camera);
    for (int i = 0; i < 3; i++) {
        g_pass.player[i] = at[0] * camera[0][i] + at[1] * camera[1][i] + at[2] * camera[2][i] + camera[3][i];
    }
    const uint8_t* next;
    for (const uint8_t* character = pointer_at(scene + WSMOD_CHARACTER_LIST);
         character && g_items.model_count < WSMOD_PASS_ITEMS_MODELS; character = next) {
        next = pointer_at(character + CHARACTER_NEXT);
        float min[3];
        float max[3];
        memcpy(min, character + CHARACTER_BOX_MIN, sizeof min);
        memcpy(max, character + CHARACTER_BOX_MAX, sizeof max);
        const WSModCloseUpFit fit = wsmod_close_up_fit(&g_pass.close_up, to_clip, min, max, EDGE_M / CLOSE_UP_M);
        const uint8_t* model = pointer_at(character + WSMOD_CHARACTER_MODEL);
        if (fit == WSMOD_CLOSE_UP_OUTSIDE || !model) {
            continue;
        }
        const WSModPassItemsModel wanted = {.model = model, .only_later = fit == WSMOD_CLOSE_UP_INSIDE};
        g_items.models[g_items.model_count] = wanted;
        g_items.model_count++;
    }
    return g_items.model_count > 0;
}

/// Before the world's shadow map's pass: takes the characters around the player out of it, if the filter that reads
/// their own map works. When they alone are
/// rendered, nothing else is drawn: the map stays as it is.
///
/// @param queue  The render queue.
/// @param pass   The pass: its list is the queue's head for it.
/// @param mask   Which items are drawn.
/// @return Whether the rest of the pass is drawn.
static bool before_pass(void* queue, const int32_t pass, const uint32_t mask) {
    const bool draw_rest = !g_alone;
    g_items.item_count = 0;
    const uint8_t* scene = wsmod_scene_view_world();
    if (!g_device || !scene || (!g_alone && !wsmod_scene_view_shadow_camera(scene))) {
        return draw_rest;
    }
    if (!g_alone) {
        memcpy(g_map_clip, scene + SCENE_TO_CLIP, sizeof g_map_clip);
        g_map_clip_known = true;
    }
    if (wsmod_shadow_cost_characters_paused() || !wsmod_shadow_filter_works() || !have_map()) {
        return draw_rest;
    }
    const int64_t start = wsmod_shadow_cost_on() ? wsmod_clock_ticks() : 0;
    float to_clip[4][4];
    if (find_characters(scene, to_clip)) {
        uint8_t* const* head = (uint8_t* const*)queue + pass;
        wsmod_pass_items_take(&g_items, head, mask, wsmod_game_image_rva_to_ptr(MODEL_DRAW_RVA, 1));
    }
    if (wsmod_shadow_cost_on()) {
        wsmod_shadow_cost_add_characters(wsmod_clock_ticks() - start, 0);
    }
    return draw_rest;
}

/// Remembers the targets bound now as the game's, in place of those remembered before, and binds the character map.
///
/// @param c  The immediate context.
static void take_targets(ID3D11DeviceContext* c) {
    for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        WSMOD_RELEASE_CLEAR(g_game_targets[i]);
    }
    WSMOD_RELEASE_CLEAR(g_game_depth);
    ID3D11DeviceContext_OMGetRenderTargets(c, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, g_game_targets, &g_game_depth);
    wsmod_d3d11_set_targets(c, 0, nullptr, g_map.target);
}

/// Binds the targets the game bound last, and forgets them.
///
/// @param c  The immediate context.
static void give_targets_back(ID3D11DeviceContext* c) {
    wsmod_d3d11_set_targets(c, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, g_game_targets, g_game_depth);
    for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        WSMOD_RELEASE_CLEAR(g_game_targets[i]);
    }
    WSMOD_RELEASE_CLEAR(g_game_depth);
}

/// Keeps where the game draws its map from the viewport it bound for the characters, for the lookup: it is half a
/// texel in, which is several of ours. One that cannot be the map's is left out, and what was kept stays.
static void keep_drawn_at() {
    const D3D11_VIEWPORT* game = &g_game_viewport;
    const bool of_the_map = game->Width >= 256.0f && game->Width == game->Height && fabsf(game->TopLeftX) <= 1.0f &&
        fabsf(game->TopLeftY) <= 1.0f;
    if (!of_the_map) {
        return;
    }
    const float u = game->TopLeftX / game->Width;
    const float v = game->TopLeftY / game->Height;
    if (u == g_map.drawn_at[0] && v == g_map.drawn_at[1]) {
        return;
    }
    g_map.drawn_at[0] = u;
    g_map.drawn_at[1] = v;
    wsmod_log("shadows: the game draws its shadow map %.2f, %.2f texels in, of %.0f; the character map's lookup allows "
              "for it", (double)game->TopLeftX, (double)game->TopLeftY, (double)game->Width);
}

/// Draws the characters taken out (and those in both) with the game's runner, through the close-up, into our map.
///
/// @param queue  The render queue, its list for the pass holding only them.
/// @param pass   The pass.
/// @param mask   Which items are drawn.
static void draw_characters(void* queue, const int32_t pass, const uint32_t mask) {
    ID3D11DeviceContext* c = g_immediate;
    wsmod_shadow_map_pass_end(c); // the game's own viewport and rasterizer state go back first
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &g_game_viewport);
    ID3D11DeviceContext_RSGetState(c, &g_game_raster);
    g_our_raster = nullptr;

    take_targets(c);
    ID3D11DeviceContext_ClearDepthStencilView(c, g_map.target, D3D11_CLEAR_DEPTH, wsmod_shadow_filter_far_depth(), 0);
    float game_matrix[4][4];
    float matrix[4][4];
    memcpy(game_matrix, g_items.renderer + RENDERER_TO_CLIP, sizeof game_matrix);
    memcpy(matrix, game_matrix, sizeof matrix);
    wsmod_close_up_apply(&g_pass.close_up, matrix);
    memcpy(g_items.renderer + RENDERER_TO_CLIP, matrix, sizeof matrix);
    g_drawing = true;
    (void)wsmod_pass_run_game_unsorted(queue, pass, mask);
    g_drawing = false;
    keep_drawn_at();
    memcpy(g_items.renderer + RENDERER_TO_CLIP, game_matrix, sizeof game_matrix);

    // what the game bound last, since it keeps track of that and binds nothing twice
    give_targets_back(c);
    ID3D11DeviceContext_RSSetViewports(c, 1, &g_game_viewport);
    ID3D11DeviceContext_RSSetState(c, g_game_raster);
    WSMOD_RELEASE_CLEAR(g_game_raster);
}

/// After the pass: the characters drawn, and its list made what it was. With none to draw the map holds what it did:
/// when they alone are rendered, the last frame's.
///
/// @param queue  The render queue.
/// @param pass   The pass.
/// @param mask   Which items are drawn.
static void after_pass(void* queue, const int32_t pass, const uint32_t mask) {
    if (g_items.item_count == 0) {
        return;
    }
    const int64_t start = wsmod_shadow_cost_on() ? wsmod_clock_ticks() : 0;
    const unsigned items = (unsigned)g_items.item_count;
    uint8_t** head = (uint8_t**)queue + pass;
    wsmod_pass_items_only(&g_items, head);
    draw_characters(queue, pass, mask);
    wsmod_pass_items_put_back(&g_items, head);
    g_map.holds = true;
    g_map.close_up = g_pass.in_map;
    memcpy(g_map.player, g_pass.player, sizeof g_map.player);
    wsmod_shadow_log_characters_drawn(items);
    if (wsmod_shadow_cost_on()) {
        wsmod_shadow_cost_add_characters(wsmod_clock_ticks() - start, items);
    }
}

/// Before a frame that uses the game's map again: the characters around the player are rendered, if the map can be kept
/// from the game's clear and it holds them.
///
/// @param scene    Unused.
/// @param at       Receives where the player is.
/// @param reach_m  Receives half the close-up's width.
/// @return False to leave them as the last frame drew them.
static bool characters_begin([[maybe_unused]] const uint8_t* scene, float at[3], float* reach_m) {
    const uint8_t* player = wsmod_scene_view_player();
    const uint8_t* body = player ? pointer_at(player + WSMOD_CHARACTER_MODEL) : nullptr;
    if (!body || !g_device || !g_map.holds || !g_map_clip_known || wsmod_shadow_cost_characters_paused() ||
        !wsmod_d3d11_clear_depth_hooked()) {
        return false;
    }
    memcpy(at, body + MODEL_PLACE, 3 * sizeof(float));
    *reach_m = CLOSE_UP_M * 0.5f;
    g_alone = true;
    return true;
}

/// After it.
static void characters_end() {
    g_alone = false;
}

/// Checks the scene's code, then asks to split the pass (which checks the runner's).
void wsmod_shadow_characters_install() {
    if (!wsmod_scene_view_known()) {
        wsmod_log("shadows: the scene's code is not the build this knows; the characters stay in the game's map");
        return;
    }
    const WSModShadowPassSplit split = {.before = before_pass, .after = after_pass};
    if (!wsmod_pass_run_split_shadows(&split)) {
        wsmod_log("shadows: the shadow map's pass cannot be split; the characters stay in the game's map");
        return;
    }
    g_on = true;
    const WSModShadowCharactersRender render = {.begins = characters_begin, .ends = characters_end};
    if (!wsmod_scene_view_render_characters(&render)) {
        wsmod_log("shadows: the characters' shadows are drawn only as often as the map");
    }
}

/// g_on.
bool wsmod_shadow_characters_on() {
    return g_on;
}

/// Keeps both.
void wsmod_shadow_characters_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_device = device;
    g_immediate = immediate;
}

/// g_alone.
bool wsmod_shadow_characters_alone() {
    return g_alone;
}

/// Nothing is drawn alone from now on: the listeners are told no more, so the map's clear would not be left out.
void wsmod_shadow_characters_device_lost() {
    g_map.holds = false;
    g_device = nullptr;
}

/// Until its characters are drawn.
void wsmod_shadow_characters_map_bound() {
    g_map.holds = false;
}

/// g_drawing.
bool wsmod_shadow_characters_drawing() {
    return g_drawing;
}

/// Whatever is bound that is not ours, the game bound since: remembered, then ours bound over it. The targets too: the
/// game keeps a change of targets until its next draw (FUN_140279560), and with the characters alone rendered that is
/// the first of theirs, which would draw them into the game's map.
void wsmod_shadow_characters_before_draw(ID3D11DeviceContext* c) {
    ID3D11DepthStencilView* depth = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, 0, nullptr, &depth);
    const bool ours_bound = depth == g_map.target;
    WSMOD_RELEASE(depth);
    if (!ours_bound) {
        take_targets(c);
    }
    const D3D11_VIEWPORT ours = {
            .Width = (FLOAT)CHARACTER_MAP_SIZE, .Height = (FLOAT)CHARACTER_MAP_SIZE, .MaxDepth = 1.0f,
        };
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &viewport);
    if (memcmp(&viewport, &ours, sizeof ours) != 0) {
        g_game_viewport = viewport;
        ID3D11DeviceContext_RSSetViewports(c, 1, &ours);
    }
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(c, &raster);
    if (raster && raster == g_our_raster) {
        ID3D11RasterizerState_Release(raster);
        return;
    }
    WSMOD_RELEASE(g_game_raster);
    g_game_raster = raster; // keeps the reference
    g_our_raster = nullptr;
    if (!raster) {
        return; // the default state: no bias, no scissor
    }
    D3D11_RASTERIZER_DESC desc;
    ID3D11RasterizerState_GetDesc(raster, &desc);
    const WSModRasterChange change = {.depth_bias = desc.DepthBias > 0 ? DEPTH_BIAS : 0, .unclipped = true};
    g_our_raster = wsmod_raster_states_get(g_device, raster, change);
    if (g_our_raster) {
        ID3D11DeviceContext_RSSetState(c, g_our_raster);
        ID3D11RasterizerState_Release(g_our_raster); // the context keeps it while it is bound
    }
}

/// Its view only while it holds the game's map's characters.
WSModShadowFilterCharacters wsmod_shadow_characters_for_filter(const WSModShadowZoom* zoom) {
    WSModShadowFilterCharacters with = {};
    if (!g_on || !g_map.holds) {
        return with;
    }
    with.view = g_map.view;
    wsmod_close_up_lookup(&g_map.close_up, zoom ? zoom->scale : 1.0f, zoom ? zoom->offset_u : 0.0f,
                          zoom ? zoom->offset_v : 0.0f, g_map.drawn_at, with.window, with.depth);
    with.window[3] = CLOSE_UP_M / EDGE_M;
    memcpy(with.player, g_map.player, sizeof g_map.player);
    with.player[3] = GONE_M;
    with.fade_per_m = 1.0f / (GONE_M - FULL_M);
    return with;
}
