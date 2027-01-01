// test_map_zoom.c - what the wheel, the frames, and the buttons do to the zone map with map_zoom
// (src/gameplay/map_zoom/map_zoom.c), on a stand-in for the game's window and its functions
//
// The stand-ins work their sizes out as the game's do, each from the others through what the feature hooked them with:
// so a place on the map can be followed from the mouse to the land and into the picture that is drawn.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"

#include "gameplay/map_zoom/map_zoom.h"
#include "gameplay/map_zoom/zoom_steps.h"
#include "platform/clock.h"
#include "platform/game/image.h"
#include "platform/hook.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    int32_t x;
    int32_t y;
} Point;

typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} Rectangle;

/// The game's window, by its offsets.
typedef union {
    uint8_t bytes[0x660];

    struct {
        uint8_t skip_flags[0x1c];
        uint8_t flags;
    };

    struct {
        uint8_t skip_style[0x298];
        uint8_t style;
    };

    struct {
        uint8_t skip_area[0x2cc];
        Rectangle area;
    };

    struct {
        uint8_t skip_changed[0x400];
        int32_t is_changed;
    };

    struct {
        uint8_t skip_zone[0x480];
        void* zone;
    };

    struct {
        uint8_t skip_held[0x4c4];
        int32_t is_held;
        int32_t was_moved;
    };

    struct {
        uint8_t skip_scroll[0x4e0];
        float scroll[4];
        int32_t level;
        int32_t closest_level;
    };
} Window;

typedef struct {
    const Window* window;
    void* function;
} DrawSetup;

/// A Lua state, as far as the game's functions here use it, and the window they are called on.
typedef struct {
    Window* window;
    uint8_t unused[0x08];

    struct {
        int32_t boolean;
        int32_t unused_0;
        int32_t type;
        int32_t unused_1;
    } * top;
} Lua;

static_assert(offsetof(Lua, top) == 0x10);

typedef float LandPerPixel(const Window* window);
typedef Rectangle* MapPart(const Window* window, Rectangle* part);
typedef uint64_t TurnWheel(Window* window, const Point* mouse, int32_t direction);
typedef void Tick(Window* window);
typedef uint64_t SetLevel(void* lua);
typedef uint64_t CanZoom(void* lua);
typedef void SetUpShader(const Window* window);
typedef void DrawPart(void* renderer, const DrawSetup* setup, const Point* size, const float* part, const float* place,
                      const float* color, uint32_t blend);

enum { NOTCH = 120 }; ///< What Windows sends for one notch of the wheel.

enum { SUPER_PANNING = 1, PANNING = 2, SCALED = 3, CONTINENT = 4 };

static constexpr float LAND_PER_PIXEL = 1.5f;
static constexpr int32_t MARGIN = 200; ///< The map is not square: so much of its picture is empty above and below.
static constexpr int32_t TICKS_PER_MS = 1000;
static constexpr int32_t FRAME_MS = 10;

// what the feature hooked each of the game's functions with
static LandPerPixel* g_land_per_pixel;
static MapPart* g_map_part;
static TurnWheel* g_turn_wheel;
static Tick* g_tick;
static SetLevel* g_set_level;
static CanZoom* g_can_zoom;
static SetUpShader* g_set_up_map;
static SetUpShader* g_set_up_unseen;
static DrawPart* g_draw_part;

static uint32_t g_unknown_rva; ///< Where the game's code is that of another build; 0 for nowhere.
static bool g_hooks_work;
static int64_t g_now;
static Window g_window;
static Lua g_lua = {.window = &g_window};
static int32_t g_level_wanted; ///< What the interface sets.
static int g_level_changes; ///< How often the interface was told.
static float g_shader_land; ///< What the shader was given.
static Rectangle g_shader_part;
static float g_drawn_part[8];

// the game

/// The game's FUN_14052b130.
static float game_land_per_pixel([[maybe_unused]] const Window* window) {
    return LAND_PER_PIXEL;
}

