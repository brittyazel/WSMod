// solid_things.c - reading the game's props, models, and buildings (see solid_things.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "solid_things.h"

#include "../../platform/game/image.h"
#include "../../platform/game/model_layout.h"
#include "../../platform/game/square_layout.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stdlib.h>
#include <string.h>

// The line tests of a prop, a model, and a building: not called, but their place in an object's table tells what it is,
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

/// A square: flags (0x10: its props are listed), and whether it is to have plants.
static constexpr size_t SQUARE_FLAGS = 0x24;
static constexpr uint32_t FLAG_PROPS_LISTED = 0x10;
static constexpr size_t SQUARE_WANTED = 0x310;

/// A prop: its content (a model or a building), and whether it is loaded.
static constexpr size_t PROP_CONTENT = 0x30;
static constexpr size_t PROP_LOADED = 0x4c;

/// A model: a flag (it has solid parts), which of its solid shapes is used, and which of its
/// parts are shown: a set of bits of its own and one of the model it belongs to.
static constexpr size_t MODEL_FLAGS = 0x30;
static constexpr uint8_t MODEL_HAS_SOLID = 1;
static constexpr size_t MODEL_SOLID_NUMBER = 0x138;
static constexpr size_t MODEL_SHOWN = 0x410;
static constexpr size_t MODEL_OWNER = 0x4c8;
/// A model's file: its parts (4 bytes each, first the part's bit) and its solid shapes.
static constexpr size_t FILE_PART_COUNT = 0x200;
static constexpr size_t FILE_PARTS = 0x208;
static constexpr size_t FILE_SOLIDS = 0x498;
static constexpr size_t SOLID_SIZE = 0x40;
/// A solid shape: its trees (their first node, and the part each is for), corners, corner numbers, and nodes.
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

static const void* g_prop_test; ///< nullptr if the game's code is not known.
static const void* g_model_test;
static const void* g_building_test;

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
/// @param things  The square's list.
/// @param shape   The shape.
/// @return False if there is no memory.
static bool add_shape(WSModSolidThings* things, const WSModSolidShape* shape) {
    void* shapes = things->shapes;
    const bool fits = make_room(&shapes, things->shape_count, &things->shape_room, sizeof *shape);
    things->shapes = shapes;
    if (fits) {
        things->shapes[things->shape_count] = *shape;
        things->shape_count++;
    }
    return fits;
}

/// Tells whether a bit of a set is there.
///
/// @param set  The game's set: a pointer to its bytes, and how many.
/// @param bit  The bit.
/// @return True if so.
static bool has_bit(const uint8_t* set, const uint32_t bit) {
    const uint8_t* bytes = wsmod_pointer_at(set);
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
    if (part >= wsmod_number_at(file, FILE_PART_COUNT)) {
        return true;
    }
    const uint16_t bit = *(const uint16_t*)(wsmod_pointer_at(file + FILE_PARTS) + (size_t)part * 4);
    const uint8_t* owner = wsmod_pointer_at(model + MODEL_OWNER);
    return owner != nullptr && has_bit(owner + MODEL_SHOWN, bit) && has_bit(model + MODEL_SHOWN, bit);
}

/// Adds the solid trees of a model.
///
/// @param things  The square's list.
/// @param model   The model.
/// @return False if there is no memory.
static bool add_model(WSModSolidThings* things, const uint8_t* model) {
    const uint8_t* file = wsmod_pointer_at(model + WSMOD_MODEL_DATA);
    if ((model[MODEL_FLAGS] & MODEL_HAS_SOLID) == 0 || file == nullptr) {
        return true;
    }
    const size_t which = wsmod_number_at(model, MODEL_SOLID_NUMBER);
    const uint8_t* solid = wsmod_pointer_at(file + FILE_SOLIDS) + which * SOLID_SIZE;
    WSModSolidShape shape = {
            .corners = (const float*)wsmod_pointer_at(solid + SOLID_CORNERS),
            .indices = (const uint32_t*)wsmod_pointer_at(solid + SOLID_INDICES),
            .nodes = (const WSModSolidNode*)wsmod_pointer_at(solid + SOLID_NODES),
        };
    for (size_t row = 0; row < 3; row++) {
        memcpy(shape.axes[row], model + WSMOD_MODEL_MATRIX + row * 4 * sizeof(float), sizeof shape.axes[row]);
    }
    memcpy(shape.position, model + WSMOD_MODEL_MATRIX + 12 * sizeof(float), sizeof shape.position);
    const uint32_t count = wsmod_number_at(solid, SOLID_TREE_COUNT);
    const uint8_t* trees = wsmod_pointer_at(solid + SOLID_TREES);
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* tree = trees + (size_t)i * TREE_SIZE;
        shape.root = wsmod_number_at(tree, 0);
        if (part_is_shown(model, file, *(const uint16_t*)(tree + TREE_PART)) && !add_shape(things, &shape)) {
            return false;
        }
    }
    return true;
}

