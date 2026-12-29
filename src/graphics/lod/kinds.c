// kinds.c - see kinds.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kinds.h"

#include "kept_textures.h"
#include "model_kind.h"
#include "model_pictures.h"
#include "model_sizes.h"
#include "models_ahead.h"
#include "simple_shapes.h"

#include "../../platform/clock.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/log.h"

#include <windows.h>

#include <string.h>

/// The share of a frame's time in which kinds are put on the graphics card: one at least, as nothing else shows that it
/// takes too long.
static constexpr double FRAME_SHARE = 0.125;
/// How many kinds can wait to have their pictures drawn, with all their textures, before no more are read.
static constexpr size_t MOST_WAITING = 32;

/// Which kinds there are. Only the thread that reads uses it, but for the names: it writes them under the lock below,
/// as all threads log them.
static WSModKindList g_list;

static volatile LONG g_users[WSMOD_ALL_KINDS]; ///< How many objects there are of each kind; both threads count.
/// How high a meter is at the view distance, in thousandths of a pixel; the thread that renders sets it. As it is with
/// 600 m and a screen of 1440 lines until then.
static volatile LONG g_pixels_a_meter = 2568;
static volatile LONG g_stopped; ///< Nothing is made any more; the thread that renders sets it.

/// A kind on its way.
typedef struct {
    WSModModelKind* read; ///< Its shape is read; its textures are not.
    WSModModelKind* made; ///< It is to be put on the graphics card.
    uint32_t order; ///< When it came up: the nearest squares are read first.
    uint32_t turn; ///< Counts the kinds that had the number: what was begun for the last is dropped.
    bool outdated; ///< What there is on the graphics card is the last one's.
    bool unfinished; ///< It is not on the graphics card yet.
} OnItsWay;

static SRWLOCK g_lock = SRWLOCK_INIT;
static OnItsWay g_kinds[WSMOD_ALL_KINDS]; ///< Under the lock.
/// Under the lock: how many are made, or being made, of those that get pictures.
static size_t g_waiting;

static bool g_ready[WSMOD_ALL_KINDS]; ///< Only the thread that renders uses it.

/// Whether a kind gets pictures.
///
/// @param kind  Its number.
/// @return True if so.
static bool has_pictures(const uint32_t kind) {
    return !WSMOD_FORM_ROOMS[wsmod_form_of_kind(kind)].solid;
}

/// Whether any object around is of a kind (see WSModKindUsed).
///
/// @param kind  Its number.
/// @return True if so.
static bool is_used(const uint32_t kind) {
    return InterlockedCompareExchange(&g_users[kind], 0, 0) > 0;
}

/// Logs, once for each form, that there is no room for more kinds of it.
static void say_full() {
    static bool said[WSMOD_FORMS];
    for (WSModForm form = 0; form < WSMOD_FORMS; form++) {
        if (g_list.full[form] && !said[form]) {
            const WSModFormRoom* room = &WSMOD_FORM_ROOMS[form];
            said[form] = true;
            wsmod_log("lod: more than %u kinds are around as %s: the others have %s",
                      room->kinds - room->kept, room->name,
                      room->coarser != WSMOD_FORMS ? "coarser stand-ins" : "no stand-ins");
        }
    }
}

/// How high a meter is where stand-ins take over.
///
/// @return So many pixels.
static float pixels_a_meter() {
    return (float)InterlockedCompareExchange(&g_pixels_a_meter, 0, 0) / 1000.0f;
}

/// Which form an object is to have.
///
/// @param facts  What is known of its model.
/// @param place  The object.
/// @return It.
static WSModForm form_for(const WSModKindFacts* facts, const WSModModelPlace* place) {
    const float height = 2.0f * wsmod_stand_in_radius(&facts->reach, place->scale);
    return wsmod_form_for(height * pixels_a_meter(), place->type->detailed, facts->coarsest);
}

/// Whether there is something to draw of a model.
///
/// @param reach  How far it reaches.
/// @return True if so.
static bool shows(const WSModModelReach* reach) {
    return reach->high > reach->low;
}

