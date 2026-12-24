// wall_guard.c - noting the solid things and taking the plants out (see wall_guard.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "wall_guard.h"

#include "grass_lean.h"
#include "plant_outline.h"
#include "solid_shape.h"
#include "wall_sweep.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static constexpr uint32_t STOP_SQUARE_RVA = 0x383760;
#define STOP_SQUARE_START "48 89 74 24 10 57 48 83 EC 30 48 8B F9 48 8B 89 60 03 00 00 33 F6 48 85 C9 74 34"
// The line tests of a prop, a model and a building: not called, but their place in an object's table tells what it is,
// and that its parts are where this looks for them.
static constexpr uint32_t PROP_TEST_RVA = 0x3798f0;
#define PROP_TEST_START "40 53 55 56 57 41 54 41 55 41 56 41 57 48 81 EC 68 01 00 00 48 8B 05"
static constexpr uint32_t MODEL_TEST_RVA = 0x2fe940;
#define MODEL_TEST_START "40 55 53 57 41 54 41 55 41 56 48 8D AC 24 D8 F5 FF FF 48 81 EC 28 0B 00 00"
static constexpr uint32_t BUILDING_TEST_RVA = 0x2cde20;
#define BUILDING_TEST_START "40 53 57 41 56 41 57 48 83 EC 58 83 BC 24 C0 00 00 00 00 49 8B F9"

/// Places in the objects' tables of functions. All of them can be held and let go.
static constexpr size_t FUNCTION_HOLD = 0;
static constexpr size_t FUNCTION_LET_GO = 1;
static constexpr size_t PROP_TEST = 14;
static constexpr size_t PROP_IS_SOLID = 36;
static constexpr size_t CONTENT_MODEL = 7;
static constexpr size_t CONTENT_BUILDING = 8;
static constexpr size_t MODEL_TEST = 166;
static constexpr size_t BUILDING_TEST = 55;

/// A square: its scene, the lists of what stands on it, flags (0x10: its props are listed), whether it is to have
/// plants, and its job's result.
static constexpr size_t SQUARE_LISTS = 0x18;
static constexpr size_t SQUARE_FLAGS = 0x24;
static constexpr uint32_t FLAG_PROPS_LISTED = 0x10;
static constexpr size_t SQUARE_WANTED = 0x310;
static constexpr size_t SQUARE_RESULT = 0x370;
static constexpr size_t LISTS_PROPS = 0x30;
static constexpr size_t NODE_PROP = 0x08;
static constexpr size_t NODE_NEXT = 0x18;
/// A scene's list of results that no job uses.
static constexpr size_t SCENE_FREE_RESULTS = 0x9f8;

/// A prop: its content (a model or a building), and whether it is loaded.
static constexpr size_t PROP_CONTENT = 0x30;
static constexpr size_t PROP_LOADED = 0x4c;

/// A model: a flag (it has solid parts), its file, its matrix, which of its solid shapes is used, and which of its
/// parts are shown: a set of bits of its own and one of the model it belongs to.
static constexpr size_t MODEL_FLAGS = 0x30;
static constexpr uint8_t MODEL_HAS_SOLID = 1;
static constexpr size_t MODEL_FILE = 0x40;
static constexpr size_t MODEL_MATRIX = 0x50;
static constexpr size_t MODEL_SOLID_NUMBER = 0x138;
static constexpr size_t MODEL_SHOWN = 0x410;
static constexpr size_t MODEL_OWNER = 0x4c8;
/// A model's file: its parts (4 bytes each, first the part's bit) and its solid shapes.
static constexpr size_t FILE_PART_COUNT = 0x200;
static constexpr size_t FILE_PARTS = 0x208;
static constexpr size_t FILE_SOLIDS = 0x498;
static constexpr size_t SOLID_SIZE = 0x40;
/// A solid shape: its trees (their first node, and the part each is for), corners, corner numbers and nodes.
static constexpr size_t SOLID_TREE_COUNT = 0x00;
static constexpr size_t SOLID_TREES = 0x08;
static constexpr size_t SOLID_CORNERS = 0x18;
static constexpr size_t SOLID_INDICES = 0x28;
static constexpr size_t SOLID_NODES = 0x38;
static constexpr size_t TREE_SIZE = 0x10;
static constexpr size_t TREE_PART = 0x0c;

