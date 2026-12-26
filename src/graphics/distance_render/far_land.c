// far_land.c - see far_land.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_land.h"

#include "far_trees.h"
#include "haze.h"
#include "land_drawing.h"
#include "land_ground.h"
#include "land_patches.h"
#include "land_textures.h"
#include "object_list.h"
#include "tree_pictures.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/game/image.h"
#include "../../platform/game/outdoor_light.h"
#include "../../platform/game/render_stage.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/// FUN_140362750: draws a scene's far land (the thread that renders, once a picture, from FUN_14035ff70).
///
/// @param scene  The scene.
/// @return An HRESULT.
typedef uint64_t DrawFarLand(const uint8_t* scene);
static constexpr uint32_t DRAW_FAR_LAND_RVA = 0x362750;
#define DRAW_FAR_LAND_START "48 8B C4 57 48 81 EC E0 00 00 00 48 83 79 20 00 48 8B F9"

/// FUN_140262570: works out where a pixel lies in the blurred picture of the sky (it changes nothing).
///
/// @param helper   The renderer's helper.
/// @param picture  The game's texture object.
/// @param place    Receives it: the pixel's place, less a half, times the first two and the last two added.
typedef void PlaceInSky(const void* helper, void* picture, float place[4]);
static constexpr uint32_t PLACE_IN_SKY_RVA = 0x262570;
#define PLACE_IN_SKY_START "48 89 5C 24 08 57 48 83 EC 40 49 8B D8 48 8B F9 48 85 D2 0F 84 0A 01 00"
static constexpr uint32_t HELPER_POINTER_RVA = 0xc65688;

/// Where a scene's block of light has the sky's picture (a pointer), and the scene the room the camera is in.
static constexpr size_t BLOCK_SKY_PICTURE = 0x300;
static constexpr size_t SCENE_CAMERA_ROOM = 0x1538;
/// The register FogPS reads that picture from.
static constexpr UINT FOG_SKY_SLOT = 0;

static DrawFarLand draw_far_land_detour;
static DrawFarLand* g_real_draw_far_land;
static PlaceInSky* g_place_in_sky;
static void* const* g_helper;

static ID3D11DeviceContext* g_context; ///< The game's immediate context; nullptr: nothing can be drawn.
static bool g_on;
static bool g_with_trees;
static const uint8_t* g_wanted; ///< The scene whose far land was to be drawn: ours is, once its haze is laid.
static bool g_missed; ///< What it is drawn with was not there the last time.
static ID3D11ShaderResourceView* g_sky; ///< The outdoors' picture of the sky, as last bound for its haze.

/// Replacement for FUN_140362750 (see DrawFarLand): for the world's scene, ours later in the same picture. If that
/// could not be drawn the last time the game's is, so that there is never none.
///
/// @param scene  The scene.
/// @return What the game's function returns; 0 (all went well) in its place.
static uint64_t draw_far_land_detour(const uint8_t* scene) {
    if (!g_on || scene != wsmod_world_scene()) {
        return g_real_draw_far_land(scene);
    }
    g_wanted = scene;
    return g_missed ? g_real_draw_far_land(scene) : 0;
}

