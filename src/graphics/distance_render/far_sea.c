// far_sea.c - see far_sea.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_sea.h"

#include "far_camera.h"
#include "sea_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/predication.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/game/image.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/square_layout.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// FUN_140363090 and FUN_1403638c0: a scene's water, first how far away it is, then its surface (the thread that
/// renders, once a picture each, from FUN_14035ff70).
///
/// @param scene  The scene.
/// @return An HRESULT.
typedef uint64_t DrawWater(uint8_t* scene);
static constexpr uint32_t DRAW_DISTANCE_RVA = 0x363090;
#define DRAW_DISTANCE_START "48 89 5C 24 18 56 57 41 55 41 56 41 57 48 83 EC 50 4C 8D B1 B8 12 00 00 48 8B F1"
static constexpr uint32_t DRAW_SURFACE_RVA = 0x3638c0;
#define DRAW_SURFACE_START "40 53 48 83 EC 60 48 83 B9 C0 12 00 00 00 48 8B D9 75 12 48 83 B9 D8 12 00 00 00"

/// Where a scene has the squares in view (a pointer to the first), the squares whose sea it draws in this picture (an
/// array of pointers, and how many), what the sea is like (a pointer; nullptr: the usual), and whether the camera is
/// under water (an int).
static constexpr size_t SCENE_SQUARES = 0x920;
static constexpr size_t SCENE_SEA_SQUARES = 0x12d0;
static constexpr size_t SCENE_SEA_COUNT = 0x12d8;
static constexpr size_t SCENE_SEA_LOOK = 0x12c8;
static constexpr size_t SCENE_UNDER_WATER = 0x10f0;
/// And all the squares it has loaded: pointers, row by row, by the remainders of their row and column; the first column
/// and row and those after the last; how many columns and rows there is room for.
static constexpr size_t SCENE_LOADED = 0x8e0;
static constexpr size_t SCENE_LOADED_BOUNDS = 0x88c;
static constexpr size_t SCENE_LOADED_ROOM = 0x89c;
/// Which of the kinds of water there are it is, in what the sea is like (a uint32_t).
static constexpr size_t LOOK_KIND = 0x24;

/// What the game reads of a square to draw its sea: the scene; its column and row (from the west and the north, the
/// middle of the world is WSMOD_SEA_MIDDLE_CELL); its record in the map file; whether it has the sea; the four kinds of
/// wave, nullptr for none, and after them three pictures of how much of each there is and of its tint; the box it
/// tests, with the middle and the radius of a ball around it; and the next square in view.
static constexpr size_t SQUARE_SCENE = 0x00;
static constexpr size_t SQUARE_COLUMN = 0x08;
static constexpr size_t SQUARE_RECORD = 0x10;
static constexpr size_t SQUARE_HAS_SEA = 0x460;
static constexpr size_t SQUARE_WAVES = 0x468;
static constexpr size_t SQUARE_PICTURES = 0x488;
static constexpr size_t SQUARE_BOX = 0x4a0;
static constexpr size_t SQUARE_NEXT = 0x590;
static constexpr size_t SQUARE_BYTES = 0x600;
static constexpr size_t LISTS_BYTES = 0x100; ///< More than any of its lists begins at.
static constexpr size_t WAVES_AND_PICTURES_SIZE = 7 * sizeof(void*);
static constexpr size_t PICTURES = 3;
/// Its kinds of wave, a bit for each, when it has all four.
static constexpr uint32_t ALL_KINDS = (1 << WSMOD_CELL_WAVES) - 1;
/// What the game gives a square whose record has no waves: the first kind, and none of that in its pictures. With waves
/// of its own a square has more than one kind.
static constexpr uint32_t NO_WAVES = 1;

/// The registers of sea.hlsl. None of the game's shaders use them.
static constexpr UINT SEA_SLOT = 10;
static constexpr UINT CELLS_SLOT = 17;
/// Where the game's fog has the picture of how far away the first solid thing is.
static constexpr UINT FOG_REACH_SLOT = 3;
/// Where OceanPS has the two pictures of how much of each kind of wave there is, one after the other, and their tint.
static constexpr UINT MIX_SLOT = 8;
static constexpr UINT TINT_SLOT = 15;
/// The game marks the water's pixels in the stencil by the first of these. The second is ours, beside it: three bits
/// that say what kind of solid thing is there, by which the lamps go. No bit is free, but of these the game sets one at
/// most: the ground has 0x08, a model 0x10, 0x20 or none, and each takes the others away. Water over one keeps it.
static constexpr UINT8 WATER_MARK = 0x04;
static constexpr UINT8 FAR_MARK = 0x08 | 0x10 | 0x20;
static constexpr UINT8 BOTH_MARKS = WATER_MARK | FAR_MARK;

