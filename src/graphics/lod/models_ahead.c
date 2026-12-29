// models_ahead.c - see models_ahead.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "models_ahead.h"

#include "model_sizes.h"

#include "../../platform/game/map_squares.h"
#include "../../platform/log.h"

#include <windows.h>

#include <string.h>

/// What is wider to one side than so many times its height has no picture: it would look wrong standing up.
static constexpr float MOST_TIMES_WIDER = 2.0f;

/// A model that is wanted.
typedef struct {
    uint16_t name[WSMOD_MODEL_NAME_MAX];
    uint64_t mark;
    uint32_t look;
    const WSModObjectType* type;
    float scale; ///< The largest object's that is one.
    float least; ///< With a smaller radius that has no stand-in; 0: whatever it has.
    WSModModelKind* read; ///< nullptr also if it cannot be read, or is too small.
    WSModKindFacts facts; ///< Unless it is too small.
    float radius; ///< 0 if it cannot be read.
    bool small; ///< Too small, at that scale: only its radius is known.
    bool done;
} Wanted;

static SRWLOCK g_lock = SRWLOCK_INIT; ///< Of all below.
static CONDITION_VARIABLE g_done = CONDITION_VARIABLE_INIT; ///< Woken when one was read.
/// More than nearly all squares have that are new. What there is no room for is read when it is taken.
static Wanted g_wanted[256];
static size_t g_count;
static size_t g_begun; ///< So many were given to a thread, in their order.

/// Works out what is known of a model.
///
/// @param kind  It; nullptr: it cannot be read.
/// @param type  Its type.
/// @return That. If there is nothing to draw of it, its reach says so.
static WSModKindFacts facts_of(const WSModModelKind* kind, const WSModObjectType* type) {
    WSModKindFacts facts = {.coarsest = type->solid ? WSMOD_FORM_SIMPLE : WSMOD_FORM_SMALL};
    if (!kind) {
        return facts;
    }
    const WSModModelShape* shape = &kind->shape;
    facts.coarsest = wsmod_model_kind_coarsest(kind, type);
    if (!WSMOD_FORM_ROOMS[facts.coarsest].solid &&
        (type->no_pictures || !(shape->wide < MOST_TIMES_WIDER * (shape->high - shape->low)))) {
        return facts;
    }
    for (size_t axis = 0; axis < 3; axis++) {
        facts.reach.min[axis] = shape->min[axis];
        facts.reach.max[axis] = shape->max[axis];
    }
    facts.reach.low = shape->low;
    facts.reach.high = shape->high;
    facts.reach.wide = shape->wide;
    return facts;
}

/// Reads a model that is wanted. Only one thread is at each.
///
/// @param wanted  It; what is wanted of it does not change meanwhile.
static void read_model(Wanted* wanted) {
    WSModModelKind* read = wsmod_model_kind_read(wanted->name, wanted->look);
    if (read) {
        const WSModModelReach reach = {.low = read->shape.low, .high = read->shape.high, .wide = read->shape.wide};
        wanted->radius = wsmod_stand_in_radius(&reach, 1.0f);
    }
    else if (wanted->least == 0.0f) {
        wsmod_log("lod: %ls has no stand-in: its file cannot be read or understood, or nothing is seen from outside",
                  (const wchar_t*)wanted->name);
    }
    wanted->small = wanted->radius * wanted->scale < wanted->least;
    if (wanted->small) {
        wsmod_model_kind_free(read);
        return;
    }
    wanted->facts = facts_of(read, wanted->type);
    wanted->read = read;
}

/// Notes down what is wanted.
///
/// @param name    The model's file.
/// @param place   An object that is one.
/// @param least   With a smaller radius it has no stand-in.
/// @param wanted  Receives it.
static void note(const uint16_t* name, const WSModModelPlace* place, const float least, Wanted* wanted) {
    memset(wanted, 0, sizeof *wanted);
    for (size_t i = 0; i + 1 < WSMOD_MODEL_NAME_MAX && name[i] != 0; i++) {
        wanted->name[i] = name[i];
    }
    wanted->mark = wsmod_model_mark(name);
    wanted->look = place->look;
    wanted->type = place->type;
    wanted->scale = place->scale;
    wanted->least = least;
}

/// Finds a model among those wanted. The lock is held.
///
/// @param mark  Its mark.
/// @param look  Its look.
/// @return Its place, or g_count.
static size_t find(const uint64_t mark, const uint32_t look) {
    size_t i = 0;
    while (i < g_count && !(g_wanted[i].mark == mark && g_wanted[i].look == look)) {
        i++;
    }
    return i;
}

/// Once for all objects that are one.
void wsmod_models_want(const uint16_t* name, const WSModModelPlace* place, const float least) {
    const uint64_t mark = wsmod_model_mark(name);
    AcquireSRWLockExclusive(&g_lock);
    const size_t at = find(mark, place->look);
    if (at == g_count && g_count < sizeof g_wanted / sizeof g_wanted[0]) {
        note(name, place, least, &g_wanted[at]);
        g_count++;
    }
    else if (at < g_count && at >= g_begun && place->scale > g_wanted[at].scale) {
        g_wanted[at].scale = place->scale;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

/// The next that no thread has begun with.
bool wsmod_models_read_one() {
    AcquireSRWLockExclusive(&g_lock);
    Wanted* wanted = g_begun < g_count ? &g_wanted[g_begun] : nullptr;
    if (wanted != nullptr) {
        g_begun++;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!wanted) {
        return false;
    }
    read_model(wanted);
    AcquireSRWLockExclusive(&g_lock);
    wanted->done = true;
    ReleaseSRWLockExclusive(&g_lock);
    WakeAllConditionVariable(&g_done);
    return true;
}

/// Waits only for those a helper is at.
void wsmod_models_read_wanted() {
    AcquireSRWLockExclusive(&g_lock);
    const bool several = g_count > g_begun + 1;
    ReleaseSRWLockExclusive(&g_lock);
    if (several) {
        wsmod_map_squares_more();
    }
    while (wsmod_models_read_one()) {}
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < g_count; i++) {
        while (!g_wanted[i].done) {
            SleepConditionVariableSRW(&g_done, &g_lock, INFINITE, 0);
        }
        wsmod_model_radius_note(g_wanted[i].mark, g_wanted[i].radius);
    }
    ReleaseSRWLockExclusive(&g_lock);
}

/// All that were wanted are read by now, so no other thread is at any.
WSModModelKind* wsmod_models_take(const uint16_t* name, const WSModModelPlace* place, const float least,
                                  WSModKindFacts* facts) {
    AcquireSRWLockExclusive(&g_lock);
    const size_t at = find(wsmod_model_mark(name), place->look);
    Wanted* ahead = at < g_count && g_wanted[at].done && !g_wanted[at].small ? &g_wanted[at] : nullptr;
    WSModModelKind* read = nullptr;
    if (ahead) {
        read = ahead->read;
        *facts = ahead->facts;
        ahead->read = nullptr;
        ahead->mark = 0; // whoever asks again gets one of his own
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!ahead) {
        Wanted now;
        note(name, place, least, &now);
        read_model(&now);
        wsmod_model_radius_note(now.mark, now.radius);
        read = now.read;
        *facts = now.facts;
    }
    return read;
}

/// With those nobody took.
void wsmod_models_forget() {
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < g_count; i++) {
        wsmod_model_kind_free(g_wanted[i].read);
    }
    g_count = 0;
    g_begun = 0;
    ReleaseSRWLockExclusive(&g_lock);
}
