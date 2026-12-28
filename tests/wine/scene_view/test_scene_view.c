// test_scene_view.c - tests of `game/scene_view` (its shadow map used again too), and of `occlusion_cull`'s
// `unseen_props`, `hidden_characters` and `hidden_rooms`
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: it keeps the detours scene_view
// asks to install and calls them as the game would, on a scene that is plain memory. The box test's detour is the
// real assembly wrapper, called with the registers the game's prop list keeps across the call.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/occlusion_cull/hidden_characters.h"
#include "performance/occlusion_cull/hidden_rooms.h"
#include "performance/occlusion_cull/unseen_props.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/game/outdoor_light.h"
#include "platform/game/scene_view.h"
#include "platform/game/world.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <windows.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static constexpr uint32_t BOX_VISIBLE_RVA = 0x35bdf0;
static constexpr uint32_t SHADOW_RENDER_RVA = 0x36f190;
static constexpr uint32_t LIST_CHARACTERS_RVA = 0x35b0e0;
static constexpr uint32_t WORLD_RVA = 0xc65898;
static constexpr uint32_t TO_SUN_RVA = 0xc7ac50;
static constexpr size_t IMAGE_SIZE = 0xc80000;

typedef uint64_t BoxVisible(const uint8_t* scene, const float* bounds);
typedef uint64_t ShadowRender(uint8_t* scene, const float* view, const float* inverse, const float* projection);

typedef void ListCharacters(uint8_t* scene, void* parameters, uint64_t index, void* passed_on);

static uint8_t* g_image;
static ListCharacters* g_list_characters;
static uint8_t g_characters[2][0x4b0]; ///< One in the open, one hidden (see wsmod_occlusion_map_test here).
static uint8_t g_character_models[2][0x640];
static WSModOcclusionMap g_map;
static uint8_t g_world[0x7250];
static uint8_t g_scene[0x1a00];
static uint8_t g_other_scene[0x1a00];
static void* g_box_visible; ///< The wrapper.
static ShadowRender* g_shadow_render;
static bool g_known = true; ///< The game's bytes match.
static bool g_switch_on; ///< The off switch file is there.
static char g_last_log[512];
static uint64_t g_result = 7; ///< What the game's shadow render returns.
static unsigned g_renders; ///< How often it ran.
static float g_uv_a_metre; ///< What a render leaves in that matrix's first place; 0: a pattern of its own.

/// Boxes: in view; out of it with the shadow falling in; out of it for good; and one the game itself leaves out.
static const float IN_VIEW[8] = {0, 0, 0, 0, 1, 2, 1, 0};
static const float SHADOW_IN_VIEW[8] = {-20, 0, 0, 0, -19, 2, 1, 0};
static const float UNSEEN[8] = {50, 0, 0, 0, 51, 2, 1, 0};
static const float GAME_LEAVES_OUT[8] = {1000, 0, 0, 0, 1001, 2, 1, 0};

// what the shadow render saw
static bool g_answers[4];
static bool g_had_camera;
static bool g_camera_right;

// what is around a point (test_around): the props, two ground tiles and a room that link to them, and what was seen
typedef uint64_t SetView(uint8_t* scene, const void* view, const void* inverse, const float* projection,
                         const float* corners);
typedef uint64_t ListProps(uint8_t* scene);
static constexpr uint32_t SET_VIEW_RVA = 0x36ec90;
static constexpr uint32_t LIST_PROPS_RVA = 0x3640d0;
#define PROPS 4
static SetView* g_set_view;
static ListProps* g_list_props;
static uint8_t g_props[PROPS][0x500];
static float g_strengths_seen[PROPS]; ///< The props' shadows while the game listed them.
static uint32_t g_draws_seen; ///< What the scene was to draw while it rendered.
static float g_plane_seen; ///< How far off the first side plane was then.

/// Keeps the last line logged.
void wsmod_log(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(g_last_log, sizeof g_last_log, format, arguments);
    va_end(arguments);
}

/// The stand-in image.
uintptr_t wsmod_game_image_base() {
    return (uintptr_t)g_image;
}

/// Into the stand-in image.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    return rva + length <= IMAGE_SIZE ? g_image + rva : nullptr;
}

/// As g_known says, but never for a function already hooked: its first bytes are the hook's jump by then.
bool wsmod_game_image_matches(const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    const bool hooked = (rva == BOX_VISIBLE_RVA && g_box_visible) || (rva == SHADOW_RENDER_RVA && g_shadow_render) ||
        (rva == LIST_CHARACTERS_RVA && g_list_characters) || (rva == SET_VIEW_RVA && g_set_view) ||
        (rva == LIST_PROPS_RVA && g_list_props);
    return g_known && !hooked;
}

/// The game's box test: everything short of x = 1000 is in view. Writes over the registers the game's own may.
///
/// @param scene   Unused.
/// @param bounds  The box.
/// @return 1 or 0 in eax, with rubbish above it.
static uint64_t game_box_visible([[maybe_unused]] const uint8_t* scene, const float* bounds) {
    const uint64_t rubbish = 0xabcd00000000u;
    return rubbish | (bounds[0] < 1000.0f ? 1u : 0u);
}