/// A building: how far it is loaded, and its sections.
static constexpr size_t BUILDING_STATE = 0x38;
static constexpr int32_t BUILDING_LOADED = 5;
static constexpr size_t BUILDING_SECTIONS = 0xf8;
static constexpr size_t BUILDING_SECTION_COUNT = 0x100;
static constexpr size_t SECTION_SIZE = 0x1a0;
/// A section: its file and the matrix from the world into it. The file: what loads it, and its lists.
static constexpr size_t SECTION_FILE = 0x18;
static constexpr size_t SECTION_MATRIX = 0x80;
static constexpr size_t SECTION_FILE_LOADER = 0x00;
static constexpr size_t SECTION_FILE_LISTS = 0x10;
static constexpr size_t LISTS_CORNERS = 0x40;
static constexpr size_t LISTS_INDICES = 0x60;
static constexpr size_t LISTS_TRIANGLE_COUNT = 0x68;
static constexpr size_t LISTS_FLAGS = 0x70;

/// A job's result: its placed plants and how many. A placed plant: its place, up, scale, turn and plant. A plant: its
/// flags (bit 2: its up is used), its model's file and its own copy of the model's points.
static constexpr size_t RESULT_PLACED = 0x68;
static constexpr size_t RESULT_PLACED_COUNT = 0x70;
static constexpr size_t PLACED_SIZE = 0x80;
static constexpr size_t PLACED_POSITION = 0x10;
static constexpr size_t PLACED_UP = 0x20;
static constexpr size_t PLACED_SCALE = 0x64;
static constexpr size_t PLACED_TURN = 0x68;
static constexpr size_t PLACED_PLANT = 0x70;
static constexpr size_t PLANT_FLAGS = 0x24;
static constexpr uint32_t FLAG_FOLLOWS_GROUND = 2;
static constexpr size_t PLANT_FILE = 0x50;
static constexpr size_t PLANT_POINTS = 0x138;
static constexpr size_t POINT_SIZE = 0x4c;
static constexpr size_t FILE_MESH = 0x258;
static constexpr size_t MESH_POINT_COUNT = 0x18;

/// The scale of a plant that is left out: 0 would leave its normals without a length.
static constexpr float LEFT_OUT_SCALE = 0.0001f;
static constexpr size_t MOST_KINDS = 96; ///< Different plants a square can have.
static constexpr uint64_t LOG_INTERVAL_MS = 10000;

/// FUN_140383760: stops a square's job, or ends it: waits for it and gives its result back (main thread).
///
/// @param square  The square.
typedef void StopSquare(uint8_t* square);

/// Holds an object, or lets go of it.
///
/// @param object  The object.
/// @return How often it is held now.
typedef uint32_t HoldObject(uint8_t* object);

/// Tells whether a prop has solid parts.
///
/// @param prop  The prop.
/// @return Not 0 if so.
typedef int32_t PropIsSolid(uint8_t* prop);

/// Gets the model or the building of a prop's content.
///
/// @param content  The content.
/// @return It, or nullptr if the content is not that.
typedef uint8_t* GetContent(uint8_t* content);

/// The solid things over a square, from before its job starts until it is over.
typedef struct SquareWalls {
    struct SquareWalls* next;
    const uint8_t* square;
    WSModSolidShape* shapes;
    size_t shape_count;
    size_t shape_room;
    uint8_t** held; ///< The models and buildings they are from.
    size_t held_count;
    size_t held_room;
} SquareWalls;

static StopSquare stop_square_detour;
static StopSquare* g_real_stop_square; ///< nullptr if this could not be started.
static const void* g_prop_test;
static const void* g_model_test;
static const void* g_building_test;