/// The game's FUN_14052b810, which asks the other for the land.
static Rectangle* game_map_part(const Window* window, Rectangle* part) {
    const float height = (float)(2048 - 2 * MARGIN) * LAND_PER_PIXEL;
    part->left = 0;
    part->top = (int32_t)((2048.0f - height / g_land_per_pixel(window)) * 0.5f);
    part->right = 2048;
    part->bottom = 2048 - part->top;
    return part;
}

/// Says how large the game draws the map at a level, by itself.
///
/// @param window  The window.
/// @return 2 in the closest, else 1.
static int32_t level_scale(const Window* window) {
    return window->level == SUPER_PANNING ? 2 : 1;
}

/// The game's FUN_14052b440, as wide_map has it.
static Rectangle* game_find_place(const Window* window, Rectangle* place) {
    Rectangle part;
    (void)g_map_part(window, &part);
    const int32_t width = (part.right - part.left) * level_scale(window);
    const int32_t height = (part.bottom - part.top) * level_scale(window);
    const int32_t window_width = window->area.right - window->area.left;
    const int32_t window_height = window->area.bottom - window->area.top;
    *place = window->area;
    float fits = 1.0f;
    if (window->level == SCALED) {
        fits = fminf(1.0f, fminf((float)window_width / (float)width, (float)window_height / (float)height));
    }
    const int32_t shown_width = (int32_t)((float)width * fits);
    const int32_t shown_height = (int32_t)((float)height * fits);
    if (shown_width < window_width) {
        place->left += (window_width - shown_width) / 2;
        place->right = place->left + shown_width;
    }
    if (shown_height < window_height) {
        place->top += (window_height - shown_height) / 2;
        place->bottom = place->top + shown_height;
    }
    return place;
}

/// The game's FUN_14052e280.
static void game_limit_scroll(Window* window) {
    Rectangle part;
    Rectangle place;
    (void)g_map_part(window, &part);
    (void)game_find_place(window, &place);
    const int32_t width = (part.right - part.left) * level_scale(window) - (place.right - place.left);
    const int32_t height = (part.bottom - part.top) * level_scale(window) - (place.bottom - place.top);
    window->scroll[0] = fmaxf(fminf(window->scroll[0], (float)width), 0.0f);
    window->scroll[1] = fmaxf(fminf(window->scroll[1], (float)height), 0.0f);
}

/// The game's FUN_14052e4a0: one level, with the mouse's place put into the middle, for which nothing here stands.
static uint64_t game_turn_wheel(Window* window, [[maybe_unused]] const Point* mouse, const int32_t direction) {
    if ((window->flags & 0x80) == 0 || (window->style & 1) != 0) {
        return 1;
    }
    int32_t level = window->level + (direction < 0 ? 1 : -1);
    if (level < window->closest_level) {
        level = window->closest_level;
    }
    if (level != window->level) {
        window->level = level;
        window->scroll[0] = 0.0f;
        window->scroll[1] = 0.0f;
        g_level_changes++;
    }
    return 0;
}

/// The game's FUN_14052a8c0, which lays the regions out anew if it is to.
static void game_tick(Window* window) {
    window->is_changed = 0;
}

/// The game's FUN_140530dd0.
static uint64_t game_set_level(void* lua) {
    ((Lua*)lua)->window->level = g_level_wanted;
    return 0;
}

/// The game's FUN_14052e9b0.
static Window* game_window_of(void* lua) {
    return ((Lua*)lua)->window;
}

/// The game's FUN_140530160: whether the map at the game's own size is larger than the window.
static uint64_t game_can_zoom(void* lua) {
    Lua* const state = lua;
    const Window* const window = state->window;
    if (window == nullptr) {
        return 0;
    }
    const int32_t size = window->zone != nullptr ? 2048 * level_scale(window) : 0;
    const bool is_wider = window->area.right - window->area.left < size;
    const bool is_higher = window->area.bottom - window->area.top < size;
    state->top->boolean = is_wider || is_higher;
    state->top->type = 1;
    state->top++;
    return 1;
}