/// Calls the wrapper with values in the registers the game keeps across the call, and checks they are kept.
///
/// @param scene   The scene.
/// @param bounds  The box.
/// @return Whether the box is in view.
static bool box_visible(const uint8_t* scene, const float* bounds) {
    uint64_t answer = (uint64_t)(uintptr_t)g_box_visible;
    uint64_t kept_9 = 0;
    uint64_t kept_10 = 0;
    uint64_t kept_11 = 0;
    uint64_t kept_xmm = 0;
    __asm__ volatile(
        "movq $0x1909, %%r9\n"
        "movq $0x1910, %%r10\n"
        "movq $0x1911, %%r11\n"
        "movq %%r11, %%xmm5\n"
        "subq $32, %%rsp\n"
        "callq *%%rax\n"
        "addq $32, %%rsp\n"
        "movq %%r9, %[r9]\n"
        "movq %%r10, %[r10]\n"
        "movq %%r11, %[r11]\n"
        "movq %%xmm5, %[xmm]\n"
        : "+a"(answer), [r9] "=&r"(kept_9), [r10] "=&r"(kept_10), [r11] "=&r"(kept_11), [xmm] "=&r"(kept_xmm),
          "+c"(scene), "+d"(bounds)
        :
        : "r8", "r9", "r10", "r11", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "memory", "cc");
    CHECK(kept_9 == 0x1909 && kept_10 == 0x1910 && kept_11 == 0x1911 && kept_xmm == 0x1911);
    return (uint32_t)answer != 0;
}

/// The game's shadow render: replaces the planes with the light's (which see everything), then lists the boxes.
///
/// @param scene       The scene.
/// @param view        Unused.
/// @param inverse     Unused.
/// @param projection  Unused.
/// @return g_result, to see it handed on.
static uint64_t game_shadow_render(uint8_t* scene, [[maybe_unused]] const float* view,
                                   [[maybe_unused]] const float* inverse, [[maybe_unused]] const float* projection) {
    float camera_planes[6][4];
    memcpy(camera_planes, scene + WSMOD_SCENE_PLANES, sizeof camera_planes);
    memset(scene + WSMOD_SCENE_PLANES, 0, sizeof camera_planes);
    int32_t kind = 1;
    memcpy(scene + 0x1818, &kind, sizeof kind);
    CHECK(wsmod_scene_view_shadow_camera(scene) == nullptr); // the camera's view, still
    kind = 2;
    memcpy(scene + 0x1818, &kind, sizeof kind);
    const WSModShadowCamera* camera = wsmod_scene_view_shadow_camera(scene);
    g_had_camera = camera != nullptr;
    g_camera_right = camera && memcmp(camera->planes, camera_planes, sizeof camera_planes) == 0 &&
        camera->eye[0] == 1.0f && camera->eye[1] == 2.0f && camera->eye[2] == 3.0f &&
        camera->from_sun[0] == 0.5f && camera->from_sun[1] < -0.7f && camera->from_sun[2] == 0.5f;
    g_answers[0] = box_visible(scene, IN_VIEW);
    g_answers[1] = box_visible(scene, SHADOW_IN_VIEW);
    g_answers[2] = box_visible(scene, UNSEEN);
    g_answers[3] = box_visible(scene, GAME_LEAVES_OUT);
    memcpy(&g_draws_seen, scene + 0x80, sizeof g_draws_seen);
    if (g_set_view && g_list_props) {
        CHECK(g_set_view(scene, nullptr, nullptr, nullptr, nullptr) == 3);
        memcpy(&g_plane_seen, scene + WSMOD_SCENE_PLANES + 3 * sizeof(float), sizeof g_plane_seen);
        CHECK(g_list_props(scene) == 5);
    }
    g_renders++;
    memset(scene + 0xd10, (int)(g_renders & 0xff), 64); // the matrix from the world to the map
    if (g_uv_a_metre != 0.0f) {
        memcpy(scene + 0xd10, &g_uv_a_metre, sizeof g_uv_a_metre);
    }
    memcpy(scene + 0xda8, scene + 0x1578, 8); // the map the lighting reads
    return g_result;
}

/// The game's listing of a view's scenery: notes the props' shadows as it would find them.
///
/// @param scene  Unused.
/// @return 5, to see it handed on.
static uint64_t game_list_props([[maybe_unused]] uint8_t* scene) {
    for (int i = 0; i < PROPS; i++) {
        memcpy(&g_strengths_seen[i], g_props[i] + 0x80, sizeof(float));
    }
    return 5;
}