static SRWLOCK g_lock = SRWLOCK_INIT;
static SquareWalls* g_walls; ///< Under g_lock; an entry stays where it is until its square's job is over.

static bool g_on; ///< Main thread.
static atomic_uint g_squares; ///< Squares looked at, since the last log.
static atomic_ullong g_plants;
static atomic_ullong g_left_out;
static atomic_ullong g_ticks; ///< How long it took on the workers (wsmod_clock_ticks).
static uint64_t g_next_log_ms; ///< Main thread.
static bool g_first_logged; ///< Main thread.

/// Reads a pointer out of one of the game's objects.
///
/// @param object  The object.
/// @param offset  Where.
/// @return It.
static uint8_t* pointer_at(const uint8_t* object, const size_t offset) {
    return *(uint8_t* const*)(object + offset);
}

/// Reads a 32-bit number out of one of the game's objects.
///
/// @param object  The object.
/// @param offset  Where.
/// @return It.
static uint32_t number_at(const uint8_t* object, const size_t offset) {
    return *(const uint32_t*)(object + offset);
}

/// Gets a function out of an object's table.
///
/// @param object  The object.
/// @param place   Its place in the table.
/// @return It.
static void* function_of(const uint8_t* object, const size_t place) {
    return (*(void* const* const*)object)[place];
}

/// Makes room for one more in a list.
///
/// @param list   The list: a pointer to its first element's pointer.
/// @param count  How many it has.
/// @param room   How many it has room for.
/// @param size   The size of one.
/// @return False if there is no memory.
static bool make_room(void** list, const size_t count, size_t* room, const size_t size) {
    if (count < *room) {
        return true;
    }
    const size_t wanted = *room == 0 ? 16 : *room * 2;
    void* bigger = realloc(*list, wanted * size);
    if (bigger == nullptr) {
        return false;
    }
    *list = bigger;
    *room = wanted;
    return true;
}

/// Adds a shape.
///
/// @param walls  The square's list.
/// @param shape  The shape.
/// @return False if there is no memory.
static bool add_shape(SquareWalls* walls, const WSModSolidShape* shape) {
    void* shapes = walls->shapes;
    const bool fits = make_room(&shapes, walls->shape_count, &walls->shape_room, sizeof *shape);
    walls->shapes = shapes;
    if (fits) {
        walls->shapes[walls->shape_count++] = *shape;
    }
    return fits;
}

/// Tells whether a bit of a set is there.
///
/// @param set  The game's set: a pointer to its bytes, and how many.
/// @param bit  The bit.
/// @return True if so.
static bool has_bit(const uint8_t* set, const uint32_t bit) {
    const uint8_t* bytes = pointer_at(set, 0);
    const uint64_t count = *(const uint64_t*)(set + sizeof bytes);
    return bit / 8 < count && (bytes[bit / 8] >> (bit % 8) & 1) != 0;
}

/// Tells whether the part of a model that a tree is for is shown, as the game's test does.
///
/// @param model  The model.
/// @param file   Its file.
/// @param part   The part's number; one past the last means the tree is for all.
/// @return True if so.
static bool part_is_shown(const uint8_t* model, const uint8_t* file, const uint16_t part) {
    if (part >= number_at(file, FILE_PART_COUNT)) {
        return true;
    }
    const uint16_t bit = *(const uint16_t*)(pointer_at(file, FILE_PARTS) + (size_t)part * 4);
    const uint8_t* owner = pointer_at(model, MODEL_OWNER);
    return owner != nullptr && has_bit(owner + MODEL_SHOWN, bit) && has_bit(model + MODEL_SHOWN, bit);
}

