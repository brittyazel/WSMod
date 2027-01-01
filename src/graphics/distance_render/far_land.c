// far_land.c - see far_land.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_land.h"

#include "far_camera.h"
#include "far_sea.h"
#include "haze.h"
#include "land_drawing.h"
#include "land_ground.h"
#include "land_patches.h"
#include "land_textures.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/game/far_glow.h"
#include "../../platform/game/image.h"
#include "../../platform/game/outdoor_light.h"
#include "../../platform/game/render_stage.h"
#include "../../platform/game/renderer_layout.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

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
/// @param place    Receives it: the pixel's place, less a half, times the first two and the last two added. It has to be
///                 16-byte aligned: it is written with movaps.
typedef void PlaceInSky(const void* helper, void* picture, float place[4]);
static constexpr uint32_t PLACE_IN_SKY_RVA = 0x262570;
#define PLACE_IN_SKY_START "48 89 5C 24 08 57 48 83 EC 40 49 8B D8 48 8B F9 48 85 D2 0F 84 0A 01 00"

/// Where a scene's block of light has the sky's picture (a pointer), and the scene the room the camera is in.
static constexpr size_t BLOCK_SKY_PICTURE = 0x300;
/// And the sky all around, whose last channel is how much cloud there is (a pointer to the game's texture object, a
/// cube's: FUN_1402a7350 makes its views); and how dark the clouds' shadows are at most.
static constexpr size_t BLOCK_SKY_AROUND = 0x2f8;
static constexpr size_t BLOCK_CLOUDS = 0x2e8;
/// Where a texture object has its ID3D11Texture2D, and a scene the place its clouds' shadows are measured from.
static constexpr size_t OBJECT_TEXTURE = 0x70;
static constexpr size_t SCENE_CLOUDS_FROM = 0x360;
static constexpr size_t SCENE_CAMERA_ROOM = 0x1538;
/// The register FogPS reads that picture from.
static constexpr UINT FOG_SKY_SLOT = 0;

static DrawFarLand draw_far_land_detour;
static DrawFarLand* g_real_draw_far_land;
static PlaceInSky* g_place_in_sky;
static void* const* g_helper;

static ID3D11DeviceContext* g_context; ///< The game's immediate context; nullptr: nothing can be drawn.
static bool g_on;
static const uint8_t* g_wanted; ///< The scene whose far land was to be drawn: ours is, once its haze is laid.
static bool g_missed; ///< What it is drawn with was not there the last time.
static ID3D11ShaderResourceView* g_sky; ///< The outdoors' picture of the sky, as last bound for its haze.
static ID3D11ShaderResourceView* g_clouds; ///< The sky all around; nullptr: there is none.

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

/// Fills in how the scene is seen.
///
/// @param scene  The scene.
/// @param out    Receives it.
/// @return False if the scene has no view distance.
static bool fill_view(const uint8_t* scene, WSModFarConstants* out) {
    float fade[2];
    memcpy(fade, &wsmod_outdoor_light_of(scene)[WSMOD_SUN_BLOCK_EDGE_START], sizeof fade);
    wsmod_far_camera(scene, out);
    out->screen[2] = fade[0];
    out->screen[3] = fade[1];
    return fade[0] > 0.0f && fade[1] > fade[0];
}

/// Fills in the light and the haze.
///
/// @param light  The outdoors' light.
/// @param out    Receives them.
static void fill_light(const WSModOutdoorLight* light, WSModFarConstants* out) {
    const float share = wsmod_sky_light_ground_share(); // the near land goes dark while the sun hands over to the moon
    for (size_t color = 0; color < 3; color++) {
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_SKY_NUMBERS; i++) {
            out->sky[i][color] = light->block[color * WSMOD_SUN_BLOCK_SKY_STRIDE + i];
        }
        out->sun[color] = light->block[WSMOD_SUN_BLOCK_SUN + color] * share;
        out->to_sun[color] = light->block[WSMOD_SUN_BLOCK_TO_SUN + color];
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

/// Finds the picture of the sky the outdoors' haze takes its color from. It is the last haze laid unless the camera is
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

/// Has a view of the sky all around, if the scene has one.
///
/// @param scene  The scene.
static void find_clouds(const uint8_t* scene) {
    uint64_t object;
    ID3D11Texture2D* texture = nullptr;
    memcpy(&object, (const uint8_t*)wsmod_outdoor_light_of(scene) + BLOCK_SKY_AROUND, sizeof object);
    (void)wsmod_memory_read(object + OBJECT_TEXTURE, &texture, sizeof texture); // else: there is none
    if (texture && wsmod_d3d11_view_is_of((ID3D11View*)g_clouds, texture)) {
        return;
    }
    WSMOD_RELEASE_CLEAR(g_clouds);
    if (!texture) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(texture, &desc);
    if ((desc.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) != 0) {
        const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
                .Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE,
                .TextureCube = {.MipLevels = 1},
            };
        ID3D11Device* device = nullptr;
        ID3D11DeviceContext_GetDevice(g_context, &device);
        if (FAILED(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, &view, &g_clouds))) {
            g_clouds = nullptr;
        }
        WSMOD_RELEASE(device);
    }
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("distance_render: %s", g_clouds
                                             ? "clouds cast shadows on the far land too"
                                             : "the clouds cannot be read: the far land has none of their shadows");
    }
}