/// The game's setting of a view: one side plane, 500 m off across x.
///
/// @param scene       The scene.
/// @param view        Unused.
/// @param inverse     Unused.
/// @param projection  Unused.
/// @param corners     Unused.
/// @return 3, to see it handed on.
static uint64_t game_set_view(uint8_t* scene, [[maybe_unused]] const void* view, [[maybe_unused]] const void* inverse,
                              [[maybe_unused]] const float* projection, [[maybe_unused]] const float* corners) {
    const float across[4] = {0.70710677f, 0.0f, -0.70710677f, -500.0f}; // along it the sunlight runs
    memcpy(scene + WSMOD_SCENE_PLANES, across, sizeof across);
    return 3;
}

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put_pointer(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// The depth map: everything past x = 100 is hidden.
WSModOcclusionResult wsmod_occlusion_map_test(const WSModOcclusionMap* map, const float min[3],
                                              [[maybe_unused]] const float max[3]) {
    CHECK(map == &g_map);
    return min[0] > 100.0f ? WSMOD_OCCLUSION_HIDDEN : WSMOD_OCCLUSION_SEEN;
}

/// The game's listing: both characters, none marked as drawn.
///
/// @param scene       The scene.
/// @param parameters  Handed on.
/// @param index       Handed on.
/// @param passed_on   Handed on.
static void game_list_characters(uint8_t* scene, void* parameters, const uint64_t index, void* passed_on) {
    CHECK(parameters == &g_map && index == 0x123456789u && passed_on == g_image);
    uint8_t* link = scene + 0x14a8;
    for (size_t i = 0; i < 2; i++) {
        uint8_t* character = g_characters[i];
        const float x = i == 0 ? 0.0f : 200.0f;
        const float min[3] = {x, 0, 0};
        const float max[3] = {x + 1, 2, 1};
        memset(character, 0, sizeof g_characters[i]);
        put_pointer(character + 0x20, g_character_models[i]);
        memcpy(character + 0x100, min, sizeof min);
        memcpy(character + 0x110, max, sizeof max);
        put_pointer(character + 0x440, link);
        put_pointer(link, character);
        link = character + 0x448;
    }
    put_pointer(link, nullptr);
}

/// Keeps the detour and hands out the stand-in for the function at that RVA.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    if (rva == BOX_VISIBLE_RVA) {
        CHECK(!g_box_visible); // hooked once
        g_box_visible = detour;
        *original = (void*)game_box_visible;
        return true;
    }
    if (rva == SHADOW_RENDER_RVA) {
        CHECK(!g_shadow_render);
        g_shadow_render = (ShadowRender*)detour;
        *original = (void*)game_shadow_render;
        return true;
    }
    if (rva == LIST_CHARACTERS_RVA) {
        CHECK(!g_list_characters);
        g_list_characters = (ListCharacters*)detour;
        *original = (void*)game_list_characters;
        return true;
    }
    if (rva == SET_VIEW_RVA) {
        CHECK(!g_set_view);
        g_set_view = (SetView*)detour;
        *original = (void*)game_set_view;
        return true;
    }
    if (rva == LIST_PROPS_RVA) {
        CHECK(!g_list_props);
        g_list_props = (ListProps*)detour;
        *original = (void*)game_list_props;
        return true;
    }
    return false;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, [[maybe_unused]] const char* relative) {
    return true;
}

/// Follows g_switch_on.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_switch_on;
    file_switch->on = g_switch_on;
    return changed;
}

/// As occlusion_cull's handler does for props.
///
/// @param context     Unused.
/// @param scene       The scene.
/// @param bounds      The box.
/// @param returns_to  Unused (the wrapper's caller is checked by where it is, in the test).
/// @param in_view     The game's answer.
/// @return True to leave the box out.
static bool leave_out([[maybe_unused]] void* context, const uint8_t* scene, const float* bounds,
                      const uintptr_t returns_to, const bool in_view) {
    CHECK(returns_to > (uintptr_t)box_visible && returns_to < (uintptr_t)box_visible + 0x400);
    const WSModShadowCamera* camera = wsmod_scene_view_shadow_camera(scene);
    return in_view && camera && wsmod_unseen_props_leave_out(camera, bounds);
}

/// Renders a scene's shadow map, with the camera seeing x and z from -10 to 10.
///
/// @param scene  The scene.
/// @return The boxes' answers as bits, IN_VIEW the lowest.
static unsigned render(uint8_t* scene) {
    static const float VIEW[6][4] = {
            {1, 0, 0, -10}, {-1, 0, 0, -10}, {0, 1, 0, -20}, {0, -1, 0, -5}, {0, 0, 1, -10}, {0, 0, -1, -10},
        };
    static const float EYE[3] = {1, 2, 3};
    memcpy(scene + WSMOD_SCENE_PLANES, VIEW, sizeof VIEW);
    memcpy(scene + 0x390, EYE, sizeof EYE);
    CHECK(g_shadow_render(scene, nullptr, nullptr, nullptr) == 7);
    CHECK(wsmod_scene_view_shadow_camera(scene) == nullptr); // over
    unsigned bits = 0;
    for (unsigned i = 0; i < 4; i++) {
        bits |= (g_answers[i] ? 1u : 0u) << i;
    }
    return bits;
}

/// A feature that can tell what is hidden: in the scene, boxes that start past 100 to the east.
///
/// @param scene  The scene.
/// @param min    The box's smallest corner.
/// @param max    Its largest.
/// @return True if it is hidden.
static bool hidden_past_100(const uint8_t* scene, const float min[3], const float max[3]) {
    CHECK(max[0] >= min[0]);
    return scene == g_scene && min[0] > 100.0f;
}