/// Adds the solid trees of a model.
///
/// @param walls  The square's list.
/// @param model  The model.
/// @return False if there is no memory.
static bool add_model(SquareWalls* walls, const uint8_t* model) {
    const uint8_t* file = pointer_at(model, MODEL_FILE);
    if ((model[MODEL_FLAGS] & MODEL_HAS_SOLID) == 0 || file == nullptr) {
        return true;
    }
    const uint8_t* solid = pointer_at(file, FILE_SOLIDS) + (size_t)number_at(model, MODEL_SOLID_NUMBER) * SOLID_SIZE;
    WSModSolidShape shape = {
            .corners = (const float*)pointer_at(solid, SOLID_CORNERS),
            .indices = (const uint32_t*)pointer_at(solid, SOLID_INDICES),
            .nodes = (const WSModSolidNode*)pointer_at(solid, SOLID_NODES),
        };
    for (size_t row = 0; row < 3; row++) {
        memcpy(shape.axes[row], model + MODEL_MATRIX + row * 4 * sizeof(float), sizeof shape.axes[row]);
    }
    memcpy(shape.position, model + MODEL_MATRIX + 12 * sizeof(float), sizeof shape.position);
    const uint32_t count = number_at(solid, SOLID_TREE_COUNT);
    const uint8_t* tree = pointer_at(solid, SOLID_TREES);
    for (uint32_t i = 0; i < count; i++, tree += TREE_SIZE) {
        shape.root = number_at(tree, 0);
        if (part_is_shown(model, file, *(const uint16_t*)(tree + TREE_PART)) && !add_shape(walls, &shape)) {
            return false;
        }
    }
    return true;
}

/// Adds the sections of a building.
///
/// @param walls     The square's list.
/// @param building  The building.
/// @return False if there is no memory.
static bool add_building(SquareWalls* walls, const uint8_t* building) {
    if (*(const int32_t*)(building + BUILDING_STATE) != BUILDING_LOADED) {
        return true;
    }
    const uint8_t* section = pointer_at(building, BUILDING_SECTIONS);
    const uint64_t count = *(const uint64_t*)(building + BUILDING_SECTION_COUNT);
    for (uint64_t i = 0; i < count; i++, section += SECTION_SIZE) {
        const uint8_t* file = pointer_at(section, SECTION_FILE);
        if (file == nullptr || pointer_at(file, SECTION_FILE_LOADER) != nullptr) {
            continue;
        }
        const uint8_t* lists = pointer_at(file, SECTION_FILE_LISTS);
        if (lists == nullptr) {
            continue;
        }
        WSModSolidShape shape = {
                .corners = (const float*)pointer_at(lists, LISTS_CORNERS),
                .indices = (const uint32_t*)pointer_at(lists, LISTS_INDICES),
                .flags = pointer_at(lists, LISTS_FLAGS),
                .triangle_count = number_at(lists, LISTS_TRIANGLE_COUNT),
            };
        if (wsmod_solid_shape_place(&shape, (const float*)(section + SECTION_MATRIX)) && !add_shape(walls, &shape)) {
            return false;
        }
    }
    return true;
}

/// Adds what is solid of a prop, and holds on to its model or building.
///
/// @param walls  The square's list.
/// @param prop   The prop.
/// @return False if there is no memory.
static bool add_prop(SquareWalls* walls, uint8_t* prop) {
    uint8_t* content = pointer_at(prop, PROP_CONTENT);
    if (function_of(prop, PROP_TEST) != g_prop_test || number_at(prop, PROP_LOADED) == 0 || content == nullptr ||
        ((PropIsSolid*)function_of(prop, PROP_IS_SOLID))(prop) == 0) {
        return true;
    }
    uint8_t* model = ((GetContent*)function_of(content, CONTENT_MODEL))(content);
    uint8_t* object = model != nullptr ? model : ((GetContent*)function_of(content, CONTENT_BUILDING))(content);
    if (object == nullptr ||
        function_of(object, model != nullptr ? MODEL_TEST : BUILDING_TEST) !=
            (model != nullptr ? g_model_test : g_building_test)) {
        return true;
    }
    void* held = walls->held;
    const bool fits = make_room(&held, walls->held_count, &walls->held_room, sizeof *walls->held);
    walls->held = held;
    if (!fits) {
        return false;
    }
    (void)((HoldObject*)function_of(object, FUNCTION_HOLD))(object);
    walls->held[walls->held_count++] = object;
    return model != nullptr ? add_model(walls, object) : add_building(walls, object);
}

