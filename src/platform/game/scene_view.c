// scene_view.c - the hooks on the box test, the shadow map's render, the scene's view, and the characters' listing (see
// scene_view.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "scene_view.h"

#include "image.h"
#include "square_layout.h"
#include "world.h"

#include "../hook.h"
#include "../log.h"
#include "../../utils/fields.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

static constexpr uint32_t BOX_VISIBLE_RVA = 0x35bdf0;
static constexpr uint8_t BOX_VISIBLE_BYTES[] = {
        0x48, 0x83, 0xec, 0x18, 0x83, 0xb9, 0x70, 0x07, 0x00, 0x00, 0x00, 0x0f, 0x29, 0x34, 0x24, 0x0f,
    };
static constexpr uint32_t SHADOW_RENDER_RVA = 0x36f190;
static constexpr uint8_t SHADOW_RENDER_BYTES[] = {
        0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x55, 0x56, 0x57, 0x48, 0x8d, 0xa8, 0xf8, 0xfd, 0xff,
        0xff, 0x48, 0x81, 0xec, 0xf0, 0x02, 0x00, 0x00,
    };

static constexpr uint32_t SET_VIEW_RVA = 0x36ec90;
static constexpr uint8_t SET_VIEW_BYTES[] = {
        0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x70, 0x18, 0x55, 0x57, 0x41, 0x56, 0x48,
        0x8d, 0x68, 0xa9, 0x48, 0x81, 0xec, 0xd0, 0x00, 0x00, 0x00,
    };
static constexpr uint32_t LIST_CHARACTERS_RVA = 0x35b0e0;
static constexpr uint8_t LIST_CHARACTERS_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48,
        0x83, 0xec, 0x60, 0x4c, 0x8d, 0xb1, 0xa8, 0x14, 0x00, 0x00,
    };

/// The listing of a view's scenery (FUN_1403640d0). In the light's view it leaves out a prop whose shadow has no
/// strength (PROP_SHADOW is 0), as nearly every one in the shade of something far off has.
static constexpr uint32_t LIST_PROPS_RVA = 0x3640d0;
static constexpr uint8_t LIST_PROPS_BYTES[] = {
        0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x18, 0x55, 0x56, 0x57, 0x48, 0x81, 0xec, 0xc0, 0x00, 0x00, 0x00,
    };
/// Its call of the box test: `call FUN_14035bdf0; test eax, eax`.
static constexpr uint32_t PROPS_CALL_RVA = 0x3642b7;
static constexpr uint8_t PROPS_CALL_BYTES[] = {0xe8, 0x34, 0x7b, 0xff, 0xff, 0x85, 0xc0};
static constexpr uint32_t CALL_LENGTH = 5;
static constexpr size_t PROP_SHADOW = 0x80; ///< How strong a prop's shadow is (a float).
static constexpr size_t PROP_RADIUS = 0x2a0; ///< Of the sphere around it (a float).
/// Where the scene keeps its first room in view, and a room the next one and its first link to a prop (square_layout.h
/// has the same of the squares of ground).
static constexpr size_t SCENE_ROOMS = 0x1558;
static constexpr size_t ROOM_NEXT = 0x148;
static constexpr size_t ROOM_PROPS = 0x78;
/// Props wider than this (meters) keep having no shadow: the landscape's own pieces.
static constexpr float SHADED_PROP_RADIUS_M = 30.0f;
/// The most props given a shadow in one listing; the rest have none.
static constexpr size_t MAX_SHADED_PROPS = 4096;

