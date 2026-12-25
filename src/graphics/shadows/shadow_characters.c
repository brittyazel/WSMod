// shadow_characters.c - the split of the shadow pass, and the character map's draws (see shadow_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_characters.h"

#include "close_up.h"
#include "pass_items.h"
#include "raster_states.h"
#include "scenery_age.h"
#include "shadow_switch.h"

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

static constexpr UINT MAP_SIZE = 4096; ///< Texels across, each of the two (32 MB).

/// What one of the two maps shows, and how it is drawn.
typedef struct {
    char name[16]; ///< For the log.
    float size_m; ///< How much ground it spans.
    /// Along its sides what it shows fades out over this much ground. A character reaching in there is in both the
    /// character map and the others: the close-up's shadow would end at the side in a line that moves with the player.
    float edge_m;
    float above_m; ///< How far above and below the player its depths reach.
    float below_m;
    bool held; ///< They are counted from a height that stays while the player jumps (wsmod_close_up_hold).
    bool flattened; ///< Casters past them are flattened onto its ends; false: they are cut away.
    /// The depth bias in place of the game's 8 steps of 1.8 cm, in this map's own steps (2.4 and 1.5 mm).
    INT depth_bias;
} MapKind;

/// The characters around the player, crisp, drawn every frame.
static constexpr MapKind CHARACTERS = {
        .name = "character", .size_m = 26.0f, .edge_m = 3.0f, .above_m = 80.0f, .below_m = 80.0f, .held = false,
        .flattened = true, .depth_bias = 3,
    };
/// The scenery around the player, and the characters farther off than the other map. What is more than above_m over the
/// player is cut away: under a tree's canopy hundreds of metres up, in the sun's way, the game's map holds nothing but
/// the canopy, and nothing below it had a shadow.
/// The cut stays at its height while the player jumps: a branch that came into the map with each jump hid what is below
/// it, whose shadow went away in a hard line.
/// (The filter fades out the shadow of what is high above the ground it shades, and of what is near the cut, so that
/// the cut does not show: SCENERY_HEIGHT_M and SCENERY_TOP_FADE_M.)
static constexpr MapKind SCENERY = {
        .name = "scenery", .size_m = 80.0f, .edge_m = 8.0f, .above_m = 25.0f, .below_m = 75.0f, .held = true,
        .flattened = false, .depth_bias = 10,
    };
/// How far what a character holds or wears may reach out of its box.
static constexpr float HELD_M = 1.0f;

/// The models' draw (FUN_1403283c0): the address their handler's vtable has. (Its bytes are not checked: by now they
/// may be parallel_draws' hook. An item whose handler has another address is left alone.)
static constexpr uint32_t MODEL_DRAW_RVA = 0x3283c0;
/// Where the model renderer keeps the matrix to clip space its draws use (row vectors, from view space).
static constexpr size_t RENDERER_TO_CLIP = 0x590;
/// Where the scene keeps the matrix from the world to clip space (the light's, while the shadow map is drawn).
static constexpr size_t SCENE_TO_CLIP = 0x5c0;
/// Where a model keeps its place in the world. (A character's box is loose: its middle moves by over a metre while the
/// character stands still.)
static constexpr size_t MODEL_PLACE = 0x80;
static constexpr size_t CHARACTER_NEXT = 0x448;

static bool g_on;
static ID3D11Device* g_device;
static ID3D11DeviceContext* g_immediate;

/// One of the two maps.
typedef struct {
    const MapKind* kind;
    ID3D11Texture2D* texture;
    ID3D11DepthStencilView* target;
    ID3D11ShaderResourceView* view;
    bool holds; ///< What it shows is in it.
    bool placed; ///< And it is looked up from the game's map as that is now.
    WSModCloseUp close_up; ///< In the clip space of the game's map as it is now.
    float used[4]; ///< Where in it anything was drawn, as uv: from [0], [1] to [2], [3].
    unsigned drawing; ///< How many times it was drawn.
} Map;

