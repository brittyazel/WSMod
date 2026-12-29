// test_square_limits.c - tests of `foliage`'s `square_limits` and `square_job` with its parts: the numbers written into
// the game's code, changed by the off switch and the density only while a scene's plants are stopped, the densities of
// what keeps the game's number, the plants that turn more freely, the grass that is tipped up, and the plants left out
// that come out of a wall
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: a copy of the job's code, a
// scene with an area of squares, and the function that sets the area.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/square_job.h"
#include "graphics/foliage/square_limits.h"
#include "graphics/foliage/square_log.h"
#include "graphics/foliage/wall_guard.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static constexpr uint32_t CODE_RVA = 0x381df8;
static constexpr uint32_t SET_AREA_RVA = 0x355d50;
static constexpr size_t SCENE_AREA = 0x9c0;

/// The game's bytes from the vertex compare to the jump after the index compare.
static const uint8_t GAME_CODE[] = {
        0x81, 0xf9, 0x00, 0x40, 0x00, 0x00, 0x0f, 0x87, 0x0b, 0x03, 0x00, 0x00, 0x41, 0x8b, 0x4d, 0x68,
        0x03, 0xcf, 0x81, 0xf9, 0x00, 0x00, 0x01, 0x00, 0x0f, 0x87, 0xf9, 0x02, 0x00, 0x00,
    };
static const int32_t AREA[4] = {3, 4, 12, 13};

/// The game's bytes from the most tries to the end of what is checked after the shift.
static constexpr uint32_t TRIES_RVA = 0x381a65;
static uint8_t g_tries[43];
static const uint8_t GAME_MOST_TRIES[] = {0x41, 0xb8, 0x40, 0x1f, 0x00, 0x00};
static const uint8_t GAME_SHIFT[] = {0xc1, 0xe2, 0x04, 0x8b};
static constexpr size_t SHIFT = 30;

static uint8_t g_code[sizeof GAME_CODE];
static bool g_known;
static bool g_writable = true;
static bool g_switch_on; ///< The off switch file is there.
static unsigned g_emptied; ///< Calls of the function that sets the area.
static bool g_stopped; ///< The scene's plants are stopped: the limits may be written.
static unsigned g_writes_while_growing;
static uint8_t g_scene[0xa00];

static char g_logged[2][400]; ///< The last two lines.

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    memcpy(g_logged[0], g_logged[1], sizeof g_logged[0]);
    va_list values;
    va_start(values, format);
    vsnprintf(g_logged[1], sizeof g_logged[1], format, values);
    va_end(values);
}

/// As g_known says.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known;
}

/// The game's function that sets the area: it must be given an empty one, for the scene.
///
/// @param scene  The scene.
/// @param area   The new area.
/// @return 0.
static uint64_t set_area(uint8_t* scene, const int32_t* area) {
    CHECK(scene == g_scene && area[0] >= area[2] && area[1] >= area[3]);
    memcpy(scene + SCENE_AREA, area, sizeof AREA);
    g_emptied++;
    g_stopped = true;
    return 0;
}

/// Stand for the line tests of props, models, and buildings, which are only compared.
static void prop_test() {}
static void model_test() {}
static void building_test() {}

/// The copy of the compares, set_area, and the line tests.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    if (rva == SET_AREA_RVA) {
        return (void*)set_area;
    }
    if (rva == 0x3798f0) {
        return (void*)prop_test;
    }
    if (rva == 0x2fe940) {
        return (void*)model_test;
    }
    if (rva == 0x2cde20) {
        return (void*)building_test;
    }
    if (rva >= TRIES_RVA && rva + length <= TRIES_RVA + sizeof g_tries) {
        return g_tries + (rva - TRIES_RVA);
    }
    CHECK(rva >= CODE_RVA && rva + length <= CODE_RVA + sizeof g_code);
    return g_code + (rva - CODE_RVA);
}

/// Writes into the copy, and notes when that is while plants grow.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    if (!g_writable) {
        return false;
    }
    if (!g_stopped) {
        g_writes_while_growing++;
    }
    memcpy(destination, source, length);
    return true;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, const char* relative) {
    CHECK(strcmp(relative, "wsmod\\foliage_off") == 0);
    return true;
}

/// Follows g_switch_on.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_switch_on;
    file_switch->on = g_switch_on;
    return changed;
}