/// The kind of view the scene is drawing: the camera's, or the shadow map's.
static constexpr size_t SCENE_VIEW = 0x1818;
static constexpr int32_t CAMERA_VIEW = 1;
static constexpr int32_t SHADOW_VIEW = 2;
/// What a shadow render leaves in the scene for the lighting: the map's view (a pointer), and the matrix from the world
/// to the map; and the scene's own map, which it renders into.
static constexpr size_t SCENE_LIT_MAP = 0xda8;
static constexpr size_t SCENE_WORLD_TO_MAP = 0xd10;
static constexpr size_t SCENE_OWN_MAP = 0x1578;
static constexpr size_t MATRIX_BYTES = 64;
/// What the scene draws (bits). For the shadow map: 0x4 the ground, 0x60 the scenery, 0x1000 the effects' models; the
/// characters are 0x880.
static constexpr size_t SCENE_DRAWS = 0x80;
static constexpr uint32_t DRAWS_NOT_AROUND = 0x4 | 0x1000; ///< What render_around leaves out.
/// The game's direction to the sun (three floats, a unit vector), set as the game starts and never changed by it.
static constexpr uint32_t TO_SUN_RVA = 0xc7ac50;

/// FUN_14035bdf0: whether a box (min +0, max +0x10, sphere center +0x20, radius +0x30) is in the scene's view.
///
/// @param scene   The scene.
/// @param bounds  The box.
/// @return 1 in view, 0 not (in eax).
typedef uint64_t BoxVisible(const uint8_t* scene, const float* bounds);

/// FUN_14036f190: renders the shadow map for the camera the scene was just set to.
///
/// @param scene       The scene.
/// @param view        The camera's view matrix.
/// @param inverse     Its inverse.
/// @param projection  Its projection.
/// @return An HRESULT.
typedef uint64_t ShadowRender(uint8_t* scene, const float* view, const float* inverse, const float* projection);

/// FUN_14036ec90: sets the scene to a view: its matrices and frustum planes.
///
/// @param scene       The scene.
/// @param view        The view matrix.
/// @param inverse     Its inverse.
/// @param projection  The projection.
/// @param corners     The planes in the view's own space.
/// @return An HRESULT.
typedef uint64_t SetView(uint8_t* scene, const void* view, const void* inverse, const float* projection,
                         const float* corners);

/// FUN_14035b0e0: a job (one thread at a time) that lists the characters in the view being drawn. The game's function
/// reads only the scene; the job system's other arguments are handed on as they came.
///
/// @param scene       The scene.
/// @param parameters  The job's parameters.
/// @param index       Which of the job's shares.
/// @param passed_on   Handed on as it came.
typedef void ListCharacters(uint8_t* scene, void* parameters, uint64_t index, void* passed_on);

static ShadowRender shadow_render_detour;
static SetView set_view_detour;
static ListCharacters list_characters_detour;
static BoxVisible* g_real_box_visible;
static ShadowRender* g_real_shadow_render;
static SetView* g_real_set_view;
static ListCharacters* g_real_list_characters;

/// The wrapper the box test is hooked with (box_visible_thunk below): keeps rcx, rdx, r8-r11, and xmm0-xmm5 as they
/// were, then calls scene_box_visible with the call's return address. The game's function writes only rax, rcx,
/// r8, and xmm0-xmm6 (saving xmm6), and the prop list's loop keeps values in r9, r10, and r11 across the call: a C
/// function in its place would lose them.
void box_visible_thunk();

static WSModBoxHandler g_handlers[WSMOD_MAX_SCENE_VIEW_HANDLERS];
static size_t g_handler_count;
static WSModBoxHidden* g_box_hidden; ///< nullptr: no feature can tell.
static WSModShadowRenderStarts* g_starts[WSMOD_MAX_SCENE_VIEW_HANDLERS];
static size_t g_starts_count;
static WSModCharactersListed* g_listed[WSMOD_MAX_SCENE_VIEW_HANDLERS];
static size_t g_listed_count;

static WSModShadowReuseDecision* g_reuse;
/// What the world's last shadow render left, to put back in a frame that uses its map again (main thread).
static struct {
    const uint8_t* scene; ///< nullptr: there is none.
    const void* map;
    uint8_t world_to_map[MATRIX_BYTES];
} g_kept;

static WSModShadowAroundRender g_around;
static bool g_has_around;
/// While what is around a point is rendered (main thread): what the light's view is narrowed to.
static struct {
    bool on;
    float at[3];
    float reach_m;
    float from_sun[3];
} g_narrowed;

