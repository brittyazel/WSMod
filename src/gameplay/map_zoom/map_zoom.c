// map_zoom.c - the hooks on the game's zone map (see map_zoom.h)
//
// All of it runs on the main thread, as the game's interface does.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "map_zoom.h"

#include "zoom_steps.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

/// The game's own steps of the zoom: CodeEnumDisplayMode.
enum { LEVEL_CLOSEST = 1, LEVEL_PANNING = 2, LEVEL_WHOLE_ZONE = 3 };

static constexpr float CLOSEST_LEVEL_ZOOM = 2.0f; ///< How large the game draws the map at LEVEL_CLOSEST; else at 1.
static constexpr uint8_t MOUSE_IS_OVER = 0x80; ///< In MapWindow.flags.
static constexpr uint8_t WHEEL_IS_OFF = 0x01; ///< In MapWindow.style: the form's DisableWheelZoom.
static constexpr float WHEEL_NOTCH = 120.0f; ///< Windows' WHEEL_DELTA: what one notch of an ordinary wheel sends.
static constexpr float HARDLY_LARGER = 1.1f; ///< A map this many times larger looks the same at a glance.
static constexpr double LONGEST_FRAME_MS = 100.0; ///< A glide goes on as if no frame took longer.

/// A place in pixels.
typedef struct {
    int32_t x;
    int32_t y;
} Point;

/// A rectangle in pixels.
typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} Rectangle;

/// What is used of the game's ZoneMapWindow. Places in it count from its own upper left corner.
typedef struct {
    uint8_t unused_0[0x1c];
    uint8_t flags;
    uint8_t unused_1[0x298 - 0x1d];
    uint8_t style;
    uint8_t unused_2[0x2cc - 0x299];
    Rectangle area; ///< The window's own.
    uint8_t unused_3[0x400 - 0x2dc];
    int32_t is_changed; ///< Has the regions and their names laid out anew.
    uint8_t unused_4[0x480 - 0x404];
    void* zone; ///< The zone shown.
    uint8_t unused_5[0x4c4 - 0x488];
    int32_t is_held; ///< Whether the mouse has hold of the map.
    int32_t was_moved; ///< Whether the player moved the map: it no longer follows the character.
    uint8_t unused_6[0x4e0 - 0x4cc];
    float scroll[4]; ///< How many of the map's pixels are left of the window, and above; the others are 0.
    int32_t level; ///< The step of the zoom: LEVEL_CLOSEST and so on.
    int32_t closest_level; ///< The first that it may have.
} MapWindow;

static_assert(offsetof(MapWindow, flags) == 0x1c && offsetof(MapWindow, style) == 0x298);
static_assert(offsetof(MapWindow, area) == 0x2cc && offsetof(MapWindow, is_changed) == 0x400);
static_assert(offsetof(MapWindow, zone) == 0x480 && offsetof(MapWindow, is_held) == 0x4c4);
static_assert(offsetof(MapWindow, was_moved) == 0x4c8 && offsetof(MapWindow, scroll) == 0x4e0);
static_assert(offsetof(MapWindow, level) == 0x4f0 && offsetof(MapWindow, closest_level) == 0x4f4);

/// A value on Lua's stack (TValue).
typedef struct {
    int32_t boolean;
    int32_t unused_0;
    int32_t type;
    int32_t unused_1;
} LuaValue;

/// What is used of a lua_State.
typedef struct {
    uint8_t unused[0x10];
    LuaValue* top; ///< Where the next value goes.
} LuaState;

static_assert(sizeof(LuaValue) == 0x10 && offsetof(LuaState, top) == 0x10);

/// What a drawing of the renderer's calls to set its shader up.
typedef struct {
    const MapWindow* window; ///< What it is called with.
    void* function;
} DrawSetup;

/// FUN_14052b130: says how much land a pixel shows, at a zoom of 1.
///
/// @param window  The window.
/// @return The meters.
typedef float LandPerPixel(const MapWindow* window);

/// FUN_14052b810: says where in its square picture the map is, at a zoom of 1.
///
/// @param window  The window.
/// @param part    Receives the rectangle.
/// @return `part`.
typedef Rectangle* MapPart(const MapWindow* window, Rectangle* part);