/// Gives a number to a kind that was read, for the helpers to go on with.
///
/// @param kind   The number.
/// @param name   The model's file.
/// @param look   Its look.
/// @param facts  What is known of it.
/// @param read   It; nullptr: there is nothing to draw of it.
static void put_kind(const uint32_t kind, const uint16_t* name, const uint32_t look, const WSModKindFacts* facts,
                     WSModModelKind* read) {
    OnItsWay* way = &g_kinds[kind];
    AcquireSRWLockExclusive(&g_lock);
    wsmod_kind_list_put(&g_list, kind, name, look, facts);
    wsmod_model_kind_free(way->read);
    way->read = read;
    way->order = g_list.asked;
    way->turn++;
    if (way->made && has_pictures(kind)) {
        g_waiting--;
    }
    wsmod_model_kind_free(way->made);
    way->made = nullptr;
    way->outdated = true;
    way->unfinished = read != nullptr;
    ReleaseSRWLockExclusive(&g_lock);
}

/// The least radius objects of a type have that have a stand-in.
///
/// @param type  The type.
/// @return It, in meters; 0: whatever they have.
static float least_radius(const WSModObjectType* type) {
    return type->least_pixels / 2.0f / pixels_a_meter();
}

/// Whether an object is too small for its type, as far as is known.
///
/// @param name   Its model's file.
/// @param place  The object.
/// @return True if so.
static bool too_small(const uint16_t* name, const WSModModelPlace* place) {
    const float least = least_radius(place->type);
    float radius;
    return least > 0.0f && wsmod_model_radius(wsmod_model_mark(name), &radius) && radius * place->scale < least;
}

/// Whether there is room for another model of a type. Without any a model is not read again for each of its objects.
///
/// @param type  The type.
/// @return True if so.
static bool has_room(const WSModObjectType* type) {
    const WSModForm usual = type->solid ? WSMOD_FORM_SIMPLE : WSMOD_FORM_SMALL;
    return wsmod_kind_list_room(&g_list, usual, is_used) != WSMOD_NO_KIND;
}

/// Finds the kind an object is of; reads its model if it is new.
///
/// @param name   Its file.
/// @param place  The object.
/// @return Its number, or WSMOD_NO_KIND if there is no room for it, or it is too small.
static uint32_t find_kind(const uint16_t* name, const WSModModelPlace* place) {
    if (too_small(name, place)) {
        return WSMOD_NO_KIND;
    }
    const WSModKindsFound found = wsmod_kind_list_find(&g_list, name, place->look);
    if (found.any != WSMOD_NO_KIND && !shows(&g_list.facts[found.any].reach)) {
        return found.any;
    }
    WSModModelKind* read = nullptr;
    WSModKindFacts facts;
    if (found.any != WSMOD_NO_KIND) {
        facts = g_list.facts[found.any];
    }
    else {
        if (!has_room(place->type)) {
            return WSMOD_NO_KIND;
        }
        read = wsmod_models_take(name, place, least_radius(place->type), &facts);
        if (too_small(name, place)) {
            return WSMOD_NO_KIND; // that is known now
        }
    }
    bool is_new;
    const uint32_t kind = wsmod_kind_list_choose(&g_list, &found, form_for(&facts, place), facts.coarsest, is_used,
                                                 &is_new);
    if (is_new && wsmod_form_of_kind(kind) < facts.coarsest) {
        // there was no room but in a form it cannot have: remembered, or it would be read for each of its objects
        wsmod_log("lod: %ls has no stand-in: there is no room for it", (const wchar_t*)name);
        memset(&facts.reach, 0, sizeof facts.reach);
    }
    if (is_new && !read && shows(&facts.reach)) {
        read = wsmod_model_kind_read(name, place->look); // it is there in another form
    }
    if (!is_new || !shows(&facts.reach)) {
        wsmod_model_kind_free(read);
        read = nullptr;
    }
    if (is_new) {
        put_kind(kind, name, place->look, &facts, read);
    }
    return kind;
}

/// If it is new and there is room for it.
void wsmod_kind_announce(const uint16_t* name, const WSModModelPlace* place) {
    if (!too_small(name, place) && wsmod_kind_list_find(&g_list, name, place->look).any == WSMOD_NO_KIND &&
        has_room(place->type)) {
        wsmod_models_want(name, place, least_radius(place->type));
    }
}

