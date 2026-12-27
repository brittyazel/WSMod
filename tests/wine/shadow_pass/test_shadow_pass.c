// test_shadow_pass.c - test of the shadow map's pass as `shadows` splits it: who is drawn into which of the three maps,
// and when the two around the player are used
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game (a scene with characters, a render
// queue with a list of items and the runner that draws it) and for the few methods of Direct3D that are called.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/near_draws.h"
#include "graphics/shadows/near_maps.h"
#include "graphics/shadows/raster_states.h"
#include "graphics/shadows/shadow_pass.h"
#include "graphics/shadows/shadow_switch.h"
#include "platform/d3d11/hooks.h"
#include "platform/game/character_list.h"
#include "platform/game/image.h"
#include "platform/game/model_layout.h"
#include "platform/game/pass_run.h"
#include "platform/game/render_sort.h"
#include "platform/game/scene_view.h"
#include "platform/game/world.h"
#include "platform/log.h"

#include <math.h>
#include <string.h>

/// The models and their items: the player, a robot half in the characters' map, one far off, a bird and a tent.
enum { PLAYER, ROBOT, FAR_OFF, BIRD, TENT, THINGS };

static constexpr size_t RENDERER_TO_CLIP = 0x590;
static constexpr uint32_t MASK = 1;

static uint8_t g_scene[0x2000];
static uint8_t g_character[THINGS][0x500]; ///< But for the tent's, which is none.
static uint8_t g_model[THINGS][0x500];
static uint8_t g_item[THINGS][0x60];
static uint8_t g_handler[0x18];
static uint8_t g_methods[0x20];
static uint8_t g_renderer[0x600];
static uint8_t* g_queue[8]; ///< The passes' lists.
static int g_model_draw;
static float g_place[THINGS][3]; ///< The middle of each,
static const float HALF_M[THINGS] = {0.5f, 4.0f, 0.5f, 0.5f, 1.0f}; ///< and half its size.
static float g_moved; ///< How far the game's map is from where it was, in clip space.
static bool g_has_player = true;
static float g_air_m;
static bool g_switched_off;
static bool g_filter_works = true;

static WSModShadowPassSplit g_split;
static WSModShadowAroundRender g_render;
static WSModShadowRenderStarts* g_starts;

/// What was drawn, a bit for each thing: into the game's map, and into each of ours by the scale it was drawn at.
static unsigned g_into_games;
static unsigned g_into[WSMOD_NEAR_MAPS];

// what is bound: views are told by their address
static int g_games_target;
static ID3D11DepthStencilView* g_target;
static D3D11_VIEWPORT g_viewport;
static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11DepthStencilViewVtbl g_view_methods;
static ID3D11Device g_device = {.lpVtbl = &g_device_methods};
static ID3D11DeviceContext g_context = {.lpVtbl = &g_context_methods};
static ID3D11DepthStencilView g_views[16];
static size_t g_view_count;

// what is used of the rest of WSMod

/// Drops the line.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// The scene.
const uint8_t* wsmod_world_scene() {
    return g_scene;
}

/// Where the player is, if there is one.
bool wsmod_world_player_place(float at[3]) {
    memcpy(at, g_place[PLAYER], 3 * sizeof at[0]);
    return g_has_player;
}

/// The box round the character's thing.
bool wsmod_character_box(const uint8_t* character, const float margin_m, float min[3], float max[3]) {
    const size_t thing = (size_t)(character - g_character[0]) / sizeof g_character[0];
    for (int axis = 0; axis < 3; axis++) {
        min[axis] = g_place[thing][axis] - HALF_M[thing] - margin_m;
        max[axis] = g_place[thing][axis] + HALF_M[thing] + margin_m;
    }
    return true;
}

/// The models' draw.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    CHECK(rva == WSMOD_MODEL_DRAW_RVA);
    return &g_model_draw;
}

/// It is.
bool wsmod_scene_view_known() {
    return true;
}