static Map g_characters = {.kind = &CHARACTERS};
static Map g_scenery = {.kind = &SCENERY};
static bool g_made; ///< Making them was tried,
static bool g_broken; ///< and failed.
static WSModSceneryAge g_scenery_age;
static float g_held_height = INFINITY; ///< What the scenery map's depths are counted from (MapKind's `held`).
static bool g_slow; ///< The frame rate has been low for a while: characters farther off stay out of the scenery map.
/// The top-left of the viewport the game draws its map through, as a part of its size.
static float g_drawn_at[2];

/// The characters' close-up for the pass being split, in its own clip space and in the game's map's.
static struct {
    WSModCloseUp close_up;
    WSModCloseUp in_map;
    float used[4]; ///< Where in the characters' map they are (Map's `used`).
} g_pass;

/// The matrix from the world to clip space the game's map was drawn with.
static float g_map_clip[4][4];
static bool g_map_clip_known;
/// Only what is around the player is being rendered, in a frame that uses the game's map again.
static bool g_alone;

static WSModPassItems g_items;
/// The items of the characters left out of the scenery map while g_slow.
static WSModPassItems g_farther;
/// The items of what flies, left out of the game's map while shadows show in the air: a lone bird drew a streak of
/// shade across the sky, in the beams (godrays). What is in our maps has its shadow on the ground all the same.
static WSModPassItems g_flyers;
/// Higher above the player than this it flies: people on the hills round a town stand 10 to 14 m up.
static constexpr float FLYING_M = 15.0f;

// while one of the maps is drawn: which (the recording threads read that, and it stays until they are done), what is
// bound for it, and what the game bound last
static const Map* g_drawing;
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

/// Makes a map: its depth texture, depth target and view.
///
/// @param map  The map.
/// @return False if one of them could not be made; what was is left for release_map.
static bool make_map(Map* map) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = MAP_SIZE, .Height = MAP_SIZE, .MipLevels = 1, .ArraySize = 1,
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
    return SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &map->texture)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilView(g_device, (ID3D11Resource*)map->texture, &target,
            &map->target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)map->texture, &view, &map->view));
}

/// Releases what make_map made.
///
/// @param map  The map.
static void release_map(Map* map) {
    WSMOD_RELEASE_CLEAR(map->view);
    WSMOD_RELEASE_CLEAR(map->target);
    WSMOD_RELEASE_CLEAR(map->texture);
}

/// Makes both maps, once.
///
/// @return False if one could not be made, now or before.
static bool have_maps() {
    if (g_made) {
        return !g_broken;
    }
    g_made = true;
    if (!make_map(&g_characters) || !make_map(&g_scenery)) {
        wsmod_log("shadows: could not make the maps of what is around the player; it stays in the game's");
        g_broken = true;
        release_map(&g_characters);
        release_map(&g_scenery);
        return false;
    }
    const Map* maps[] = {&g_characters, &g_scenery};
    for (size_t i = 0; i < sizeof maps / sizeof maps[0]; i++) {
        const MapKind* kind = maps[i]->kind;
        wsmod_log("shadows: made the %s map, %ux%u over %.0f m around the player: %.1f mm of ground a texel",
                  kind->name, MAP_SIZE, MAP_SIZE, (double)kind->size_m,
                  1000.0 * (double)kind->size_m / (double)MAP_SIZE);
    }
    return true;
}

/// Reads where the player stands.
///
/// @param at  Receives it, in the world.
/// @return False if there is no player.
static bool player_place(float at[3]) {
    const uint8_t* player = wsmod_scene_view_player();
    const uint8_t* body = player ? pointer_at(player + WSMOD_CHARACTER_MODEL) : nullptr;
    if (!body) {
        return false;
    }
    memcpy(at, body + MODEL_PLACE, 3 * sizeof(float));
    return true;
}