/// Counted as an object's if there is something to draw.
uint32_t wsmod_kind_for(const uint16_t* name, const WSModModelPlace* place, WSModModelReach* reach) {
    const uint32_t kind = find_kind(name, place);
    say_full();
    if (kind == WSMOD_NO_KIND || !shows(&g_list.facts[kind].reach)) {
        return WSMOD_NO_KIND;
    }
    *reach = g_list.facts[kind].reach;
    if (InterlockedIncrement(&g_users[kind]) == 1) {
        wsmod_map_squares_more(); // it may be on its way: nobody goes on with a kind that is not used
    }
    return kind;
}

/// Its number can go to another once it has no object.
void wsmod_kind_leave(const uint32_t kind) {
    InterlockedDecrement(&g_users[kind]);
}

/// Kept: there is no way back.
void wsmod_kinds_stop() {
    InterlockedExchange(&g_stopped, 1);
}

/// Takes the kind that has waited longest for its textures. One that no object has is left: its world is gone, or its
/// square. If many wait to have their pictures drawn, no more of those are taken until some are.
///
/// @param kind  Receives its number.
/// @param turn  And which of those that had it this is.
/// @return It, or nullptr if there is none.
static WSModModelKind* take_read(uint32_t* kind, uint32_t* turn) {
    WSModModelKind* read = nullptr;
    *kind = WSMOD_NO_KIND;
    AcquireSRWLockExclusive(&g_lock);
    const bool pictures = g_waiting < MOST_WAITING;
    for (uint32_t i = 0; i < WSMOD_ALL_KINDS; i++) {
        if (!g_kinds[i].read) {
            continue;
        }
        const bool waited_longer = *kind == WSMOD_NO_KIND || g_kinds[i].order < g_kinds[*kind].order;
        const bool can_go_on = pictures || !has_pictures(i);
        if (waited_longer && can_go_on && is_used(i)) {
            *kind = i;
        }
    }
    if (*kind != WSMOD_NO_KIND) {
        OnItsWay* way = &g_kinds[*kind];
        read = way->read;
        way->read = nullptr;
        *turn = way->turn;
        g_waiting += has_pictures(*kind);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return read;
}

/// Each thread another kind. The models of a square that is being read come first: that waits for them.
bool wsmod_kinds_go_on() {
    if (wsmod_models_read_one()) {
        return true;
    }
    uint32_t kind;
    uint32_t turn = 0;
    WSModModelKind* read = InterlockedCompareExchange(&g_stopped, 0, 0) == 0 ? take_read(&kind, &turn) : nullptr;
    if (!read) {
        return false;
    }
    const bool made = wsmod_model_kind_make(read, wsmod_form_of_kind(kind));
    AcquireSRWLockExclusive(&g_lock);
    OnItsWay* way = &g_kinds[kind];
    const bool still = way->turn == turn;
    if (still && !made) {
        wsmod_log("lod: %ls has no stand-in: it cannot be made simple", (const wchar_t*)g_list.names[kind]);
    }
    if (still) {
        way->made = read;
    }
    else {
        g_waiting -= has_pictures(kind); // another has its number now
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!still) {
        wsmod_model_kind_free(read);
    }
    return true;
}

/// Logs, once, what every object around has.
static void say_all() {
    static bool said;
    LONG objects = 0;
    size_t kinds[WSMOD_FORMS] = {};
    for (uint32_t i = 0; i < WSMOD_ALL_KINDS && !said; i++) {
        objects += InterlockedCompareExchange(&g_users[i], 0, 0);
        kinds[wsmod_form_of_kind(i)] += is_used(i);
    }
    if (objects > 0) {
        said = true;
        wsmod_log("lod: %ld objects around have stand-ins: %zu kinds as pictures, %zu as large ones, %zu as small "
                  "ones, %zu as simple shapes, %zu as fine ones, %zu as the finest (a meter is %.2f pixels "
                  "high at the view distance)", objects, kinds[WSMOD_FORM_PICTURE], kinds[WSMOD_FORM_LARGE],
                  kinds[WSMOD_FORM_SMALL], kinds[WSMOD_FORM_SIMPLE], kinds[WSMOD_FORM_FINE],
                  kinds[WSMOD_FORM_FINEST], (double)InterlockedCompareExchange(&g_pixels_a_meter, 0, 0) / 1000.0);
    }
}

/// If it is because all is there.
void wsmod_kinds_rest() {
    if (!wsmod_kinds_loading()) {
        wsmod_kept_textures_forget();
        say_all();
    }
}

/// Puts a kind on the graphics card.
///
/// @param kind  Its number.
/// @param made  It.
/// @return False if there is nothing to draw of it.
static bool finish(const uint32_t kind, const WSModModelKind* made) {
    const WSModFormRoom* room = &WSMOD_FORM_ROOMS[wsmod_form_of_kind(kind)];
    const uint32_t first = wsmod_first_slot(kind);
    if (!room->solid) {
        return wsmod_model_pictures_draw(first, room->across, made);
    }
    if (made->simple) {
        wsmod_simple_shapes_put(first, made->simple, room->slots);
    }
    return made->simple != nullptr;
}

/// Takes the next kind that is to be put on the graphics card.
///
/// @param kind  From this number on; receives the kind's.
/// @param turn  Receives which of those that had it this is.
/// @return It, or nullptr if there is none.
static WSModModelKind* take_made(uint32_t* kind, uint32_t* turn) {
    WSModModelKind* made = nullptr;
    AcquireSRWLockExclusive(&g_lock);
    while (*kind < WSMOD_ALL_KINDS && !g_kinds[*kind].made) {
        (*kind)++;
    }
    if (*kind < WSMOD_ALL_KINDS) {
        made = g_kinds[*kind].made;
        *turn = g_kinds[*kind].turn;
        g_kinds[*kind].made = nullptr;
        g_waiting -= has_pictures(*kind);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return made;
}

/// Forgets what there is of numbers that other kinds have now.
static void forget_outdated() {
    AcquireSRWLockExclusive(&g_lock);
    for (uint32_t i = 0; i < WSMOD_ALL_KINDS; i++) {
        if (g_kinds[i].outdated) {
            g_kinds[i].outdated = false;
            g_ready[i] = false;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

/// Marks a kind as finished. If another got its number meanwhile, that one is not. It can be so new itself that what
/// the last one left was not forgotten yet: that is done with it.
///
/// @param kind   Its number.
/// @param turn   Which of those that had it.
/// @param ready  Whether there is something to draw of it.
static void set_finished(const uint32_t kind, const uint32_t turn, const bool ready) {
    AcquireSRWLockExclusive(&g_lock);
    if (g_kinds[kind].turn == turn) {
        g_kinds[kind].unfinished = false;
        g_kinds[kind].outdated = false;
        g_ready[kind] = ready;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

/// As many as fit into their share of the frame's time, by that of the last.
void wsmod_kinds_frame(const float pixels_a_meter) {
    static int64_t last;
    const int64_t begun = wsmod_clock_ticks();
    const double share_ms = wsmod_clock_ms(begun - last) * FRAME_SHARE;
    last = begun;
    if (pixels_a_meter > 0.0f) {
        InterlockedExchange(&g_pixels_a_meter, (LONG)(pixels_a_meter * 1000.0f));
    }
    forget_outdated();
    bool any = false;
    uint32_t kind = 0;
    do {
        uint32_t turn = 0;
        WSModModelKind* made = take_made(&kind, &turn);
        if (!made) {
            break;
        }
        any = true;
        set_finished(kind, turn, finish(kind, made));
        wsmod_model_kind_free(made);
    }
    while (wsmod_clock_ms(wsmod_clock_ticks() - begun) < share_ms);
    if (any) {
        wsmod_map_squares_more(); // there is room for more
    }
}

/// Those that no object has are not waited for: nobody goes on with them.
bool wsmod_kinds_loading() {
    bool any = false;
    AcquireSRWLockExclusive(&g_lock);
    for (uint32_t i = 0; i < WSMOD_ALL_KINDS && !any; i++) {
        any = g_kinds[i].unfinished && is_used(i);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return any;
}

/// Until the first that is not.
bool wsmod_kinds_finished(const WSModStandIn* objects, const size_t count) {
    bool finished = true;
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < count && finished; i++) {
        finished = !g_kinds[objects[i].kind].unfinished;
    }
    ReleaseSRWLockExclusive(&g_lock);
    return finished;
}

/// As of the last frame.
const bool* wsmod_kinds_ready() {
    return g_ready;
}