/// One shadow render's camera: written by the main thread before g_shadow_scene, read by the render's jobs after it.
static WSModShadowCamera g_shadow_camera;
static float g_shadow_distance; ///< As last said (main thread); 0: not known.
static float g_air_distance; ///< The same, for shadows in the air; 0: they do not show.
static float g_air_above; ///< From what height of the world up those show.
static atomic_uintptr_t g_shadow_scene; ///< The world's scene while its shadow map renders; 0 otherwise.

// box_visible_thunk: six pushes (48 bytes) and 136 more keep rsp 16-byte aligned at the call (it is 8 past a multiple
// of 16 on entry); xmm0-xmm5 go above the 32-byte home area; the game's return address is at 136 + 48.
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".def box_visible_thunk; .scl 3; .type 32; .endef\n"
    "box_visible_thunk:\n"
    ".seh_proc box_visible_thunk\n"
    "    pushq %rcx\n"
    ".seh_pushreg %rcx\n"
    "    pushq %rdx\n"
    ".seh_pushreg %rdx\n"
    "    pushq %r8\n"
    ".seh_pushreg %r8\n"
    "    pushq %r9\n"
    ".seh_pushreg %r9\n"
    "    pushq %r10\n"
    ".seh_pushreg %r10\n"
    "    pushq %r11\n"
    ".seh_pushreg %r11\n"
    "    subq $136, %rsp\n"
    ".seh_stackalloc 136\n"
    "    movaps %xmm0, 32(%rsp)\n"
    "    movaps %xmm1, 48(%rsp)\n"
    "    movaps %xmm2, 64(%rsp)\n"
    "    movaps %xmm3, 80(%rsp)\n"
    "    movaps %xmm4, 96(%rsp)\n"
    "    movaps %xmm5, 112(%rsp)\n"
    ".seh_endprologue\n"
    "    movq 184(%rsp), %r8\n"
    "    call scene_box_visible\n"
    "    movaps 32(%rsp), %xmm0\n"
    "    movaps 48(%rsp), %xmm1\n"
    "    movaps 64(%rsp), %xmm2\n"
    "    movaps 80(%rsp), %xmm3\n"
    "    movaps 96(%rsp), %xmm4\n"
    "    movaps 112(%rsp), %xmm5\n"
    "    addq $136, %rsp\n"
    "    popq %r11\n"
    "    popq %r10\n"
    "    popq %r9\n"
    "    popq %r8\n"
    "    popq %rdx\n"
    "    popq %rcx\n"
    "    ret\n"
    ".seh_endproc\n"
);

/// What box_visible_thunk calls in place of FUN_14035bdf0 (see BoxVisible): the game's answer, unless a handler leaves
/// the box out.
///
/// @param scene           The scene.
/// @param bounds          The box.
/// @param return_address  Where the game's call returns to.
/// @return The game's answer, or 0.
__attribute__((used)) static uint64_t scene_box_visible(const uint8_t* scene, const float* bounds,
                                                        const void* return_address) {
    const uint64_t visible = g_real_box_visible(scene, bounds);
    const bool in_view = (uint32_t)visible != 0;
    for (size_t i = 0; i < g_handler_count; i++) {
        const WSModBoxHandler* handler = &g_handlers[i];
        if (handler->leave_out(handler->context, scene, bounds, (uintptr_t)return_address, in_view)) {
            return 0;
        }
    }
    return visible;
}

/// Set before the game renders, and never changed after.
void wsmod_scene_view_set_box_hidden(WSModBoxHidden* hidden) {
    g_box_hidden = hidden;
}

/// Asks the feature that can tell.
bool wsmod_scene_view_box_hidden(const uint8_t* scene, const float min[3], const float max[3]) {
    return g_box_hidden && g_box_hidden(scene, min, max);
}