/// sea.hlsl's cbuffer Sea.
typedef struct {
    float first_cell[4];
} SeaConstants;

static DrawWater draw_distance_detour;
static DrawWater draw_surface_detour;
static DrawWater* g_real_draw_distance;
static DrawWater* g_real_draw_surface;

static ID3D11DeviceContext* g_context; ///< The game's immediate context; nullptr: nothing can be drawn.
static ID3D11DeviceContext1* g_context1;
static WSModD3D11Fullscreen g_fullscreen;
static ID3D11PixelShader* g_distance_pixel;
static ID3D11PixelShader* g_land_pixel;
static ID3D11PixelShader* g_hidden_pixel;
static ID3D11VertexShader* g_surface_vertex;
static ID3D11Buffer* g_camera_buffer; ///< far_view.hlsl's cbuffer Far, of which only the camera is filled in.
static ID3D11Buffer* g_sea_buffer;
static ID3D11Texture2D* g_cells;
static ID3D11ShaderResourceView* g_cells_view;
static ID3D11DepthStencilState* g_mark; ///< Marks what the game has not, where nothing of the world is nearer.
static ID3D11DepthStencilState* g_unmark; ///< Takes our marks away.
static ID3D11DepthStencilState* g_marked; ///< Draws only where our marks are, and writes the depth.

static ID3D11Texture2D* g_shares; ///< How much of each kind of wave there is, cell by cell (WSModSeaShares).
static ID3D11ShaderResourceView* g_shares_view;
static ID3D11ShaderResourceView* g_no_waves;
static ID3D11ShaderResourceView* g_no_change;
static ID3D11ShaderResourceView* g_no_tint;
static ID3D11SamplerState* g_smooth;

static WSModSeaMap g_map;
alignas(16) static uint8_t g_square[SQUARE_BYTES]; ///< The square put on the scene's list.
/// The lists of what stands on it: all empty. The game's jobs that list what is in view, FUN_14035b640 and
/// FUN_14035b910, can still go through the scene's squares meanwhile, and look into each one's lists unasked.
alignas(16) static const uint8_t g_no_lists[LISTS_BYTES];
static const uint8_t* g_waves; ///< The square of the game's whose waves it has; nullptr: none yet.
static uint32_t g_kinds; ///< Which kinds of wave that has, a bit for each; NO_WAVES: it has none.
static int32_t g_waves_at[2]; ///< Its column and row: the game uses a square's memory again for others.

/// The game's squares in view whose sea has no waves, as many as it can have loaded and more: flat among the others, or
/// black without flat_water. The game's own haze hid them.
#define MOST_BARE 4096
static uint8_t* g_bare[MOST_BARE];
static size_t g_bare_count;

static bool g_on;
static const uint8_t* g_drawn; ///< The scene in whose picture the far sea is; nullptr: in none.
static ID3D11Texture2D* g_reach; ///< The game's picture of how far away the first solid thing is.
static ID3D11RenderTargetView* g_reach_target;
static ID3D11ShaderResourceView* g_distance; ///< Its picture of how far away the sea is.
static ID3D11DepthStencilView* g_marks; ///< The world's depth, as the game binds it to mark the water.

/// Asks whether a box is hidden (see WSModSeaView).
///
/// @param scene  The scene.
/// @param min    The box's smallest corner.
/// @param max    Its largest.
/// @return True if so.
static bool box_hidden(const void* scene, const float min[3], const float max[3]) {
    return wsmod_scene_view_box_hidden(scene, min, max);
}