/// Nothing is hidden until a feature can tell; then its answer is handed on.
static void test_box_hidden() {
    const float near_min[3] = {90.0f, 0.0f, 0.0f};
    const float far_min[3] = {110.0f, 0.0f, 0.0f};
    const float max[3] = {120.0f, 1.0f, 1.0f};
    CHECK(!wsmod_scene_view_box_hidden(g_scene, far_min, max));
    wsmod_scene_view_set_box_hidden(hidden_past_100);
    CHECK(wsmod_scene_view_box_hidden(g_scene, far_min, max));
    CHECK(!wsmod_scene_view_box_hidden(g_scene, near_min, max));
    CHECK(!wsmod_scene_view_box_hidden(g_other_scene, far_min, max));
    wsmod_scene_view_set_box_hidden(nullptr);
}

/// Only the prop that cannot show is left out, only of the world's shadow map, and none while the switch or the
/// feature is off or before the sun is set; outside the render the camera's view keeps every box.
static void test_props() {
    CHECK(render(g_scene) == 0b011 && g_had_camera && g_camera_right);
    CHECK(render(g_other_scene) == 0b111 && !g_had_camera);
    CHECK(box_visible(g_scene, UNSEEN) && !box_visible(g_scene, GAME_LEAVES_OUT));
    g_switch_on = true;
    CHECK(render(g_scene) == 0b111 && strstr(g_last_log, "skip_unseen_shadows off") != nullptr);
    g_switch_on = false;
    CHECK(render(g_scene) == 0b011);
    wsmod_unseen_props_pause(true);
    CHECK(render(g_scene) == 0b111);
    wsmod_unseen_props_pause(false);
    float to_sun[3];
    memcpy(to_sun, g_image + TO_SUN_RVA, sizeof to_sun);
    memset(g_image + TO_SUN_RVA, 0, sizeof to_sun);
    CHECK(render(g_scene) == 0b111 && !g_had_camera);
    memcpy(g_image + TO_SUN_RVA, to_sun, sizeof to_sun);
    put_pointer(g_image + WORLD_RVA, nullptr);
    CHECK(render(g_scene) == 0b111 && !g_had_camera); // no world
    put_pointer(g_image + WORLD_RVA, g_world);
    CHECK(render(g_scene) == 0b011);
    // shadows that show only near the camera: the box whose shadow falls into view does so 15 m from it
    wsmod_scene_view_set_shadow_distance(100.0f);
    CHECK(render(g_scene) == 0b011);
    wsmod_scene_view_set_shadow_distance(1.0f);
    CHECK(render(g_scene) == 0b001);
    wsmod_scene_view_set_shadow_distance(0.0f);
    CHECK(render(g_scene) == 0b011);
    // the world's renders, three boxes the game keeps in each, but in the one with no sun set
    wsmod_unseen_props_log();
    CHECK(strstr(g_last_log, "per map drawn (9): 2.7 props in the shadow map's reach, 1.0 whose shadows cannot show, "
        "left out"));
    wsmod_scene_view_set_shadow_distance(1.0f);
    // and in the air further off (beams): it is needed for that, and no limit stays none
    wsmod_scene_view_set_air_distance(100.0f);
    CHECK(wsmod_scene_view_air_distance() == 100.0f);
    CHECK(render(g_scene) == 0b011);
    wsmod_scene_view_set_air_distance(0.5f);
    CHECK(render(g_scene) == 0b001);
    wsmod_scene_view_set_shadow_distance(0.0f);
    CHECK(render(g_scene) == 0b011);
    wsmod_scene_view_set_air_distance(0.0f);
    wsmod_scene_view_set_shadow_distance(1.0f);
    CHECK(render(g_scene) == 0b001);
    wsmod_scene_view_set_shadow_distance(0.0f);
}

static bool g_use_again; ///< What use_again answers.
static bool g_kept; ///< What it was told.
static unsigned g_told[2]; ///< How often a frame was told of: [1] with the map rendered.

/// As shadows decides.
///
/// @param kept        Whether the last map is there.
/// @param inverse     Checked to be the render's.
/// @param projection  Checked to be the render's.
/// @return g_use_again.
static bool use_again(const bool kept, const float* inverse, const float* projection) {
    CHECK(inverse == (const float*)g_world && projection == (const float*)g_image);
    g_kept = kept;
    return g_use_again;
}

/// As pose_cull counts frames.
///
/// @param rendered  Whether the map is rendered.
static void frame_told(const bool rendered) {
    g_told[rendered ? 1 : 0]++;
}

/// Whether what the lighting reads in a scene is what the last render left: the scene's map, and a matrix of the
/// render's number.
///
/// @param scene   The scene.
/// @param render  The render's number (g_renders after it).
/// @return True if it is.
static bool lit_by(const uint8_t* scene, const unsigned render) {
    uint8_t matrix[64];
    memset(matrix, (int)(render & 0xff), sizeof matrix);
    return memcmp(scene + 0xd10, matrix, sizeof matrix) == 0 && memcmp(scene + 0xda8, scene + 0x1578, 8) == 0;
}

