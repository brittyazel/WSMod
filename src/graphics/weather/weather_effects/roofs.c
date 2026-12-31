// roofs.c - see roofs.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "roofs.h"

#include "../../../platform/clock.h"
#include "../../../platform/game/ground_shape.h"
#include "../../../platform/game/ground_squares.h"
#include "../../../platform/game/map_sizes.h"
#include "../../../platform/game/solid_things.h"
#include "../../../platform/log.h"
#include "../../../platform/worker_pool.h"

#include <math.h>
#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

/// How wide a square of ground is, in meters.
static constexpr float SQUARE_M = 32.0f;
/// Once the player is so far from its middle the map is made anew: well before its side shows.
static constexpr float NEW_AFTER_M = 6.0f;
/// Farther than this it is no map of where they are.
static constexpr float LOST_AFTER_M = 24.0f;
/// And where they stand still, after so long.
static constexpr uint64_t NEW_AFTER_MS = 4000;

/// Room for the marks of the things on a map: a city has some 2,000 in its reach. A power of 2.
#define WSMOD_ROOF_MARKS 8192

static WSModWorkerPool* g_pool; ///< nullptr: there is never a map.

static WSModRoofMap g_maps[2];
static size_t g_whole; ///< Which of the two is the last whole one; the other is being made.
static bool g_has_whole;
static uint32_t g_version;
static uint64_t g_made_ms; ///< When making it began.
static const uint8_t* g_scene; ///< The scene it is of.

/// The map being made: which squares, and which is next.
static struct {
    bool going_on;
    int32_t first_column;
    int32_t first_row;
    int32_t columns;
    int32_t rows;
    int32_t next;
    uint64_t began_ms;
} g_making;

static WSModSolidThings g_things; ///< What the thread puts on the map,
static WSModGroundShape g_ground; ///< and the ground under it,
static bool g_has_ground; ///< if that is known.
static bool g_running;
static atomic_bool g_stop; ///< The frame ends: the thread is to stop where it is.

/// Of the map being made, for the thread while it runs. A square may take several frames: the things over it are noted
/// anew in each, and those that are on the map already are told by their marks.
static struct {
    uint64_t marks[WSMOD_ROOF_MARKS]; ///< Of the things on the map, each at the place its mark leads to or after; 0: none.
    size_t mark_count;
    uint64_t begun; ///< The mark of the thing the thread stopped at,
    uint32_t begun_triangles; ///< and how many of its triangles are on the map.
    bool ground_done; ///< The square's ground is on the map,
    bool square_done; ///< and all else of it.
} g_put;

static int64_t g_ticks;
static unsigned g_maps_made;

/// Tells a thing from others: by which corners it has, which part of them it is, and where it stands. A thing that
/// reaches over several squares is in the list of each.
///
/// @param shape  The thing.
/// @return Its mark, never 0.
static uint64_t mark_of(const WSModSolidShape* shape) {
    uint64_t mark = (uint64_t)(uintptr_t)shape->corners + shape->root;
    for (size_t i = 0; i < 3; i++) {
        uint32_t bits;
        memcpy(&bits, &shape->position[i], sizeof bits);
        mark = (mark ^ bits) * 0x9e3779b97f4a7c15u;
        mark ^= mark >> 32;
    }
    return mark | 1;
}

/// Finds a thing's place among the marks.
///
/// @param mark  Its mark.
/// @return Where it is, or where it would go.
static size_t place_of(const uint64_t mark) {
    size_t place = (size_t)(mark >> 1) % WSMOD_ROOF_MARKS;
    while (g_put.marks[place] != 0 && g_put.marks[place] != mark) {
        place = (place + 1) % WSMOD_ROOF_MARKS;
    }
    return place;
}

/// Goes through a thing's triangles.
typedef struct {
    WSModRoofMap* map;
    uint32_t seen; ///< How many it was given,
    uint32_t skip; ///< and how many of these are on the map already.
} Putter;