/// Reads a pointer of the game's.
///
/// @param at  Where it is.
/// @return It.
static uint8_t* pointer_at(const uint8_t* at) {
    uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Whether a square of the game's has all its pictures.
///
/// @param square  The square.
/// @return True if so.
static bool has_pictures(const uint8_t* square) {
    for (size_t i = 0; i < PICTURES; i++) {
        if (!pointer_at(square + SQUARE_PICTURES + i * sizeof(void*))) {
            return false;
        }
    }
    return true;
}

/// Whether the square whose waves were taken last is still loaded, in the same place.
///
/// @param scene  The scene.
/// @return True if so.
static bool still_has_waves(const uint8_t* scene) {
    int32_t bounds[4];
    int32_t room[2];
    memcpy(bounds, scene + SCENE_LOADED_BOUNDS, sizeof bounds);
    memcpy(room, scene + SCENE_LOADED_ROOM, sizeof room);
    const uint8_t* loaded = pointer_at(scene + SCENE_LOADED);
    const int32_t column = g_waves_at[0];
    const int32_t row = g_waves_at[1];
    if (!g_waves || !loaded || room[0] <= 0 || room[1] <= 0 || column < bounds[0] || row < bounds[1] ||
        column >= bounds[2] || row >= bounds[3] || column < 0 || row < 0) {
        return false;
    }
    const size_t place = (size_t)(row % room[1]) * (size_t)room[0] + (size_t)(column % room[0]);
    if (pointer_at(loaded + place * sizeof(void*)) != g_waves) {
        return false;
    }
    int32_t at[2];
    memcpy(at, g_waves + SQUARE_COLUMN, sizeof at);
    return at[0] == column && at[1] == row && has_pictures(g_waves);
}

/// Which kinds of wave a square of the game's has.
///
/// @param square  The square.
/// @return A bit for each.
static uint32_t kinds_of(const uint8_t* square) {
    uint32_t kinds = 0;
    for (size_t i = 0; i < WSMOD_CELL_WAVES; i++) {
        if (pointer_at(square + SQUARE_WAVES + i * sizeof(void*))) {
            kinds |= 1u << i;
        }
    }
    return kinds;
}

/// Goes through the squares in view: finds the end of their list, and one to take the waves of, unless there is one
/// with all kinds: that with the most kinds, and of those the one furthest from the player. Notes those without waves:
/// they are to have those as well. On some maps none has waves: then the far sea is as flat as the game's, which is
/// left alone.
///
/// @param scene   The scene.
/// @param middle  Where the player is, in the world.
/// @return Where the pointer to the next square is that is nullptr.
static uint8_t* go_through(uint8_t* scene, const float middle[3]) {
    if (!still_has_waves(scene)) {
        g_waves = nullptr;
        g_kinds = 0;
    }
    const bool look = g_kinds != ALL_KINDS;
    g_bare_count = 0;
    float furthest = -1.0f;
    uint8_t* end = scene + SCENE_SQUARES;
    for (uint8_t* square = pointer_at(end); square; square = pointer_at(end)) {
        end = square + SQUARE_NEXT;
        if (!(square[SQUARE_HAS_SEA] & 1)) {
            continue;
        }
        const uint32_t kinds = kinds_of(square);
        if (kinds <= NO_WAVES && g_bare_count < MOST_BARE) {
            g_bare[g_bare_count++] = square;
        }
        if (!look || !has_pictures(square)) {
            continue;
        }
        const int more = __builtin_popcount(kinds) - __builtin_popcount(g_kinds);
        int32_t at[2];
        memcpy(at, square + SQUARE_COLUMN, sizeof at);
        const float x = (float)((at[0] - WSMOD_SEA_MIDDLE_CELL) * WSMOD_SEA_CELL_M) - middle[0];
        const float z = (float)((at[1] - WSMOD_SEA_MIDDLE_CELL) * WSMOD_SEA_CELL_M) - middle[2];
        if (more > 0 || (more == 0 && furthest >= 0.0f && x * x + z * z > furthest)) {
            furthest = x * x + z * z;
            g_waves = square;
            g_kinds = kinds;
            memcpy(g_waves_at, at, sizeof at);
        }
    }
    if (g_kinds <= NO_WAVES) {
        g_bare_count = 0;
    }
    return end;
}

/// Has the game leave out the sea of the squares without waves, or draw it again. What it leaves out ours takes the
/// place of.
///
/// @param has  Whether they are to have the sea.
static void set_bare(const bool has) {
    for (size_t i = 0; i < g_bare_count; i++) {
        g_bare[i][SQUARE_HAS_SEA] = (uint8_t)((g_bare[i][SQUARE_HAS_SEA] & ~1) | has);
    }
}

/// Makes our square: with the waves, the pictures and the record of g_waves, and nothing that stands on it; always in
/// view by its box, and never seen, as it lies further away than the camera sees.
///
/// @param scene   The scene.
/// @param middle  Where the player is, in the world.
static void make_square(uint8_t* scene, const float middle[3]) {
    static constexpr float FAR_AWAY = 1.0e6f;
    static constexpr int32_t OUT_OF_SIGHT = 400; // cells
    const int32_t at[2] = {
            (int32_t)middle[0] / WSMOD_SEA_CELL_M + WSMOD_SEA_MIDDLE_CELL + OUT_OF_SIGHT,
            (int32_t)middle[2] / WSMOD_SEA_CELL_M + WSMOD_SEA_MIDDLE_CELL + OUT_OF_SIGHT,
        };
    const float box[13] = {
            -FAR_AWAY, WSMOD_SEA_LEVEL_M, -FAR_AWAY, 0.0f, FAR_AWAY, WSMOD_SEA_LEVEL_M, FAR_AWAY, 0.0f,
            0.0f, WSMOD_SEA_LEVEL_M, 0.0f, 0.0f, 2.0f * FAR_AWAY,
        };
    static_assert(SQUARE_PICTURES == SQUARE_WAVES + 4 * sizeof(void*));
    memset(g_square, 0, sizeof g_square);
    memcpy(g_square + SQUARE_SCENE, &scene, sizeof scene);
    memcpy(g_square + SQUARE_COLUMN, at, sizeof at);
    memcpy(g_square + SQUARE_RECORD, g_waves + SQUARE_RECORD, sizeof(void*));
    wsmod_set_pointer_at(g_square + WSMOD_SQUARE_LISTS, g_no_lists);
    g_square[SQUARE_HAS_SEA] = 1;
    memcpy(g_square + SQUARE_WAVES, g_waves + SQUARE_WAVES, WAVES_AND_PICTURES_SIZE);
    memcpy(g_square + SQUARE_BOX, box, sizeof box);
}

/// Whether our square is the last of those whose sea the game draws in this picture: then what is bound once it has
/// drawn is ours.
///
/// @param scene  The scene.
/// @return True if so.
static bool is_last(const uint8_t* scene) {
    uint64_t count;
    memcpy(&count, scene + SCENE_SEA_COUNT, sizeof count);
    const uint8_t* squares = pointer_at(scene + SCENE_SEA_SQUARES);
    return count > 0 && squares && pointer_at(squares + (count - 1) * sizeof(void*)) == g_square;
}

/// Writes a buffer anew.
///
/// @param buffer  The buffer.
/// @param data    What to write.
/// @param size    How many bytes.
/// @return False if it cannot be written.
static bool write_buffer(ID3D11Buffer* buffer, const void* data, const size_t size) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(g_context, (ID3D11Resource*)buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    memcpy(mapped.pData, data, size);
    ID3D11DeviceContext_Unmap(g_context, (ID3D11Resource*)buffer, 0);
    return true;
}

/// Works out how much of each kind of wave there is around, when the sea around is another or its waves are.
///
/// @param settled  The sea around is another.
static void update_shares(const bool settled) {
    static WSModSeaShares shares; // 230 KB
    static uint32_t kinds[WSMOD_CELL_WAVES];
    static bool pending;
    pending = pending || settled;
    if (g_kinds <= NO_WAVES) {
        return;
    }
    const WSModCellWaves* waves = wsmod_sea_waves_at(&g_map, g_waves_at[0], g_waves_at[1]);
    if (!pending && (!waves || memcmp(kinds, waves->kinds, sizeof kinds) == 0)) {
        return;
    }
    if (waves) { // else those of before, or by their places alone
        memcpy(kinds, waves->kinds, sizeof kinds);
    }
    pending = false;
    wsmod_sea_shares(&g_map, kinds, shares);
    ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_shares, 0, nullptr, shares, sizeof shares[0],
                                          0);
}