/// One frame of a scene, whose light block the game has set up afresh: the shadow map's render as the game calls it.
///
/// @param scene  The scene.
/// @return Whether the game's render ran.
static bool frame(uint8_t* scene) {
    memset(scene + 0xd10, 0xee, 64);
    memset(scene + 0xda8, 0xee, 8);
    const unsigned before = g_renders;
    const uint64_t result = g_shadow_render(scene, nullptr, (const float*)g_world, (const float*)g_image);
    const bool rendered = g_renders != before;
    CHECK(result == (rendered ? g_result : 0));
    CHECK(wsmod_scene_view_shadow_camera(scene) == nullptr);
    return rendered;
}

/// Whether the shadows are cast from a direction, written with the height the game's has.
///
/// @param height  That height.
/// @param to_sun  The direction.
/// @return True if they are.
static bool shadows_from(const float height, const float to_sun[3]) {
    float given[3];
    memcpy(given, g_image + TO_SUN_RVA, sizeof given);
    const float times = height / to_sun[1];
    return given[1] == height && fabsf(given[0] - to_sun[0] * times) < 1e-5f &&
        fabsf(given[2] - to_sun[2] * times) < 1e-5f;
}

/// The last map is used again when that is decided and it is still the scene's, with what its render left put back; and
/// never after another scene's render, into another map, for another world's scene, or after a render that failed.
static void test_reuse() {
    int maps[2];
    put_pointer(g_scene + 0x1578, &maps[0]);
    put_pointer(g_other_scene + 0x1578, &maps[0]);
    CHECK(wsmod_scene_view_watch_shadows(frame_told) && wsmod_scene_view_reuse_shadows(use_again));
    CHECK(!wsmod_scene_view_reuse_shadows(use_again)); // one decides
    g_use_again = false;
    memset(g_told, 0, sizeof g_told);
    CHECK(frame(g_scene) && lit_by(g_scene, g_renders));
    CHECK(frame(g_scene) && g_kept && lit_by(g_scene, g_renders));
    CHECK(g_told[1] == 2 && g_told[0] == 0);
    g_use_again = true;
    CHECK(!frame(g_scene) && lit_by(g_scene, g_renders));
    CHECK(!frame(g_scene) && lit_by(g_scene, g_renders));
    CHECK(g_told[1] == 2 && g_told[0] == 2);
    CHECK(frame(g_other_scene) && g_told[1] == 2); // not the world's: not told of, but it may be the same map
    CHECK(frame(g_scene) && !g_kept);
    CHECK(!frame(g_scene) && g_kept);
    put_pointer(g_scene + 0x1578, &maps[1]);
    CHECK(frame(g_scene) && !g_kept && lit_by(g_scene, g_renders));
    CHECK(!frame(g_scene));
    put_pointer(g_other_scene + 0x1578, &maps[1]);
    put_pointer(g_world + 0x7248, g_other_scene);
    CHECK(frame(g_other_scene) && !g_kept);
    put_pointer(g_world + 0x7248, g_scene);
    CHECK(frame(g_scene) && !g_kept);
    CHECK(!frame(g_scene));
    g_use_again = false;
    g_result = 0x80004005u;
    CHECK(frame(g_scene));
    g_use_again = true;
    g_result = 7;
    CHECK(frame(g_scene) && !g_kept);
    CHECK(!frame(g_scene));
    // the shadows cast another way: not while a map drawn the old way is used, and put back the same way
    float games[3];
    memcpy(games, g_image + TO_SUN_RVA, sizeof games);
    const float higher[3] = {0.0f, 0.8f, 0.6f};
    wsmod_scene_view_set_to_sun(higher);
    CHECK(!frame(g_scene) && memcmp(g_image + TO_SUN_RVA, games, sizeof games) == 0);
    g_use_again = false;
    CHECK(frame(g_scene) && shadows_from(games[1], higher));
    g_use_again = true;
    wsmod_scene_view_set_to_sun(nullptr);
    CHECK(!frame(g_scene) && shadows_from(games[1], higher));
    g_use_again = false;
    CHECK(frame(g_scene) && memcmp(g_image + TO_SUN_RVA, games, sizeof games) == 0);
    // in another world the first map is the game's: the scene the last was drawn for may be gone, and is not read
    wsmod_scene_view_set_to_sun(higher);
    CHECK(frame(g_scene) && shadows_from(games[1], higher));
    put_pointer(g_world + 0x7248, g_other_scene);
    CHECK(frame(g_other_scene) && memcmp(g_image + TO_SUN_RVA, games, sizeof games) == 0);
    CHECK(frame(g_other_scene) && shadows_from(games[1], higher));
    put_pointer(g_world + 0x7248, g_scene);
    wsmod_scene_view_set_to_sun(nullptr);
    CHECK(frame(g_scene) && memcmp(g_image + TO_SUN_RVA, games, sizeof games) == 0);
    // once it is given back, another scene has the game's too, though the world draws no more maps
    wsmod_scene_view_set_to_sun(higher);
    CHECK(frame(g_scene) && shadows_from(games[1], higher));
    wsmod_scene_view_set_to_sun(nullptr);
    CHECK(frame(g_other_scene) && memcmp(g_image + TO_SUN_RVA, games, sizeof games) == 0);
    // a kilometre below the world's height 0 it turns by steps, each of which moves the map by whole squares of 1024
    g_uv_a_metre = 0.004575f;
    CHECK(frame(g_scene)); // which leaves that known
    float eye[3];
    memcpy(eye, g_scene + 0x390, sizeof eye);
    const float low[3] = {eye[0], -1040.0f, eye[2]};
    memcpy(g_scene + 0x390, low, sizeof low);
    float last = 0.0f;
    unsigned steps = 0;
    for (int i = 0; i < 40; i++) {
        const float slope = 0.5f + 0.00002f * (float)i;
        const float length = sqrtf(1.0f + slope * slope);
        const float to_sun[3] = {slope / length, 1.0f / length, 0.0f};
        wsmod_scene_view_set_to_sun(to_sun);
        CHECK(frame(g_scene));
        float given[3];
        memcpy(given, g_image + TO_SUN_RVA, sizeof given);
        const float squares = given[0] / given[1] * 1040.0f * g_uv_a_metre * 1024.0f;
        CHECK(given[1] == games[1] && fabsf(squares - roundf(squares)) < 0.02f);
        CHECK(fabsf(given[0] / given[1] - slope) < 0.0002f);
        steps += i > 0 && given[0] != last;
        last = given[0];
    }
    CHECK(steps >= 3 && steps <= 5);
    g_uv_a_metre = 0.0f;
    wsmod_scene_view_set_to_sun(nullptr);
    CHECK(frame(g_scene) && memcmp(g_image + TO_SUN_RVA, games, sizeof games) == 0);
    memcpy(g_scene + 0x390, eye, sizeof eye);
    g_use_again = true;
    put_pointer(g_scene + 0x1578, nullptr);
    CHECK(frame(g_scene) && !g_kept); // no map
}