/// Places a map's close-up around the player, for the matrix the scene has now.
///
/// @param kind      The map's kind.
/// @param to_clip   The scene's matrix from the world to the light's clip space.
/// @param close_up  Receives the close-up, in that clip space.
/// @param in_map    Receives it in the clip space of the game's map as it is now.
/// @return False if there is no player or its place cannot be used.
static bool place(const MapKind* kind, const float to_clip[4][4], WSModCloseUp* close_up, WSModCloseUp* in_map) {
    float at[3];
    if (!player_place(at)) {
        return false;
    }
    float rise = 0.0f; // of the height the depths are counted from, over the player (the sides follow the player)
    if (kind->held) {
        g_held_height = wsmod_close_up_hold(at[1], g_held_height);
        rise = g_held_height - at[1];
    }
    if (!wsmod_close_up_place(to_clip, at, kind->size_m, kind->above_m + rise, kind->below_m - rise, MAP_SIZE,
                              close_up)) {
        return false;
    }
    *in_map = *close_up;
    return !g_alone || wsmod_close_up_rebase(in_map, to_clip, g_map_clip, at);
}

/// Places the characters' close-up, and lists the characters in it as the models wanted from the pass, and those that
/// fly (g_flyers).
///
/// @param scene    The world's scene, while its shadow map is drawn.
/// @param to_clip  Its matrix from the world to the light's clip space.
/// @return False if there is no player or its place cannot be used: nothing is taken out of the pass.
static bool find_characters(const uint8_t* scene, const float to_clip[4][4]) {
    g_items.model_count = 0;
    g_flyers.model_count = 0;
    if (!place(&CHARACTERS, to_clip, &g_pass.close_up, &g_pass.in_map)) {
        return false;
    }
    constexpr float edge = CHARACTERS.edge_m / CHARACTERS.size_m;
    constexpr float nothing[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    memcpy(g_pass.used, nothing, sizeof g_pass.used);
    float at[3];
    const bool leave_out_flyers = !g_alone && wsmod_scene_view_air_distance() > 0.0f && player_place(at);
    const uint8_t* next;
    for (const uint8_t* character = pointer_at(scene + WSMOD_CHARACTER_LIST);
         character && g_items.model_count < WSMOD_PASS_ITEMS_MODELS; character = next) {
        next = pointer_at(character + CHARACTER_NEXT);
        float min[3];
        float max[3];
        if (!wsmod_character_box(character, HELD_M, min, max)) {
            continue;
        }
        if (leave_out_flyers && min[1] - at[1] > FLYING_M && g_flyers.model_count < WSMOD_PASS_ITEMS_MODELS) {
            const WSModPassItemsModel flyer = {
                    .model = pointer_at(character + WSMOD_CHARACTER_MODEL), .only_later = true,
                };
            g_flyers.models[g_flyers.model_count] = flyer;
            g_flyers.model_count++;
        }
        const WSModCloseUpFit fit = wsmod_close_up_fit(&g_pass.close_up, to_clip, min, max, edge);
        if (fit == WSMOD_CLOSE_UP_OUTSIDE) {
            continue;
        }
        const uint8_t* model = pointer_at(character + WSMOD_CHARACTER_MODEL);
        const WSModPassItemsModel wanted = {.model = model, .only_later = fit == WSMOD_CLOSE_UP_INSIDE};
        g_items.models[g_items.model_count] = wanted;
        wsmod_close_up_use(&g_pass.close_up, to_clip, min, max, HELD_M, g_pass.used);
        g_items.model_count++;
    }
    return g_items.model_count > 0;
}

/// Takes the characters not wholly in the character map out of the pass, which is about to be drawn into the scenery
/// map: wsmod_pass_items_give_back after it.
///
/// @param scene  The world's scene.
/// @param head   Where the pass's list starts.
/// @param mask   Which items are drawn.
static void leave_out_farther(const uint8_t* scene, uint8_t* const* head, const uint32_t mask) {
    // (what lies wholly in the character map was taken out before: its items have no mask now, and are not noted)
    g_farther.model_count = 0;
    const uint8_t* next;
    for (const uint8_t* character = pointer_at(scene + WSMOD_CHARACTER_LIST);
         character && g_farther.model_count < WSMOD_PASS_ITEMS_MODELS; character = next) {
        next = pointer_at(character + CHARACTER_NEXT);
        const uint8_t* model = pointer_at(character + WSMOD_CHARACTER_MODEL);
        if (model) {
            const WSModPassItemsModel wanted = {.model = model, .only_later = true};
            g_farther.models[g_farther.model_count] = wanted;
            g_farther.model_count++;
        }
    }
    wsmod_pass_items_take(&g_farther, head, mask, wsmod_game_image_rva_to_ptr(MODEL_DRAW_RVA, 1));
}

/// Remembers the targets bound now as the game's, in place of those remembered before, and binds the map being
/// drawn.
///
/// @param c  The immediate context.
static void take_targets(ID3D11DeviceContext* c) {
    for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        WSMOD_RELEASE_CLEAR(g_game_targets[i]);
    }
    WSMOD_RELEASE_CLEAR(g_game_depth);
    ID3D11DeviceContext_OMGetRenderTargets(c, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, g_game_targets, &g_game_depth);
    wsmod_d3d11_set_targets(c, 0, nullptr, g_drawing->target);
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
    if (u == g_drawn_at[0] && v == g_drawn_at[1]) {
        return;
    }
    g_drawn_at[0] = u;
    g_drawn_at[1] = v;
    wsmod_log("shadows: the game draws its shadow map %.2f, %.2f texels in, of %.0f; our maps' lookups allow "
              "for it", (double)game->TopLeftX, (double)game->TopLeftY, (double)game->Width);
}