/// What the game's step has bound, and how large it is.
typedef struct {
    ID3D11RenderTargetView* water; ///< How much of it there is behind its surface.
    ID3D11RenderTargetView* surface; ///< How far away that is.
    UINT width;
    UINT height;
} Targets;

/// Finds what is bound to put the sea's distance into and to mark it.
///
/// @param targets  Receives the targets, with references.
/// @return False if they are not what is expected there.
static bool take_targets(Targets* targets) {
    ID3D11RenderTargetView* bound[2] = {};
    WSMOD_RELEASE_CLEAR(g_marks);
    ID3D11DeviceContext_OMGetRenderTargets(g_context, 2, bound, &g_marks);
    targets->water = bound[0];
    targets->surface = bound[1];
    D3D11_TEXTURE2D_DESC desc = {};
    D3D11_TEXTURE2D_DESC reach = {};
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)bound[1], &desc);
    const bool known = wsmod_d3d11_texture_desc((ID3D11Resource*)g_reach, &reach);
    targets->width = desc.Width;
    targets->height = desc.Height;
    bool there = texture && bound[0] && g_marks && known && desc.BindFlags & D3D11_BIND_SHADER_RESOURCE &&
        reach.Width == desc.Width && reach.Height == desc.Height;
    if (there && !wsmod_d3d11_view_is_of((ID3D11View*)g_distance, texture)) {
        WSMOD_RELEASE_CLEAR(g_distance);
        ID3D11Device* device = nullptr;
        ID3D11DeviceContext_GetDevice(g_context, &device);
        there = SUCCEEDED(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, nullptr,
                                                                &g_distance));
        WSMOD_RELEASE(device);
    }
    WSMOD_RELEASE(texture);
    return there;
}