/// Tells whether the code is the game's with only these two limits in it.
///
/// @param vertices  The vertex limit.
/// @param indices   The index limit.
/// @return True if so.
static bool code_has(const uint32_t vertices, const uint32_t indices) {
    uint8_t expected[sizeof GAME_CODE];
    memcpy(expected, GAME_CODE, sizeof expected);
    memcpy(expected + 2, &vertices, sizeof vertices);
    memcpy(expected + 20, &indices, sizeof indices);
    return memcmp(g_code, expected, sizeof expected) == 0;
}

/// Tells how many tries the code makes for a density.
///
/// @param density  The density.
/// @return The tries, by the multiply and the most that are in it; 0 if the multiply is not whole.
static uint32_t tries(const uint32_t density) {
    uint32_t most;
    memcpy(&most, g_tries + 2, sizeof most);
    CHECK(g_tries[0] == 0x41 && g_tries[1] == 0xb8 && g_tries[SHIFT + 3] == 0x8b);
    if (g_tries[SHIFT] != 0x6b || g_tries[SHIFT + 1] != 0xd2) {
        return 0;
    }
    const uint32_t wanted = density * g_tries[SHIFT + 2];
    return wanted < most ? wanted : most;
}

static uint32_t g_percent = 200; ///< The density.

/// One frame: ours, then the game sets the area to what it should be and the plants grow.
///
/// @param area  What the area should be.
static void frame(const int32_t area[4]) {
    wsmod_square_limits_frame(g_scene, 0, g_percent);
    memcpy(g_scene + SCENE_AREA, area, sizeof AREA);
    g_stopped = false;
}

static uint64_t (*g_start_square)(uint8_t* square);
static uint8_t g_sets[4][0x30]; ///< Plant sets: a road's, one it shares with the grass, the grass's own, mushrooms.
static float g_seen[4]; ///< Their densities when the game's function ran.
static uint8_t* g_next_result; ///< The result a square gets as its job starts; nullptr if it does not start.

/// Reads or writes a set's density.
///
/// @param set  Which set.
/// @return Where it is.
static float* density(const size_t set) {
    return (float*)(g_sets[set] + 0x28);
}

/// The game's start of a square's job: notes the densities, and starts it if there is a result.
///
/// @param square  The square.
/// @return 7, to see it handed on.
static uint64_t game_start_square(uint8_t* square) {
    for (size_t i = 0; i < 4; i++) {
        g_seen[i] = *density(i);
    }
    if (g_next_result != nullptr) {
        memcpy(square + 0x360, &g_next_result, sizeof g_next_result);
        memcpy(square + 0x370, &g_next_result, sizeof g_next_result);
    }
    return 7;
}

static void (*g_resize_points)(uint8_t* list, uint64_t count);
static uint64_t g_resized; ///< What the game's function was last given.

/// The game's function that makes room for the points.
///
/// @param list   The list.
/// @param count  How many points.
static void game_resize_points([[maybe_unused]] uint8_t* list, const uint64_t count) {
    g_resized = count;
}

static void (*g_stop_square)(uint8_t* square);
static unsigned g_held; ///< How many times models and buildings are held now.
static unsigned g_held_as_stopped; ///< That, when the game's function ran.

static uint64_t (*g_grow_square)(uint8_t* square);

/// The game's job: what it made is in the result already.
///
/// @param square  The square.
/// @return 0, as the game's.
static uint64_t game_grow_square([[maybe_unused]] uint8_t* square) {
    return 0;
}

/// The game's end of a job: gives its result back.
///
/// @param square  The square.
static void game_stop_square(uint8_t* square) {
    g_held_as_stopped = g_held;
    memset(square + 0x360, 0, sizeof(void*));
    memset(square + 0x370, 0, sizeof(void*));
}

/// Keeps the detour.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    if (rva == 0x383760) {
        g_stop_square = (void (*)(uint8_t*))detour;
        *original = (void*)game_stop_square;
        return true;
    }
    if (rva == 0x389e30) {
        g_resize_points = (void (*)(uint8_t*, uint64_t))detour;
        *original = (void*)game_resize_points;
        return true;
    }
    if (rva == 0x381970) {
        g_grow_square = detour;
        *original = (void*)game_grow_square;
        return true;
    }
    CHECK(rva == 0x381300);
    g_start_square = (uint64_t (*)(uint8_t*))detour;
    *original = (void*)game_start_square;
    return true;
}

