// queue_sort.c - the render queue's sort of a pass, with each item's sort fields read once (see
// queue_sort.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "queue_sort.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../utils/array.h"

#include <stddef.h>
#include <string.h>

/// The game's comparison for passes 0-4, FUN_1407c23a0.
static constexpr uint32_t COMPARE_RVA = 0x7c23a0;
static constexpr uint8_t COMPARE_BYTES[] = {
        0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x41, 0x0c, 0x44, 0x8b, 0x4a, 0x0c, 0x49, 0x8b, 0xd8,
    };
/// The model handler's comparison, FUN_140327690: its vtable's second function.
static constexpr uint32_t MODEL_COMPARE_RVA = 0x327690;
static constexpr uint8_t MODEL_COMPARE_BYTES[] = {
        0x4c, 0x89, 0x4c, 0x24, 0x20, 0x4c, 0x89, 0x44, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x55, 0x41,
    };

/// The other mesh handler's comparison, FUN_1402d2af0 (its draw is FUN_1402d2ba0): the mesh object's (item +0x30)
/// vtable +0x10 result's +0x18 (u64), the object's +0x18 (u64), that result, the object (addresses), then -1 if the
/// item's +0x38 -> +0x14 byte is below the other's, else 0.
static constexpr uint32_t MESH_COMPARE_RVA = 0x2d2af0;
static constexpr uint8_t MESH_COMPARE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48,
    };
static constexpr size_t MESH_QUERY_SLOT = 0x10 / sizeof(void*);
static constexpr size_t MESH_RESULT_ORDER = 0x18; // u64, in the query's result
static constexpr size_t MESH_ORDER = 0x18; // u64, in the mesh object
static constexpr size_t ITEM_MESH_DATA = 0x38; // -> byte at +0x14
static constexpr size_t MESH_DATA_ORDER = 0x14;

// the queue's items
static constexpr size_t ITEM_ORDER = 0x0c; // u32
static constexpr size_t ITEM_HANDLER = 0x18;
static constexpr size_t ITEM_LINK = 0x20; // where the pointer to the item is kept
static constexpr size_t ITEM_NEXT = 0x28;
static constexpr size_t ITEM_MODEL = 0x30;
static constexpr size_t ITEM_SUBMESH = 0x40;
static constexpr size_t ITEM_KIND = 0x48; // -> -> u16 at +6: 2 = later
static constexpr size_t ITEM_ORDER_2 = 0x54; // u32
static constexpr size_t ITEM_ORDER_3 = 0x58; // u32
static constexpr uint16_t LATER_KIND = 2;
static constexpr size_t KIND_VALUE = 0x06;
// a handler
static constexpr size_t HANDLER_ORDER = 0x08; // u32
static constexpr size_t HANDLER_COMPARE_SLOT = 1;
// a model's item's submesh entry
static constexpr size_t SUBMESH_ORDER = 0x20; // s16
static constexpr size_t SUBMESH_ENTRY_INDEX = 0x16; // u16
// a model
static constexpr size_t MODEL_DATA = 0x40;
static constexpr size_t MODEL_TEXTURES = 0x420; // table: +0x10 + 0x18 * index -> the texture
static constexpr size_t MODEL_ORDER = 0x720; // u32
static constexpr size_t MODEL_SIDE = 0x694; // float: its sign is compared
static constexpr size_t MODEL_QUERY_SLOT = 0x118 / sizeof(void*);
// the model's data
static constexpr size_t DATA_TEXTURE_COUNT = 0x1c0; // u32
static constexpr size_t DATA_ENTRIES = 0x1f8; // + 8 + 0x30 * index -> a material entry
static constexpr size_t ENTRIES_FIRST = 0x08;
static constexpr size_t ENTRY_SIZE = 0x30;
// a material entry
static constexpr size_t ENTRY_ID = 0x00; // s32
static constexpr size_t ENTRY_FLAGS = 0x04; // u32: flag 2 then flag 1 are compared, set = later
static constexpr size_t ENTRY_LAYER_COUNT = 0x18; // u32
static constexpr size_t ENTRY_LAYERS = 0x20;
static constexpr size_t LAYER_SIZE = 0x128; // two u16 texture indices at +0 and +2
// the texture table and a texture
static constexpr size_t TEXTURES_FIRST = 0x10;
static constexpr size_t TEXTURE_SLOT_SIZE = 0x18;
static constexpr size_t TEXTURE_IDENTITY_SLOT = 0x40 / sizeof(void*);
static constexpr uint64_t NO_TEXTURE = UINT64_MAX;

