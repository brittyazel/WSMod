// wall_guard.c - the solid things of each square that grows, and taking the plants out (see wall_guard.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "wall_guard.h"

#include "grass_lean.h"
#include "plant_layout.h"
#include "plant_outline.h"
#include "wall_sweep.h"

#include "../../platform/clock.h"
#include "../../platform/game/model_layout.h"
#include "../../platform/game/solid_shape.h"
#include "../../platform/game/solid_things.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/// A plant's own copy of its model's points (plant_layout.h has the rest).
static constexpr size_t PLANT_POINTS = 0x138;
static constexpr size_t POINT_SIZE = 0x4c;

/// Whether a square is to have plants.
static constexpr size_t SQUARE_WANTED = 0x310;

/// The scale of a plant that is left out: 0 would leave its normals without a length.
static constexpr float LEFT_OUT_SCALE = 0.0001f;

/// The solid things over a square, from before its job starts until it is over.
typedef struct SquareWalls {
    struct SquareWalls* next;
    const uint8_t* square;
    WSModSolidThings things;
} SquareWalls;

static SRWLOCK g_lock = SRWLOCK_INIT;
static SquareWalls* g_walls; ///< Under g_lock; an entry stays where it is until its square's job is over.

static bool g_known; ///< The game keeps its solid things where this looks. Main thread.
static atomic_uint g_squares; ///< Squares looked at, since the last log.
static atomic_ullong g_plants;
static atomic_ullong g_left_out;
static atomic_ullong g_ticks; ///< How long it took on the workers (wsmod_clock_ticks).
static WSModInterval g_log_interval; ///< Main thread.
static bool g_first_logged; ///< Main thread.