/// Puts one of a thing's triangles on the map, unless the frame ends. A few are put in any case, so that it goes on even
/// if the thread was woken late.
///
/// @param context  A Putter.
/// @param points   The triangle.
/// @return False to stop.
static bool put_triangle(void* context, const float points[3][3]) {
    static constexpr uint32_t AT_LEAST = 8;
    Putter* putter = context;
    if (putter->seen < putter->skip) {
        putter->seen++;
        return true;
    }
    if (putter->seen >= putter->skip + AT_LEAST && atomic_load_explicit(&g_stop, memory_order_relaxed)) {
        return false;
    }
    wsmod_roof_map_triangle(putter->map, points);
    putter->seen++;
    return true;
}

/// Puts a thing on the map if it is not there yet.
///
/// @param map    The map.
/// @param shape  The thing.
/// @param least  The box the map is of: its smallest corner,
/// @param most   and its largest.
/// @return False if the frame ended before it was all there.
static bool put_thing(WSModRoofMap* map, const WSModSolidShape* shape, const float least[3], const float most[3]) {
    const uint64_t mark = mark_of(shape);
    const size_t place = place_of(mark);
    if (g_put.marks[place] == mark) {
        return true;
    }
    Putter putter = {.map = map, .skip = g_put.begun == mark ? g_put.begun_triangles : 0};
    if (!wsmod_solid_shape_triangles(shape, least, most, put_triangle, &putter)) {
        g_put.begun = mark;
        g_put.begun_triangles = putter.seen;
        return false;
    }
    // with too many of them the rest is put on the map once for each square, which only takes longer
    if (g_put.mark_count < WSMOD_ROOF_MARKS * 3 / 4) {
        g_put.marks[place] = mark;
        g_put.mark_count++;
    }
    return true;
}

/// Puts what is solid over a square on the map, as far as it comes in this frame.
///
/// @param index    Not used.
/// @param context  Not used.
static void put_on_map([[maybe_unused]] const size_t index, [[maybe_unused]] void* context) {
    WSModRoofMap* map = &g_maps[1 - g_whole];
    if (g_has_ground && !g_put.ground_done) {
        wsmod_ground_shape_triangles(&g_ground, wsmod_roof_map_triangle, map);
        g_put.ground_done = true;
    }
    float least[3];
    float most[3];
    wsmod_roof_map_box(map, least, most);
    for (size_t i = 0; i < g_things.shape_count; i++) {
        if (!put_thing(map, &g_things.shapes[i], least, most)) {
            return;
        }
    }
    g_put.square_done = true;
}

/// How far a place is from the middle of a map.
///
/// @param map  The map.
/// @param at   The place, in the world.
/// @return In meters.
static float distance_from(const WSModRoofMap* map, const float at[3]) {
    const float x = at[0] - map->middle[0];
    const float y = at[1] - map->middle[1];
    const float z = at[2] - map->middle[2];
    return sqrtf(x * x + y * y + z * z);
}

/// Forgets both maps.
static void forget() {
    g_has_whole = false;
    g_making.going_on = false;
}

/// Whether the last whole map will not do any more.
///
/// @param player  Where the player stands.
/// @param slant   How rain falls.
/// @param now_ms  The time.
/// @return True if so.
static bool wants_new(const float player[3], const float slant[2], const uint64_t now_ms) {
    if (!g_has_whole) {
        return true;
    }
    const WSModRoofMap* map = &g_maps[g_whole];
    const bool other_slant = map->slant[0] != slant[0] || map->slant[1] != slant[1];
    return other_slant || distance_from(map, player) > NEW_AFTER_M || now_ms - g_made_ms > NEW_AFTER_MS;
}

/// The square that a place is in, along one of the axes.
///
/// @param at  The place, in the world.
/// @return Its column or row.
static int32_t square_at(const float at) {
    return (int32_t)floorf(at / SQUARE_M) + WSMOD_GROUND_MIDDLE;
}

/// Begins a map.
///
/// @param player  Where the player stands: its middle.
/// @param slant   How rain falls.
/// @param now_ms  The time.
static void begin(const float player[3], const float slant[2], const uint64_t now_ms) {
    WSModRoofMap* map = &g_maps[1 - g_whole];
    wsmod_roof_map_start(map, player, slant);
    float least[3];
    float most[3];
    wsmod_roof_map_box(map, least, most);
    g_making.first_column = square_at(least[0]);
    g_making.first_row = square_at(least[2]);
    g_making.columns = square_at(most[0]) - g_making.first_column + 1;
    g_making.rows = square_at(most[2]) - g_making.first_row + 1;
    g_making.next = 0;
    memset(&g_put, 0, sizeof g_put);
    g_making.began_ms = now_ms;
    g_making.going_on = true;
}