/// FUN_14052b440: works out where in its window the map is drawn.
///
/// @param window  The window.
/// @param place   Receives the rectangle.
/// @return `place`.
typedef Rectangle* FindPlace(const MapWindow* window, Rectangle* place);

/// FUN_14052e280: keeps the scrolling within the map.
///
/// @param window  The window.
typedef void LimitScroll(MapWindow* window);

/// FUN_14052e4a0: a turn of the wheel over the window, which goes to the next level and tells the interface.
///
/// @param window  The window.
/// @param mouse   Where the mouse is.
/// @param turn    How far, 120 for a notch: above 0 to go closer, below to go further away.
/// @return 0 if it was used.
typedef uint64_t TurnWheel(MapWindow* window, const Point* mouse, int32_t turn);

/// FUN_14052a8c0: the window's work in each frame.
///
/// @param window  The window.
typedef void Tick(MapWindow* window);

/// FUN_140530dd0: ZoneMapWindow:SetDisplayMode, with which the interface sets the level.
///
/// @param lua  The Lua state, with the window and the level.
/// @return How many values it gives Lua.
typedef uint64_t SetLevel(void* lua);

/// FUN_14052e9b0: finds the window a function of Lua's was called on, or raises Lua's error.
///
/// @param lua  The Lua state.
/// @return The window, or nullptr.
typedef MapWindow* WindowOf(void* lua);

/// FUN_140530160: ZoneMapWindow:CanZoomZone, with which the interface asks whether a map is larger than its window.
///
/// @param lua  The Lua state, with the window; receives a boolean.
/// @return How many values it gives Lua: 0 without a window.
typedef uint64_t CanZoom(void* lua);

/// FUN_14052db00 and FUN_14052de20: hand the shader its numbers for the map, and for the land not seen yet.
///
/// @param window  The window.
typedef void SetUpShader(const MapWindow* window);

/// FUN_140286880: draws a part of a picture with a shader of the caller's.
///
/// @param renderer  The interface's renderer.
/// @param setup     What sets the shader up.
/// @param size      The picture's size.
/// @param part      Which part of it: left, top, 0, 0, right, bottom, 0, 0, in its pixels.
/// @param place     Where to, in the same way.
/// @param color     What it is multiplied with.
/// @param blend     Handed on.
typedef void DrawPart(void* renderer, const DrawSetup* setup, const Point* size, const float* part, const float* place,
        const float* color, uint32_t blend);

static LandPerPixel land_per_pixel_detour;
static MapPart map_part_detour;
static TurnWheel turn_wheel_detour;
static Tick tick_detour;
static SetLevel set_level_detour;
static CanZoom can_zoom_detour;
static SetUpShader set_up_map_detour;
static SetUpShader set_up_unseen_detour;
static DrawPart draw_part_detour;

static LandPerPixel* g_real_land_per_pixel;
static MapPart* g_real_map_part;
static TurnWheel* g_real_turn_wheel;
static Tick* g_real_tick;
static SetLevel* g_real_set_level;
static CanZoom* g_real_can_zoom;
static SetUpShader* g_real_set_up_map;
static SetUpShader* g_real_set_up_unseen;
static DrawPart* g_real_draw_part;

static FindPlace* g_find_place;
static LimitScroll* g_limit_scroll;
static WindowOf* g_window_of;

/// The addresses in the game of the functions a drawing names to have its shader set up.
static const void* g_set_up_map;
static const void* g_set_up_unseen;

/// The game's code that is hooked or called, with bytes to know it by.
typedef struct {
    uint32_t rva;
    uint8_t bytes[24];
} KnownCode;

static constexpr uint32_t LAND_PER_PIXEL_RVA = 0x52b130;
static constexpr uint32_t MAP_PART_RVA = 0x52b810;
static constexpr uint32_t TURN_WHEEL_RVA = 0x52e4a0;
static constexpr uint32_t TICK_RVA = 0x52a8c0;
static constexpr uint32_t SET_LEVEL_RVA = 0x530dd0;
static constexpr uint32_t CAN_ZOOM_RVA = 0x530160;
static constexpr uint32_t SET_UP_MAP_RVA = 0x52db00;
static constexpr uint32_t SET_UP_UNSEEN_RVA = 0x52de20;
static constexpr uint32_t DRAW_PART_RVA = 0x286880;
static constexpr uint32_t FIND_PLACE_RVA = 0x52b440;
static constexpr uint32_t LIMIT_SCROLL_RVA = 0x52e280;
static constexpr uint32_t WINDOW_OF_RVA = 0x52e9b0;