/// Sets the depth map's camera to see 2,000 m to the east from a place on, and as far up, down and ahead as there is.
///
/// @param west  The least x in view.
static void see_from(const float west) {
    memset(&g_map.view_projection, 0, sizeof g_map.view_projection);
    g_map.view_projection.m[0][0] = 0.001f;
    g_map.view_projection.m[3][0] = -1.0f - west * 0.001f;
    g_map.view_projection.m[3][3] = 1.0f;
}

/// As occlusion_cull does for the camera's list of the world.
///
/// @param scene  The scene.
static void characters_listed(uint8_t* scene) {
    if (scene == g_scene) {
        wsmod_hidden_characters_leave_out(scene, &g_map);
    }
}

/// Lists a scene's characters.
///
/// @param scene  The scene.
/// @return Whether the hidden one is still listed; checks the other always is, and that neither is marked as drawn: for
///         one marked, the game works out its face and its whole pose for the interface.
static bool hidden_listed(uint8_t* scene) {
    g_list_characters(scene, &g_map, 0x123456789u, g_image);
    const uint8_t* first;
    const uint8_t* second;
    memcpy(&first, scene + 0x14a8, sizeof first);
    memcpy(&second, g_characters[0] + 0x448, sizeof second);
    CHECK(first == g_characters[0] && (!second || second == g_characters[1]));
    int32_t drawn[2];
    memcpy(&drawn[0], g_characters[0] + 0x3c0, sizeof drawn[0]);
    memcpy(&drawn[1], g_characters[1] + 0x3c0, sizeof drawn[1]);
    CHECK(drawn[0] == 0 && drawn[1] == 0);
    return second != nullptr;
}

/// The hidden character is left out of the world's list while culling, and not by the switch, when only counting, or of
/// another scene's.
static void test_characters() {
    wsmod_hidden_characters_frame();
    CHECK(!hidden_listed(g_scene) && hidden_listed(g_other_scene));
    g_switch_on = true;
    wsmod_hidden_characters_frame();
    CHECK(strstr(g_last_log, "hide_characters off") && hidden_listed(g_scene));
    g_switch_on = false;
    wsmod_hidden_characters_init(true); // only counting
    wsmod_hidden_characters_frame();
    CHECK(hidden_listed(g_scene));
    wsmod_hidden_characters_init(false);
    wsmod_hidden_characters_frame();
    CHECK(!hidden_listed(g_scene));
    wsmod_hidden_characters_log();
    CHECK(strstr(g_last_log, "(4 frames): 2.0 characters in view, 1.0 hidden, left out"));
}

/// One beside the camera's view is left out as well: the game listed it by a box larger than it is.
static void test_beside() {
    wsmod_hidden_characters_frame();
    see_from(50.0f);
    g_list_characters(g_scene, &g_map, 0x123456789u, g_image);
    const uint8_t* first;
    memcpy(&first, g_scene + 0x14a8, sizeof first);
    CHECK(!first); // the one in the open is beside the view, the other hidden
    see_from(-1000.0f);
}