/// Lets go of everything and frees an entry that is not in the list.
///
/// @param walls  The entry, or nullptr.
static void free_walls(SquareWalls* walls) {
    if (walls == nullptr) {
        return;
    }
    for (size_t i = 0; i < walls->held_count; i++) {
        (void)((HoldObject*)function_of(walls->held[i], FUNCTION_LET_GO))(walls->held[i]);
    }
    free(walls->held);
    free(walls->shapes);
    free(walls);
}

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
    free_walls(found);
}

/// Looks first whether the job can start at all: a square that waits comes by every frame.
void wsmod_wall_guard_starting(const uint8_t* square) {
    if (!g_on || g_real_stop_square == nullptr || number_at(square, SQUARE_WANTED) == 0 ||
        pointer_at(pointer_at(square, 0), SCENE_FREE_RESULTS) == nullptr) {
        return;
    }
    const uint8_t* lists = pointer_at(square, SQUARE_LISTS);
    if (lists == nullptr || (number_at(square, SQUARE_FLAGS) & FLAG_PROPS_LISTED) == 0) {
        return;
    }
    SquareWalls* walls = calloc(1, sizeof *walls);
    if (walls == nullptr) {
        return;
    }
    walls->square = square;
    for (const uint8_t* node = pointer_at(lists, LISTS_PROPS); node != nullptr; node = pointer_at(node, NODE_NEXT)) {
        uint8_t* prop = pointer_at(node, NODE_PROP);
        if (prop != nullptr && !add_prop(walls, prop)) {
            break;
        }
    }
    if (walls->shape_count == 0) {
        free_walls(walls);
        return;
    }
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
    while (walls != nullptr && pointer_at(walls->square, SQUARE_RESULT) != result) {
        walls = walls->next;
    }
    ReleaseSRWLockShared(&g_lock);
    return walls;
}

/// The lines of the different plants of a square.
typedef struct {
    const uint8_t* plants[MOST_KINDS];
    WSModPlantOutline outlines[MOST_KINDS];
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
    if (kinds->count == MOST_KINDS) {
        return nullptr;
    }
    WSModPlantOutline outline = {};
    const uint8_t* file = plant != nullptr ? pointer_at(plant, PLANT_FILE) : nullptr;
    const uint8_t* points = plant != nullptr ? pointer_at(plant, PLANT_POINTS) : nullptr;
    const uint8_t* mesh = file != nullptr ? pointer_at(file, FILE_MESH) : nullptr;
    if (mesh != nullptr && points != nullptr) {
        outline = wsmod_plant_outline(points, POINT_SIZE, number_at(mesh, MESH_POINT_COUNT));
    }
    kinds->plants[kinds->count] = plant;
    kinds->outlines[kinds->count] = outline;
    return &kinds->outlines[kinds->count++];
}

/// Reads where the game placed a plant.
///
/// @param placed  The game's record.
/// @param plant   The plant.
/// @return It.
static WSModPlacedPlant read_placed(const uint8_t* placed, const uint8_t* plant) {
    WSModPlacedPlant at = {.up = {0.0f, 1.0f, 0.0f}};
    memcpy(at.position, placed + PLACED_POSITION, sizeof at.position);
    if ((number_at(plant, PLANT_FLAGS) & FLAG_FOLLOWS_GROUND) != 0) {
        memcpy(at.up, placed + PLACED_UP, sizeof at.up);
    }
    memcpy(&at.scale, placed + PLACED_SCALE, sizeof at.scale);
    memcpy(&at.turn, placed + PLACED_TURN, sizeof at.turn);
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
    for (uint64_t i = 0; i < count; i++, placed += PLACED_SIZE) {
        const uint8_t* plant = pointer_at(placed, PLACED_PLANT);
        const WSModPlantOutline* outline = outline_of(&kinds, plant);
        if (outline == nullptr || outline->count == 0) {
            continue;
        }
        const WSModPlacedPlant at = read_placed(placed, plant);
        for (size_t k = 0; k < outline->count; k++) {
            WSModPlantLine* line = &lines[line_count];
            wsmod_grass_lean_place(&at, outline->roots[k], line->root);
            wsmod_grass_lean_place(&at, outline->tips[k], line->tip);
            line->comes_out = false;
            owners[line_count++] = (uint32_t)i;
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
            memcpy(placed + last * PLACED_SIZE + PLACED_SCALE, &LEFT_OUT_SCALE, sizeof LEFT_OUT_SCALE);
            left_out++;
        }
    }
    return left_out;
}