/// Keeps it.
bool wsmod_scene_view_watch_shadows(WSModShadowRenderStarts* starts) {
    g_starts = starts;
    return true;
}

/// Keeps it.
bool wsmod_scene_view_render_around(const WSModShadowAroundRender* render) {
    g_render = *render;
    return true;
}

/// The game's map is being drawn whenever this is asked.
const WSModShadowCamera* wsmod_scene_view_shadow_camera([[maybe_unused]] const uint8_t* scene) {
    static const WSModShadowCamera camera;
    return &camera;
}

/// As set.
float wsmod_scene_view_air_distance() {
    return g_air_m;
}

/// Keeps it.
bool wsmod_pass_run_split_shadows(const WSModShadowPassSplit* split) {
    g_split = *split;
    return true;
}

/// As set.
bool wsmod_shadow_switch_off() {
    return g_switched_off;
}

/// As set.
bool wsmod_shadow_filter_works() {
    return g_filter_works;
}

/// It is.
bool wsmod_d3d11_clear_depth_hooked() {
    return true;
}

/// Binds the depth target.
void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] const UINT count,
                             [[maybe_unused]] ID3D11RenderTargetView* const* targets, ID3D11DepthStencilView* depth) {
    g_target = depth;
}

/// Makes one that is never looked at.
HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
    CHECK(desc->Width == 4096 && desc->Height == 4096);
    *texture = (ID3D11Texture2D*)&g_views[0];
    return S_OK;
}

/// None: the game's stays.
ID3D11RasterizerState* wsmod_raster_states_get([[maybe_unused]] ID3D11Device* device,
                                               [[maybe_unused]] ID3D11RasterizerState* game,
                                               [[maybe_unused]] const WSModRasterChange change) {
    return nullptr;
}

/// The list as the game's runner draws it, a draw of the game's for each item, told of before as d3d11/hooks tells of
/// it. The game binds its own map before the first, as it keeps a change of targets until then.
///
/// @param queue  The render queue.
/// @param pass   The pass.
/// @param mask   Which items.
static void run(void* queue, const int32_t pass, const uint32_t mask) {
    CHECK(queue == (void*)g_queue && pass == 0);
    float matrix[4][4];
    memcpy(matrix, g_renderer + RENDERER_TO_CLIP, sizeof matrix);
    float games[4][4];
    memcpy(games, g_scene + WSMOD_SCENE_TO_CLIP, sizeof games);
    const float closer = matrix[0][0] / games[0][0]; // 1 into the game's map
    const bool drawing = wsmod_near_draws_drawing();
    CHECK(drawing == (fabsf(closer - 1.0f) > 1e-3f));
    if (drawing) {
        CHECK(g_target != (ID3D11DepthStencilView*)&g_games_target);
        g_target = (ID3D11DepthStencilView*)&g_views[15];
    }
    const WSModNearMap map = closer > 5.0f ? WSMOD_NEAR_CHARACTERS : WSMOD_NEAR_SCENERY;
    unsigned* into = drawing ? &g_into[map] : &g_into_games;
    for (const uint8_t* item = g_queue[0]; item;) {
        uint32_t item_mask;
        memcpy(&item_mask, item + WSMOD_RENDER_ITEM_MASK, sizeof item_mask);
        if (item_mask & mask) {
            if (drawing) {
                wsmod_near_draws_before_draw(&g_context);
                CHECK(g_target != (ID3D11DepthStencilView*)&g_views[15] && g_viewport.Width == 4096.0f);
            }
            *into |= 1u << ((size_t)(item - g_item[0]) / sizeof g_item[0]);
        }
        memcpy(&item, item + WSMOD_RENDER_ITEM_NEXT, sizeof item);
    }
}

/// The scenery's list, which other threads may draw.
uint64_t wsmod_pass_run_shadows_unsorted(void* queue, const int32_t pass, const uint32_t mask) {
    run(queue, pass, mask);
    return 0;
}

