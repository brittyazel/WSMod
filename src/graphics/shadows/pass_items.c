// pass_items.c - the walk over the chain, and its changes (see pass_items.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pass_items.h"

#include "../../platform/game/render_sort.h"
#include "../../utils/fields.h"

#include <string.h>

/// Where a model keeps the one it is attached to (a pointer; nullptr for a body).
static constexpr size_t MODEL_PARENT = 0x4c0;
/// How far up it is followed (2 is the most seen).
static constexpr int DEEPEST = 8;
/// Where a handler keeps its renderer.
static constexpr size_t HANDLER_RENDERER = 0x10;

/// The wanted model an item's model is, or is attached to.
///
/// @param items  The wanted models.
/// @param model  The item's model.
/// @return It, or nullptr.
static const WSModPassItemsModel* wanted(const WSModPassItems* items, const uint8_t* model) {
    for (int depth = 0; depth < DEEPEST && model; depth++) {
        const uint8_t* parent = wsmod_pointer_at(model + MODEL_PARENT);
        if (!parent) {
            break;
        }
        model = parent;
    }
    for (size_t i = 0; i < items->model_count; i++) {
        if (items->models[i].model == model) {
            return &items->models[i];
        }
    }
    return nullptr;
}

/// One walk along the chain.
void wsmod_pass_items_take(WSModPassItems* items, uint8_t* const* head, const uint32_t mask, const void* draw) {
    items->item_count = 0;
    items->full = false;
    items->renderer = nullptr;
    uint8_t* first_renderer = nullptr;
    for (uint8_t* item = *head; item; item = wsmod_pointer_at(item + WSMOD_RENDER_ITEM_NEXT)) {
        uint32_t item_mask;
        memcpy(&item_mask, item + WSMOD_RENDER_ITEM_MASK, sizeof item_mask);
        if ((item_mask & mask) == 0) {
            continue;
        }
        const uint8_t* handler = wsmod_pointer_at(item + WSMOD_RENDER_ITEM_HANDLER);
        const uint8_t* methods = wsmod_pointer_at(handler);
        if (wsmod_pointer_at(methods + WSMOD_RENDER_HANDLER_DRAW_SLOT * sizeof(void*)) != draw) {
            continue;
        }
        const WSModPassItemsModel* model = wanted(items, wsmod_pointer_at(item + WSMOD_RENDER_ITEM_MODEL));
        uint8_t* renderer = wsmod_pointer_at(handler + HANDLER_RENDERER);
        first_renderer = first_renderer ? first_renderer : renderer;
        if (!model || !renderer || (items->renderer && renderer != items->renderer)) {
            continue;
        }
        if (items->item_count == WSMOD_PASS_ITEMS_MAX) {
            items->full = true;
            break;
        }
        items->renderer = renderer;
        items->items[items->item_count] = item;
        items->masks[items->item_count] = item_mask;
        items->item_count++;
        if (model->only_later) {
            constexpr uint32_t none = 0;
            memcpy(item + WSMOD_RENDER_ITEM_MASK, &none, sizeof none);
        }
    }
    items->renderer = items->renderer ? items->renderer : first_renderer;
}

/// Writes the masks back.
///
/// @param items  The items.
static void give_masks_back(const WSModPassItems* items) {
    for (size_t i = 0; i < items->item_count; i++) {
        memcpy(items->items[i] + WSMOD_RENDER_ITEM_MASK, &items->masks[i], sizeof items->masks[i]);
    }
}

/// The masks, and no items.
void wsmod_pass_items_give_back(WSModPassItems* items) {
    give_masks_back(items);
    items->item_count = 0;
}

/// The masks first, then each item linked to the next noted one. (The runner follows the next item only.)
void wsmod_pass_items_only(WSModPassItems* items, uint8_t** head) {
    items->first = *head;
    give_masks_back(items);
    for (size_t i = 0; i < items->item_count; i++) {
        const uint8_t* item = items->items[i];
        items->nexts[i] = wsmod_pointer_at(item + WSMOD_RENDER_ITEM_NEXT);
        items->links[i] = wsmod_pointer_at(item + WSMOD_RENDER_ITEM_LINK);
    }
    for (size_t i = 0; i < items->item_count; i++) {
        const uint8_t* next = i + 1 < items->item_count ? items->items[i + 1] : nullptr;
        wsmod_set_pointer_at(items->items[i] + WSMOD_RENDER_ITEM_NEXT, next);
    }
    *head = items->item_count ? items->items[0] : nullptr;
}

/// Each item's next and link, and the first.
void wsmod_pass_items_put_back(WSModPassItems* items, uint8_t** head) {
    for (size_t i = 0; i < items->item_count; i++) {
        wsmod_set_pointer_at(items->items[i] + WSMOD_RENDER_ITEM_NEXT, items->nexts[i]);
        wsmod_set_pointer_at(items->items[i] + WSMOD_RENDER_ITEM_LINK, items->links[i]);
    }
    *head = items->first;
    items->item_count = 0;
}