static const KnownCode KNOWN_CODE[] = {
        {LAND_PER_PIXEL_RVA, {0x48, 0x83, 0xec, 0x48, 0x48, 0x8b, 0x89, 0x80, 0x04, 0x00, 0x00, 0x48,
                              0x85, 0xc9, 0x75, 0x0d, 0xf3, 0x0f, 0x10, 0x05, 0x88, 0xed, 0x64, 0x00}},
        {MAP_PART_RVA, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x50, 0x48, 0x8b,
                        0xd9, 0x48, 0x8b, 0x89, 0x80, 0x04, 0x00, 0x00, 0x0f, 0x29, 0x74, 0x24}},
        {TURN_WHEEL_RVA, {0x40, 0x55, 0x56, 0x57, 0x48, 0x83, 0xec, 0x50, 0xf6, 0x41, 0x1c, 0x80,
                          0x41, 0x8b, 0xe8, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9, 0x75, 0x0d, 0xe8}},
        {TICK_RVA, {0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x55, 0x48,
                    0x8b, 0xec, 0x48, 0x83, 0xec, 0x70, 0x33, 0xf6, 0x48, 0x89, 0xbc, 0x24}},
        {SET_LEVEL_RVA, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b,
                         0xd9, 0xe8, 0xce, 0xdb, 0xff, 0xff, 0x48, 0x8b, 0xf8, 0x48, 0x85, 0xc0}},
        {CAN_ZOOM_RVA, {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0xe8, 0x42, 0xe8,
                        0xff, 0xff, 0x48, 0x85, 0xc0, 0x75, 0x06, 0x48, 0x83, 0xc4, 0x20, 0x5b}},
        {SET_UP_MAP_RVA, {0x40, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x70, 0x4c, 0x8b,
                          0xf1, 0x48, 0x8b, 0x0d, 0x5c, 0x7b, 0x73, 0x00, 0x33, 0xed, 0x48, 0x8b}},
        {SET_UP_UNSEEN_RVA, {0x4c, 0x8b, 0xdc, 0x55, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x48,
                             0x83, 0xb9, 0xa8, 0x05, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xe9, 0x0f, 0x84}},
        {DRAW_PART_RVA, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89,
                         0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83}},
        // not its start, where wide_map has its hook: where it looks at the level
        {FIND_PLACE_RVA + 0x73, {0x8b, 0x81, 0xf0, 0x04, 0x00, 0x00, 0x83, 0xf8, 0x04, 0x75, 0x23, 0x48,
                                 0x8b, 0x81, 0xa8, 0x04, 0x00, 0x00, 0x48, 0x85, 0xc0, 0x0f, 0x84, 0x4a}},
        {LIMIT_SCROLL_RVA, {0x48, 0x8b, 0xc4, 0x53, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x48,
                            0x83, 0xb9, 0x80, 0x04, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xd9, 0x0f, 0x84}},
        {WINDOW_OF_RVA, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0xba, 0x01,
                         0x00, 0x00, 0x00, 0x48, 0x8b, 0xf9, 0xe8, 0xd9, 0x7c, 0xba, 0xff, 0x48}},
    };

/// A place on the map that is to stay where it shows.
typedef struct {
    Point point; ///< Where in the window.
    float x; ///< Where on the map, in pixels at a zoom of 1.
    float y;
} Spot;

/// The zoom of the one map that was last zoomed. It counts only while that window is at the level it was made for: a
/// level set in any other way brings the game's own zoom with it.
static struct {
    const MapWindow* window;
    int32_t level;
    float zoom; ///< As it is drawn now.
    float target; ///< Where it glides to.
    bool is_gliding;
    bool ends_whole; ///< The whole zone is where it goes: once there, the game's level for that is next.
    Spot spot; ///< What stays in place.
    int64_t last_ticks; ///< When the glide last moved.
} g_view;

/// Whether the game's own sizes are asked for, whatever the zoom.
static bool g_wants_own_sizes;