/// The most layers whose textures a key holds; two items with more than this many in common are compared by the
/// game's comparison past them.
static constexpr size_t MAX_LAYERS = 8;
/// The fewest items the arrays are made room for.
static constexpr size_t MINIMUM_ITEMS = 4096;

/// FUN_1407c23a0: compares two items of the queue for pass `*pass`. Below 0: `a` goes first; above: `b`.
typedef int32_t ItemCompare(const void* a, const void* b, void* pass);
/// The model's vtable +0x118: a number the model handler's comparison orders models by.
typedef int32_t ModelQuery(const void* model);
/// A texture's vtable +0x40: its identity, which the model handler's comparison orders layers by.
typedef uint64_t TextureIdentity(const void* texture);
/// The mesh object's vtable +0x10: an object the other mesh handler's comparison orders by.
typedef const uint8_t* MeshQuery(const void* mesh);

/// Which handler's fields a key holds.
typedef enum {
    KEY_GAME, ///< none: two items of the same handler are compared by the game's comparison
    KEY_MODEL, ///< the model handler's (FUN_140327690), up to the item's +0x58
    KEY_MESH, ///< the other mesh handler's (FUN_1402d2af0), all of them
} KeyKind;

/// One item's fields, in the order the game's comparisons look at them.
typedef struct {
    const uint8_t* item;
    const uint8_t* handler;
    uint32_t item_order;
    uint32_t handler_order;
    KeyKind kind; ///< which handler's fields were read
    // the other mesh handler's
    uint64_t mesh_result_order;
    uint64_t mesh_order;
    uintptr_t mesh_result;
    uintptr_t mesh;
    uint8_t mesh_data_order;
    // the model handler's
    int16_t submesh_order;
    uint32_t model_order;
    int32_t model_query;
    int32_t side; ///< the sign of the model's +0x694: -1, 0 or 1
    uint32_t flags;
    int32_t entry_id;
    uint32_t layers;
    uint64_t textures[2 * MAX_LAYERS]; ///< the first MAX_LAYERS layers' two textures' identities
    bool later_kind; ///< the item's +0x48 -> -> u16 at +6 is 2
    uint32_t item_order_2; ///< the item's +0x54
    uint32_t item_order_3; ///< the item's +0x58
} SortKey;

static const void* g_model_compare;
static const void* g_mesh_compare;
static SortKey* g_keys;
static size_t g_key_capacity;
static uint32_t* g_order;
static size_t g_order_capacity;
static uint32_t* g_spare;
static size_t g_spare_capacity;
/// The last sort's count and comparison, for wsmod_queue_sort_check.
static size_t g_last_count;
static ItemCompare* g_last_game;
static void* g_last_pass;