/// Says whether the scene has a result for another job.
///
/// @param free  Whether it has.
static void set_free_result(const bool free) {
    void* result = free ? g_sets : nullptr;
    memcpy(g_scene + 0x9f8, &result, sizeof result);
}

/// Puts a square into the scene.
///
/// @param square  The square.
static void put_into_scene(uint8_t* square) {
    void* scene = g_scene;
    memcpy(square, &scene, sizeof scene);
}

/// Starts a square of a road (twice, sharing its sets) and grass, and checks what the game's function saw.
///
/// @param road       The part of its density it must see of the road's set and of the one the grass shares.
/// @param mushrooms  The same for the grass's mushrooms, which have a cap.
/// @param job        The square's running job, or nullptr.
static void check_square(const float road, const float mushrooms, void* job) {
    alignas(8) static uint8_t square[0x400];
    static uint8_t layers[3][0x10];
    const uint32_t ids[3] = {2, 113, 113};
    // the shared set has a cap of its own (305), but the road's is lower; it comes with the grass first
    const uint32_t set_ids[4] = {175, 305, 264, 305};
    void* slots[16] = {
            g_sets[1], g_sets[2], g_sets[3], nullptr, g_sets[0], g_sets[1], nullptr, nullptr, g_sets[0],
        };
    for (size_t i = 0; i < 3; i++) {
        memcpy(layers[i] + 0x0c, &ids[i], sizeof ids[i]);
        void* layer = layers[i];
        memcpy(square + 0x38 + i * sizeof layer, &layer, sizeof layer);
    }
    for (size_t i = 0; i < 4; i++) {
        memcpy(g_sets[i] + 0x18, &set_ids[i], sizeof set_ids[i]);
    }
    put_into_scene(square);
    memcpy(square + 0x200, slots, sizeof slots);
    memcpy(square + 0x360, &job, sizeof job);
    *density(0) = 100;
    *density(1) = 60;
    *density(2) = 250;
    *density(3) = 64;
    CHECK(g_start_square(square) == 7);
    CHECK(g_seen[0] == 100 * road && g_seen[1] == 60 * road && g_seen[2] == 250 && g_seen[3] == 64 * mushrooms);
    CHECK(*density(0) == 100 && *density(1) == 60 && *density(2) == 250 && *density(3) == 64); // put back
}

static constexpr size_t STANDING = 4; ///< Plants of the square below, each placed twice.
alignas(8) static uint8_t g_stand_square[0x400];
alignas(8) static uint8_t g_stand_plants[4][0x58];
alignas(8) static uint8_t g_stand_result[0x600];
alignas(8) static uint8_t g_stand_placed[8][0x80];
/// A curl that the game turns a little, a pod with a single angle, a grass that lies flat with a single angle, and one
/// that stands upright on a slope, which the game turns.
static const float GAME_TURNS[4][2] = {{-0.838f, 0.925f}, {0.5f, 0.5f}, {1, 1}, {0, 6}};
static const float SLOPE[3] = {0.6f, 0.8f, 0};

/// Fills the square: its sixth set has the four plants.
static void make_standing() {
    static const wchar_t* const PATHS[4] = {
            L"Art\\Clutter_Celestion_Plant_Curly_LifeInfused_003.m3", L"Art\\Clutter_Celestion_Plant_Pod_001.m3",
            L"Art\\Clutter_Galeras_Grass_001.m3", L"Art\\Clutter_Ellevar_Grass_000.m3",
        };
    alignas(8) static uint8_t set[0x60];
    const uint32_t count = STANDING;
    const uint32_t game_flags = 4;
    memcpy(set + 0x2c, &count, sizeof count);
    for (size_t i = 0; i < STANDING; i++) {
        void* plant = g_stand_plants[i];
        memcpy(g_stand_plants[i] + 0x24, &game_flags, sizeof game_flags);
        memcpy(g_stand_plants[i] + 0x30, GAME_TURNS[i], sizeof GAME_TURNS[i]);
        memcpy(g_stand_plants[i] + 0x40, &PATHS[i], sizeof PATHS[i]);
        memcpy(set + 0x30 + i * sizeof plant, &plant, sizeof plant);
        // the last set's last four
        memcpy(g_stand_result + 0x120 + 15 * 0x40 + (i + 2) * sizeof plant, &plant, sizeof plant);
    }
    void* its_set = set;
    memcpy(g_stand_square + 0x200 + 5 * sizeof its_set, &its_set, sizeof its_set);
    put_into_scene(g_stand_square);
}