/// Binds what sea.hlsl's pixel shaders read.
static void bind_sea() {
    ID3D11DeviceContext_PSSetConstantBuffers(g_context, SEA_SLOT, 1, &g_sea_buffer);
    ID3D11DeviceContext_PSSetShaderResources(g_context, CELLS_SLOT, 1, &g_cells_view);
}

/// Puts the sea into the game's pictures and marks it, as the game has just done with its own.
///
/// @param targets  The pictures.
static void put_distance(const Targets* targets) {
    // one of the pictures can still be bound to be read from the last frame, which making it a target ends
    constexpr WSModD3D11PassSlots slots = {.textures = {.first = 0, .count = WSMOD_D3D11_PASS_SLOTS}};
    WSModD3D11PassState saved;
    WSModD3D11Predication held;
    wsmod_d3d11_predication_lift(g_context, &held);
    wsmod_d3d11_pass_state_save(g_context, g_context1, &slots, &saved);
    ID3D11RenderTargetView* const all[3] = {targets->water, targets->surface, g_reach_target};
    constexpr FLOAT none[4] = {};
    wsmod_d3d11_set_targets(g_context, 3, all, g_marks);
    wsmod_d3d11_fullscreen_bind(g_context, &g_fullscreen, targets->width, targets->height);
    ID3D11DeviceContext_OMSetBlendState(g_context, nullptr, none, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_mark, BOTH_MARKS);
    ID3D11DeviceContext_PSSetConstantBuffers(g_context, WSMOD_FAR_CONSTANTS_SLOT, 1, &g_camera_buffer);
    bind_sea();
    ID3D11DeviceContext_PSSetShader(g_context, g_distance_pixel, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(g_context);
    wsmod_d3d11_pass_state_restore(g_context, g_context1, &saved);
    wsmod_d3d11_predication_restore(g_context, &held);
}

/// Says once whether it worked.
///
/// @param drawn  It did.
static void say(const bool drawn) {
    static bool said[2];
    if (!said[drawn]) {
        said[drawn] = true;
        wsmod_log("distance_render: %s", drawn ? "the sea goes on behind the view distance"
                                               : "the sea could not be drawn behind the view distance in a picture");
    }
}

/// Replacement for FUN_140363090 (see DrawWater): the game's with our square at the end of the scene's list, then the
/// far sea.
///
/// @param scene  The scene.
/// @return What the game's function returns.
static uint64_t draw_distance_detour(uint8_t* scene) {
    if (!g_on || !g_reach_target || scene != wsmod_world_scene()) {
        return g_real_draw_distance(scene);
    }
    g_drawn = nullptr;
    WSModFarConstants camera = {};
    wsmod_far_camera(scene, &camera);
    const bool settled = wsmod_sea_map_settle(&g_map, camera.middle[0], camera.middle[2]);
    if (settled) {
        ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_cells, 0, nullptr, g_map.around,
                                              sizeof g_map.around[0], 0);
    }
    WSModSeaView view = {.hidden = box_hidden, .hidden_context = scene};
    memcpy(view.middle, camera.middle, sizeof view.middle);
    memcpy(view.to_clip, camera.to_clip, sizeof view.to_clip);
    int32_t under_water;
    memcpy(&under_water, scene + SCENE_UNDER_WATER, sizeof under_water);
    const bool above = under_water == 0 && camera.middle[1] + camera.eye[1] > WSMOD_SEA_LEVEL_M;
    // seen from below it ends in the water's own fog
    uint8_t* end = above && wsmod_sea_shows(&g_map, &view) ? go_through(scene, camera.middle) : nullptr;
    if (!end || !g_waves) {
        return g_real_draw_distance(scene);
    }
    make_square(scene, camera.middle);
    update_shares(settled);
    const uint8_t* ours = g_square;
    const uint8_t* none = nullptr;
    memcpy(end, &ours, sizeof ours);
    set_bare(false);
    const uint64_t result = g_real_draw_distance(scene);
    set_bare(true);
    memcpy(end, &none, sizeof none);
    Targets targets = {};
    if (is_last(scene) && take_targets(&targets)) {
        const uint8_t* look = pointer_at(scene + SCENE_SEA_LOOK);
        uint32_t kind = 0;
        if (look) {
            memcpy(&kind, look + LOOK_KIND, sizeof kind);
        }
        const int32_t first_column = (g_map.middle.column - WSMOD_SEA_SQUARES - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M;
        const int32_t first_row = (g_map.middle.row - WSMOD_SEA_SQUARES - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M;
        const SeaConstants sea = {
                .first_cell = {
                    (float)first_column - camera.middle[0], (float)first_row - camera.middle[2], (float)kind,
                },
            };
        camera.screen[0] = 1.0f / (float)targets.width;
        camera.screen[1] = 1.0f / (float)targets.height;
        if (write_buffer(g_camera_buffer, &camera, sizeof camera) && write_buffer(g_sea_buffer, &sea, sizeof sea)) {
            put_distance(&targets);
            g_drawn = scene;
        }
    }
    say(g_drawn != nullptr);
    WSMOD_RELEASE(targets.water);
    WSMOD_RELEASE(targets.surface);
    return result;
}

/// Replacement for FUN_1403638c0 (see DrawWater): the game's, then the waves of the far sea.
///
/// @param scene  The scene.
/// @return What the game's function returns.
static uint64_t draw_surface_detour(uint8_t* scene) {
    const uint64_t result = g_real_draw_surface(scene);
    if (!g_drawn || g_drawn != scene || !is_last(scene)) {
        return result;
    }
    constexpr WSModD3D11PassSlots slots = {
            .textures = {.first = MIX_SLOT, .count = TINT_SLOT - MIX_SLOT + 1},
            .samplers = {.first = MIX_SLOT, .count = 1},
        };
    WSModD3D11PassState saved;
    WSModD3D11Predication held;
    wsmod_d3d11_predication_lift(g_context, &held);
    wsmod_d3d11_pass_state_save(g_context, g_context1, &slots, &saved);
    // the cell's are for that cell alone
    ID3D11ShaderResourceView* const mix[2] = {g_kinds > NO_WAVES ? g_shares_view : g_no_waves, g_no_change};
    ID3D11DeviceContext_PSSetShaderResources(g_context, MIX_SLOT, 2, mix);
    ID3D11DeviceContext_PSSetSamplers(g_context, MIX_SLOT, 1, &g_smooth);
    ID3D11DeviceContext_PSSetShaderResources(g_context, TINT_SLOT, 1, &g_no_tint);
    ID3D11DeviceContext_VSSetConstantBuffers(g_context, WSMOD_FAR_CONSTANTS_SLOT, 1, &g_camera_buffer);
    ID3D11DeviceContext_VSSetConstantBuffers(g_context, SEA_SLOT, 1, &g_sea_buffer);
    ID3D11DeviceContext_VSSetShader(g_context, g_surface_vertex, nullptr, 0);
    ID3D11DeviceContext_IASetInputLayout(g_context, nullptr);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_RSSetState(g_context, g_fullscreen.raster); // seen from either side
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_marked, BOTH_MARKS);
    wsmod_d3d11_draw(g_context, 4, 0);
    wsmod_d3d11_pass_state_restore(g_context, g_context1, &saved);
    wsmod_d3d11_predication_restore(g_context, &held);
    return result;
}

/// Checks the game's code, then hooks it. The surface first: without it the distance is not to be put down either.
bool wsmod_far_sea_install() {
    if (!wsmod_game_image_matches_pattern(DRAW_DISTANCE_RVA, DRAW_DISTANCE_START) ||
        !wsmod_game_image_matches_pattern(DRAW_SURFACE_RVA, DRAW_SURFACE_START)) {
        wsmod_log("distance_render: the sea's code is not the build this knows: it ends at the view distance");
        return false;
    }
    if (!wsmod_hook_install(DRAW_SURFACE_RVA, (void*)draw_surface_detour, (void**)&g_real_draw_surface) ||
        !wsmod_hook_install(DRAW_DISTANCE_RVA, (void*)draw_distance_detour, (void**)&g_real_draw_distance)) {
        wsmod_log("distance_render: could not hook the sea: it ends at the view distance");
        return false;
    }
    return true;
}

/// Makes a buffer of constants that is written anew each frame.
///
/// @param device  The device.
/// @param size    Its size in bytes.
/// @param buffer  Receives it.
/// @return What Direct3D returned.
static HRESULT make_buffer(ID3D11Device* device, const size_t size, ID3D11Buffer** buffer) {
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = (UINT)size, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
            .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
        };
    return ID3D11Device_CreateBuffer(device, &desc, nullptr, buffer);
}