/// Draws the pass's list through a close-up into one of our maps: the scenery's as the game's map is drawn, on several
/// threads if a feature does that; the few characters' with the game's runner.
///
/// @param map       The map.
/// @param close_up  Its close-up, in the clip space the scene has now.
/// @param queue     The render queue, its list for the pass holding only what goes in.
/// @param pass   The pass.
/// @param mask   Which items are drawn.
static void draw_map(const Map* map, const WSModCloseUp* close_up, void* queue, const int32_t pass,
                     const uint32_t mask) {
    ID3D11DeviceContext* c = g_immediate;
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &g_game_viewport);
    ID3D11DeviceContext_RSGetState(c, &g_game_raster);
    g_our_raster = nullptr;

    g_drawing = map;
    take_targets(c);
    ID3D11DeviceContext_ClearDepthStencilView(c, map->target, D3D11_CLEAR_DEPTH, wsmod_shadow_filter_far_depth(), 0);
    float game_matrix[4][4];
    float matrix[4][4];
    memcpy(game_matrix, g_items.renderer + RENDERER_TO_CLIP, sizeof game_matrix);
    memcpy(matrix, game_matrix, sizeof matrix);
    wsmod_close_up_apply(close_up, matrix);
    memcpy(g_items.renderer + RENDERER_TO_CLIP, matrix, sizeof matrix);
    if (map == &g_scenery) {
        (void)wsmod_pass_run_shadows_unsorted(queue, pass, mask);
        g_drawing = nullptr; // (where the game draws is not kept: it binds its viewport in the recordings, unseen here)
    }
    else {
        (void)wsmod_pass_run_game_unsorted(queue, pass, mask);
        g_drawing = nullptr;
        keep_drawn_at();
    }
    memcpy(g_items.renderer + RENDERER_TO_CLIP, game_matrix, sizeof game_matrix);

    // what the game bound last, since it keeps track of that and binds nothing twice
    give_targets_back(c);
    ID3D11DeviceContext_RSSetViewports(c, 1, &g_game_viewport);
    ID3D11DeviceContext_RSSetState(c, g_game_raster);
    WSMOD_RELEASE_CLEAR(g_game_raster);
}