/// Reads a number out of a placed plant's record.
///
/// @param placed  Which.
/// @param offset  Where.
/// @return It.
static float placed_number(const size_t placed, const size_t offset) {
    float number;
    memcpy(&number, g_stand_placed[placed] + offset, sizeof number);
    return number;
}

/// Grows the square and checks how its plants stand.
///
/// @param ours   They must be turned and tipped up, else stand as the game places them.
/// @param count  The number of points the job makes room for: 0 as it starts, when the records are the last one's.
static void check_standing(const bool ours, const uint64_t count) {
    static const float UP[3] = {0, 1, 0};
    const float scale = 1;
    const uint64_t placed_count = 2 * STANDING;
    void* list = g_stand_placed;
    void* no_job = nullptr;
    memcpy(g_stand_square + 0x360, &no_job, sizeof no_job);
    CHECK(g_start_square(g_stand_square) == 7);
    for (size_t i = 0; i < STANDING; i++) {
        uint32_t flags;
        memcpy(&flags, g_stand_plants[i] + 0x24, sizeof flags);
        CHECK(flags == (ours && i == 3 ? 6 : 4)); // the one that has the job look at the up of its record
        CHECK(memcmp(g_stand_plants[i] + 0x30, GAME_TURNS[i], sizeof GAME_TURNS[i]) == 0); // the game's stay
    }
    memcpy(g_stand_result + 0x68, &list, sizeof list);
    memcpy(g_stand_result + 0x70, &placed_count, sizeof placed_count);
    for (size_t i = 0; i < 2 * STANDING; i++) {
        const float position[3] = {10.0f + (float)i, 20, 30};
        void* plant = g_stand_plants[i / 2];
        memcpy(g_stand_placed[i] + 0x10, position, sizeof position);
        memcpy(g_stand_placed[i] + 0x20, i / 2 == 3 ? SLOPE : UP, sizeof UP);
        memcpy(g_stand_placed[i] + 0x64, &scale, sizeof scale);
        memcpy(g_stand_placed[i] + 0x68, &GAME_TURNS[i / 2][0], sizeof(float));
        memcpy(g_stand_placed[i] + 0x70, &plant, sizeof plant);
    }
    g_resize_points(g_stand_result + 0x10, count);
    CHECK(g_resized == count);
    const bool changed = ours && count > 0;
    for (size_t i = 0; i < 2 * STANDING; i++) {
        const size_t plant = i / 2;
        const float turned = fabsf(placed_number(i, 0x68) - GAME_TURNS[plant][0]);
        const float most = plant == 0 ? 3.1416f : 0.1746f;
        CHECK(changed && plant < 3 ? turned > 0 && turned < most : turned == 0);
        const float up = placed_number(i, 0x24);
        if (plant == 2) {
            CHECK(changed ? up > 0.86f && up < 0.96f : up == 1); // 18 to 28 degrees
        }
        else if (plant == 3) {
            CHECK(changed ? up > 0.9f && up < 0.98f : up == SLOPE[1]); // 15 to 25 degrees, from upright
        }
        else {
            CHECK(up == 1);
        }
        const bool moved = placed_number(i, 0x10) != 10.0f + (float)i || placed_number(i, 0x18) != 30;
        CHECK(moved == (changed && plant >= 2));
    }
    // two of a kind do not turn alike
    CHECK(!changed || placed_number(0, 0x68) != placed_number(1, 0x68));
    CHECK(!changed || placed_number(2, 0x68) != placed_number(3, 0x68));
    if (changed) {
        // the grass is tipped the way it leans after it was turned: 0.375 along x and -0.927 along z
        const float turn = placed_number(4, 0x68);
        const float leans_x = 0.375f * cosf(turn) - 0.927f * sinf(turn);
        const float leans_z = -0.375f * sinf(turn) - 0.927f * cosf(turn);
        const float across = placed_number(4, 0x20) * leans_z - placed_number(4, 0x28) * leans_x;
        CHECK(fabsf(across) < 0.002f && placed_number(4, 0x20) * leans_x + placed_number(4, 0x28) * leans_z < -0.2f);
    }
}