/// The game's FUN_14052db00 and FUN_14052de20: what they work with is kept.
static void game_set_up(const Window* window) {
    g_shader_land = g_land_per_pixel(window);
    (void)g_map_part(window, &g_shader_part);
}

/// The other of the two: a function of its own, as the feature tells them by their addresses.
static void game_set_up_unseen(const Window* window) {
    game_set_up(window);
    g_shader_land += 0.0f;
}

/// The game's FUN_140286880.
static void game_draw_part([[maybe_unused]] void* renderer, [[maybe_unused]] const DrawSetup* setup, const Point* size,
                           const float* part, const float* place, const float* color, const uint32_t blend) {
    CHECK(size->x == 2048 && place != nullptr && color != nullptr && blend == 1);
    memcpy(g_drawn_part, part, sizeof g_drawn_part);
}

// what the feature uses

/// The game's functions by their RVAs.
static const struct {
    uint32_t rva;
    void* function;
    void** detour; ///< Receives what the feature hooks it with; nullptr if it only calls it.
} GAME[] = {
        {0x52b130, (void*)game_land_per_pixel, (void**)&g_land_per_pixel},
        {0x52b810, (void*)game_map_part, (void**)&g_map_part},
        {0x52e4a0, (void*)game_turn_wheel, (void**)&g_turn_wheel},
        {0x52a8c0, (void*)game_tick, (void**)&g_tick},
        {0x530dd0, (void*)game_set_level, (void**)&g_set_level},
        {0x530160, (void*)game_can_zoom, (void**)&g_can_zoom},
        {0x52db00, (void*)game_set_up, (void**)&g_set_up_map},
        {0x52de20, (void*)game_set_up_unseen, (void**)&g_set_up_unseen},
        {0x286880, (void*)game_draw_part, (void**)&g_draw_part},
        {0x52b440, (void*)game_find_place, nullptr},
        {0x52e280, (void*)game_limit_scroll, nullptr},
        {0x52e9b0, (void*)game_window_of, nullptr},
    };

static constexpr size_t GAME_COUNT = sizeof GAME / sizeof GAME[0];

/// Stands in for platform/game/image's.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t size) {
    CHECK(bytes != nullptr && size >= 16);
    return g_unknown_rva == 0 || rva - g_unknown_rva >= 0x80;
}

/// Stands in for platform/game/image's.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    for (size_t i = 0; i < GAME_COUNT; i++) {
        if (GAME[i].rva == rva) {
            return GAME[i].function;
        }
    }
    CHECK(!"a function the test does not know");
    return nullptr;
}

/// Stands in for platform/hook's.
bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    if (!g_hooks_work) {
        return false;
    }
    for (size_t i = 0; i < list->count; i++) {
        for (size_t j = 0; j < GAME_COUNT; j++) {
            if (GAME[j].rva == list->targets[i].rva) {
                CHECK(GAME[j].detour != nullptr);
                *GAME[j].detour = list->targets[i].detour;
                *list->targets[i].original = GAME[j].function;
            }
        }
    }
    return true;
}

/// Stands in for platform/clock's.
int64_t wsmod_clock_ticks() {
    return g_now;
}

/// Stands in for platform/clock's.
double wsmod_clock_ms(const int64_t ticks) {
    return (double)ticks / TICKS_PER_MS;
}

// the tests

/// Opens the map: the whole zone, on a 21:9 screen, with the mouse over it.
static void open_map() {
    static int zone;
    const Window window = {};
    g_window = window;
    g_window.flags = 0x80;
    const Rectangle area = {0, 0, 3440, 1382};
    g_window.area = area;
    g_window.zone = &zone;
    g_window.level = SCALED;
    g_window.closest_level = SUPER_PANNING;
    g_level_changes = 0;
}

/// Lets frames go by.
///
/// @param count  How many.
static void frames(const int count) {
    for (int i = 0; i < count; i++) {
        g_now += FRAME_MS * TICKS_PER_MS;
        g_tick(&g_window);
    }
}

