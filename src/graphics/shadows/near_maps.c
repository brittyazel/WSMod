// near_maps.c - the maps' textures, their places and whether they are used (see near_maps.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "near_maps.h"

#include "reuse_rule.h"
#include "shadow_sizes.h"
#include "shadow_switch.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"

#include <math.h>
#include <string.h>

/// The characters around the player, crisp, drawn every frame.
static constexpr WSModNearMapKind CHARACTERS = {
        .name = "character", .size_m = 26.0f, .edge_m = 3.0f, .above_m = 80.0f, .below_m = 80.0f, .held = false,
        .flattened = true, .depth_bias = 3,
    };
/// The scenery around the player, and the characters farther off than the other map. What is more than above_m over the
/// player is cut away: under a tree's canopy hundreds of metres up, in the sun's way, the game's map holds nothing but
/// the canopy, and nothing below it had a shadow.
/// The cut stays at its height while the player jumps: a branch that came into the map with each jump hid what is below
/// it, whose shadow went away in a hard line.
/// (The filter fades out the shadow of what is high above the ground it shades, and of what is near the cut, so that
/// the cut does not show: shadow_sizes.h, and SCENERY_TOP_FADE_M in shadow_filter.hlsl.)
static constexpr WSModNearMapKind SCENERY = {
        .name = "scenery", .size_m = 80.0f, .edge_m = 8.0f, .above_m = WSMOD_SCENERY_ABOVE_M, .below_m = 75.0f,
        .held = true,
        .flattened = false, .depth_bias = 10,
    };
/// The scenery map is drawn in the frames that use the game's again, and reuse_rule lets no more than this many in a
/// row draw the game's. After more there are none (the reuse is switched off, or nothing near the player casts a
/// shadow): what it holds is forgotten then, or its shadows would stay where the player was.
static constexpr unsigned SCENERY_MOST_MAPS = WSMOD_SHADOW_REUSE_MOST_FOR_CAMERA + 2;

static ID3D11Device* g_device;

/// One of the two maps.
typedef struct {
    const WSModNearMapKind* kind;
    ID3D11Texture2D* texture;
    ID3D11DepthStencilView* target;
    ID3D11ShaderResourceView* view;
    bool holds; ///< What it shows is in it.
    bool placed; ///< And it is looked up from the game's map as that is now.
    WSModCloseUp close_up; ///< In the clip space of the game's map as it is now.
    float used[4]; ///< Where in it anything was drawn, as uv: from [0], [1] to [2], [3].
    unsigned drawing; ///< How many times it was drawn.
} Map;

static Map g_maps[WSMOD_NEAR_MAPS] = {
        [WSMOD_NEAR_CHARACTERS] = {.kind = &CHARACTERS}, [WSMOD_NEAR_SCENERY] = {.kind = &SCENERY},
    };
static bool g_made; ///< Making them was tried,
static bool g_broken; ///< and failed.
static unsigned g_maps_since; ///< How often the game drew its own map since the scenery map was drawn.
static float g_held_height = INFINITY; ///< What the scenery map's depths are counted from (the kind's `held`).
/// The top-left of the viewport the game draws its map through, as a part of its size.
static float g_drawn_at[2];

/// The matrix from the world to clip space the game's map was drawn with.
static float g_map_clip[4][4];
static bool g_map_clip_known; ///< It is that of the map as it is now.

/// Keeps it.
void wsmod_near_maps_device_made(ID3D11Device* device) {
    g_device = device;
}

/// Neither holds anything.
void wsmod_near_maps_device_lost() {
    g_maps[WSMOD_NEAR_CHARACTERS].holds = false;
    g_maps[WSMOD_NEAR_SCENERY].holds = false;
    g_device = nullptr;
}

/// Makes a map: its depth texture, depth target and view.
///
/// @param map  The map.
/// @return False if one of them could not be made; what was is left for release_map.
static bool make_map(Map* map) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = WSMOD_NEAR_MAP_TEXELS, .Height = WSMOD_NEAR_MAP_TEXELS, .MipLevels = 1, .ArraySize = 1,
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