/// Tells whether a prop has solid parts.
///
/// @param prop  The prop.
/// @return 0 for the one that has none.
static int32_t prop_is_solid(const uint8_t* prop) {
    return prop[0x100] == 0;
}

/// Holds an object.
///
/// @param object  The object.
/// @return 1.
static uint32_t hold([[maybe_unused]] uint8_t* object) {
    g_held++;
    return 1;
}

/// Lets go of an object.
///
/// @param object  The object.
/// @return 1.
static uint32_t let_go([[maybe_unused]] uint8_t* object) {
    CHECK(g_held > 0);
    g_held--;
    return 1;
}

/// Gets the model of a content.
///
/// @param content  The content: its table, its model, and its building.
/// @return It.
static uint8_t* get_model(const uint8_t* content) {
    return *(uint8_t* const*)(content + 8);
}

/// Gets the building of a content.
///
/// @param content  The content.
/// @return It.
static uint8_t* get_building(const uint8_t* content) {
    return *(uint8_t* const*)(content + 16);
}

/// Writes a pointer into a stand-in for one of the game's objects.
///
/// @param object  The object.
/// @param offset  Where.
/// @param value   The pointer.
static void put(uint8_t* object, const size_t offset, const void* value) {
    memcpy(object + offset, &value, sizeof value);
}

/// Writes a number into one.
///
/// @param object  The object.
/// @param offset  Where.
/// @param value   The number.
static void put_number(uint8_t* object, const size_t offset, const uint64_t value) {
    memcpy(object + offset, &value, sizeof value);
}

static constexpr size_t WALL_PLANTS = 5;
alignas(8) static uint8_t g_wall_scene[0xa00];
alignas(8) static uint8_t g_wall_square[0x400];
alignas(8) static uint8_t g_wall_result[0x600];
alignas(8) static uint8_t g_wall_placed[5][0x80];
alignas(8) static uint8_t g_wall_props[3][0x400];
alignas(8) static uint8_t g_wall_model[0x600];
alignas(8) static uint8_t g_wall_building[0x140];