/// Finds the place in the zone's picture that a point of the window shows, by the picture as it is drawn.
///
/// @param point  The point.
/// @param axis   0 for across, 1 for down.
/// @return The place, in the picture's own pixels.
static float shown_at(const Point point, const int axis) {
    Rectangle place;
    Rectangle part;
    (void)game_find_place(&g_window, &place);
    (void)g_map_part(&g_window, &part);
    const float width = (float)(place.right - place.left);
    const float height = (float)(place.bottom - place.top);
    float wanted[8] = {(float)part.left, (float)part.top, 0, 0, (float)part.right, (float)part.bottom, 0, 0};
    if (g_window.level < SCALED) {
        // as the game's drawing does it, where the closest level has a scale of its own
        const float own = (float)level_scale(&g_window);
        wanted[0] = (float)part.left + g_window.scroll[0] / own;
        wanted[1] = (float)part.top + g_window.scroll[1] / own;
        wanted[4] = wanted[0] + width / own;
        wanted[5] = wanted[1] + height / own;
    }
    const DrawSetup setup = {&g_window, (void*)game_set_up};
    const Point size = {2048, 2048};
    static const float ANY[8];
    g_draw_part(nullptr, &setup, &size, wanted, ANY, ANY, 1);
    const float along = axis == 0 ? (float)(point.x - place.left) / width : (float)(point.y - place.top) / height;
    return g_drawn_part[axis] + along * (g_drawn_part[4 + axis] - g_drawn_part[axis]);
}

/// Finds the land a point of the window shows, as the game does for the mouse and, the other way, for the markers.
///
/// @param point  The point.
/// @param axis   0 for across, 1 for down.
/// @return The meters from the zone's edge.
static float land_at(const Point point, const int axis) {
    Rectangle place;
    (void)game_find_place(&g_window, &place);
    float land = g_land_per_pixel(&g_window) / (float)level_scale(&g_window);
    if (g_window.level == SCALED) {
        land *= 2048.0f / (float)(place.right - place.left);
    }
    const int32_t from_edge = axis == 0 ? point.x - place.left : point.y - place.top;
    const float scroll = g_window.level < SCALED ? g_window.scroll[axis] : 0.0f;
    return ((float)from_edge + scroll) * land;
}

/// Checks that the picture and the land under a point are what they should be: they go together, markers and all.
///
/// @param point  The point.
/// @param x      The place in the picture.
/// @param y      Likewise.
static void check_spot(const Point point, const float x, const float y) {
    const float tolerance = 1.6f; // the game's sizes are whole pixels, of which the picture's are up to 1.5 here
    CHECK(near(shown_at(point, 0), x, tolerance));
    CHECK(near(shown_at(point, 1), y, tolerance));
    CHECK(near(land_at(point, 0) / LAND_PER_PIXEL, x, tolerance));
    CHECK(near(land_at(point, 1) / LAND_PER_PIXEL, y - (float)MARGIN, tolerance));
}

/// Another build in any place, or hooks that fail, are left alone, and the log says so.
static void test_nothing_changed() {
    g_hooks_work = true;
    for (size_t i = 0; i < GAME_COUNT; i++) {
        g_unknown_rva = GAME[i].rva;
        wsmod_map_zoom_feature.apply(nullptr);
        CHECK(strstr(stand_in_log_last(), "not the build this knows, nothing changed") != nullptr);
        CHECK(g_turn_wheel == nullptr);
    }
    g_unknown_rva = 0;
    g_hooks_work = false;
    wsmod_map_zoom_feature.apply(nullptr);
    CHECK(strstr(stand_in_log_last(), "failed, nothing changed") != nullptr);
    CHECK(g_turn_wheel == nullptr);
}