/// The length of three floats.
///
/// @param v  The three.
/// @return Their length.
static float length_of(const float v[3]) {
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/// Fills in how the scene is seen.
///
/// @param scene  The scene.
/// @param out    Receives it.
/// @return False if the scene has no view distance.
static bool fill_view(const uint8_t* scene, WSModLandConstants* out) {
    float columns[4][4]; // the game's: column by column
    float middle[3];
    float eye[3];
    float fade[2];
    memcpy(columns, scene + WSMOD_SCENE_TO_CLIP, sizeof columns);
    memcpy(middle, scene + WSMOD_SCENE_MIDDLE, sizeof middle);
    memcpy(eye, scene + WSMOD_SCENE_VIEW_AXES + 3 * sizeof columns[0], sizeof eye);
    memcpy(fade, &wsmod_outdoor_light_of(scene)[WSMOD_SUN_BLOCK_EDGE_START], sizeof fade);
    for (size_t row = 0; row < 4; row++) {
        double moved = columns[3][row]; // a place relative to the middle needs less exact numbers than one in the world
        for (size_t c = 0; c < 3; c++) {
            out->to_clip[row][c] = columns[c][row];
            moved += (double)columns[c][row] * (double)middle[c];
        }
        out->to_clip[row][3] = (float)moved;
    }
    memcpy(out->middle, middle, sizeof middle);
    for (size_t c = 0; c < 3; c++) {
        out->eye[c] = eye[c] - middle[c];
    }
    // the first two rows are the view's axes, stretched; the last is where it looks
    for (size_t axis = 0; axis < 2; axis++) {
        const float stretched = length_of(out->to_clip[axis]);
        out->view[axis] = 1.0f / stretched;
        for (size_t c = 0; c < 3; c++) {
            out->axes[axis][c] = out->to_clip[axis][c] / stretched;
        }
    }
    memcpy(out->axes[2], out->to_clip[3], 3 * sizeof(float));
    float projection[4][4];
    memcpy(projection, scene + WSMOD_SCENE_PROJECTION, sizeof projection);
    // the depth is (z * p22 + p32) / (z * p23), and z * p23 the metres along the view. From the projection alone:
    // to_clip is rounded differently for each way the camera looks, and worked out of that it was up to 3.5 m off at
    // 600 m
    out->view[2] = projection[2][2] * projection[2][3];
    out->view[3] = projection[3][2];
    out->screen[2] = fade[0];
    out->screen[3] = fade[1];
    return fade[0] > 0.0f && fade[1] > fade[0];
}

/// Fills in the light and the haze.
///
/// @param light  The outdoors' light.
/// @param out    Receives them.
static void fill_light(const WSModOutdoorLight* light, WSModLandConstants* out) {
    const float share = wsmod_sky_light_ground_share(); // the near land goes dark while the sun hands over to the moon
    for (size_t colour = 0; colour < 3; colour++) {
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_SKY_NUMBERS; i++) {
            out->sky[i][colour] = light->block[colour * WSMOD_SUN_BLOCK_SKY_STRIDE + i];
        }
        out->sun[colour] = light->block[WSMOD_SUN_BLOCK_SUN + colour] * share;
        out->to_sun[colour] = light->block[WSMOD_SUN_BLOCK_TO_SUN + colour];
    }
    for (size_t axis = 0; axis < 3; axis++) {
        memcpy(out->light_axes[axis], light->camera[axis], sizeof light->camera[axis]);
    }
    float left[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(left, light->block, sizeof left);
    wsmod_haze_thin(left, true);
    const WSModHazeThickness thickness = wsmod_haze_thickness(left);
    out->haze[0] = thickness.per_m2;
    out->haze[1] = thickness.full;
}

/// Finds the picture of the sky the outdoors' haze takes its colour from. It is the last haze laid unless the camera is
/// in a room: then the last such picture is taken, which is the same texture.
///
/// @param scene  The scene.
static void find_sky(const uint8_t* scene) {
    uint64_t room;
    memcpy(&room, scene + SCENE_CAMERA_ROOM, sizeof room);
    if (room != 0) {
        return;
    }
    WSMOD_RELEASE_CLEAR(g_sky);
    ID3D11DeviceContext_PSGetShaderResources(g_context, FOG_SKY_SLOT, 1, &g_sky);
}

/// Whether what is bound is the world's light and its depth: they are as large as each other.
///
/// @param light  The target; can be nullptr.
/// @param depth  The depth; can be nullptr.
/// @return True if so.
static bool are_the_worlds(ID3D11RenderTargetView* light, ID3D11DepthStencilView* depth) {
    if (!light || !depth) {
        return false;
    }
    UINT light_width = 0;
    UINT light_height = 0;
    UINT depth_width = 0;
    UINT depth_height = 0;
    wsmod_d3d11_view_size((ID3D11View*)light, &light_width, &light_height);
    wsmod_d3d11_view_size((ID3D11View*)depth, &depth_width, &depth_height);
    return light_width == depth_width && light_height == depth_height;
}

/// Asks whether a box is hidden (see WSModLandHidden).
///
/// @param scene  The scene.
/// @param min    The box's smallest corner.
/// @param max    Its largest.
/// @return True if so.
static bool box_hidden(const void* scene, const float min[3], const float max[3]) {
    return wsmod_scene_view_box_hidden(scene, min, max);
}

/// Chooses the trees on the land.
///
/// @param constants  How it is seen.
/// @param drawing    Receives them.
static void choose_trees(const WSModLandConstants* constants, WSModLandDrawing* drawing) {
    static WSModTreeDrawn trees[WSMOD_MOST_TREES_DRAWN]; // only the thread's that renders
    drawing->tree_count = 0;
    if (!g_with_trees) {
        return;
    }
    WSModTreeView view = {.far_m = WSMOD_LAND_END_M, .solid = wsmod_object_list_solid};
    memcpy(view.middle, constants->middle, sizeof view.middle);
    memcpy(view.eye, constants->eye, sizeof view.eye);
    memcpy(view.to_clip, constants->to_clip, sizeof view.to_clip);
    drawing->trees = trees;
    drawing->tree_count = wsmod_far_trees_choose(&view, trees);
    drawing->tree_pictures = wsmod_tree_pictures_view();
}

/// Draws the land.
///
/// @param scene  The world's scene.
/// @param light  The world's light.
/// @param depth  Its depth.
/// @return False if it cannot be drawn.
static bool draw_land(const uint8_t* scene, ID3D11RenderTargetView* light, ID3D11DepthStencilView* depth) {
    static WSModLandDrawing drawing; // 33 KB, only the thread's that renders
    WSModLandConstants* constants = &drawing.constants;
    WSModOutdoorLight outdoors;
    if (!fill_view(scene, constants) || !wsmod_outdoor_light_get(&outdoors)) {
        return false;
    }
    fill_light(&outdoors, constants);
    void* picture;
    memcpy(&picture, (const uint8_t*)wsmod_outdoor_light_of(scene) + BLOCK_SKY_PICTURE, sizeof picture);
    g_place_in_sky(*g_helper, picture, constants->to_picture);

    WSModPatchView view = {
            .start = constants->screen[2], .range = wsmod_land_ground_range, .hidden = box_hidden,
            .hidden_context = scene,
        };
    memcpy(view.middle, constants->middle, sizeof view.middle);
    memcpy(view.eye, constants->eye, sizeof view.eye);
    memcpy(view.to_clip, constants->to_clip, sizeof view.to_clip);
    drawing.patch_count = wsmod_choose_patches(&view, &drawing.patches);
    if (drawing.patch_count == 0) {
        return true; // nothing of it shows
    }
    choose_trees(constants, &drawing);
    drawing.ground = wsmod_land_textures_views();
    drawing.sky = g_sky;
    drawing.light = light;
    drawing.depth = depth;
    if (!wsmod_land_draw(&drawing)) {
        return false;
    }
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("distance_render: the far land is drawn behind the detailed world");
    }
    return true;
}