/// Draws what is left of the pass, the characters of the other map taken out, into the scenery map.
///
/// @param queue    The render queue.
/// @param pass     The pass.
/// @param mask     Which items are drawn.
/// @param to_clip  The scene's matrix from the world to the light's clip space.
static void draw_scenery(void* queue, const int32_t pass, const uint32_t mask, const float to_clip[4][4]) {
    WSModCloseUp close_up;
    WSModCloseUp in_map;
    if (!place(&SCENERY, to_clip, &close_up, &in_map)) {
        return;
    }
    draw_map(&g_scenery, &close_up, queue, pass, mask);
    g_scenery.holds = true;
    g_scenery.placed = true;
    g_scenery.close_up = in_map;
    constexpr float everywhere[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    memcpy(g_scenery.used, everywhere, sizeof g_scenery.used);
    g_scenery.drawing++;
    wsmod_scenery_age_drawn(&g_scenery_age, GetTickCount64());
}

/// Logs that something flying was left out, the first time.
static void note_flyers() {
    static bool said;
    if (!said && g_flyers.item_count > 0) {
        said = true;
        wsmod_log("shadows: what flies more than %.0f m above the player casts no shadow in the air",
                  (double)FLYING_M);
    }
}

/// Before the world's shadow map's pass: takes the characters around the player out of it, if the filter that reads
/// their own map works. When only what is around the player is rendered, the rest goes into the scenery map: the game's
/// stays as it is.
///
/// @param queue  The render queue.
/// @param pass   The pass: its list is the queue's head for it.
/// @param mask   Which items are drawn.
/// @return Whether the rest of the pass is drawn.
static bool before_pass(void* queue, const int32_t pass, const uint32_t mask) {
    const bool draw_rest = !g_alone;
    g_items.item_count = 0;
    g_flyers.item_count = 0;
    const uint8_t* scene = wsmod_scene_view_world();
    if (!g_device || !scene || (!g_alone && !wsmod_scene_view_shadow_camera(scene))) {
        return draw_rest;
    }
    float to_clip[4][4];
    memcpy(to_clip, scene + SCENE_TO_CLIP, sizeof to_clip);
    if (!g_alone) {
        // the game's map is drawn anew, placed again: what the scenery map holds is looked up from the new one
        const bool too_old = wsmod_scenery_age_map_drawn(&g_scenery_age, GetTickCount64());
        float at[3];
        g_scenery.holds = g_scenery.holds && !too_old && !wsmod_shadow_switch_off() && player_place(at) &&
            wsmod_close_up_rebase(&g_scenery.close_up, g_map_clip, to_clip, at);
        g_scenery.placed = true;
        memcpy(g_map_clip, to_clip, sizeof g_map_clip);
        g_map_clip_known = true;
    }
    if (wsmod_shadow_switch_off() || !wsmod_shadow_filter_works() || !have_maps()) {
        return draw_rest;
    }
    uint8_t* const* head = (uint8_t* const*)queue + pass;
    if (find_characters(scene, to_clip)) {
        wsmod_pass_items_take(&g_items, head, mask, wsmod_game_image_rva_to_ptr(MODEL_DRAW_RVA, 1));
    }
    if (g_flyers.model_count > 0) {
        // (those wholly in the characters' map were taken out just now, and are not noted)
        wsmod_pass_items_take(&g_flyers, head, mask, wsmod_game_image_rva_to_ptr(MODEL_DRAW_RVA, 1));
        note_flyers();
    }
    if (g_alone && g_items.renderer) {
        if (g_slow) {
            leave_out_farther(scene, head, mask);
        }
        draw_scenery(queue, pass, mask, to_clip);
        wsmod_pass_items_give_back(&g_farther);
    }
    return draw_rest;
}

/// After the pass: the characters drawn, and its list made what it was. With none to draw the map holds what it did:
/// when they alone are rendered, the last frame's.
///
/// @param queue  The render queue.
/// @param pass   The pass.
/// @param mask   Which items are drawn.
static void after_pass(void* queue, const int32_t pass, const uint32_t mask) {
    wsmod_pass_items_give_back(&g_flyers);
    if (g_items.item_count == 0) {
        return;
    }
    uint8_t** head = (uint8_t**)queue + pass;
    wsmod_pass_items_only(&g_items, head);
    draw_map(&g_characters, &g_pass.close_up, queue, pass, mask);
    wsmod_pass_items_put_back(&g_items, head);
    g_characters.holds = true;
    g_characters.placed = true;
    g_characters.close_up = g_pass.in_map;
    memcpy(g_characters.used, g_pass.used, sizeof g_characters.used);
    g_characters.drawing++;
}

/// Before a frame that uses the game's map again: what is around the player is rendered, if the map can be kept
/// from the game's clear and it holds them.
///
/// @param scene    Unused.
/// @param at       Receives where the player is.
/// @param reach_m  Receives half the scenery map's width.
/// @return False to leave our maps as they were last drawn.
static bool characters_begin([[maybe_unused]] const uint8_t* scene, float at[3], float* reach_m) {
    const uint8_t* player = wsmod_scene_view_player();
    const uint8_t* body = player ? pointer_at(player + WSMOD_CHARACTER_MODEL) : nullptr;
    if (!body || !g_device || wsmod_shadow_switch_off() || !g_characters.holds || !g_map_clip_known ||
        !wsmod_d3d11_clear_depth_hooked()) {
        return false;
    }
    memcpy(at, body + MODEL_PLACE, 3 * sizeof(float));
    *reach_m = SCENERY.size_m * 0.5f;
    g_alone = true;
    return true;
}

/// After it.
static void characters_end() {
    g_alone = false;
}

/// Before the game's shadow map is rendered: one drawn anew lies elsewhere. The scenery map is looked up from the new
/// one in before_pass, which does not come when nothing casts a shadow: the last trees' shadows slid over a bare plain
/// with the camera.
///
/// @param rendered  Whether it is drawn anew.
static void map_starts(const bool rendered) {
    g_scenery.placed = g_scenery.placed && !rendered;
}

/// Checks the scene's code, then asks to split the pass (which checks the runner's).
void wsmod_shadow_characters_install() {
    if (!wsmod_scene_view_known()) {
        wsmod_log("shadows: the scene's code is not the build this knows; the characters stay in the game's map");
        return;
    }
    const WSModShadowPassSplit split = {.before = before_pass, .after = after_pass};
    if (!wsmod_scene_view_watch_shadows(map_starts) || !wsmod_pass_run_split_shadows(&split)) {
        wsmod_log("shadows: the shadow map's pass cannot be split; the characters stay in the game's map");
        return;
    }
    g_on = true;
    const WSModShadowCharactersRender render = {.begins = characters_begin, .ends = characters_end};
    if (!wsmod_scene_view_render_characters(&render)) {
        wsmod_log("shadows: the characters' shadows are drawn only as often as the map");
    }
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
    g_characters.holds = false;
    g_scenery.holds = false;
    g_device = nullptr;
}

/// Until its characters are drawn. (The scenery's stays: before_pass has it looked up from the new map.)
void wsmod_shadow_characters_map_bound() {
    g_characters.holds = false;
}

/// g_drawing.
bool wsmod_shadow_characters_drawing() {
    return g_drawing != nullptr;
}

/// By the map's age, if such a frame could draw it (characters_begin).
WSModShadowReuseWish wsmod_shadow_characters_wish() {
    const bool could = g_on && g_characters.holds;
    return could ? wsmod_scenery_age_wish(&g_scenery_age, GetTickCount64()) : WSMOD_SHADOW_REUSE_AS_USUAL;
}

/// Keeps both.
void wsmod_shadow_characters_answered(const bool wished, const bool slow) {
    g_slow = slow;
    if (wished) {
        wsmod_scenery_age_given(&g_scenery_age, GetTickCount64());
    }
}

/// The viewport of either map.
static constexpr D3D11_VIEWPORT MAP_VIEWPORT = {
        .Width = (FLOAT)MAP_SIZE, .Height = (FLOAT)MAP_SIZE, .MaxDepth = 1.0f,
    };

/// Whether the map being drawn is a context's depth target.
///
/// @param c  The context.
/// @return True if it is.
static bool map_bound(ID3D11DeviceContext* c) {
    ID3D11DepthStencilView* depth = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, 0, nullptr, &depth);
    const bool bound = depth == g_drawing->target;
    WSMOD_RELEASE(depth);
    return bound;
}