/// Reads the direction the light travels.
///
/// @param from_sun  Receives it, a unit vector.
/// @return False if it does not point down (not set yet).
static bool read_sun(float from_sun[3]) {
    const float* to_sun = wsmod_game_image_rva_to_ptr(TO_SUN_RVA, 3 * sizeof(float));
    if (!to_sun) {
        return false;
    }
    const float length = sqrtf(to_sun[0] * to_sun[0] + to_sun[1] * to_sun[1] + to_sun[2] * to_sun[2]);
    if (!(length > 0.5f) || !(length < 10.0f)) {
        return false;
    }
    for (int axis = 0; axis < 3; axis++) {
        from_sun[axis] = -to_sun[axis] / length;
    }
    return from_sun[1] < -0.1f;
}

/// The direction wanted (wsmod_scene_view_set_to_sun), and the game's own.
static struct {
    bool wanted;
    bool changed; ///< The game's is not in its place now.
    float to_sun[3];
    float games[3];
} g_sun;

/// The squares a shadow map has at least, each way: what is a whole number of theirs is one of a finer map's too.
static constexpr float FEWEST_SQUARES = 1024.0f;
/// Nearer to the world's height 0 than this a map's squares hardly move as the light turns.
static constexpr float LOW_M = 100.0f;

/// Works out what the game is given for a direction: as long as leaves its height as the game has it, since how much
/// ground the map spans goes by that alone; and turned by steps. The map's squares lie as they do at height 0 of the
/// world, and where the player is, a kilometer from there, they slid over the ground by a third of a meter a second
/// with a sun that crossed the sky in hours: every edge sparkled. A step moves them by whole squares there.
///
/// @param scene   The world's scene, the one the last map was drawn for.
/// @param to_sun  Receives it.
static void step_sun(const uint8_t* scene, float to_sun[3]) {
    static float held = INFINITY; // the height the steps are for
    float eye[3];
    float across; // the map's uv a meter
    memcpy(eye, scene + WSMOD_SCENE_EYE, sizeof eye);
    memcpy(&across, g_kept.world_to_map, sizeof across);
    if (!(fabsf(eye[1] - held) < 8.0f)) {
        held = roundf(eye[1] / 8.0f) * 8.0f;
    }
    const float square_m = 1.0f / fabsf(across) / FEWEST_SQUARES;
    const float step = fabsf(held) > LOW_M ? square_m / fabsf(held) : 0.0f;
    to_sun[1] = g_sun.games[1];
    for (int axis = 0; axis < 3; axis += 2) {
        const float slope = g_sun.to_sun[axis] / g_sun.to_sun[1];
        const float stepped = step > 0.0f && isfinite(step) ? roundf(slope / step) * step : slope;
        to_sun[axis] = stepped * to_sun[1];
    }
}

/// Puts the direction wanted in the game's place, or the game's own back. Only as a new map is about to be drawn: one
/// used again was drawn the old way, and what is rendered around the player goes with it. A scene's first map has the
/// game's: the steps go by the last map, and the scene that was drawn for may be gone.
///
/// @param scene  The world's scene.
static void turn_sun(const uint8_t* scene) {
    float* place = wsmod_game_image_rva_to_ptr(TO_SUN_RVA, 3 * sizeof(float));
    float from_sun[3];
    if (!place || (!g_sun.wanted && !g_sun.changed) || !read_sun(from_sun)) {
        return;
    }
    if (!g_sun.changed) {
        memcpy(g_sun.games, place, sizeof g_sun.games);
    }
    float to_sun[3];
    memcpy(to_sun, g_sun.games, sizeof to_sun);
    if (g_sun.wanted && g_kept.scene == scene) {
        step_sun(scene, to_sun);
    }
    memcpy(place, to_sun, sizeof to_sun);
    g_sun.changed = g_sun.wanted;
}

/// Kept for the next map.
void wsmod_scene_view_set_to_sun(const float* to_sun) {
    g_sun.wanted = to_sun != nullptr;
    if (to_sun) {
        memcpy(g_sun.to_sun, to_sun, sizeof g_sun.to_sun);
    }
}

/// Whether the map of the world's last shadow render can be used again: the scene's own map is still that one.
///
/// @param scene  The world's scene.
/// @return True if it can.
static bool map_kept(const uint8_t* scene) {
    const void* map;
    memcpy(&map, scene + SCENE_OWN_MAP, sizeof map);
    return g_kept.scene == scene && map && g_kept.map == map;
}