/// Says how large the game draws the map at a level that can be scrolled.
///
/// @param level  LEVEL_CLOSEST or LEVEL_PANNING.
/// @return The zoom.
static float zoom_of_level(const int32_t level) {
    return level == LEVEL_CLOSEST ? CLOSEST_LEVEL_ZOOM : 1.0f;
}

/// Tells whether the zoom of g_view is that of a window.
///
/// @param window  The window.
/// @return True if so.
static bool is_in_view(const MapWindow* window) {
    return window == g_view.window && window->level == g_view.level && window->level <= LEVEL_PANNING;
}

/// Says how large a map that can be scrolled is drawn.
///
/// @param window  The window, at LEVEL_CLOSEST or LEVEL_PANNING.
/// @return The zoom.
static float zoom_of(const MapWindow* window) {
    return is_in_view(window) ? g_view.zoom : zoom_of_level(window->level);
}

/// Says by how much the game's sizes have to be changed: it puts the zoom of the level on top by itself.
///
/// @param window  The window.
/// @return The factor: 1 for the game's own.
static float extra_scale(const MapWindow* window) {
    if (g_wants_own_sizes || !is_in_view(window)) {
        return 1.0f;
    }
    return g_view.zoom / zoom_of_level(window->level);
}

/// Replacement for FUN_14052b130 (see LandPerPixel).
///
/// @param window  The window.
/// @return The meters, for the zoom.
static float land_per_pixel_detour(const MapWindow* window) {
    return g_real_land_per_pixel(window) / extra_scale(window);
}

/// Asks the game for the map's place in its picture, whatever the zoom: it uses FUN_14052b130 for it.
///
/// @param window  The window.
/// @param part    Receives the rectangle.
/// @return `part`.
static Rectangle* own_map_part(const MapWindow* window, Rectangle* part) {
    const bool wanted_before = g_wants_own_sizes;
    g_wants_own_sizes = true;
    Rectangle* const result = g_real_map_part(window, part);
    g_wants_own_sizes = wanted_before;
    return result;
}

/// Replacement for FUN_14052b810 (see MapPart).
///
/// @param window  The window.
/// @param part    Receives the rectangle, for the zoom.
/// @return `part`.
static Rectangle* map_part_detour(const MapWindow* window, Rectangle* part) {
    Rectangle* const result = own_map_part(window, part);
    const float scale = extra_scale(window);
    if (scale != 1.0f) {
        part->left = (int32_t)lroundf((float)part->left * scale);
        part->top = (int32_t)lroundf((float)part->top * scale);
        part->right = (int32_t)lroundf((float)part->right * scale);
        part->bottom = (int32_t)lroundf((float)part->bottom * scale);
    }
    return result;
}

/// Has a shader set up with the game's own sizes: its numbers are about the picture, not the screen.
///
/// @param real    The game's function.
/// @param window  The window.
static void set_up_with_own_sizes(SetUpShader* real, const MapWindow* window) {
    const bool wanted_before = g_wants_own_sizes;
    g_wants_own_sizes = true;
    real(window);
    g_wants_own_sizes = wanted_before;
}

/// Replacement for FUN_14052db00 (see SetUpShader).
///
/// @param window  The window.
static void set_up_map_detour(const MapWindow* window) {
    set_up_with_own_sizes(g_real_set_up_map, window);
}

/// Replacement for FUN_14052de20 (see SetUpShader).
///
/// @param window  The window.
static void set_up_unseen_detour(const MapWindow* window) {
    set_up_with_own_sizes(g_real_set_up_unseen, window);
}

/// Replacement for FUN_140286880 (see DrawPart): for the map, the part comes in pixels of the zoom.
///
/// @param renderer  The interface's renderer.
/// @param setup     What sets the shader up, which tells the map from all else.
/// @param size      The picture's size.
/// @param part      Which part of it.
/// @param place     Where to.
/// @param color     What it is multiplied with.
/// @param blend     Handed on.
static void draw_part_detour(void* renderer, const DrawSetup* setup, const Point* size, const float* part,
        const float* place, const float* color, const uint32_t blend) {
    const bool is_map = setup->function == g_set_up_map || setup->function == g_set_up_unseen;
    const float scale = is_map ? extra_scale(setup->window) : 1.0f;
    if (scale == 1.0f) {
        g_real_draw_part(renderer, setup, size, part, place, color, blend);
        return;
    }
    alignas(16) float own_part[8]; // the game reads it four at a time
    for (size_t i = 0; i < 8; i++) {
        own_part[i] = part[i] / scale;
    }
    g_real_draw_part(renderer, setup, size, own_part, place, color, blend);
}