/// Sweeps the square's solid things over its plants. Without memory the plants stay.
void wsmod_wall_guard_placed(uint8_t* result) {
    const uint64_t count = *(const uint64_t*)(result + RESULT_PLACED_COUNT);
    const SquareWalls* walls = g_real_stop_square != nullptr && count > 0 ? find_walls(result) : nullptr;
    if (walls == nullptr) {
        return;
    }
    const int64_t start = wsmod_clock_ticks();
    uint8_t* placed = pointer_at(result, RESULT_PLACED);
    WSModPlantLine* lines = malloc(count * WSMOD_PLANT_LINES * sizeof *lines);
    uint32_t* owners = malloc(count * WSMOD_PLANT_LINES * sizeof *owners);
    const size_t line_count = lines != nullptr && owners != nullptr ? lines_of(placed, count, lines, owners) : 0;
    WSModWallSweep sweep;
    if (line_count > 0 && wsmod_wall_sweep_init(&sweep, lines, line_count)) {
        for (size_t i = 0; i < walls->shape_count; i++) {
            wsmod_solid_shape_sweep(&walls->shapes[i], &sweep);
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

/// Replacement for FUN_140383760 (see StopSquare): what the job needed is let go once it is over.
///
/// @param square  The square, passed through.
static void stop_square_detour(uint8_t* square) {
    g_real_stop_square(square);
    wsmod_wall_guard_stopped(square);
}

/// Checks the bytes, then hooks the end of a job.
void wsmod_wall_guard_start() {
    if (!wsmod_game_image_matches_pattern(PROP_TEST_RVA, PROP_TEST_START) ||
        !wsmod_game_image_matches_pattern(MODEL_TEST_RVA, MODEL_TEST_START) ||
        !wsmod_game_image_matches_pattern(BUILDING_TEST_RVA, BUILDING_TEST_START) ||
        !wsmod_game_image_matches_pattern(STOP_SQUARE_RVA, STOP_SQUARE_START)) {
        wsmod_log("foliage: the code of solid things is not the build this knows: plants may come out of walls");
        return;
    }
    g_prop_test = wsmod_game_image_rva_to_ptr(PROP_TEST_RVA, 1);
    g_model_test = wsmod_game_image_rva_to_ptr(MODEL_TEST_RVA, 1);
    g_building_test = wsmod_game_image_rva_to_ptr(BUILDING_TEST_RVA, 1);
    if (!wsmod_hook_install(STOP_SQUARE_RVA, (void*)stop_square_detour, (void**)&g_real_stop_square)) {
        g_real_stop_square = nullptr;
        wsmod_log("foliage: the end of a square's job cannot be hooked: plants may come out of walls");
    }
}

/// Logs the first plants here, as the workers should not wait for the log.
void wsmod_wall_guard_frame(const bool on, const uint64_t now_ms, const bool log_counts) {
    g_on = on;
    if (!g_first_logged && atomic_load(&g_left_out) > 0) {
        g_first_logged = true;
        wsmod_log("foliage: plants that come out of a wall are left out (%llu of the first %llu)",
                  (unsigned long long)atomic_load(&g_left_out), (unsigned long long)atomic_load(&g_plants));
    }
    if (!log_counts || now_ms < g_next_log_ms) {
        return;
    }
    g_next_log_ms = now_ms + LOG_INTERVAL_MS;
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