/// The characters', with the game's runner.
uint64_t wsmod_pass_run_game_unsorted(void* queue, const int32_t pass, const uint32_t mask) {
    run(queue, pass, mask);
    return 0;
}

// the methods

static ULONG STDMETHODCALLTYPE release([[maybe_unused]] ID3D11DepthStencilView* view) {
    return 1;
}

static HRESULT STDMETHODCALLTYPE make_target([[maybe_unused]] ID3D11Device* device,
                                             [[maybe_unused]] ID3D11Resource* resource,
                                             [[maybe_unused]] const D3D11_DEPTH_STENCIL_VIEW_DESC* desc,
                                             ID3D11DepthStencilView** view) {
    g_view_count++;
    *view = &g_views[g_view_count];
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE make_view([[maybe_unused]] ID3D11Device* device,
                                           [[maybe_unused]] ID3D11Resource* resource,
                                           [[maybe_unused]] const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                           ID3D11ShaderResourceView** view) {
    g_view_count++;
    *view = (ID3D11ShaderResourceView*)&g_views[g_view_count];
    return S_OK;
}

static void STDMETHODCALLTYPE get_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                                          ID3D11RenderTargetView** targets, ID3D11DepthStencilView** depth) {
    for (UINT i = 0; i < count; i++) {
        targets[i] = nullptr;
    }
    // (the game's stand-in has no methods: it is handed out as one of the views that has, and known again by it)
    *depth = g_target == (ID3D11DepthStencilView*)&g_games_target ? &g_views[14] : g_target;
}

static void STDMETHODCALLTYPE get_viewports([[maybe_unused]] ID3D11DeviceContext* context, UINT* count,
                                            D3D11_VIEWPORT* viewports) {
    *count = 1;
    viewports[0] = g_viewport;
}