/// From inside a room the scene's planes are narrowed to the doorway: one in the room, beside the doorway but in the
/// view, stays (it vanished in full sight), and the hidden one is still left out.
static void test_in_a_room() {
    wsmod_hidden_characters_frame();
    uint8_t planes[6 * 4 * sizeof(float)];
    memcpy(planes, g_scene + WSMOD_SCENE_PLANES, sizeof planes);
    const float past_the_door[4] = {-1.0f, 0.0f, 0.0f, 50.0f}; // in the doorway: x of 50 or more
    memcpy(g_scene + WSMOD_SCENE_PLANES, past_the_door, sizeof past_the_door);
    CHECK(!hidden_listed(g_scene));
    memcpy(g_scene + WSMOD_SCENE_PLANES, planes, sizeof planes);
}

static bool g_begins; ///< What around_begins answers.
static unsigned g_ended; ///< How often around_ends ran.

/// As shadows' maps of what is around the player ask.
///
/// @param scene    The scene.
/// @param at       Receives the origin.
/// @param reach_m  Receives 40 m.
/// @return g_begins.
static bool around_begins(const uint8_t* scene, float at[3], float* reach_m) {
    CHECK(scene == g_scene);
    memset(at, 0, 3 * sizeof(float));
    *reach_m = 40.0f;
    return g_begins;
}

/// Counts.
static void around_ends() {
    g_ended++;
}

/// Sets up a prop.
///
/// @param index     Which.
/// @param strength  How strong its shadow is.
/// @param radius    How wide it is.
static void set_prop(const int index, const float strength, const float radius) {
    memcpy(g_props[index] + 0x80, &strength, sizeof strength);
    memcpy(g_props[index] + 0x2a0, &radius, sizeof radius);
}

/// In a frame that uses the last map again, what is around a point is rendered: the ground and the effects left out,
/// the scenery and the characters not, the light's side planes moved in; and the props without a shadow, but for one too
/// wide, have one while the game lists them, those in a room too, and what they had after. In other frames, or when the
/// feature does not want it, nothing of that.
static void test_around() {
    static uint8_t tiles[2][0x600];
    static uint8_t nodes[2][0x40];
    static uint8_t links[5][0x20];
    static uint8_t room[0x150];
    static int map;
    const int linked[5] = {0, 1, 2, 0, 3}; // the first prop from both tiles; the last from the room
    for (int i = 0; i < 5; i++) {
        put_pointer(links[i] + 0x8, g_props[linked[i]]);
    }
    put_pointer(links[0] + 0x18, links[1]);
    put_pointer(links[1] + 0x18, links[2]);
    put_pointer(nodes[0] + 0x30, links[0]);
    put_pointer(nodes[1] + 0x30, links[3]);
    put_pointer(tiles[0] + 0x18, nodes[0]);
    put_pointer(tiles[1] + 0x18, nodes[1]);
    put_pointer(tiles[0] + 0x590, tiles[1]);
    put_pointer(room + 0x78, links[4]);
    put_pointer(g_scene + 0x920, tiles[0]);
    put_pointer(g_scene + 0x1558, room);
    put_pointer(g_scene + 0x1578, &map);
    set_prop(0, 0.0f, 2.0f);
    set_prop(1, 0.25f, 2.0f);
    set_prop(2, 0.0f, 40.0f);
    set_prop(3, 0.0f, 2.0f);
    constexpr uint32_t draws = 0xb7bfffd;
    memcpy(g_scene + 0x80, &draws, sizeof draws);

    const WSModShadowAroundRender around = {.begins = around_begins, .ends = around_ends};
    CHECK(wsmod_scene_view_render_around(&around) && g_set_view && g_list_props);
    g_use_again = false;
    g_begins = true;
    CHECK(frame(g_scene) && g_draws_seen == draws && g_plane_seen == -500.0f && g_ended == 0);
    CHECK(g_strengths_seen[0] == 0.0f && g_strengths_seen[1] == 0.25f && g_strengths_seen[3] == 0.0f);

    g_use_again = true;
    const unsigned map_render = g_renders;
    memset(g_scene + 0xd10, 0xee, 64);
    memset(g_scene + 0xda8, 0xee, 8);
    CHECK(g_shadow_render(g_scene, nullptr, (const float*)g_world, (const float*)g_image) == 0);
    CHECK(g_renders == map_render + 1 && g_ended == 1); // the game's render ran, for what is around
    CHECK(lit_by(g_scene, map_render)); // and what the lighting reads is still the map's
    CHECK(g_draws_seen == (draws & ~(0x4u | 0x1000u)) && (g_draws_seen & 0x60) == 0x60);
    CHECK(fabsf(g_plane_seen + 40.0f) < 1e-3f);
    CHECK(g_strengths_seen[0] == 1.0f && g_strengths_seen[1] == 0.25f && g_strengths_seen[2] == 0.0f &&
        g_strengths_seen[3] == 1.0f);
    const float after[PROPS] = {0.0f, 0.25f, 0.0f, 0.0f};
    for (int i = 0; i < PROPS; i++) {
        CHECK(memcmp(g_props[i] + 0x80, &after[i], sizeof(float)) == 0);
    }
    uint32_t draws_after;
    memcpy(&draws_after, g_scene + 0x80, sizeof draws_after);
    CHECK(draws_after == draws);

    g_begins = false;
    CHECK(!frame(g_scene) && g_ended == 1);
}