/// Works out the zoom at which a window shows its whole zone.
///
/// @param window  The window, with a zone.
/// @return The zoom.
static float whole_zoom(const MapWindow* window) {
    Rectangle part;
    (void)own_map_part(window, &part);
    return wsmod_zoom_whole((float)(window->area.right - window->area.left),
            (float)(window->area.bottom - window->area.top), (float)(part.right - part.left),
            (float)(part.bottom - part.top));
}

/// Finds the place on the map that a point of the window shows.
///
/// @param window  The window.
/// @param point   The point.
/// @param zoom    How large the map is drawn now.
/// @return The place, for g_view.
static Spot find_spot(const MapWindow* window, const Point point, const float zoom) {
    Rectangle place;
    (void)g_find_place(window, &place);
    const bool scrolls = window->level <= LEVEL_PANNING;
    const float scroll_x = scrolls ? window->scroll[0] : 0.0f;
    const float scroll_y = scrolls ? window->scroll[1] : 0.0f;
    const Spot spot = {
            .point = point,
            .x = ((float)(point.x - place.left) + scroll_x) / zoom,
            .y = ((float)(point.y - place.top) + scroll_y) / zoom,
        };
    return spot;
}

/// Scrolls the map so that the place kept is where it was, as far as the map goes.
///
/// @param window  The window, whose zoom is that of g_view.
static void scroll_to_spot(MapWindow* window) {
    Rectangle place;
    (void)g_find_place(window, &place);
    window->scroll[0] = g_view.spot.x * g_view.zoom - (float)(g_view.spot.point.x - place.left);
    window->scroll[1] = g_view.spot.y * g_view.zoom - (float)(g_view.spot.point.y - place.top);
    if (!g_view.is_gliding) { // the game puts markers on whole pixels
        window->scroll[0] = roundf(window->scroll[0]);
        window->scroll[1] = roundf(window->scroll[1]);
    }
    window->scroll[2] = 0.0f;
    window->scroll[3] = 0.0f;
    g_limit_scroll(window);
    window->is_changed = 1;
}

/// Goes to one of the game's levels, by its own handler of the wheel, so that the interface hears of it.
///
/// @param window  The window, with the mouse over it.
/// @param mouse   Where the mouse is.
/// @param level   The level: the next one either way.
/// @return False if the game did not go there.
static bool go_to_level(MapWindow* window, const Point* mouse, const int32_t level) {
    (void)g_real_turn_wheel(window, mouse, level < window->level ? 1 : -1);
    return window->level == level;
}

/// Zooms a map that shows a zone by one turn of the wheel.
///
/// @param window   The window, at LEVEL_WHOLE_ZONE only to go closer.
/// @param mouse    Where the mouse is.
/// @param notches  How far it was turned, as for wsmod_zoom_step.
static void zoom_by_step(MapWindow* window, const Point mouse, const float notches) {
    const float whole = whole_zoom(window);
    const bool was_whole = window->level == LEVEL_WHOLE_ZONE;
    const float zoom = was_whole ? whole : zoom_of(window);
    const bool was_gliding = !was_whole && is_in_view(window) && g_view.is_gliding;
    const float target = wsmod_zoom_step(was_gliding ? g_view.target : zoom, notches, whole);
    const Spot spot = find_spot(window, mouse, zoom);

    // The level for it. The interface shows more markers the closer the level is.
    int32_t level = target >= CLOSEST_LEVEL_ZOOM ? LEVEL_CLOSEST : LEVEL_PANNING;
    if (level < window->closest_level) {
        level = window->closest_level;
    }
    if (was_whole) {
        level = LEVEL_PANNING; // the game goes one at a time; the next turn, or the button, finds the other
    }
    if (level != window->level && !go_to_level(window, &mouse, level)) {
        return;
    }
    g_view.window = window;
    g_view.level = level;
    g_view.zoom = zoom;
    g_view.target = target;
    g_view.spot = spot;
    g_view.is_gliding = true;
    g_view.ends_whole = notches < 0.0f && target <= whole;
    if (!was_gliding) {
        g_view.last_ticks = wsmod_clock_ticks();
    }
    window->was_moved = 1; // else the map jumps back to the character with its next step
    scroll_to_spot(window);
}