static void STDMETHODCALLTYPE set_viewports([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                                            const D3D11_VIEWPORT* viewports) {
    CHECK(count == 1);
    g_viewport = viewports[0];
}

static void STDMETHODCALLTYPE get_raster([[maybe_unused]] ID3D11DeviceContext* context,
                                         ID3D11RasterizerState** state) {
    *state = nullptr;
}

static void STDMETHODCALLTYPE set_raster([[maybe_unused]] ID3D11DeviceContext* context,
                                         [[maybe_unused]] ID3D11RasterizerState* state) {
}

static void STDMETHODCALLTYPE clear_depth([[maybe_unused]] ID3D11DeviceContext* context,
                                          [[maybe_unused]] ID3D11DepthStencilView* view, [[maybe_unused]] UINT flags,
                                          const FLOAT depth, [[maybe_unused]] UINT8 stencil) {
    CHECK(depth == 1.0f);
}

// the test

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  It.
static void put(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Sets up the scene for a frame: its matrix, its list of characters and the queue's list of items.
///
/// @param things  A bit for each thing that is there.
static void set_scene(const unsigned things) {
    constexpr float across = 2.0f / 218.6f; // clip units a metre
    constexpr float up = 0.70710678f; // how far a metre of height goes across
    const float to_clip[4][4] = {
            {across, 0.0f, 0.0f, 0.0f}, {across * up, -across * up, -1.0f / 1150.0f, 0.0f},
            {0.0f, -across, 0.0f, 0.0f}, {g_moved, 0.0f, 0.5f, 1.0f},
        };
    memcpy(g_scene + WSMOD_SCENE_TO_CLIP, to_clip, sizeof to_clip);
    memcpy(g_renderer + RENDERER_TO_CLIP, to_clip, sizeof to_clip);
    put(g_methods + WSMOD_RENDER_HANDLER_DRAW_SLOT * sizeof(void*), &g_model_draw);
    put(g_handler, g_methods);
    put(g_handler + 0x10, g_renderer);
    uint8_t* character_at = g_scene + WSMOD_CHARACTER_LIST;
    uint8_t* item_at = (uint8_t*)&g_queue[0];
    for (int i = 0; i < THINGS; i++) {
        memcpy(g_model[i] + WSMOD_MODEL_PLACE, g_place[i], sizeof g_place[i]);
        if (!(things & 1u << i)) {
            continue;
        }
        put(item_at, g_item[i]);
        memcpy(g_item[i] + WSMOD_RENDER_ITEM_MASK, &MASK, sizeof MASK);
        put(g_item[i] + WSMOD_RENDER_ITEM_HANDLER, g_handler);
        put(g_item[i] + WSMOD_RENDER_ITEM_LINK, item_at);
        put(g_item[i] + WSMOD_RENDER_ITEM_MODEL, g_model[i]);
        item_at = g_item[i] + WSMOD_RENDER_ITEM_NEXT;
        if (i != TENT) {
            put(character_at, g_character[i]);
            put(g_character[i] + WSMOD_CHARACTER_MODEL, g_model[i]);
            character_at = g_character[i] + WSMOD_CHARACTER_NEXT;
        }
    }
    put(item_at, nullptr);
    put(character_at, nullptr);
}

/// The pass as game/pass_run runs it, and that everything is as it was after.
static void pass() {
    static uint8_t items[THINGS][0x60];
    memcpy(items, g_item, sizeof items);
    uint8_t* const first = g_queue[0];
    g_target = (ID3D11DepthStencilView*)&g_games_target;
    const D3D11_VIEWPORT games = {.TopLeftX = 0.5f, .TopLeftY = 0.5f, .Width = 4096, .Height = 4096, .MaxDepth = 1.0f};
    g_viewport = games;
    float matrix[16];
    memcpy(matrix, g_renderer + RENDERER_TO_CLIP, sizeof matrix);
    if (g_split.before(g_queue, 0, MASK)) {
        run(g_queue, 0, MASK);
    }
    g_split.after(g_queue, 0, MASK);
    CHECK(!wsmod_near_draws_drawing() && g_queue[0] == first && memcmp(items, g_item, sizeof items) == 0);
    CHECK(memcmp(matrix, g_renderer + RENDERER_TO_CLIP, sizeof matrix) == 0);
}

/// A frame that draws the game's map.
///
/// @param things  What is there.
static void draw_games(const unsigned things) {
    set_scene(things);
    g_into_games = 0;
    memset(g_into, 0, sizeof g_into);
    g_starts(true);
    wsmod_near_maps_games_bound();
    CHECK(!wsmod_shadow_pass_around());
    if (things) {
        pass(); // (with nothing that casts the game does not come to it)
    }
}

/// A frame that uses it again, in which what is around the player is rendered.
///
/// @param things  What is there.
/// @return False if that is not wanted: nothing is.
static bool draw_around(const unsigned things) {
    set_scene(things);
    g_into_games = 0;
    memset(g_into, 0, sizeof g_into);
    g_starts(false);
    float at[3];
    float reach_m = 0.0f;
    if (!g_render.begins(g_scene, at, &reach_m)) {
        return false;
    }
    CHECK(reach_m == 40.0f && at[0] == g_place[PLAYER][0] && wsmod_shadow_pass_around());
    pass();
    g_render.ends();
    CHECK(!wsmod_shadow_pass_around() && g_into_games == 0);
    return true;
}

/// Whether the filter is given a map.
///
/// @param map  The map.
/// @return True if so.
static bool used(const WSModNearMap map) {
    const WSModShadowFilterMaps maps = wsmod_shadow_pass_maps();
    const WSModShadowFilterMap* one = map == WSMOD_NEAR_CHARACTERS ? &maps.characters : &maps.scenery;
    CHECK(!one->view || (one->size_m == (map == WSMOD_NEAR_CHARACTERS ? 26.0f : 80.0f) && one->window[0] > 1.0f));
    return one->view != nullptr;
}

static constexpr unsigned ALL = 1u << PLAYER | 1u << ROBOT | 1u << FAR_OFF | 1u << BIRD | 1u << TENT;

/// Everything where it starts.
static void put_things() {
    static const float PLACES[THINGS][3] = {
            {100, 0, 50}, {112, 4, 50}, {140, 1, 50}, {130, 40, 60}, {95, 1, 45},
        };
    memcpy(g_place, PLACES, sizeof g_place);
}

/// Who goes where: the player into the characters' map alone, the robot at its side into both, the rest into the
/// game's, or in the frames between into the scenery's.
static void test_who() {
    put_things();
    draw_games(ALL);
    CHECK(g_into_games == (ALL & ~(1u << PLAYER)));
    CHECK(g_into[WSMOD_NEAR_CHARACTERS] == (1u << PLAYER | 1u << ROBOT) && g_into[WSMOD_NEAR_SCENERY] == 0);
    CHECK(used(WSMOD_NEAR_CHARACTERS) && !used(WSMOD_NEAR_SCENERY));
    const unsigned drawing = wsmod_shadow_pass_maps().characters.drawing;
    CHECK(draw_around(ALL));
    CHECK(g_into[WSMOD_NEAR_SCENERY] == (ALL & ~(1u << PLAYER)));
    CHECK(g_into[WSMOD_NEAR_CHARACTERS] == (1u << PLAYER | 1u << ROBOT));
    CHECK(used(WSMOD_NEAR_CHARACTERS) && used(WSMOD_NEAR_SCENERY));
    CHECK(wsmod_shadow_pass_maps().characters.drawing == drawing + 1);
}

/// With shadows in the air what flies is left out of the game's map, not of ours.
static void test_flying() {
    g_air_m = 100.0f;
    draw_games(ALL);
    CHECK(g_into_games == (ALL & ~(1u << PLAYER | 1u << BIRD)));
    CHECK(draw_around(ALL) && (g_into[WSMOD_NEAR_SCENERY] & 1u << BIRD));
    g_air_m = 0.0f;
}

/// Without a character the scenery has its map all the same, and the characters' is not used; with nothing at all
/// neither is.
static void test_no_characters() {
    draw_games(1u << TENT);
    CHECK(g_into_games == 1u << TENT && !used(WSMOD_NEAR_CHARACTERS));
    wsmod_near_maps_forget(WSMOD_NEAR_SCENERY);
    CHECK(draw_around(1u << TENT));
    CHECK(g_into[WSMOD_NEAR_SCENERY] == 1u << TENT && g_into[WSMOD_NEAR_CHARACTERS] == 0);
    CHECK(used(WSMOD_NEAR_SCENERY) && !used(WSMOD_NEAR_CHARACTERS));
    CHECK(draw_around(0) && !used(WSMOD_NEAR_SCENERY));
}

/// The scenery map goes with the game's when that is drawn anew elsewhere, for as many as reuse_rule draws in a row and
/// two more; and it is not used while it is not known where the game's lies, as when nothing casts.
static void test_games_map_moves() {
    draw_games(ALL);
    CHECK(draw_around(ALL));
    const WSModShadowFilterMap before = wsmod_shadow_pass_maps().scenery;
    g_moved = 0.25f;
    draw_games(ALL);
    const WSModShadowFilterMap after = wsmod_shadow_pass_maps().scenery;
    // a point's uv in the game's map is 0.125 more now, and its place in ours the same
    CHECK(after.view && fabsf(after.window[0] * 0.125f + after.window[1] - before.window[1]) < 1e-3f);
    CHECK(after.window[2] == before.window[2] && after.drawing == before.drawing);
    for (int i = 2; i <= 12; i++) {
        draw_games(ALL);
        CHECK(used(WSMOD_NEAR_SCENERY));
    }
    draw_games(ALL);
    CHECK(!used(WSMOD_NEAR_SCENERY));
    CHECK(draw_around(ALL) && used(WSMOD_NEAR_SCENERY));
    draw_games(0);
    CHECK(!used(WSMOD_NEAR_SCENERY) && !used(WSMOD_NEAR_CHARACTERS));
    CHECK(!draw_around(ALL)); // not known where the game's map lies
    draw_games(ALL);
    CHECK(draw_around(ALL));
    g_moved = 0.0f;
}

/// In a frame that uses the game's map again the scene has a matrix of its own, but ours are looked up from that map
/// where it was drawn.
static void test_drawn_from_elsewhere() {
    draw_games(ALL);
    CHECK(draw_around(ALL));
    const WSModShadowFilterMaps before = wsmod_shadow_pass_maps();
    draw_games(ALL);
    g_moved = 0.25f;
    CHECK(draw_around(ALL));
    const WSModShadowFilterMaps after = wsmod_shadow_pass_maps();
    CHECK(fabsf(after.characters.window[1] - before.characters.window[1]) < 1e-3f);
    CHECK(fabsf(after.scenery.window[1] - before.scenery.window[1]) < 1e-3f);
    g_moved = 0.0f;
}

/// What goes down is allowed for in the map it was not just drawn into.
static void test_sinking() {
    draw_games(ALL);
    CHECK(draw_around(ALL));
    g_place[ROBOT][1] -= 0.25f;
    draw_games(ALL);
    const WSModShadowFilterMaps maps = wsmod_shadow_pass_maps();
    CHECK(fabsf(maps.scenery.sunk_m - 0.25f) < 1e-3f && maps.sunk_m == 0.0f);
    g_place[ROBOT][1] -= 0.25f;
    CHECK(draw_around(ALL) && fabsf(wsmod_shadow_pass_maps().sunk_m - 0.25f) < 1e-3f);
    put_things();
}

/// Switched off, without the filter that reads our maps, without a player or with the device gone, the game's map has
/// everything and ours are not drawn.
static void test_off() {
    g_switched_off = true;
    draw_games(ALL);
    CHECK(g_into_games == ALL && !g_into[WSMOD_NEAR_CHARACTERS] && !draw_around(ALL) && !used(WSMOD_NEAR_SCENERY));
    g_switched_off = false;
    g_filter_works = false;
    draw_games(ALL);
    CHECK(g_into_games == ALL && !g_into[WSMOD_NEAR_CHARACTERS] && !draw_around(ALL));
    g_filter_works = true;
    g_has_player = false;
    draw_games(ALL);
    CHECK(g_into_games == ALL && !g_into[WSMOD_NEAR_CHARACTERS] && !draw_around(ALL));
    g_has_player = true;
    draw_games(ALL);
    CHECK(g_into_games == (ALL & ~(1u << PLAYER)) && draw_around(ALL));
    wsmod_shadow_pass_device_lost();
    CHECK(!used(WSMOD_NEAR_CHARACTERS) && !used(WSMOD_NEAR_SCENERY));
    draw_games(ALL);
    CHECK(g_into_games == ALL && !g_into[WSMOD_NEAR_CHARACTERS] && !draw_around(ALL));
}

/// Fills the stand-ins' methods and runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_view_methods.Release = release;
    for (size_t i = 0; i < sizeof g_views / sizeof g_views[0]; i++) {
        g_views[i].lpVtbl = &g_view_methods;
    }
    g_device_methods.CreateDepthStencilView = make_target;
    g_device_methods.CreateShaderResourceView = make_view;
    g_context_methods.OMGetRenderTargets = get_targets;
    g_context_methods.RSGetViewports = get_viewports;
    g_context_methods.RSSetViewports = set_viewports;
    g_context_methods.RSGetState = get_raster;
    g_context_methods.RSSetState = set_raster;
    g_context_methods.ClearDepthStencilView = clear_depth;
    wsmod_shadow_pass_install();
    wsmod_shadow_pass_device_made(&g_device, &g_context);
    test_who();
    test_flying();
    test_no_characters();
    test_games_map_moves();
    test_drawn_from_elsewhere();
    test_sinking();
    test_off();
    return check_report();
}