/// What is under the mouse stays there, in every frame, all the way in, and the levels follow at the game's sizes.
static void test_toward_the_mouse() {
    open_map();
    const Point mouse = {1720, 500}; // the middle across, where it can stay while there are bars at the sides
    const float x = 1024.0f;
    // the whole zone is 1382 high for 1648 pixels of its picture
    const float y = (float)MARGIN + 500.0f * 1648.0f / 1382.0f;
    check_spot(mouse, x, y);
    for (int turn = 0; turn < 10; turn++) {
        CHECK(g_turn_wheel(&g_window, &mouse, NOTCH) == 0);
        CHECK(g_window.was_moved == 1);
        for (int i = 0; i < 40; i++) {
            check_spot(mouse, x, y);
            frames(1);
        }
    }
    CHECK(g_window.level == SUPER_PANNING);
    CHECK(g_level_changes == 2); // each of the game's levels on the way, once
    CHECK(near(g_land_per_pixel(&g_window) / 2.0f, LAND_PER_PIXEL / WSMOD_MAP_ZOOM_CLOSEST, 1e-4f));
}

/// The zoom glides, and has the regions laid out anew as it does, but not after.
static void test_glide() {
    open_map();
    const Point mouse = {1700, 500};
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    CHECK(g_window.level == PANNING && g_window.is_changed == 1);
    float land = g_land_per_pixel(&g_window);
    CHECK(near(land, LAND_PER_PIXEL * 1648.0f / 1382.0f, 1e-3f)); // it starts from where it was
    int changes = 0;
    for (int i = 0; i < 100; i++) {
        frames(1);
        const float next = g_land_per_pixel(&g_window);
        CHECK(next <= land);
        changes += next < land;
        land = next;
    }
    CHECK(changes > 10 && changes < 60);
    CHECK(near(land, LAND_PER_PIXEL * 1648.0f / 1382.0f / 1.25f, 1e-3f));
}

/// Away from the middle too, once the map fills the window.
static void test_toward_a_corner() {
    open_map();
    g_level_wanted = SUPER_PANNING;
    (void)g_set_level(&g_lua);
    const Point mouse = {3100, 1200};
    const float x = shown_at(mouse, 0);
    const float y = shown_at(mouse, 1);
    CHECK(x > 1300.0f && y > 1200.0f);
    for (int turn = 0; turn < 2; turn++) {
        (void)g_turn_wheel(&g_window, &mouse, NOTCH);
        for (int i = 0; i < 40; i++) {
            frames(1);
            check_spot(mouse, x, y);
        }
    }
    (void)g_turn_wheel(&g_window, &mouse, -NOTCH);
    frames(100);
    check_spot(mouse, x, y);
}