/// Fills in how dark the clouds' shadows are, and where they are measured from.
///
/// @param scene  The scene; its middle is filled in already.
/// @param out    Receives them.
static void fill_clouds(const uint8_t* scene, WSModFarConstants* out) {
    float from[3];
    memcpy(from, scene + SCENE_CLOUDS_FROM, sizeof from);
    for (size_t axis = 0; axis < 3; axis++) {
        out->clouds[axis] = from[axis] - out->middle[axis];
    }
    out->clouds[3] = 0.0f;
    if (g_clouds) {
        memcpy(&out->clouds[3], (const uint8_t*)wsmod_outdoor_light_of(scene) + BLOCK_CLOUDS, sizeof out->clouds[3]);
    }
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

/// Draws the land.
///
/// @param scene  The world's scene.
/// @param light  The world's light.
/// @param depth  Its depth.
/// @return False if it cannot be drawn.
static bool draw_land(const uint8_t* scene, ID3D11RenderTargetView* light, ID3D11DepthStencilView* depth) {
    static WSModLandDrawing drawing; // 33 KB, only the thread's that renders
    WSModFarConstants* constants = &drawing.constants;
    WSModOutdoorLight outdoors;
    if (!fill_view(scene, constants) || !wsmod_outdoor_light_get(&outdoors)) {
        return false;
    }
    fill_light(&outdoors, constants);
    find_clouds(scene);
    fill_clouds(scene, constants);
    const WSModFarGlow glow = wsmod_far_glow();
    memcpy(constants->glow, &glow, sizeof glow);
    void* picture;
    memcpy(&picture, (const uint8_t*)wsmod_outdoor_light_of(scene) + BLOCK_SKY_PICTURE, sizeof picture);
    alignas(16) float to_picture[4];
    g_place_in_sky(*g_helper, picture, to_picture);
    memcpy(constants->to_picture, to_picture, sizeof to_picture);

    WSModPatchView view = {
            .start = constants->screen[2], .range = wsmod_land_ground_range,
            .hidden = wsmod_scene_view_box_hidden, .scene = scene,
        };
    memcpy(view.middle, constants->middle, sizeof view.middle);
    memcpy(view.eye, constants->eye, sizeof view.eye);
    memcpy(view.to_clip, constants->to_clip, sizeof view.to_clip);
    drawing.patch_count = wsmod_choose_patches(&view, &drawing.patches);
    if (drawing.patch_count == 0 && !wsmod_far_sea_distance()) {
        return true; // nothing of it shows
    }
    drawing.ground = wsmod_land_textures_views();
    drawing.scene = scene;
    drawing.sky = g_sky;
    drawing.clouds = g_clouds;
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
    g_helper = wsmod_game_image_rva_to_ptr(WSMOD_RENDERER_HELPER_POINTER_RVA, sizeof(void*));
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
    (void)wsmod_far_sea_install(); // else it ends at the view distance
    return true;
}

/// Keeps the context if all can be made.
bool wsmod_far_land_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    if (!wsmod_land_drawing_init(device, immediate)) {
        return false;
    }
    g_context = immediate;
    (void)wsmod_far_sea_init(device, immediate); // else it ends at the view distance
    return true;
}

/// From the next picture on.
void wsmod_far_land_set(const bool on) {
    g_on = on && g_context;
    g_wanted = nullptr;
    wsmod_far_sea_set(g_on && !g_missed);
}