/// Makes a texture with a pixel for each cell.
///
/// @param device   The device.
/// @param format   Its format.
/// @param texture  Receives it.
/// @param view     Receives a view of it.
/// @return What Direct3D returned.
static HRESULT make_cells(ID3D11Device* device, const DXGI_FORMAT format, ID3D11Texture2D** texture,
                          ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = WSMOD_SEA_CELLS_ACROSS, .Height = WSMOD_SEA_CELLS_ACROSS, .MipLevels = 1, .ArraySize = 1,
            .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    HRESULT hr = wsmod_d3d11_create_texture_2d(device, &desc, nullptr, texture);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)*texture, nullptr, view);
    }
    return hr;
}

/// Makes a picture of one pixel.
///
/// @param device  The device.
/// @param color   Its colour.
/// @param view    Receives it.
/// @return What Direct3D returned.
static HRESULT make_pixel(ID3D11Device* device, const float color[4], ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = color, .SysMemPitch = 4 * sizeof color[0]};
    ID3D11Texture2D* texture = nullptr;
    HRESULT hr = wsmod_d3d11_create_texture_2d(device, &desc, &data, &texture);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, nullptr, view);
    }
    WSMOD_RELEASE(texture);
    return hr;
}

/// Makes a depth-stencil state that goes by the marks.
///
/// @param device  The device.
/// @param read    Which marks it looks at.
/// @param asks    How they have to compare with the reference.
/// @param pass    What becomes of both marks where something is drawn.
/// @param depth   What is drawn by its depth; D3D11_COMPARISON_ALWAYS: all, and its depth is written.
/// @param state   Receives it.
/// @return What Direct3D returned.
static HRESULT make_state(ID3D11Device* device, const UINT8 read, const D3D11_COMPARISON_FUNC asks,
                          const D3D11_STENCIL_OP pass, const D3D11_COMPARISON_FUNC depth,
                          ID3D11DepthStencilState** state) {
    const bool written = depth == D3D11_COMPARISON_ALWAYS;
    const D3D11_DEPTH_STENCILOP_DESC marks = {
            .StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = pass,
            .StencilFunc = asks,
        };
    const D3D11_DEPTH_STENCIL_DESC desc = {
            .DepthEnable = TRUE, .DepthWriteMask = written ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO,
            .DepthFunc = depth, .StencilEnable = TRUE, .StencilReadMask = read, .StencilWriteMask = BOTH_MARKS,
            .FrontFace = marks, .BackFace = marks,
        };
    return ID3D11Device_CreateDepthStencilState(device, &desc, state);
}

