// model_set.c - a set of model pointers (see model_set.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_set.h"

#include <string.h>

/// The most slots added past a full set's half: kept below the slot count so a probe always ends.
static constexpr size_t MAX_COUNT = WSMOD_MODEL_SET_SLOTS / 2;

/// The slot a model's probe starts at: its address mixed (models are 16-byte aligned, so the low bits say nothing).
static size_t first_slot(const void* key) {
    const uint64_t address = (uint64_t)(uintptr_t)key >> 4;
    const uint64_t mixed = address * 0x9e3779b97f4a7c15ull;
    return (size_t)(mixed >> 40) & (WSMOD_MODEL_SET_SLOTS - 1);
}

void wsmod_model_set_clear(WSModModelSet* set) {
    set->mark++;
    if (set->mark == 0) {
        // the marks went all the way round: an old slot could look in use, so they are wiped
        memset(set->marks, 0, sizeof set->marks);
        set->mark = 1;
    }
    set->count = 0;
}

bool wsmod_model_set_add(WSModModelSet* set, const void* key, const uint32_t value) {
    if (set->mark == 0) {
        wsmod_model_set_clear(set);
    }
    size_t slot = first_slot(key);
    while (set->marks[slot] == set->mark) {
        if (set->keys[slot] == key) {
            return false;
        }
        slot = (slot + 1) & (WSMOD_MODEL_SET_SLOTS - 1);
    }
    if (set->count >= MAX_COUNT) {
        return false;
    }
    set->keys[slot] = key;
    set->values[slot] = value;
    set->marks[slot] = set->mark;
    set->count++;
    return true;
}

bool wsmod_model_set_find(const WSModModelSet* set, const void* key, uint32_t* value) {
    if (set->mark == 0) {
        return false;
    }
    size_t slot = first_slot(key);
    while (set->marks[slot] == set->mark) {
        if (set->keys[slot] == key) {
            if (value) {
                *value = set->values[slot];
            }
            return true;
        }
        slot = (slot + 1) & (WSMOD_MODEL_SET_SLOTS - 1);
    }
    return false;
}