/// Renders the world's shadow map with the game's function, and keeps what it leaves for the lighting.
///
/// @param scene       The world's scene.
/// @param view        The camera's view matrix.
/// @param inverse     Its inverse.
/// @param projection  Its projection.
/// @return What the game's function returns.
static uint64_t render_world(uint8_t* scene, const float* view, const float* inverse, const float* projection) {
    const uint64_t result = g_real_shadow_render(scene, view, inverse, projection);
    const int32_t status = (int32_t)(uint32_t)result;
    g_kept.scene = status >= 0 ? scene : nullptr;
    memcpy(&g_kept.map, scene + SCENE_LIT_MAP, sizeof g_kept.map);
    memcpy(g_kept.world_to_map, scene + SCENE_WORLD_TO_MAP, sizeof g_kept.world_to_map);
    return result;
}

/// Replacement for FUN_14036ec90 (see SetView): while what is around a point is rendered, the light's view narrowed to
/// what is around them. The game works out what is in it from the planes: the tiles, then the characters.
///
/// @param scene       The scene.
/// @param view        The view matrix.
/// @param inverse     Its inverse.
/// @param projection  The projection.
/// @param corners     The planes in the view's own space.
/// @return What the game's function returns.
static uint64_t set_view_detour(uint8_t* scene, const void* view, const void* inverse, const float* projection,
                                const float* corners) {
    const uint64_t result = g_real_set_view(scene, view, inverse, projection, corners);
    if (g_narrowed.on) {
        float planes[6][4];
        memcpy(planes, scene + WSMOD_SCENE_PLANES, sizeof planes);
        wsmod_shadow_reach_narrow(planes, g_narrowed.at, g_narrowed.from_sun, g_narrowed.reach_m);
        memcpy(scene + WSMOD_SCENE_PLANES, planes, sizeof planes);
    }
    return result;
}

/// Replaces FUN_1403640d0: lists the scenery of the view the scene is set to.
typedef uint64_t ListProps(uint8_t* scene);

static ListProps list_props_detour;
static ListProps* g_real_list_props;
static WSModPropsListing* g_props_listing; ///< Set during startup only; may be nullptr.
// the props given a shadow for the listing under way: only touched by the thread that lists, while render_around waits
static uint8_t* g_shaded_props[MAX_SHADED_PROPS];
static size_t g_shaded_count;

/// Gives each prop of a chain of links whose shadow has no strength a whole one, and notes it.
///
/// @param link  The first link; nullptr: none.
static void give_shadows(const uint8_t* link) {
    for (; link; link = wsmod_pointer_at(link + WSMOD_LINK_NEXT)) {
        uint8_t* prop = wsmod_pointer_at(link + WSMOD_LINK_PROP);
        if (!prop) {
            continue;
        }
        float strength;
        float radius;
        memcpy(&strength, prop + PROP_SHADOW, sizeof strength);
        memcpy(&radius, prop + PROP_RADIUS, sizeof radius);
        if (strength != 0.0f || !(radius < SHADED_PROP_RADIUS_M)) {
            continue; // (one linked from several tiles has its shadow by the second)
        }
        if (g_shaded_count == MAX_SHADED_PROPS) {
            static bool said; // one thread lists at a time
            if (!said) {
                said = true;
                wsmod_log("game/scene_view: more than %zu props in the shade around the player: the rest have none",
                          MAX_SHADED_PROPS);
            }
            return;
        }
        constexpr float whole = 1.0f;
        memcpy(prop + PROP_SHADOW, &whole, sizeof whole);
        g_shaded_props[g_shaded_count] = prop;
        g_shaded_count++;
    }
}