/// Makes the pictures OceanPS reads the mix of the waves from, and how it reads them. It takes the first three kinds as
/// the first picture and what the second is off a middle grey, the last kind as what they leave; and all of them as
/// strong as the first picture's last number says.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_mix(ID3D11Device* device) {
    static constexpr float NONE[4] = {};
    static constexpr float NO_CHANGE[4] = {15.0f / 31.0f, 31.0f / 63.0f, 15.0f / 31.0f, 1.0f};
    static constexpr float NO_TINT[4] = {0.5f, 0.5f, 0.5f, 0.5f}; // it is doubled
    const D3D11_SAMPLER_DESC smooth = {
            .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
            .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    HRESULT hr = make_pixel(device, NONE, &g_no_waves);
    if (SUCCEEDED(hr)) {
        hr = make_pixel(device, NO_CHANGE, &g_no_change);
    }
    if (SUCCEEDED(hr)) {
        hr = make_pixel(device, NO_TINT, &g_no_tint);
    }
    if (SUCCEEDED(hr)) {
        hr = make_cells(device, DXGI_FORMAT_R8G8B8A8_UNORM, &g_shares, &g_shares_view);
    }
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateSamplerState(device, &smooth, &g_smooth);
    }
    return hr;
}

/// Makes the shaders.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_shaders(ID3D11Device* device) {
    HRESULT hr = wsmod_d3d11_create_pixel_shader(device, sea_distance_ps, sizeof sea_distance_ps, &g_distance_pixel);
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, sea_land_ps, sizeof sea_land_ps, &g_land_pixel);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, sea_hidden_ps, sizeof sea_hidden_ps, &g_hidden_pixel);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_vertex_shader(device, sea_surface_vs, sizeof sea_surface_vs, &g_surface_vertex);
    }
    return hr;
}