/// Has the next square be looked at.
static void leave_square() {
    g_making.next++;
    g_put.ground_done = false;
    g_put.square_done = false;
}

/// Gives the thread the square it stopped at, or else the next that is loaded.
///
/// @param scene  The scene.
static void next_square(const uint8_t* scene) {
    while (g_making.next < g_making.columns * g_making.rows && !g_running) {
        const int32_t column = g_making.first_column + g_making.next % g_making.columns;
        const int32_t row = g_making.first_row + g_making.next / g_making.columns;
        const uint8_t* square = wsmod_ground_square(scene, column, row);
        if (!square) {
            leave_square();
            continue;
        }
        wsmod_solid_things_note(square, &g_things);
        g_has_ground = wsmod_ground_shape_read(square, &g_ground);
        if (g_things.shape_count == 0 && !g_has_ground) {
            wsmod_solid_things_let_go(&g_things);
            leave_square();
            continue;
        }
        g_running = true;
        if (wsmod_worker_pool_start(g_pool, 1, put_on_map, nullptr) == 0) {
            put_on_map(0, nullptr);
        }
    }
}

/// Has the map being made take the place of the last if all squares are on it.
static void end_if_whole() {
    if (!g_making.going_on || g_running || g_making.next < g_making.columns * g_making.rows) {
        return;
    }
    g_making.going_on = false;
    g_whole = 1 - g_whole;
    g_has_whole = true;
    g_version++;
    g_made_ms = g_making.began_ms;
    g_maps_made++;
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("weather: roofs keep the rain out: the first map of them is made, of %d x %d squares of ground",
                  g_making.columns, g_making.rows);
    }
}

/// Checks the game's code, then starts the thread.
bool wsmod_roofs_start() {
    if (!wsmod_solid_things_start()) {
        wsmod_log("weather: roofs do not keep the rain out, and there are no splashes");
        return false;
    }
    if (!wsmod_ground_shape_start()) {
        wsmod_log("weather: there are no splashes on bare ground");
    }
    g_pool = wsmod_worker_pool_create(1, "weather's map of roofs");
    if (!g_pool) {
        wsmod_log("weather: no thread for the map of roofs: they do not keep the rain out");
    }
    return g_pool != nullptr;
}

/// At most one square.
void wsmod_roofs_work(const uint8_t* scene, const float player[3], const float slant[2], const uint64_t now_ms) {
    if (!g_pool || g_running) {
        return;
    }
    const int64_t start = wsmod_clock_ticks();
    if (scene != g_scene) {
        forget();
        g_scene = scene;
    }
    if (g_has_whole && distance_from(&g_maps[g_whole], player) > LOST_AFTER_M) {
        forget(); // they were taken somewhere else
    }
    if (!g_making.going_on && wants_new(player, slant, now_ms)) {
        begin(player, slant, now_ms);
    }
    if (g_making.going_on) {
        next_square(scene);
        end_if_whole();
    }
    g_ticks += wsmod_clock_ticks() - start;
}

/// Has the thread stop, and lets go only once it has.
void wsmod_roofs_frame_end() {
    if (!g_running) {
        return;
    }
    const int64_t start = wsmod_clock_ticks();
    atomic_store_explicit(&g_stop, true, memory_order_relaxed);
    wsmod_worker_pool_finish(g_pool);
    atomic_store_explicit(&g_stop, false, memory_order_relaxed);
    g_running = false;
    if (g_put.square_done) {
        leave_square();
    }
    wsmod_solid_things_let_go(&g_things);
    end_if_whole();
    g_ticks += wsmod_clock_ticks() - start;
}

/// The one that is not being made.
const WSModRoofMap* wsmod_roofs_map(uint32_t* version) {
    if (!g_has_whole) {
        return nullptr;
    }
    if (version) {
        *version = g_version;
    }
    return &g_maps[g_whole];
}

/// Starts both anew.
double wsmod_roofs_took_ms(unsigned* maps) {
    const double took = wsmod_clock_ms(g_ticks);
    *maps = g_maps_made;
    g_ticks = 0;
    g_maps_made = 0;
    return took;
}