/// Replacement for FUN_1403640d0 (see ListProps): a feature may add to the scenery first; and while what is around a
/// point is rendered, what stands in the shade is listed too.
///
/// @param scene  The scene.
/// @return What the game's function returns.
static uint64_t list_props_detour(uint8_t* scene) {
    if (g_props_listing) {
        g_props_listing(scene);
    }
    if (!g_narrowed.on) {
        return g_real_list_props(scene);
    }
    g_shaded_count = 0;
    const uint8_t* tile = wsmod_pointer_at(scene + WSMOD_SCENE_SQUARES);
    for (; tile; tile = wsmod_pointer_at(tile + WSMOD_SQUARE_NEXT)) {
        give_shadows(wsmod_pointer_at(wsmod_pointer_at(tile + WSMOD_SQUARE_LISTS) + WSMOD_LISTS_PROPS));
    }
    for (const uint8_t* room = wsmod_pointer_at(scene + SCENE_ROOMS); room; room = wsmod_pointer_at(room + ROOM_NEXT)) {
        give_shadows(wsmod_pointer_at(room + ROOM_PROPS));
    }
    const uint64_t result = g_real_list_props(scene);
    constexpr float none = 0.0f;
    for (size_t i = 0; i < g_shaded_count; i++) {
        memcpy(g_shaded_props[i] + PROP_SHADOW, &none, sizeof none);
    }
    return result;
}

/// In a frame that uses the last map again: has the game's function render what is around a point, if a feature
/// asks for them.
///
/// @param scene       The world's scene.
/// @param view        The camera's view matrix.
/// @param inverse     Its inverse.
/// @param projection  Its projection.
static void render_around(uint8_t* scene, const float* view, const float* inverse, const float* projection) {
    if (!g_has_around || !read_sun(g_narrowed.from_sun) ||
        !g_around.begins(scene, g_narrowed.at, &g_narrowed.reach_m)) {
        return;
    }
    uint32_t draws;
    memcpy(&draws, scene + SCENE_DRAWS, sizeof draws);
    const uint32_t around = draws & ~DRAWS_NOT_AROUND;
    memcpy(scene + SCENE_DRAWS, &around, sizeof around);
    g_narrowed.on = true;
    (void)g_real_shadow_render(scene, view, inverse, projection); // it waits for its jobs
    g_narrowed.on = false;
    memcpy(scene + SCENE_DRAWS, &draws, sizeof draws);
    g_around.ends();
}

/// Replacement for FUN_14036f190 (see ShadowRender). For the world's scene: asks whether the last map is used again,
/// and tells the features. If it is, renders what a feature asks for, puts back what the map's render left,
/// and is done: the game sets the scene to the camera again after this function in any case. If not, keeps the
/// camera's planes, which the render replaces with the light's, for as long as it runs.
///
/// @param scene       The scene.
/// @param view        The camera's view matrix.
/// @param inverse     Its inverse.
/// @param projection  Its projection.
/// @return What the game's function returns.
static uint64_t shadow_render_detour(uint8_t* scene, const float* view, const float* inverse,
                                     const float* projection) {
    if (scene != wsmod_world_scene()) {
        g_kept.scene = nullptr; // it may render into the same map
        if (!g_sun.wanted) {
            turn_sun(scene); // on the character screen the direction is the game's again
        }
        return g_real_shadow_render(scene, view, inverse, projection);
    }
    const bool kept = map_kept(scene);
    const bool again = g_reuse && g_reuse(kept, inverse, projection) && kept;
    for (size_t i = 0; i < g_starts_count; i++) {
        g_starts[i](!again);
    }
    if (again) {
        render_around(scene, view, inverse, projection);
        memcpy(scene + SCENE_LIT_MAP, &g_kept.map, sizeof g_kept.map);
        memcpy(scene + SCENE_WORLD_TO_MAP, g_kept.world_to_map, sizeof g_kept.world_to_map);
        return 0;
    }
    turn_sun(scene);
    if (!read_sun(g_shadow_camera.from_sun)) {
        return render_world(scene, view, inverse, projection);
    }
    memcpy(g_shadow_camera.planes, scene + WSMOD_SCENE_PLANES, sizeof g_shadow_camera.planes);
    memcpy(g_shadow_camera.eye, scene + WSMOD_SCENE_EYE, sizeof g_shadow_camera.eye);
    g_shadow_camera.distance_m = g_shadow_distance;
    g_shadow_camera.air_distance_m = g_air_distance;
    g_shadow_camera.air_above = g_air_above;
    atomic_store_explicit(&g_shadow_scene, (uintptr_t)scene, memory_order_release);
    const uint64_t result = render_world(scene, view, inverse, projection);
    atomic_store_explicit(&g_shadow_scene, 0, memory_order_release); // it has waited for its jobs
    return result;
}