/// The world is lit and all its haze is over it: if its far land was to be drawn, ours is now.
static void haze_laid() {
    const uint8_t* scene = g_wanted;
    g_wanted = nullptr;
    if (!scene) {
        return;
    }
    ID3D11RenderTargetView* light = nullptr;
    ID3D11DepthStencilView* depth = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(g_context, 1, &light, &depth);
    find_sky(scene);
    g_missed = !g_sky || !are_the_worlds(light, depth) || !draw_land(scene, light, depth);
    static bool said;
    if (g_missed && !said) {
        said = true;
        wsmod_log("distance_render: the far land could not be drawn in a picture (light %s, depth %s, sky %s): the "
                  "game's is in the next", light ? "there" : "missing", depth ? "there" : "missing",
                  g_sky ? "there" : "missing");
    }
    WSMOD_RELEASE(light);
    WSMOD_RELEASE(depth);
}

/// Checks the game's code, then hooks it.
bool wsmod_far_land_install() {
    g_helper = wsmod_game_image_rva_to_ptr(HELPER_POINTER_RVA, sizeof(void*));
    if (!g_helper || !wsmod_game_image_matches_pattern(DRAW_FAR_LAND_RVA, DRAW_FAR_LAND_START) ||
        !wsmod_game_image_matches_pattern(PLACE_IN_SKY_RVA, PLACE_IN_SKY_START)) {
        wsmod_log("distance_render: the far land's code is not the build this knows: it stays the game's");
        return false;
    }
    g_place_in_sky = wsmod_game_image_rva_to_ptr(PLACE_IN_SKY_RVA, 1);
    // the step first: without it the game's land would be left out and none drawn
    if (!wsmod_render_stage_watch(WSMOD_STAGE_HAZE_LAID, haze_laid) ||
        !wsmod_hook_install(DRAW_FAR_LAND_RVA, (void*)draw_far_land_detour, (void**)&g_real_draw_far_land)) {
        wsmod_log("distance_render: could not hook the far land: it stays the game's");
        return false;
    }
    return true;
}

/// Keeps the context if all can be made.
bool wsmod_far_land_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    if (!wsmod_land_drawing_init(device, immediate)) {
        return false;
    }
    g_context = immediate;
    return true;
}

/// From the next picture on.
void wsmod_far_land_set(const bool on, const bool with_trees) {
    g_with_trees = with_trees;
    g_on = on && g_context;
    g_wanted = nullptr;
}