/// Makes a square with five plants and three props: a model with a wall at x = 10 and a part that is not shown with one
/// at x = 20, a building with a wall at x = 30, and one that is not solid. The walls' fronts look to lower x.
static void make_walls() {
    alignas(8) static uint8_t lists[0x40];
    alignas(8) static uint8_t nodes[3][0x20];
    alignas(8) static uint8_t contents[3][0x20];
    alignas(8) static uint8_t file[0x500];
    alignas(8) static uint8_t solid[2][0x40];
    alignas(8) static uint8_t trees[2][0x10];
    alignas(8) static uint8_t section[0x1a0];
    alignas(8) static uint8_t section_file[0x20];
    alignas(8) static uint8_t section_lists[0x80];
    alignas(8) static uint8_t plant[0x150];
    alignas(8) static uint8_t plant_file[0x260];
    alignas(8) static uint8_t mesh[0x20];
    alignas(8) static uint8_t points[3][0x4c];
    static void* prop_table[40];
    static void* content_table[10];
    static void* model_table[170];
    static void* building_table[60];
    static const float CORNERS[8][3] = {
            {0, -5, -50}, {0, -5, 50}, {0, 5, -50}, {0, 5, 50}, {10, -5, -50}, {10, -5, 50}, {10, 5, -50}, {10, 5, 50},
        };
    static const uint32_t INDICES[12] = {0, 1, 2, 3, 2, 1, 4, 5, 6, 7, 6, 5};
    static const struct {
        float split;
        uint32_t first, count, below[2];
    } NODES[2] = {{0, 0, 6, {0, 0}}, {0, 6, 6, {0, 0}}};
    static const uint8_t FLAGS[8] = {2, 0, 2, 0, 1, 0, 1, 0};
    static const uint8_t SHOWN[1] = {1 << 3};
    static const uint16_t PARTS[4] = {3, 0, 4, 0};
    static const float AT_TEN[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 0, 0, 1};
    static const float INTO_THIRTY[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -30, 0, 0, 1};
    static const float TIP[3] = {-1, 1, 0};
    static const float UP[3] = {0, 1, 0};
    // behind the model's wall, in front of it, behind the part that is not shown, behind the building's wall, far off
    static const float PLACES_X[5] = {10.5f, 9.5f, 20.5f, 30.5f, 25};
    const float scale = 1;

    prop_table[14] = (void*)prop_test;
    prop_table[36] = (void*)prop_is_solid;
    content_table[7] = (void*)get_model;
    content_table[8] = (void*)get_building;
    model_table[0] = building_table[0] = (void*)hold;
    model_table[1] = building_table[1] = (void*)let_go;
    model_table[166] = (void*)model_test;
    building_table[55] = (void*)building_test;

    trees[1][0] = 1; // its first node
    trees[1][0x0c] = 1; // the part it is for; the other tree is for part 0
    put_number(solid[1], 0, 2); // the file's second solid shape is the one
    put(solid[1], 0x08, trees);
    put(solid[1], 0x18, CORNERS);
    put(solid[1], 0x28, INDICES);
    put(solid[1], 0x38, NODES);
    put_number(file, 0x200, 2);
    put(file, 0x208, PARTS);
    put(file, 0x498, solid);
    put(g_wall_model, 0, model_table);
    put_number(g_wall_model, 0x30, 1);
    put(g_wall_model, 0x40, file);
    memcpy(g_wall_model + 0x50, AT_TEN, sizeof AT_TEN);
    put_number(g_wall_model, 0x138, 1);
    put(g_wall_model, 0x410, SHOWN);
    put_number(g_wall_model, 0x418, sizeof SHOWN);
    put(g_wall_model, 0x4c8, g_wall_model);

    put(section_lists, 0x40, CORNERS);
    put(section_lists, 0x60, INDICES);
    put_number(section_lists, 0x68, 4);
    put(section_lists, 0x70, FLAGS);
    put(section_file, 0x10, section_lists);
    put(section, 0x18, section_file);
    memcpy(section + 0x80, INTO_THIRTY, sizeof INTO_THIRTY);
    put(g_wall_building, 0, building_table);
    put_number(g_wall_building, 0x38, 5);
    put(g_wall_building, 0xf8, section);
    put_number(g_wall_building, 0x100, 1);

    put(contents[0], 8, g_wall_model);
    put(contents[1], 16, g_wall_building);
    put(contents[2], 8, g_wall_model);
    for (size_t i = 0; i < 3; i++) {
        put(contents[i], 0, content_table);
        put(g_wall_props[i], 0, prop_table);
        put(g_wall_props[i], 0x30, contents[i]);
        put_number(g_wall_props[i], 0x4c, 1);
        put(nodes[i], 0x08, g_wall_props[i]);
        put(nodes[i], 0x18, i < 2 ? nodes[i + 1] : nullptr);
    }
    g_wall_props[2][0x100] = 1; // not solid
    put(lists, 0x30, nodes[0]);

    memcpy(points[1], TIP, sizeof TIP);
    put_number(mesh, 0x18, 3);
    put(plant_file, 0x258, mesh);
    put_number(plant, 0x24, 2);
    put(plant, 0x50, plant_file);
    put(plant, 0x138, points);
    for (size_t i = 0; i < WALL_PLANTS; i++) {
        memcpy(g_wall_placed[i] + 0x10, &PLACES_X[i], sizeof PLACES_X[i]);
        memcpy(g_wall_placed[i] + 0x20, UP, sizeof UP);
        memcpy(g_wall_placed[i] + 0x64, &scale, sizeof scale);
        put(g_wall_placed[i], 0x70, plant);
    }
    put(g_wall_result, 0x68, g_wall_placed);
    put_number(g_wall_result, 0x70, WALL_PLANTS);
    put(g_wall_scene, 0x9f8, g_wall_result);
    put(g_wall_square, 0, g_wall_scene);
    put(g_wall_square, 0x18, lists);
    put_number(g_wall_square, 0x24, 0x10);
    put_number(g_wall_square, 0x310, 1);
}

/// Grows the square and tells which plants were left out; they are put back.
///
/// @return A bit for each.
static unsigned grow_walls() {
    CHECK(g_start_square(g_wall_square) == 7);
    g_resize_points(g_wall_result + 0x10, 12);
    unsigned left_out = 0;
    for (size_t i = 0; i < WALL_PLANTS; i++) {
        const float one = 1;
        float scale;
        memcpy(&scale, g_wall_placed[i] + 0x64, sizeof scale);
        CHECK(scale == 1 || (scale > 0 && scale < 0.001f));
        left_out |= (unsigned)(scale < 1) << i;
        memcpy(g_wall_placed[i] + 0x64, &one, sizeof one);
    }
    return left_out;
}