/// Replacement for FUN_14035b0e0 (see ListCharacters): the game's, then the features.
///
/// @param scene       The scene.
/// @param parameters  The job's parameters.
/// @param index       Which of the job's shares.
/// @param passed_on   Handed on as it came.
static void list_characters_detour(uint8_t* scene, void* parameters, const uint64_t index, void* passed_on) {
    g_real_list_characters(scene, parameters, index, passed_on);
    for (size_t i = 0; i < g_listed_count; i++) {
        g_listed[i](scene);
    }
}

/// Checks the functions' first bytes, until they have matched once: after that one may start with this module's own
/// hook, and a feature that asks later must still be told yes.
bool wsmod_scene_view_known() {
    static bool known;
    if (!known) {
        known = wsmod_game_image_matches(BOX_VISIBLE_RVA, BOX_VISIBLE_BYTES, sizeof BOX_VISIBLE_BYTES) &&
            wsmod_game_image_matches(SHADOW_RENDER_RVA, SHADOW_RENDER_BYTES, sizeof SHADOW_RENDER_BYTES) &&
            wsmod_game_image_matches(SET_VIEW_RVA, SET_VIEW_BYTES, sizeof SET_VIEW_BYTES) &&
            wsmod_game_image_matches(LIST_CHARACTERS_RVA, LIST_CHARACTERS_BYTES, sizeof LIST_CHARACTERS_BYTES);
    }
    return known;
}

/// The call, checked.
uintptr_t wsmod_scene_view_props_test() {
    if (!wsmod_game_image_matches(PROPS_CALL_RVA, PROPS_CALL_BYTES, sizeof PROPS_CALL_BYTES)) {
        return 0;
    }
    return wsmod_game_image_base() + PROPS_CALL_RVA + CALL_LENGTH;
}

/// Checks the game's code and hooks a function, unless it is hooked already.
///
/// @param rva       The function.
/// @param detour    Its replacement.
/// @param original  Receives the original; not nullptr once hooked.
/// @return True if the hook is in place.
static bool hook_once(const uint32_t rva, void* detour, void** original) {
    if (*original) {
        return true;
    }
    if (!wsmod_scene_view_known()) {
        wsmod_log("game/scene_view: the scene's code is not where this build expects, nothing hooked");
        return false;
    }
    if (!wsmod_hook_install(rva, detour, original)) {
        wsmod_log("game/scene_view: hooking 0x%x failed", rva);
        return false;
    }
    return true;
}

/// Adds the handler, then hooks the box test if it is the first. Handlers are only added during startup (the features'
/// apply, on the main thread, before the game renders), so the detour reads the list without a lock.
bool wsmod_scene_view_handle_boxes(const WSModBoxHandler* handler) {
    if (g_handler_count >= WSMOD_MAX_SCENE_VIEW_HANDLERS) {
        wsmod_log("game/scene_view: too many handlers");
        return false;
    }
    if (!hook_once(BOX_VISIBLE_RVA, (void*)box_visible_thunk, (void**)&g_real_box_visible)) {
        return false;
    }
    g_handlers[g_handler_count] = *handler;
    g_handler_count++;
    return true;
}

/// Adds the function, as wsmod_scene_view_handle_boxes does a handler.
bool wsmod_scene_view_watch_shadows(WSModShadowRenderStarts* starts) {
    if (g_starts_count >= WSMOD_MAX_SCENE_VIEW_HANDLERS) {
        wsmod_log("game/scene_view: too many watching the shadow map");
        return false;
    }
    if (!hook_once(SHADOW_RENDER_RVA, (void*)shadow_render_detour, (void**)&g_real_shadow_render)) {
        return false;
    }
    g_starts[g_starts_count] = starts;
    g_starts_count++;
    return true;
}