/// Shaders, buffers, the texture and the states.
bool wsmod_far_sea_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    HRESULT hr = wsmod_d3d11_fullscreen_make(device, &g_fullscreen) ? S_OK : E_FAIL;
    if (SUCCEEDED(hr)) {
        hr = make_shaders(device);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffer(device, sizeof(WSModFarConstants), &g_camera_buffer);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffer(device, sizeof(SeaConstants), &g_sea_buffer);
    }
    if (SUCCEEDED(hr)) {
        hr = make_cells(device, DXGI_FORMAT_R8_UINT, &g_cells, &g_cells_view);
    }
    if (SUCCEEDED(hr)) {
        hr = make_state(device, WATER_MARK, D3D11_COMPARISON_NOT_EQUAL, D3D11_STENCIL_OP_REPLACE,
                        D3D11_COMPARISON_LESS_EQUAL, &g_mark);
    }
    if (SUCCEEDED(hr)) {
        hr = make_state(device, BOTH_MARKS, D3D11_COMPARISON_EQUAL, D3D11_STENCIL_OP_ZERO,
                        D3D11_COMPARISON_LESS_EQUAL, &g_unmark); // the triangle over the screen is nearest of all
    }
    if (SUCCEEDED(hr)) { // the depth as well: the game's waves write theirs
        hr = make_state(device, BOTH_MARKS, D3D11_COMPARISON_EQUAL, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS,
                        &g_marked);
    }
    if (SUCCEEDED(hr)) {
        hr = make_mix(device);
    }
    if (FAILED(hr)) {
        wsmod_log("distance_render: could not make what the far sea is drawn with (0x%08lx): it ends at the view "
                  "distance", (unsigned long)hr);
        return false;
    }
    g_context = immediate;
    g_context1 = wsmod_d3d11_context1(immediate);
    return true;
}

/// From the next picture on.
void wsmod_far_sea_set(const bool on) {
    g_on = on && g_context && g_real_draw_distance;
    g_drawn = nullptr;
}

/// The only one.
WSModSeaMap* wsmod_far_sea_map() {
    return &g_map;
}

/// It is made anew when the size of the picture changes.
void wsmod_far_sea_find_reach() {
    if (!g_on) {
        return;
    }
    ID3D11ShaderResourceView* bound = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(g_context, FOG_REACH_SLOT, 1, &bound);
    if (bound && !(g_reach && wsmod_d3d11_view_is_of((ID3D11View*)bound, g_reach))) {
        WSMOD_RELEASE_CLEAR(g_reach_target);
        WSMOD_RELEASE_CLEAR(g_reach);
        D3D11_TEXTURE2D_DESC desc = {};
        g_reach = wsmod_d3d11_view_texture((ID3D11View*)bound, &desc);
        if (g_reach && desc.BindFlags & D3D11_BIND_RENDER_TARGET) {
            ID3D11Device* device = nullptr;
            ID3D11DeviceContext_GetDevice(g_context, &device);
            const HRESULT hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource*)g_reach, nullptr,
                                                                   &g_reach_target);
            WSMOD_RELEASE(device);
            wsmod_log("distance_render: the reach of the game's fog is a %ux%u picture of format %d (0x%08lx)",
                      desc.Width, desc.Height, (int)desc.Format, (unsigned long)hr);
        }
    }
    WSMOD_RELEASE(bound);
}

/// Of the picture being drawn.
ID3D11ShaderResourceView* wsmod_far_sea_distance() {
    return g_drawn ? g_distance : nullptr;
}

/// Near and far: the near sea hides the bed as well.
void wsmod_far_sea_put_in_land() {
    if (!g_drawn) {
        return;
    }
    bind_sea();
    ID3D11DeviceContext_PSSetShader(g_context, g_land_pixel, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(g_context);
}

/// A pass over the whole screen, of which the graphics card leaves out all that does not have our marks.
void wsmod_far_sea_unmark(ID3D11ShaderResourceView* land_depth) {
    if (!g_drawn) {
        return;
    }
    UINT width = 0;
    UINT height = 0;
    wsmod_d3d11_view_size((ID3D11View*)g_marks, &width, &height);
    ID3D11ShaderResourceView* const read[2] = {g_cells_view, land_depth};
    ID3D11ShaderResourceView* const nothing[2] = {};
    wsmod_d3d11_set_targets(g_context, 0, nullptr, g_marks);
    wsmod_d3d11_fullscreen_bind(g_context, &g_fullscreen, width, height);
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_unmark, BOTH_MARKS);
    ID3D11DeviceContext_PSSetShaderResources(g_context, CELLS_SLOT, 2, read);
    ID3D11DeviceContext_PSSetShader(g_context, g_hidden_pixel, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(g_context);
    ID3D11DeviceContext_PSSetShaderResources(g_context, CELLS_SLOT, 2, nothing);
}