/// Binds the map's own state in place of one of the game's: with its depth bias, no scissor, and casters flattened as
/// the map wants them.
///
/// @param c     The context.
/// @param game  The game's state.
/// @return Ours, identity only (the context keeps it while it is bound); nullptr if it could not be made: the game's
///         stays.
static ID3D11RasterizerState* bind_our_raster(ID3D11DeviceContext* c, ID3D11RasterizerState* game) {
    D3D11_RASTERIZER_DESC desc;
    ID3D11RasterizerState_GetDesc(game, &desc);
    const MapKind* kind = g_drawing->kind;
    const WSModRasterChange change = {
            .depth_bias = desc.DepthBias > 0 ? kind->depth_bias : 0, .flattened = kind->flattened,
        };
    ID3D11RasterizerState* ours = wsmod_raster_states_get(g_device, game, change);
    if (ours) {
        ID3D11DeviceContext_RSSetState(c, ours);
        ID3D11RasterizerState_Release(ours);
    }
    return ours;
}

/// Whatever is bound that is not ours, the game bound since: remembered, then ours bound over it. The targets too: the
/// game keeps a change of targets until its next draw (FUN_140279560), and with the characters alone rendered that is
/// the first of theirs, which would draw them into the game's map.
void wsmod_shadow_characters_before_draw(ID3D11DeviceContext* c) {
    if (!map_bound(c)) {
        take_targets(c);
    }
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &viewport);
    if (memcmp(&viewport, &MAP_VIEWPORT, sizeof viewport) != 0) {
        g_game_viewport = viewport;
        ID3D11DeviceContext_RSSetViewports(c, 1, &MAP_VIEWPORT);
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
    g_our_raster = bind_our_raster(c, raster);
}