/// Hooks the render, then keeps the function.
bool wsmod_scene_view_reuse_shadows(WSModShadowReuseDecision* decision) {
    if (g_reuse) {
        wsmod_log("game/scene_view: another feature decides when the shadow map is rendered");
        return false;
    }
    if (!hook_once(SHADOW_RENDER_RVA, (void*)shadow_render_detour, (void**)&g_real_shadow_render)) {
        return false;
    }
    g_reuse = decision;
    return true;
}

/// Checks and hooks the scenery's listing, unless it is hooked already.
///
/// @return True if the hook is in place.
static bool hook_list_props() {
    return g_real_list_props || (wsmod_game_image_matches(LIST_PROPS_RVA, LIST_PROPS_BYTES, sizeof LIST_PROPS_BYTES) &&
                                 hook_once(LIST_PROPS_RVA, (void*)list_props_detour, (void**)&g_real_list_props));
}

/// Hooks the listing, then keeps the function.
bool wsmod_scene_view_watch_props(WSModPropsListing* listing) {
    if (g_props_listing) {
        wsmod_log("game/scene_view: another feature adds to the scenery already");
        return false;
    }
    if (!hook_list_props()) {
        return false;
    }
    g_props_listing = listing;
    return true;
}

/// Hooks the render and the scene's view, then keeps the functions.
bool wsmod_scene_view_render_around(const WSModShadowAroundRender* render) {
    if (g_has_around) {
        wsmod_log("game/scene_view: another feature has what is around a point rendered already");
        return false;
    }
    if (!hook_once(SHADOW_RENDER_RVA, (void*)shadow_render_detour, (void**)&g_real_shadow_render) ||
        !hook_once(SET_VIEW_RVA, (void*)set_view_detour, (void**)&g_real_set_view)) {
        return false;
    }
    if (!hook_list_props()) {
        wsmod_log("game/scene_view: the scenery's listing cannot be hooked: what stands in the shade has no shadow");
    }
    g_around = *render;
    g_has_around = true;
    return true;
}

/// Asks no more, and forgets what the last render left.
void wsmod_scene_view_stop_reusing_shadows() {
    g_reuse = nullptr;
    g_kept.scene = nullptr;
}

/// Adds the function, as wsmod_scene_view_handle_boxes does a handler.
bool wsmod_scene_view_watch_characters(WSModCharactersListed* listed) {
    if (g_listed_count >= WSMOD_MAX_SCENE_VIEW_HANDLERS) {
        wsmod_log("game/scene_view: too many watching the characters' list");
        return false;
    }
    if (!hook_once(LIST_CHARACTERS_RVA, (void*)list_characters_detour, (void**)&g_real_list_characters)) {
        return false;
    }
    g_listed[g_listed_count] = listed;
    g_listed_count++;
    return true;
}

/// Kept for the next shadow render.
void wsmod_scene_view_set_shadow_distance(const float meters) {
    g_shadow_distance = meters;
}

/// Kept for the next map.
void wsmod_scene_view_set_air_distance(const float meters, const float above) {
    g_air_distance = meters;
    g_air_above = above;
}

/// As it was said last.
float wsmod_scene_view_air_distance() {
    return g_air_distance;
}

/// Only inside the render, while the scene's view is the shadow map's.
const WSModShadowCamera* wsmod_scene_view_shadow_camera(const uint8_t* scene) {
    if ((uintptr_t)scene != atomic_load_explicit(&g_shadow_scene, memory_order_acquire)) {
        return nullptr;
    }
    int32_t view;
    memcpy(&view, scene + SCENE_VIEW, sizeof view);
    return view == SHADOW_VIEW ? &g_shadow_camera : nullptr;
}

/// The world's scene, while it draws that kind of view.
bool wsmod_scene_view_is_camera(const uint8_t* scene) {
    int32_t view;
    memcpy(&view, scene + SCENE_VIEW, sizeof view);
    return view == CAMERA_VIEW && scene == wsmod_world_scene();
}