/// Checks which plants are left out, and that models and buildings are held while the job runs and no longer.
static void check_walls() {
    make_walls();
    g_next_result = g_wall_result;
    CHECK(grow_walls() == 0 && g_held == 0); // the guard was not started
    game_stop_square(g_wall_square);

    wsmod_wall_guard_start();
    g_switch_on = true;
    frame(AREA);
    CHECK(grow_walls() == 0 && g_held == 0); // switched off
    g_stop_square(g_wall_square);
    g_switch_on = false;
    frame(AREA);

    CHECK(grow_walls() == (1u << 0 | 1u << 3) && g_held == 2);
    CHECK(g_start_square(g_wall_square) == 7 && g_held == 2); // its job runs: nothing is held again
    g_stop_square(g_wall_square);
    CHECK(g_held_as_stopped == 2 && g_held == 0); // let go only after the job is over
    g_stop_square(g_wall_square);
    CHECK(g_held == 0);

    g_next_result = nullptr; // the job could start, but does not yet
    CHECK(g_start_square(g_wall_square) == 7 && g_held == 0);
    put(g_wall_scene, 0x9f8, nullptr); // it cannot start yet
    CHECK(g_start_square(g_wall_square) == 7 && g_held == 0);
    g_next_result = g_wall_result;
    put(g_wall_scene, 0x9f8, g_wall_result);
    put_number(g_wall_props[0], 0x4c, 0); // the model is not loaded
    put_number(g_wall_building, 0x38, 4); // nor the building
    CHECK(grow_walls() == 0);
    g_stop_square(g_wall_square);
    CHECK(g_held == 0);
    put_number(g_wall_props[0], 0x4c, 1);
    g_wall_model[0x30] = 0; // no solid parts
    CHECK(grow_walls() == 0);
    g_stop_square(g_wall_square);
    CHECK(g_held == 0);
    g_next_result = nullptr;
}

/// Has a job make a mesh of a square whose largest plant has 100 vertices and 300 indices.
///
/// @param vertices  Its vertices.
/// @param indices   And indices.
static void grow(const uint64_t vertices, const uint64_t indices) {
    alignas(8) static uint8_t geometry[0x70];
    alignas(8) static uint8_t file[0x260];
    alignas(8) static uint8_t plant[0x60];
    alignas(8) static uint8_t result[0x600];
    alignas(8) static uint8_t square[0x400];
    static const uint32_t PLANT_VERTICES = 100;
    static const uint32_t PLANT_INDICES = 300;
    memcpy(geometry + 0x18, &PLANT_VERTICES, sizeof PLANT_VERTICES);
    memcpy(geometry + 0x68, &PLANT_INDICES, sizeof PLANT_INDICES);
    put(file, 0x258, geometry);
    put(plant, 0x50, file);
    put(result, 0x120 + 15 * 0x40 + 5 * sizeof(void*), plant); // the last set's last
    put_number(result, 0x18, vertices);
    put_number(result, 0x08, indices);
    put(square, 0x370, result);
    CHECK(g_grow_square(square) == 0);
}

/// Has the log written.
///
/// @param from  What a line of it is to say.
/// @return True if one of the two lines does.
static bool logged(const char* from) {
    static uint64_t now_ms;
    now_ms += 10000;
    memset(g_logged, 0, sizeof g_logged);
    wsmod_square_log_frame(now_ms);
    return strstr(g_logged[0], from) != nullptr || strstr(g_logged[1], from) != nullptr;
}

/// debug_log_squares: which squares count as past the game's limits, and which as stopped by those in force; and what
/// counts as started and as handed over on the main thread.
///
/// @param raised  Whether the raised limits are in force, else the game's.
static void check_log(const bool raised) {
    grow(16000, 40000);
    grow(16300, 40000); // another plant would not fit into the game's
    grow(20000, 50000);
    grow(20000, 65300);
    CHECK(logged(raised ? "4 squares grown, 2 of them beyond the game's limits, and 0 stopped by the limit"
        : "4 squares grown, 2 of them beyond the game's limits, and 3 stopped by the limit"));
    grow(65400, 50000);
    grow(65436, 50000);
    grow(20000, 393000);
    CHECK(!raised || logged("3 squares grown, 3 of them beyond the game's limits, and 2 stopped by the limit"));
    (void)logged("");
}