/// Adds the sections of a building.
///
/// @param things     The square's list.
/// @param building  The building.
/// @return False if there is no memory.
static bool add_building(WSModSolidThings* things, const uint8_t* building) {
    if (*(const int32_t*)(building + BUILDING_STATE) != BUILDING_LOADED) {
        return true;
    }
    const uint8_t* sections = wsmod_pointer_at(building + BUILDING_SECTIONS);
    const uint64_t count = *(const uint64_t*)(building + BUILDING_SECTION_COUNT);
    for (uint64_t i = 0; i < count; i++) {
        const uint8_t* section = sections + i * SECTION_SIZE;
        const uint8_t* file = wsmod_pointer_at(section + SECTION_FILE);
        if (file == nullptr || wsmod_pointer_at(file + SECTION_FILE_LOADER) != nullptr) {
            continue;
        }
        const uint8_t* lists = wsmod_pointer_at(file + SECTION_FILE_LISTS);
        if (lists == nullptr) {
            continue;
        }
        WSModSolidShape shape = {
                .corners = (const float*)wsmod_pointer_at(lists + LISTS_CORNERS),
                .indices = (const uint32_t*)wsmod_pointer_at(lists + LISTS_INDICES),
                .flags = wsmod_pointer_at(lists + LISTS_FLAGS),
                .triangle_count = wsmod_number_at(lists, LISTS_TRIANGLE_COUNT),
            };
        if (wsmod_solid_shape_place(&shape, (const float*)(section + SECTION_MATRIX)) && !add_shape(things, &shape)) {
            return false;
        }
    }
    return true;
}

/// Adds what is solid of a prop, and holds on to its model or building.
///
/// @param things  The square's list.
/// @param prop    The prop.
/// @return False if there is no memory.
static bool add_prop(WSModSolidThings* things, uint8_t* prop) {
    uint8_t* content = wsmod_pointer_at(prop + PROP_CONTENT);
    if (function_of(prop, PROP_TEST) != g_prop_test || wsmod_number_at(prop, PROP_LOADED) == 0 || content == nullptr ||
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
    void* held = things->held;
    const bool fits = make_room(&held, things->held_count, &things->held_room, sizeof *things->held);
    things->held = held;
    if (!fits) {
        return false;
    }
    (void)((HoldObject*)function_of(object, FUNCTION_HOLD))(object);
    things->held[things->held_count] = object;
    things->held_count++;
    return model != nullptr ? add_model(things, object) : add_building(things, object);
}

/// Checks the bytes of the three tests.
bool wsmod_solid_things_start() {
    if (!wsmod_game_image_matches_pattern(PROP_TEST_RVA, PROP_TEST_START) ||
        !wsmod_game_image_matches_pattern(MODEL_TEST_RVA, MODEL_TEST_START) ||
        !wsmod_game_image_matches_pattern(BUILDING_TEST_RVA, BUILDING_TEST_START)) {
        wsmod_log("foliage: the code of solid things is not the build this knows: plants may come out of walls");
        return false;
    }
    g_prop_test = wsmod_game_image_rva_to_ptr(PROP_TEST_RVA, 1);
    g_model_test = wsmod_game_image_rva_to_ptr(MODEL_TEST_RVA, 1);
    g_building_test = wsmod_game_image_rva_to_ptr(BUILDING_TEST_RVA, 1);
    return true;
}

/// Goes through the square's own list of props. Without memory for all of them, those that fit are noted.
void wsmod_solid_things_note(const uint8_t* square, WSModSolidThings* things) {
    const uint8_t* lists = wsmod_pointer_at(square + WSMOD_SQUARE_LISTS);
    if (wsmod_number_at(square, SQUARE_WANTED) == 0 || lists == nullptr ||
        (wsmod_number_at(square, SQUARE_FLAGS) & FLAG_PROPS_LISTED) == 0) {
        return;
    }
    for (const uint8_t* node = wsmod_pointer_at(lists + WSMOD_LISTS_PROPS); node != nullptr;
         node = wsmod_pointer_at(node + WSMOD_LINK_NEXT)) {
        uint8_t* prop = wsmod_pointer_at(node + WSMOD_LINK_PROP);
        if (prop != nullptr && !add_prop(things, prop)) {
            return;
        }
    }
}

/// Lets go of each, then frees the lists.
void wsmod_solid_things_let_go(WSModSolidThings* things) {
    for (size_t i = 0; i < things->held_count; i++) {
        (void)((HoldObject*)function_of(things->held[i], FUNCTION_LET_GO))(things->held[i]);
    }
    free(things->held);
    free(things->shapes);
    const WSModSolidThings none = {};
    *things = none;
}