/// Once the game has replaced its device every frame renders the map, whatever was decided, and nothing is rendered
/// alone.
static void test_stop_reusing() {
    g_use_again = true;
    g_begins = true;
    const unsigned ended = g_ended;
    wsmod_scene_view_stop_reusing_shadows();
    for (int i = 0; i < 4; i++) {
        CHECK(frame(g_scene) && lit_by(g_scene, g_renders));
    }
    CHECK(g_ended == ended);
}

/// Only the world's own light is the outdoors': no other of its scene, nor another scene's; and none before there is a
/// world.
static void test_outdoor_light() {
    CHECK(wsmod_outdoor_light_is(g_scene + 0xdb0) && !wsmod_outdoor_light_is(g_scene));
    CHECK(!wsmod_outdoor_light_is(g_other_scene + 0xdb0) && !wsmod_outdoor_light_is(nullptr));
    put_pointer(g_image + WORLD_RVA, nullptr);
    CHECK(!wsmod_outdoor_light_is(g_scene + 0xdb0));
    put_pointer(g_image + WORLD_RVA, g_world);
}

/// A room is left out only when its box and its building's prop's are both hidden, and not when only counting or by the
/// switch.
static void test_rooms() {
    static uint8_t room[0x150];
    static uint8_t building[0x500];
    const float behind[8] = {150, 0, 0, 0, 160, 5, 10, 0}; // past x = 100 (see wsmod_occlusion_map_test here)
    const float in_front[8] = {50, 0, 0, 0, 160, 5, 10, 0};
    float* box = (float*)(room + 0x20);
    put_pointer(room + 0x08, building);
    memcpy(box, behind, sizeof behind);
    memcpy(building + 0x270, behind, sizeof behind);
    CHECK(!wsmod_hidden_rooms_leave_out(&g_map, box)); // before the first frame
    wsmod_hidden_rooms_init(false);
    wsmod_hidden_rooms_frame();
    CHECK(wsmod_hidden_rooms_leave_out(&g_map, box));
    memcpy(building + 0x270, in_front, sizeof in_front);
    CHECK(!wsmod_hidden_rooms_leave_out(&g_map, box));
    memcpy(building + 0x270, behind, sizeof behind);
    memcpy(box, in_front, sizeof in_front);
    CHECK(!wsmod_hidden_rooms_leave_out(&g_map, box));
    memcpy(box, behind, sizeof behind);
    put_pointer(room + 0x08, nullptr);
    CHECK(!wsmod_hidden_rooms_leave_out(&g_map, box));
    put_pointer(room + 0x08, building);
    wsmod_hidden_rooms_init(true); // only counting
    wsmod_hidden_rooms_frame();
    CHECK(!wsmod_hidden_rooms_leave_out(&g_map, box));
    wsmod_hidden_rooms_init(false);
    g_switch_on = true;
    wsmod_hidden_rooms_frame();
    CHECK(strstr(g_last_log, "hide_rooms off") && !wsmod_hidden_rooms_leave_out(&g_map, box));
    g_switch_on = false;
    wsmod_hidden_rooms_frame();
    CHECK(wsmod_hidden_rooms_leave_out(&g_map, box));
}

/// Checks a build it does not know is left alone, then registers as occlusion_cull does and runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_image = VirtualAlloc(nullptr, IMAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!g_image) {
        printf("FAIL no memory for the image\n");
        return 1;
    }
    const float to_sun[3] = {-0.5f, 0.70710677f, -0.5f};
    memcpy(g_image + TO_SUN_RVA, to_sun, sizeof to_sun);
    put_pointer(g_image + WORLD_RVA, g_world);
    put_pointer(g_world + 0x7248, g_scene);
    const WSModBoxHandler handler = {.leave_out = leave_out};
    g_known = false;
    CHECK(!wsmod_scene_view_handle_boxes(&handler) && !wsmod_unseen_props_start(false));
    CHECK(!wsmod_scene_view_watch_characters(characters_listed));
    CHECK(!g_box_visible && !g_shadow_render && !g_list_characters);
    g_known = true;
    // as at start-up: pose_cull watches the shadow map before occlusion_cull checks the code and hooks
    CHECK(wsmod_unseen_props_start(false) && wsmod_scene_view_known());
    CHECK(wsmod_scene_view_handle_boxes(&handler) && wsmod_scene_view_known());
    wsmod_hidden_characters_init(false);
    see_from(-1000.0f);
    CHECK(wsmod_scene_view_watch_characters(characters_listed) && wsmod_scene_view_known());
    if (!g_box_visible || !g_shadow_render || !g_list_characters) {
        printf("FAIL not every function was hooked (%s)\n", g_last_log);
        return 1;
    }
    test_box_hidden();
    test_props();
    test_characters();
    test_beside();
    test_in_a_room();
    test_rooms();
    test_reuse();
    test_around();
    test_stop_reusing();
    test_outdoor_light();
    return check_report();
}