/// What the main thread did.
static void check_main_thread_log() {
    static uint8_t scene[0xa00];
    static uint8_t square[0x400];
    put(square, 0, scene);
    CHECK(g_start_square(square) == 7); // no result is free: it waits
    CHECK(g_start_square(square) == 7);
    CHECK(!logged("on the main thread"));
    put(scene, 0x9f8, g_sets);
    CHECK(g_start_square(square) == 7); // it could start, but does not yet: its ground is not there
    g_next_result = (uint8_t*)g_sets;
    CHECK(g_start_square(square) == 7); // started
    CHECK(g_start_square(square) == 7); // and, as the stand-in says 7, done
    g_next_result = nullptr;
    CHECK(g_start_square(square) == 7); // (and again)
    memset(square + 0x360, 0, sizeof(void*));
    CHECK(logged("1 squares started") && strstr(g_logged[1], "2 handed over") != nullptr);
    CHECK(!logged("on the main thread")); // counted once
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const int32_t NONE[4] = {};
    memcpy(g_code, GAME_CODE, sizeof g_code);
    memcpy(g_tries, GAME_MOST_TRIES, sizeof GAME_MOST_TRIES);
    memcpy(g_tries + SHIFT, GAME_SHIFT, sizeof GAME_SHIFT);
    g_stopped = true; // nothing grows before the game starts

    CHECK(!wsmod_square_limits_start(200) && code_has(0x4000, 0x10000)); // another build: left alone
    CHECK(!wsmod_square_job_start() && g_start_square == nullptr);
    g_known = true;
    g_writable = false;
    CHECK(!wsmod_square_limits_start(200) && code_has(0x4000, 0x10000));
    g_writable = true;
    CHECK(wsmod_square_limits_start(200) && code_has(0xffff, 0x60000));
    CHECK(tries(250) == 8000 && tries(600) == 16000);
    CHECK(wsmod_square_job_start());
    set_free_result(true);
    check_square(0.5f, 29.0f / 32.0f, nullptr);
    check_square(1, 1, g_scene); // its job runs: nothing is read
    set_free_result(false); // nor while it has to wait
    check_square(1, 1, nullptr);
    set_free_result(true);

    make_standing();
    check_standing(true, 12);
    check_standing(true, 0);
    frame(AREA);
    check_walls();
    g_emptied = 0;
    wsmod_square_log_start();
    (void)logged(""); // the first call only starts the interval
    check_log(true);
    check_main_thread_log();

    frame(NONE);
    frame(AREA);
    frame(AREA);
    CHECK(g_emptied == 0); // nothing changed: the plants are left to grow

    g_switch_on = true;
    frame(AREA);
    CHECK(g_emptied == 1 && code_has(0x4000, 0x10000));
    CHECK(tries(250) == 4000 && tries(600) == 8000); // as the game's
    check_square(1, 1, nullptr);
    check_standing(false, 12);
    check_log(false);
    frame(AREA);
    CHECK(g_emptied == 1); // once

    frame(NONE);
    g_switch_on = false;
    frame(AREA); // the scene had no plants: the change waits
    CHECK(g_emptied == 1 && code_has(0x4000, 0x10000));
    frame(AREA);
    CHECK(g_emptied == 2 && code_has(0xffff, 0x60000));

    g_percent = 400;
    frame(AREA);
    CHECK(g_emptied == 3 && tries(250) == 16000 && tries(600) == 32000);
    check_square(0.25f, 29.0f / 64.0f, nullptr);
    g_percent = 100;
    frame(AREA);
    check_square(1, 1, nullptr);
    check_standing(true, 12); // at the game's density too
    g_percent = 700;
    frame(AREA);
    CHECK(g_emptied == 5 && tries(250) == 28000 && tries(600) == 56000);

    g_switch_on = true;
    g_writable = false;
    frame(AREA);
    frame(AREA);
    CHECK(g_emptied == 6); // it could not be written: not tried again every frame
    CHECK(g_writes_while_growing == 0);
    return check_report();
}