/// Takes a square's entry out of the list. What it held is let go outside the lock.
void wsmod_wall_guard_stopped(const uint8_t* square) {
    SquareWalls* found = nullptr;
    AcquireSRWLockExclusive(&g_lock);
    for (SquareWalls** link = &g_walls; *link != nullptr; link = &(*link)->next) {
        if ((*link)->square == square) {
            found = *link;
            *link = found->next;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (found != nullptr) {
        wsmod_solid_things_let_go(&found->things);
        free(found);
    }
}

/// Without anything solid there is no entry.
void wsmod_wall_guard_starting(const uint8_t* square) {
    if (!g_known || wsmod_number_at(square, SQUARE_WANTED) == 0) {
        return;
    }
    WSModSolidThings things = {};
    wsmod_solid_things_note(square, &things);
    SquareWalls* walls = things.shape_count > 0 ? calloc(1, sizeof *walls) : nullptr;
    if (walls == nullptr) {
        wsmod_solid_things_let_go(&things);
        return;
    }
    walls->square = square;
    walls->things = things;
    AcquireSRWLockExclusive(&g_lock);
    walls->next = g_walls;
    g_walls = walls;
    ReleaseSRWLockExclusive(&g_lock);
}

/// Finds the entry of the square whose job has a result.
///
/// @param result  The result.
/// @return It, or nullptr. It stays until the job is over.
static const SquareWalls* find_walls(const uint8_t* result) {
    AcquireSRWLockShared(&g_lock);
    const SquareWalls* walls = g_walls;
    while (walls != nullptr && wsmod_pointer_at(walls->square + WSMOD_SQUARE_RESULT) != result) {
        walls = walls->next;
    }
    ReleaseSRWLockShared(&g_lock);
    return walls;
}

/// The lines of the different plants of a square.
typedef struct {
    const uint8_t* plants[WSMOD_SQUARE_PLANTS];
    WSModPlantOutline outlines[WSMOD_SQUARE_PLANTS];
    size_t count;
} PlantKinds;

/// Gets the lines of a plant's model.
///
/// @param kinds  Those known so far; the plant is added.
/// @param plant  The plant.
/// @return Them, or nullptr if there are too many plants.
static const WSModPlantOutline* outline_of(PlantKinds* kinds, const uint8_t* plant) {
    for (size_t i = 0; i < kinds->count; i++) {
        if (kinds->plants[i] == plant) {
            return &kinds->outlines[i];
        }
    }
    if (kinds->count == WSMOD_SQUARE_PLANTS) {
        return nullptr;
    }
    WSModPlantOutline outline = {};
    const uint8_t* file = plant != nullptr ? wsmod_pointer_at(plant + WSMOD_PLANT_FILE) : nullptr;
    const uint8_t* points = plant != nullptr ? wsmod_pointer_at(plant + PLANT_POINTS) : nullptr;
    const uint8_t* mesh = file != nullptr ? wsmod_pointer_at(file + WSMOD_MODEL_DATA_GEOMETRY) : nullptr;
    if (mesh != nullptr && points != nullptr) {
        outline = wsmod_plant_outline(points, POINT_SIZE, wsmod_number_at(mesh, WSMOD_MODEL_POINT_COUNT));
    }
    WSModPlantOutline* added = &kinds->outlines[kinds->count];
    *added = outline;
    kinds->plants[kinds->count] = plant;
    kinds->count++;
    return added;
}

/// Reads where the game placed a plant.
///
/// @param placed  The game's record.
/// @param plant   The plant.
/// @return It.
static WSModPlacedPlant read_placed(const uint8_t* placed, const uint8_t* plant) {
    WSModPlacedPlant at = {.up = {0.0f, 1.0f, 0.0f}};
    memcpy(at.position, placed + WSMOD_PLACED_POSITION, sizeof at.position);
    if ((wsmod_number_at(plant, WSMOD_PLANT_FLAGS) & WSMOD_PLANT_FOLLOWS_GROUND) != 0) {
        memcpy(at.up, placed + WSMOD_PLACED_UP, sizeof at.up);
    }
    memcpy(&at.scale, placed + WSMOD_PLACED_SCALE, sizeof at.scale);
    memcpy(&at.turn, placed + WSMOD_PLACED_TURN, sizeof at.turn);
    return at;
}

/// Works out the lines of all placed plants.
///
/// @param placed  The game's records.
/// @param count   How many.
/// @param lines   Receives them: room for WSMOD_PLANT_LINES each.
/// @param owners  Receives for each line the number of its plant.
/// @return How many lines.
static size_t lines_of(const uint8_t* placed, const uint64_t count, WSModPlantLine* lines, uint32_t* owners) {
    PlantKinds kinds;
    kinds.count = 0;
    size_t line_count = 0;
    for (uint64_t i = 0; i < count; i++) {
        const uint8_t* one = placed + i * WSMOD_PLACED_SIZE;
        const uint8_t* plant = wsmod_pointer_at(one + WSMOD_PLACED_PLANT);
        const WSModPlantOutline* outline = outline_of(&kinds, plant);
        if (outline == nullptr || outline->count == 0) {
            continue;
        }
        const WSModPlacedPlant at = read_placed(one, plant);
        for (size_t k = 0; k < outline->count; k++) {
            WSModPlantLine* line = &lines[line_count];
            wsmod_grass_lean_place(&at, outline->roots[k], line->root);
            wsmod_grass_lean_place(&at, outline->tips[k], line->tip);
            line->comes_out = false;
            owners[line_count] = (uint32_t)i;
            line_count++;
        }
    }
    return line_count;
}

/// Shrinks the plants that have a marked line.
///
/// @param placed  The game's records.
/// @param lines   The lines, in the order of their plants.
/// @param owners  The numbers of their plants.
/// @param count   How many lines.
/// @return How many plants.
static size_t leave_out(uint8_t* placed, const WSModPlantLine* lines, const uint32_t* owners, const size_t count) {
    size_t left_out = 0;
    uint32_t last = UINT32_MAX;
    for (size_t i = 0; i < count; i++) {
        if (lines[i].comes_out && owners[i] != last) {
            last = owners[i];
            memcpy(placed + last * WSMOD_PLACED_SIZE + WSMOD_PLACED_SCALE, &LEFT_OUT_SCALE, sizeof LEFT_OUT_SCALE);
            left_out++;
        }
    }
    return left_out;
}

/// Marks the plants that come out of a triangle.
///
/// @param context  The plants (a WSModWallSweep).
/// @param points   The triangle's corners.
/// @return True: all are wanted.
static bool sweep_triangle(void* context, const float points[3][3]) {
    wsmod_wall_sweep_triangle(context, points);
    return true;
}

/// Sweeps the square's solid things over its plants. Without memory the plants stay.
void wsmod_wall_guard_placed(uint8_t* result) {
    const uint64_t count = *(const uint64_t*)(result + WSMOD_RESULT_PLACED_COUNT);
    const SquareWalls* walls = count > 0 ? find_walls(result) : nullptr;
    if (walls == nullptr) {
        return;
    }
    const int64_t start = wsmod_clock_ticks();
    uint8_t* placed = wsmod_pointer_at(result + WSMOD_RESULT_PLACED);
    WSModPlantLine* lines = malloc(count * WSMOD_PLANT_LINES * sizeof *lines);
    uint32_t* owners = malloc(count * WSMOD_PLANT_LINES * sizeof *owners);
    const size_t line_count = lines != nullptr && owners != nullptr ? lines_of(placed, count, lines, owners) : 0;
    WSModWallSweep sweep;
    if (line_count > 0 && wsmod_wall_sweep_init(&sweep, lines, line_count)) {
        for (size_t i = 0; i < walls->things.shape_count; i++) {
            (void)wsmod_solid_shape_triangles(&walls->things.shapes[i], sweep.least, sweep.most, sweep_triangle, &sweep);
        }
        wsmod_wall_sweep_free(&sweep);
        atomic_fetch_add(&g_left_out, leave_out(placed, lines, owners, line_count));
        atomic_fetch_add(&g_plants, count);
        atomic_fetch_add(&g_squares, 1);
        atomic_fetch_add(&g_ticks, (uint64_t)(wsmod_clock_ticks() - start));
    }
    free(owners);
    free(lines);
}

/// Without the solid things' code nothing is ever noted.
void wsmod_wall_guard_start() {
    g_known = wsmod_solid_things_start();
    if (!g_known) {
        wsmod_log("foliage: plants may come out of walls");
    }
}

/// Logs the first plants here, as the workers should not wait for the log.
void wsmod_wall_guard_frame(const uint64_t now_ms, const bool log_counts) {
    if (!g_first_logged && atomic_load(&g_left_out) > 0) {
        g_first_logged = true;
        wsmod_log("foliage: plants that come out of a wall are left out (%llu of the first %llu)",
                  (unsigned long long)atomic_load(&g_left_out), (unsigned long long)atomic_load(&g_plants));
    }
    if (!log_counts || !wsmod_interval_due(&g_log_interval, now_ms, WSMOD_LOG_INTERVAL_MS, nullptr)) {
        return;
    }
    const unsigned squares = atomic_exchange(&g_squares, 0);
    const uint64_t plants = atomic_exchange(&g_plants, 0);
    const uint64_t left_out = atomic_exchange(&g_left_out, 0);
    const double took_ms = wsmod_clock_ms((int64_t)atomic_exchange(&g_ticks, 0));
    if (squares > 0) {
        wsmod_log("foliage: in 10 s, %u squares near solid things: %llu of %llu plants came out of a wall and were "
                  "left out, %.2f ms a square on a worker", squares, (unsigned long long)left_out,
                  (unsigned long long)plants, took_ms / squares);
    }
}