/// Replacement for FUN_14052e4a0 (see TurnWheel). The levels past the whole zone stay the game's.
///
/// @param window  The window.
/// @param mouse   Where the mouse is.
/// @param turn    How far.
/// @return 0 if it was used.
static uint64_t turn_wheel_detour(MapWindow* window, const Point* mouse, const int32_t turn) {
    const bool can_zoom = (window->flags & MOUSE_IS_OVER) != 0 && (window->style & WHEEL_IS_OFF) == 0;
    const bool is_closer = turn >= 0; // as the game takes it
    const bool leaves_zone = window->level > LEVEL_WHOLE_ZONE || (window->level == LEVEL_WHOLE_ZONE && !is_closer);
    const bool may_scroll = window->closest_level <= LEVEL_PANNING;
    if (!can_zoom || leaves_zone || !may_scroll || window->zone == nullptr) {
        return g_real_turn_wheel(window, mouse, turn);
    }
    zoom_by_step(window, *mouse, (float)turn / WHEEL_NOTCH);
    return 0;
}

/// Moves the zoom on by a frame.
///
/// @param window  The window, which is that of g_view.
static void glide(MapWindow* window) {
    if (window->is_held != 0) { // the player moves the map now
        g_view.is_gliding = false;
        g_view.ends_whole = false;
        return;
    }
    const int64_t now = wsmod_clock_ticks();
    const double ms = fmin(wsmod_clock_ms(now - g_view.last_ticks), LONGEST_FRAME_MS);
    g_view.last_ticks = now;
    g_view.zoom = wsmod_zoom_glide(g_view.zoom, g_view.target, (float)ms);
    g_view.is_gliding = g_view.zoom != g_view.target;
    scroll_to_spot(window);
}

/// Replacement for FUN_14052a8c0 (see Tick).
///
/// @param window  The window.
static void tick_detour(MapWindow* window) {
    if (is_in_view(window) && window->zone != nullptr) {
        if (g_view.is_gliding) {
            glide(window);
        }
        const bool is_over = (window->flags & MOUSE_IS_OVER) != 0; // the game's handler does nothing without
        if (g_view.ends_whole && !g_view.is_gliding && is_over) {
            const Point mouse = g_view.spot.point;
            g_view.ends_whole = false;
            (void)go_to_level(window, &mouse, LEVEL_WHOLE_ZONE);
        }
    }
    g_real_tick(window);
}

/// Gives a window the zoom of a level that the interface has set.
///
/// @param window  The window, at LEVEL_CLOSEST or LEVEL_PANNING.
/// @param spot    What stays in place.
static void take_zoom_of_level(MapWindow* window, const Spot spot) {
    const float whole = whole_zoom(window);
    float zoom = zoom_of_level(window->level);
    if (zoom < whole * HARDLY_LARGER) { // as on a 4K screen: the button is to show something for it
        zoom = wsmod_zoom_step(whole, 1.0f, whole);
    }
    g_view.window = window;
    g_view.level = window->level;
    g_view.zoom = zoom;
    g_view.target = zoom;
    g_view.spot = spot;
    g_view.is_gliding = false;
    g_view.ends_whole = false;
    scroll_to_spot(window);
}