/// Makes both, once.
bool wsmod_near_maps_ready() {
    if (g_made) {
        return !g_broken;
    }
    g_made = true;
    if (!make_map(&g_maps[WSMOD_NEAR_CHARACTERS]) || !make_map(&g_maps[WSMOD_NEAR_SCENERY])) {
        wsmod_log("shadows: could not make the maps of what is around the player; it stays in the game's");
        g_broken = true;
        release_map(&g_maps[WSMOD_NEAR_CHARACTERS]);
        release_map(&g_maps[WSMOD_NEAR_SCENERY]);
        return false;
    }
    for (int i = 0; i < WSMOD_NEAR_MAPS; i++) {
        const WSModNearMapKind* kind = g_maps[i].kind;
        wsmod_log("shadows: made the %s map, %ux%u over %.0f m around the player: %.1f mm of ground a texel",
                  kind->name, WSMOD_NEAR_MAP_TEXELS, WSMOD_NEAR_MAP_TEXELS, (double)kind->size_m,
                  1000.0 * (double)kind->size_m / (double)WSMOD_NEAR_MAP_TEXELS);
    }
    return true;
}

/// g_broken.
bool wsmod_near_maps_broken() {
    return g_broken;
}

/// The constant.
const WSModNearMapKind* wsmod_near_maps_kind(const WSModNearMap map) {
    return g_maps[map].kind;
}

/// The map's.
ID3D11DepthStencilView* wsmod_near_maps_target(const WSModNearMap map) {
    return g_maps[map].target;
}

/// Neither the scenery map's place nor the game's map's is known until wsmod_near_maps_games_placed.
void wsmod_near_maps_games_starts(const bool rendered) {
    g_maps[WSMOD_NEAR_SCENERY].placed = g_maps[WSMOD_NEAR_SCENERY].placed && !rendered;
    g_map_clip_known = g_map_clip_known && !rendered;
}

/// Rebases the scenery map's close-up, or forgets it, and keeps the matrix.
void wsmod_near_maps_games_placed(const float to_clip[4][4]) {
    Map* scenery = &g_maps[WSMOD_NEAR_SCENERY];
    const bool too_old = ++g_maps_since > SCENERY_MOST_MAPS;
    float at[3];
    scenery->holds = scenery->holds && !too_old && !wsmod_shadow_switch_off() && wsmod_world_player_place(at) &&
        wsmod_close_up_rebase(&scenery->close_up, g_map_clip, to_clip, at);
    scenery->placed = true;
    memcpy(g_map_clip, to_clip, sizeof g_map_clip);
    g_map_clip_known = true;
}

/// The characters'.
void wsmod_near_maps_games_bound() {
    g_maps[WSMOD_NEAR_CHARACTERS].holds = false;
}

/// g_map_clip_known.
bool wsmod_near_maps_games_known() {
    return g_map_clip_known;
}

/// Keeps its top-left as a part of its size; logs a new one.
void wsmod_near_maps_games_viewport(const D3D11_VIEWPORT* game) {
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

/// The held height first, for a map that has one; then the close-up, in both clip spaces.
bool wsmod_near_maps_place(const WSModNearMap map, const float to_clip[4][4], const bool again, WSModNearPlace* place) {
    const WSModNearMapKind* kind = g_maps[map].kind;
    float at[3];
    if (!wsmod_world_player_place(at)) {
        return false;
    }
    float rise = 0.0f; // of the height the depths are counted from, over the player (the sides follow the player)
    if (kind->held) {
        g_held_height = wsmod_close_up_hold(at[1], g_held_height);
        rise = g_held_height - at[1];
    }
    if (!wsmod_close_up_place(to_clip, at, kind->size_m, kind->above_m + rise, kind->below_m - rise,
                              WSMOD_NEAR_MAP_TEXELS, &place->close_up)) {
        return false;
    }
    place->in_map = place->close_up;
    return !again || wsmod_close_up_rebase(&place->in_map, to_clip, g_map_clip, at);
}

/// Another drawing of it; the scenery's starts to age.
void wsmod_near_maps_drawn(const WSModNearMap map, const WSModNearPlace* place, const float used[4]) {
    Map* drawn = &g_maps[map];
    drawn->holds = true;
    drawn->placed = true;
    drawn->close_up = place->in_map;
    memcpy(drawn->used, used, sizeof drawn->used);
    drawn->drawing++;
    if (map == WSMOD_NEAR_SCENERY) {
        g_maps_since = 0;
    }
}

/// It holds nothing.
void wsmod_near_maps_forget(const WSModNearMap map) {
    g_maps[map].holds = false;
}

/// Its view only while it holds something.
WSModShadowFilterMap wsmod_near_maps_lookup(const WSModNearMap id) {
    const Map* map = &g_maps[id];
    WSModShadowFilterMap with = {};
    if (!map->holds || !map->placed) {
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