/// Back out it ends at the whole zone, at the game's own level for it, and only the next turn leaves the zone.
static void test_back_out() {
    open_map();
    const Point mouse = {3000, 200};
    for (int turn = 0; turn < 10; turn++) {
        (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    }
    frames(100);
    for (int turn = 0; turn < 30; turn++) {
        (void)g_turn_wheel(&g_window, &mouse, -NOTCH);
    }
    CHECK(g_window.level == PANNING);
    frames(100);
    CHECK(g_window.level == SCALED);
    CHECK(g_window.scroll[0] == 0.0f && g_window.scroll[1] == 0.0f);
    CHECK(g_land_per_pixel(&g_window) == LAND_PER_PIXEL);
    (void)g_turn_wheel(&g_window, &mouse, -NOTCH);
    CHECK(g_window.level == CONTINENT);
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    CHECK(g_window.level == SCALED);
}

/// With the mouse gone the game's handler would do nothing: the level waits for it, and the map looks the same.
static void test_mouse_gone() {
    open_map();
    const Point mouse = {1720, 500};
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    frames(100);
    (void)g_turn_wheel(&g_window, &mouse, -NOTCH);
    g_window.flags = 0;
    frames(100);
    CHECK(g_window.level == PANNING);
    check_spot(mouse, 1024.0f, (float)MARGIN + 500.0f * 1648.0f / 1382.0f);
    g_window.flags = 0x80;
    frames(1);
    CHECK(g_window.level == SCALED);
}

/// The shaders get the game's own sizes at any zoom, and what else the interface draws is left alone.
static void test_drawing() {
    open_map();
    const Point mouse = {1700, 500};
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    frames(100);
    SetUpShader* const both[] = {g_set_up_map, g_set_up_unseen};
    for (size_t i = 0; i < 2; i++) {
        both[i](&g_window);
        CHECK(g_shader_land == LAND_PER_PIXEL);
        CHECK(g_shader_part.top == MARGIN && g_shader_part.right == 2048);
    }
    CHECK(g_land_per_pixel(&g_window) != LAND_PER_PIXEL); // and the zoom is back after
    const Point size = {2048, 2048};
    static const float PART[8] = {1, 2, 0, 0, 5, 6, 0, 0};
    float parts[2][8];
    for (size_t i = 0; i < 2; i++) {
        // the map and the land not seen yet lie on each other
        const DrawSetup setup = {&g_window, i == 0 ? (void*)game_set_up : (void*)game_set_up_unseen};
        g_draw_part(nullptr, &setup, &size, PART, PART, PART, 1);
        memcpy(parts[i], g_drawn_part, sizeof parts[i]);
    }
    CHECK(parts[0][4] != PART[4] && memcmp(parts[0], parts[1], sizeof parts[0]) == 0);
    const DrawSetup other = {&g_window, (void*)game_tick};
    g_draw_part(nullptr, &other, &size, PART, PART, PART, 1);
    CHECK(memcmp(g_drawn_part, PART, sizeof PART) == 0);
    Window second = g_window; // another map, at the same level, has its own zoom
    CHECK(g_land_per_pixel(&second) == LAND_PER_PIXEL);
}

/// The buttons bring the game's own sizes, with the middle of the window where it was.
static void test_buttons() {
    open_map();
    const Point mouse = {1720, 691}; // the middle
    const float x = 1024.0f;
    const float y = 1024.0f;
    g_level_wanted = PANNING;
    (void)g_set_level(&g_lua);
    CHECK(g_land_per_pixel(&g_window) == LAND_PER_PIXEL);
    check_spot(mouse, x, y);
    for (int turn = 0; turn < 2; turn++) {
        (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    }
    frames(100);
    (void)g_set_level(&g_lua); // to the level it has: the zoom stays, as when the map is opened again
    CHECK(near(g_land_per_pixel(&g_window), LAND_PER_PIXEL / 1.5625f, 1e-3f));
    g_level_wanted = SUPER_PANNING;
    (void)g_set_level(&g_lua);
    CHECK(g_land_per_pixel(&g_window) == LAND_PER_PIXEL);
    check_spot(mouse, x, y);
    g_level_wanted = SCALED;
    (void)g_set_level(&g_lua);
    check_spot(mouse, x, y);
    g_window.zone = nullptr; // no map yet
    g_level_wanted = PANNING;
    (void)g_set_level(&g_lua);
    CHECK(g_window.level == PANNING);
}

/// Asks as the interface does whether the map can be zoomed.
///
/// @return Its answer; the stack is checked to hold that alone.
static bool interface_can_zoom() {
    static uint8_t stack[4 * 0x10];
    memset(stack, 0, sizeof stack);
    g_lua.top = (void*)(stack + 0x10);
    CHECK(g_can_zoom(&g_lua) == 1);
    CHECK((uint8_t*)g_lua.top == stack + 0x20);
    CHECK(g_lua.top[-1].type == 1 && g_lua.top[-2].boolean == 0 && g_lua.top[0].boolean == 0);
    return g_lua.top[-1].boolean != 0;
}

/// On a 4K screen the whole zone is as large as the game's next size: it zooms there too, and the button shows it.
static void test_4k() {
    open_map();
    CHECK(interface_can_zoom());
    const Rectangle area = {0, 0, 3840, 2102};
    g_window.area = area;
    CHECK(interface_can_zoom());
    const Point mouse = {1920, 700};
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    CHECK(g_window.level == PANNING);
    CHECK(interface_can_zoom());
    frames(100);
    CHECK(near(g_land_per_pixel(&g_window), LAND_PER_PIXEL / 1.25f, 1e-3f));
    (void)g_turn_wheel(&g_window, &mouse, -NOTCH);
    frames(100);
    CHECK(g_window.level == SCALED);
    g_level_wanted = PANNING;
    (void)g_set_level(&g_lua);
    CHECK(near(g_land_per_pixel(&g_window), LAND_PER_PIXEL / 1.25f, 1e-3f));
    g_window.zone = nullptr;
    CHECK(!interface_can_zoom());
    g_lua.window = nullptr;
    CHECK(g_can_zoom(&g_lua) == 0);
    g_lua.window = &g_window;
}

/// Small turns, as of a touchpad, add up to what a notch does.
static void test_small_turns() {
    open_map();
    const Point mouse = {1720, 500};
    for (int i = 0; i < 24; i++) {
        (void)g_turn_wheel(&g_window, &mouse, NOTCH / 8);
        frames(1);
    }
    frames(100);
    CHECK(near(g_land_per_pixel(&g_window), LAND_PER_PIXEL * 1648.0f / 1382.0f / (1.25f * 1.25f * 1.25f), 1e-3f));
}

/// The interface may set the level again while the map glides, or with no zone there: neither upsets the zoom.
static void test_level_set_between() {
    open_map();
    const Point mouse = {1720, 500};
    const float y = (float)MARGIN + 500.0f * 1648.0f / 1382.0f;
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    frames(3);
    g_level_wanted = PANNING;
    (void)g_set_level(&g_lua);
    frames(100);
    check_spot(mouse, 1024.0f, y);
    void* const zone = g_window.zone;
    g_window.zone = nullptr;
    g_window.level = CONTINENT;
    (void)g_set_level(&g_lua);
    g_window.zone = zone;
    CHECK(g_window.level == PANNING);
    CHECK(g_land_per_pixel(&g_window) == LAND_PER_PIXEL); // not what it was once zoomed to
}

/// The player can take hold of the map while it glides: it then stays as it is.
static void test_held() {
    open_map();
    const Point mouse = {1700, 500};
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    frames(3);
    g_window.is_held = 1;
    frames(1);
    const float land = g_land_per_pixel(&g_window);
    g_window.scroll[1] = 5.0f;
    frames(50);
    CHECK(g_land_per_pixel(&g_window) == land);
    CHECK(g_window.scroll[1] == 5.0f);
}

/// A map that must not zoom, or not as close, does as with the game's own handler.
static void test_not_ours() {
    const Point mouse = {1700, 500};
    open_map();
    g_window.style = 1;
    CHECK(g_turn_wheel(&g_window, &mouse, NOTCH) == 1);
    CHECK(g_window.level == SCALED);
    open_map();
    g_window.closest_level = SCALED;
    (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    CHECK(g_window.level == SCALED && g_window.was_moved == 0);
    open_map();
    g_window.closest_level = PANNING;
    for (int turn = 0; turn < 10; turn++) {
        (void)g_turn_wheel(&g_window, &mouse, NOTCH);
    }
    frames(100);
    CHECK(g_window.level == PANNING); // but as large as any
    CHECK(near(g_land_per_pixel(&g_window), LAND_PER_PIXEL / WSMOD_MAP_ZOOM_CLOSEST, 1e-4f));
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_nothing_changed();
    g_hooks_work = true;
    wsmod_map_zoom_feature.apply(nullptr);
    CHECK(g_turn_wheel != nullptr);
    if (g_turn_wheel != nullptr) {
        test_toward_the_mouse();
        test_toward_a_corner();
        test_glide();
        test_back_out();
        test_mouse_gone();
        test_drawing();
        test_buttons();
        test_4k();
        test_small_turns();
        test_level_set_between();
        test_held();
        test_not_ours();
    }
    return check_report();
}