/// The pointer at `at`.
///
/// @param at  Where it is.
/// @return The pointer.
static const uint8_t* pointer_at(const uint8_t* at) {
    const uint8_t* value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// The u32 at `at`.
///
/// @param at  Where it is.
/// @return The value.
static uint32_t u32_at(const uint8_t* at) {
    uint32_t value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// The u16 at `at`.
///
/// @param at  Where it is.
/// @return The value.
static uint16_t u16_at(const uint8_t* at) {
    uint16_t value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// The function in slot `slot` of the vtable of the object at `object`.
///
/// @param object  The object.
/// @param slot    The slot.
/// @return The function's address.
static const void* virtual_at(const uint8_t* object, const size_t slot) {
    return pointer_at(pointer_at(object) + slot * sizeof(void*));
}

/// Reads the model handler's fields of a model's item into `key` (see queue_sort.h). Leaves `key->kind` KEY_GAME if
/// a pointer on the way is missing (the game's comparison then decides, as it does for other handlers).
///
/// @param key   The item's key: `item` set.
static void read_model_fields(SortKey* key) {
    const uint8_t* model = pointer_at(key->item + ITEM_MODEL);
    const uint8_t* submesh = pointer_at(key->item + ITEM_SUBMESH);
    const uint8_t* data = model ? pointer_at(model + MODEL_DATA) : nullptr;
    const uint8_t* entries = data ? pointer_at(data + DATA_ENTRIES) : nullptr;
    if (!submesh || !entries) {
        return;
    }
    const uint8_t* entry = entries + ENTRIES_FIRST + (size_t)u16_at(submesh + SUBMESH_ENTRY_INDEX) * ENTRY_SIZE;
    const uint32_t layers = u32_at(entry + ENTRY_LAYER_COUNT);
    const uint8_t* layer = pointer_at(entry + ENTRY_LAYERS);
    if (layers != 0 && !layer) {
        return;
    }
    int16_t submesh_order;
    memcpy(&submesh_order, submesh + SUBMESH_ORDER, sizeof submesh_order);
    float side;
    memcpy(&side, model + MODEL_SIDE, sizeof side);
    int32_t entry_id;
    memcpy(&entry_id, entry + ENTRY_ID, sizeof entry_id);
    ModelQuery* query = (ModelQuery*)virtual_at(model, MODEL_QUERY_SLOT);
    key->submesh_order = submesh_order;
    key->model_order = u32_at(model + MODEL_ORDER);
    key->model_query = query(model);
    key->side = (side > 0.0f) - (side < 0.0f);
    key->flags = u32_at(entry + ENTRY_FLAGS);
    key->entry_id = entry_id;
    key->layers = layers;
    const uint32_t texture_count = u32_at(data + DATA_TEXTURE_COUNT);
    const uint8_t* table = pointer_at(model + MODEL_TEXTURES);
    const size_t kept = layers < MAX_LAYERS ? layers : MAX_LAYERS;
    for (size_t i = 0; i < 2 * kept; i++) {
        const uint16_t index = u16_at(layer + (i / 2) * LAYER_SIZE + (i % 2) * sizeof(uint16_t));
        const uint8_t* texture = index < texture_count && table
                                     ? pointer_at(table + TEXTURES_FIRST + (size_t)index * TEXTURE_SLOT_SIZE)
                                     : nullptr;
        key->textures[i] = NO_TEXTURE;
        if (texture) {
            TextureIdentity* identity = (TextureIdentity*)virtual_at(texture, TEXTURE_IDENTITY_SLOT);
            key->textures[i] = identity(texture);
        }
    }
    const uint8_t* kind = pointer_at(key->item + ITEM_KIND);
    key->later_kind = kind && u16_at(pointer_at(kind) + KIND_VALUE) == LATER_KIND;
    key->item_order_2 = u32_at(key->item + ITEM_ORDER_2);
    key->item_order_3 = u32_at(key->item + ITEM_ORDER_3);
    key->kind = KEY_MODEL;
}

/// Reads the other mesh handler's fields of its item into `key` (see MESH_COMPARE_RVA). Leaves `key->kind` KEY_GAME
/// if a pointer on the way is missing.
///
/// @param key   The item's key: `item` set.
static void read_mesh_fields(SortKey* key) {
    const uint8_t* mesh = pointer_at(key->item + ITEM_MODEL);
    const uint8_t* data = pointer_at(key->item + ITEM_MESH_DATA);
    if (!mesh || !data) {
        return;
    }
    MeshQuery* query = (MeshQuery*)virtual_at(mesh, MESH_QUERY_SLOT);
    const uint8_t* result = query(mesh);
    if (!result) {
        return;
    }
    memcpy(&key->mesh_result_order, result + MESH_RESULT_ORDER, sizeof key->mesh_result_order);
    memcpy(&key->mesh_order, mesh + MESH_ORDER, sizeof key->mesh_order);
    key->mesh_result = (uintptr_t)result;
    key->mesh = (uintptr_t)mesh;
    key->mesh_data_order = data[MESH_DATA_ORDER];
    key->kind = KEY_MESH;
}

/// Reads an item's key.
///
/// @param key   Receives it.
/// @param item  The item.
static void read_key(SortKey* key, const uint8_t* item) {
    key->item = item;
    key->handler = pointer_at(item + ITEM_HANDLER);
    key->item_order = u32_at(item + ITEM_ORDER);
    key->handler_order = u32_at(key->handler + HANDLER_ORDER);
    key->kind = KEY_GAME;
    const void* compare = virtual_at(key->handler, HANDLER_COMPARE_SLOT);
    if (compare == g_model_compare) {
        read_model_fields(key);
    }
    else if (compare == g_mesh_compare) {
        read_mesh_fields(key);
    }
}

/// -1, 0 or 1 as `a` is below, equal to or above `b`.
#define WSMOD_ORDER(a, b) ((a) < (b) ? -1 : (b) < (a) ? 1 : 0)

/// Compares two models' items' keys from the submesh's order on, as the model handler's comparison would.
///
/// @param a  The first; KEY_MODEL.
/// @param b  The second; KEY_MODEL.
/// @param settled  Set to false when the keys cannot tell: the game's comparison must.
/// @return Below 0 if `a` goes first, above 0 if `b` does, 0 if equal or not settled.
static int compare_model_fields(const SortKey* a, const SortKey* b, bool* settled) {
    *settled = true;
    int order = WSMOD_ORDER(a->submesh_order, b->submesh_order);
    order = order ? order : WSMOD_ORDER(a->model_order, b->model_order);
    order = order ? order : WSMOD_ORDER(a->model_query, b->model_query);
    order = order ? order : WSMOD_ORDER(a->side, b->side);
    if (order) {
        return order;
    }
    const uint32_t differ = a->flags ^ b->flags;
    if (differ & 2) {
        return a->flags & 2 ? 1 : -1;
    }
    if (differ & 1) {
        return a->flags & 1 ? 1 : -1;
    }
    order = WSMOD_ORDER(a->entry_id, b->entry_id);
    if (order) {
        return order;
    }
    const uint32_t common = a->layers < b->layers ? a->layers : b->layers;
    const size_t kept = common < MAX_LAYERS ? common : MAX_LAYERS;
    for (size_t i = 0; i < 2 * kept; i++) {
        order = WSMOD_ORDER(a->textures[i], b->textures[i]);
        if (order) {
            return order;
        }
    }
    if (common > MAX_LAYERS) {
        *settled = false; // layers in common past those kept
        return 0;
    }
    order = WSMOD_ORDER(a->layers, b->layers);
    order = order ? order : WSMOD_ORDER(a->later_kind, b->later_kind);
    order = order ? order : WSMOD_ORDER(a->item_order_2, b->item_order_2);
    order = order ? order : WSMOD_ORDER(a->item_order_3, b->item_order_3);
    *settled = order != 0; // past the item's +0x58: the game's
    return order;
}

/// Compares two of the other mesh handler's items' keys, as its comparison would (it never says the second goes first
/// on the last field: equal or above gives 0).
///
/// @param a  The first; KEY_MESH.
/// @param b  The second; KEY_MESH.
/// @return Below 0 if `a` goes first, above 0 if `b` does, 0 if equal.
static int compare_mesh_fields(const SortKey* a, const SortKey* b) {
    int order = WSMOD_ORDER(a->mesh_result_order, b->mesh_result_order);
    order = order ? order : WSMOD_ORDER(a->mesh_order, b->mesh_order);
    order = order ? order : WSMOD_ORDER(a->mesh_result, b->mesh_result);
    order = order ? order : WSMOD_ORDER(a->mesh, b->mesh);
    return order ? order : -(a->mesh_data_order < b->mesh_data_order);
}

/// What a sort needs to compare: the game's comparison and its argument, and the counts.
typedef struct {
    ItemCompare* game;
    void* pass;
    uint64_t compares;
    uint64_t game_compares;
} CompareContext;

/// Compares two items' keys as the game's comparison for passes 0-4 would, calling it when the keys are equal.
///
/// @param a        The first.
/// @param b        The second.
/// @param context  The game's comparison, and the counts.
/// @return Below 0 if `a` goes first, above 0 if `b` does, 0 if equal.
static int compare_keys(const SortKey* a, const SortKey* b, CompareContext* context) {
    context->compares++;
    int order = WSMOD_ORDER(a->item_order, b->item_order);
    order = order ? order : WSMOD_ORDER(a->handler_order, b->handler_order);
    order = order ? order : WSMOD_ORDER((uintptr_t)a->handler, (uintptr_t)b->handler);
    if (order) {
        return order;
    }
    if (a->kind == KEY_MESH && b->kind == KEY_MESH) {
        return compare_mesh_fields(a, b);
    }
    if (a->kind == KEY_MODEL && b->kind == KEY_MODEL) {
        bool settled;
        order = compare_model_fields(a, b, &settled);
        if (settled) {
            return order;
        }
    }
    context->game_compares++;
    return context->game(a->item, b->item, context->pass);
}

#undef WSMOD_ORDER

/// A stable bottom-up merge sort of `count` key indices, `order` then `spare` taking turns as the source.
///
/// @param order    The indices, 0 to count - 1 in the list's order; receives them sorted.
/// @param spare    Room for as many.
/// @param count    How many.
/// @param context  For compare_keys.
static void merge_sort(uint32_t* order, uint32_t* spare, const size_t count, CompareContext* context) {
    uint32_t* source = order;
    uint32_t* target = spare;
    for (size_t width = 1; width < count; width *= 2) {
        for (size_t low = 0; low < count; low += 2 * width) {
            const size_t middle = low + width < count ? low + width : count;
            const size_t high = low + 2 * width < count ? low + 2 * width : count;
            size_t left = low;
            size_t right = middle;
            size_t out = low;
            while (left < middle && right < high) {
                // equal: the left one first, so equal items keep their order
                if (compare_keys(&g_keys[source[left]], &g_keys[source[right]], context) <= 0) {
                    target[out++] = source[left++];
                }
                else {
                    target[out++] = source[right++];
                }
            }
            while (left < middle) {
                target[out++] = source[left++];
            }
            while (right < high) {
                target[out++] = source[right++];
            }
        }
        uint32_t* swap = source;
        source = target;
        target = swap;
    }
    if (source != order) {
        memcpy(order, source, count * sizeof *order);
    }
}

/// Counts the neighbouring pairs of the sorted indices that the game's comparison would put the other way round, or
/// that are equal but out of their first order (a stable sort keeps it).
///
/// @param order    The sorted indices.
/// @param count    How many.
/// @param context  The game's comparison.
/// @return How many pairs are wrong.
static uint64_t count_wrong(const uint32_t* order, const size_t count, const CompareContext* context) {
    uint64_t wrong = 0;
    for (size_t i = 0; i + 1 < count; i++) {
        const int32_t order_of_pair = context->game(g_keys[order[i]].item, g_keys[order[i + 1]].item, context->pass);
        wrong += order_of_pair > 0 || (order_of_pair == 0 && order[i] > order[i + 1]);
    }
    return wrong;
}

/// Checks the comparisons' bytes and notes the model handler's.
bool wsmod_queue_sort_known() {
    if (!wsmod_game_image_matches(COMPARE_RVA, COMPARE_BYTES, sizeof COMPARE_BYTES) ||
        !wsmod_game_image_matches(MODEL_COMPARE_RVA, MODEL_COMPARE_BYTES, sizeof MODEL_COMPARE_BYTES) ||
        !wsmod_game_image_matches(MESH_COMPARE_RVA, MESH_COMPARE_BYTES, sizeof MESH_COMPARE_BYTES)) {
        return false;
    }
    g_model_compare = wsmod_game_image_rva_to_ptr(MODEL_COMPARE_RVA, 1);
    g_mesh_compare = wsmod_game_image_rva_to_ptr(MESH_COMPARE_RVA, 1);
    return g_model_compare != nullptr && g_mesh_compare != nullptr;
}

/// Reads the list into keys, sorts them and links the items again in the new order.
bool wsmod_queue_sort(void* list, const void* sorter, void* pass, WSModQueueSortStats* stats) {
    if (!g_model_compare || wsmod_game_image_rva_of(sorter) != COMPARE_RVA) {
        return false;
    }
    uint8_t** head = list;
    size_t count = 0;
    for (const uint8_t* item = *head; item; item = pointer_at(item + ITEM_NEXT)) {
        count++;
    }
    if (count > UINT32_MAX ||
        !wsmod_array_reserve((void**)&g_keys, &g_key_capacity, count, sizeof *g_keys, MINIMUM_ITEMS) ||
        !wsmod_array_reserve((void**)&g_order, &g_order_capacity, count, sizeof *g_order, MINIMUM_ITEMS) ||
        !wsmod_array_reserve((void**)&g_spare, &g_spare_capacity, count, sizeof *g_spare, MINIMUM_ITEMS)) {
        return false;
    }
    const int64_t keys_start = stats ? wsmod_clock_ticks() : 0;
    size_t index = 0;
    for (const uint8_t* item = *head; item; item = pointer_at(item + ITEM_NEXT)) {
        read_key(&g_keys[index], item);
        g_order[index] = (uint32_t)index;
        index++;
    }
    if (stats) {
        stats->key_ticks += wsmod_clock_ticks() - keys_start;
    }
    CompareContext context = {.game = (ItemCompare*)sorter, .pass = pass};
    merge_sort(g_order, g_spare, count, &context);
    g_last_count = count;
    g_last_game = context.game;
    g_last_pass = pass;

    // link them again: each item's +0x20 holds where the pointer to it is kept (the head, or the item before's +0x28)
    uint8_t** pointer_to_next = head;
    for (size_t i = 0; i < count; i++) {
        uint8_t* item = (uint8_t*)g_keys[g_order[i]].item;
        *pointer_to_next = item;
        memcpy(item + ITEM_LINK, &pointer_to_next, sizeof pointer_to_next);
        pointer_to_next = (uint8_t**)(item + ITEM_NEXT);
    }
    *pointer_to_next = nullptr;

    if (stats) {
        stats->sorts++;
        stats->items += count;
        stats->compares += context.compares;
        stats->game_compares += context.game_compares;
    }
    return true;
}

/// Checks the last sort's order with count_wrong.
void wsmod_queue_sort_check(WSModQueueSortStats* stats) {
    const CompareContext context = {.game = g_last_game, .pass = g_last_pass};
    stats->checked += g_last_count > 0 ? g_last_count - 1 : 0;
    stats->wrong += g_last_game ? count_wrong(g_order, g_last_count, &context) : 0;
}