/// Replacement for FUN_140530dd0 (see SetLevel): keeps the middle of the window where it is, which the game does not.
///
/// @param lua  The Lua state.
/// @return How many values it gives Lua.
static uint64_t set_level_detour(void* lua) {
    MapWindow* const window = g_window_of(lua);
    const bool shows_zone = window != nullptr && window->zone != nullptr && window->level <= LEVEL_WHOLE_ZONE &&
            window->area.right > window->area.left && window->area.bottom > window->area.top;
    if (!shows_zone) {
        if (window == g_view.window) {
            g_view.window = nullptr; // whatever it was zoomed to is over
        }
        return g_real_set_level(lua);
    }
    const int32_t level_before = window->level;
    const Point middle = {(window->area.left + window->area.right) / 2, (window->area.top + window->area.bottom) / 2};
    const float zoom_before = level_before == LEVEL_WHOLE_ZONE ? whole_zoom(window) : zoom_of(window);
    const Spot spot = find_spot(window, middle, zoom_before);

    const uint64_t result = g_real_set_level(lua);
    if (window->level != level_before && window->level <= LEVEL_PANNING) {
        take_zoom_of_level(window, spot);
    }
    return result;
}

/// Replacement for FUN_140530160 (see CanZoom). The game's answer goes by its sizes of 2048 and 4096 pixels: on a 4K
/// screen it says no at the first, and the interface then keeps the map from being zoomed at all.
///
/// @param lua  The Lua state.
/// @return How many values it gives Lua.
static uint64_t can_zoom_detour(void* lua) {
    const MapWindow* const window = g_window_of(lua);
    const uint64_t count = g_real_can_zoom(lua);
    if (window != nullptr && window->zone != nullptr && count == 1) {
        ((LuaState*)lua)->top[-1].boolean = 1;
    }
    return count;
}

/// Checks the game's code, then hooks it.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    for (size_t i = 0; i < sizeof KNOWN_CODE / sizeof KNOWN_CODE[0]; i++) {
        const KnownCode* const known = &KNOWN_CODE[i];
        if (!wsmod_game_image_matches(known->rva, known->bytes, sizeof known->bytes)) {
            wsmod_log("map_zoom: the zone map's code is not the build this knows, nothing changed");
            return;
        }
    }
    g_find_place = (FindPlace*)wsmod_game_image_rva_to_ptr(FIND_PLACE_RVA, 1);
    g_limit_scroll = (LimitScroll*)wsmod_game_image_rva_to_ptr(LIMIT_SCROLL_RVA, 1);
    g_window_of = (WindowOf*)wsmod_game_image_rva_to_ptr(WINDOW_OF_RVA, 1);
    g_set_up_map = wsmod_game_image_rva_to_ptr(SET_UP_MAP_RVA, 1);
    g_set_up_unseen = wsmod_game_image_rva_to_ptr(SET_UP_UNSEEN_RVA, 1);

    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, LAND_PER_PIXEL_RVA, (void*)land_per_pixel_detour, (void**)&g_real_land_per_pixel);
    wsmod_hook_list_add(&hooks, MAP_PART_RVA, (void*)map_part_detour, (void**)&g_real_map_part);
    wsmod_hook_list_add(&hooks, TURN_WHEEL_RVA, (void*)turn_wheel_detour, (void**)&g_real_turn_wheel);
    wsmod_hook_list_add(&hooks, TICK_RVA, (void*)tick_detour, (void**)&g_real_tick);
    wsmod_hook_list_add(&hooks, SET_LEVEL_RVA, (void*)set_level_detour, (void**)&g_real_set_level);
    wsmod_hook_list_add(&hooks, CAN_ZOOM_RVA, (void*)can_zoom_detour, (void**)&g_real_can_zoom);
    wsmod_hook_list_add(&hooks, SET_UP_MAP_RVA, (void*)set_up_map_detour, (void**)&g_real_set_up_map);
    wsmod_hook_list_add(&hooks, SET_UP_UNSEEN_RVA, (void*)set_up_unseen_detour, (void**)&g_real_set_up_unseen);
    wsmod_hook_list_add(&hooks, DRAW_PART_RVA, (void*)draw_part_detour, (void**)&g_real_draw_part);
    if (!wsmod_hook_list_install(&hooks, "map_zoom")) {
        wsmod_log("map_zoom: hooking the zone map failed, nothing changed");
        return;
    }
    wsmod_log("map_zoom: the zone map zooms in small steps, toward the mouse");
}

const WSModFeature wsmod_map_zoom_feature = {
        .name = "map_zoom",
        .enabled_by_default = true,
        .description =
        "# On by default. The mouse wheel zooms the zone map in small, smooth steps, and what is under the mouse stays\n"
        "# there. The game has three sizes, and puts what was under the mouse into the middle.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