/// As before_draw, with nothing remembered. The copies of the renderer that draw here start with the change of targets
/// the game's still keeps for its next draw, so each binds the game's map at its first.
void wsmod_shadow_characters_before_recorded_draw(ID3D11DeviceContext* c, ID3D11RasterizerState** ours) {
    if (!map_bound(c)) {
        wsmod_d3d11_set_targets(c, 0, nullptr, g_drawing->target);
    }
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &viewport);
    if (memcmp(&viewport, &MAP_VIEWPORT, sizeof viewport) != 0) {
        ID3D11DeviceContext_RSSetViewports(c, 1, &MAP_VIEWPORT);
    }
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(c, &raster);
    if (raster && !(ours && raster == *ours)) {
        ID3D11RasterizerState* bound = bind_our_raster(c, raster);
        if (ours) {
            *ours = bound;
        }
    }
    WSMOD_RELEASE(raster);
}

/// A map's lookup, for the filter: its view only while it holds something.
///
/// @param map  The map.
/// @return How the filter reads it.
static WSModShadowFilterMap for_filter(const Map* map) {
    WSModShadowFilterMap with = {};
    if (!g_on || !map->holds || !map->placed) {
        return with;
    }
    with.view = map->view;
    wsmod_close_up_lookup(&map->close_up, g_drawn_at, with.window, with.depth);
    with.window[3] = map->kind->size_m / map->kind->edge_m;
    with.size_m = map->kind->size_m;
    memcpy(with.used, map->used, sizeof with.used);
    with.drawing = map->drawing;
    return with;
}

/// Both maps' lookups.
WSModShadowFilterMaps wsmod_shadow_characters_for_filter() {
    const WSModShadowFilterMaps with = {
            .characters = for_filter(&g_characters), .scenery = for_filter(&g_scenery),
        };
    return with;
}
