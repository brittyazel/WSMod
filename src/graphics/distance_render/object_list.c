// object_list.c - see object_list.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_list.h"

#include "late_squares.h"
#include "object_reach.h"

#include "../../platform/clock.h"
#include "../../platform/game/game_setting.h"
#include "../../platform/game/image.h"
#include "../../platform/game/object_solid.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/square_layout.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <string.h>

/// FUN_140359e70: lists the squares within the view distance, and readies them and those just behind it (main thread).
///
/// @param scene  The scene.
typedef void ListSquares(uint8_t* scene);
static constexpr uint32_t LIST_SQUARES_RVA = 0x359e70;
#define LIST_SQUARES "40 57 41 54 41 56 48 81 EC 90 00 00 00 48 8D B9 20 09 00 00"

/// Where FUN_1403640d0 begins to work out how solid a thing is, with the thing in rbx, the scene in rdi and the stack
/// aligned: `ucomiss xmm10, [rdi + 0x52c]; je`, where it looks whether sizes count...
static constexpr uint32_t SOLIDITY_RVA = 0x36462f;
#define SOLIDITY "44 0F 2E 97 2C 05 00 00 0F 84 92 00 00 00"
/// ...and where it has: `maxss xmm3, xmm2; comiss xmm3, xmm10; jbe`, with 0 in xmm10. The thing's own solidity in xmm5
/// and xmm6 is held to xmm3 after that.
static constexpr uint32_t SOLID_RVA = 0x364720;
#define SOLID "F3 0F 5F DA 41 0F 2F DA 76 38 48 8B 4B 30"

/// What a scene has where: the view distance; which kind of view is drawn (1: the camera's); how large a metre is on
/// the screen; and whether sizes there count (0: no, the shadow map's view).
static constexpr size_t SCENE_VIEW_DISTANCE = 0x88;
static constexpr size_t SCENE_VIEW = 0x1818;
static constexpr int32_t CAMERA_VIEW = 1;
static constexpr size_t SCENE_SCALE = 0x514;
static constexpr size_t SCENE_BY_SIZE = 0x52c;
/// Its first listed square; its first listed thing; and whether squares hide things that stand low behind them (0: no).
static constexpr size_t SCENE_SQUARES = 0x920;
static constexpr size_t SCENE_THINGS = 0x13c0;
static constexpr size_t SCENE_HIDDEN_BY_GROUND = 0x354;
/// Its loaded squares: the first column and row and those after the last (four int32_t), how many columns and rows the
/// table has (two), and the table: a pointer for each square, that of a column and row at their remainders.
static constexpr size_t SCENE_LOADED = 0x88c;
static constexpr size_t SCENE_TABLE_SIZE = 0x89c;
static constexpr size_t SCENE_TABLE = 0x8e0;
/// Its first square that is not finished: not all that stands on it is loaded.
static constexpr size_t SCENE_LATE_SQUARES = 0x8f8;

/// A square: its box; what a thing's top must reach to be seen over the ground (the least, and how much a metre above
/// and below the camera counts); where the list has the link to it, and its link to the next; its column and row; and
/// where the list of those not finished has the link to it (nullptr: it is finished), and its link to the next.
static constexpr size_t SQUARE_MIN = 0x100;
static constexpr size_t SQUARE_MAX = 0x110;
static constexpr size_t SQUARE_SEEN_FROM = 0x510;
static constexpr size_t SQUARE_ABOVE = 0x514;
static constexpr size_t SQUARE_BELOW = 0x518;
static constexpr size_t SQUARE_LISTED_BY = 0x588;
static constexpr size_t SQUARE_NEXT = 0x590;
static constexpr size_t SQUARE_COLUMN = 0x08;
static constexpr size_t SQUARE_ROW = 0x0c;
static constexpr size_t SQUARE_LATE_BY = 0x5b8;
static constexpr size_t SQUARE_NEXT_LATE = 0x5c0;

/// A thing: its own solidity, in two; the sphere around it; its box; the top of the box things are in view by; whether
/// it is out of doors (0: no); and its links as a square's.
static constexpr size_t THING_SOLID = 0x70;
static constexpr size_t THING_SOLID_TOO = 0x78;
static constexpr size_t THING_TOP = 0x284;
static constexpr size_t THING_CENTRE = 0x290;
static constexpr size_t THING_RADIUS = 0x2a0;
static constexpr size_t THING_MIN = 0x2b0;
static constexpr size_t THING_MAX = 0x2c0;
static constexpr size_t THING_OUT_OF_DOORS = 0x418;
static constexpr size_t THING_LISTED_BY = 0x4d0;
static constexpr size_t THING_NEXT = 0x4d8;

/// The game's setting for the size things are left out at, and the two numbers it is multiplied by for the size they
/// are gone at.
static constexpr uint32_t LEAST_SIZE_RVA = 0xc43f00;
#define LEAST_SIZE_NAME u"world.propScreenHeightPercentMin"
static constexpr float PER_PERCENT = 0.01f * 0.75f;

/// How far behind the view distance squares are gone through for parts of what is within it: the game has one more
/// square each way loaded than it draws.
static constexpr float LIST_MORE_M = 32.0f;
/// Smaller things than this are not looked for there.
static constexpr float LEAST_PART_RADIUS_M = 3.0f;
/// How far what is looked for there may stand out from its square.
static constexpr float STANDS_OUT_M = 64.0f;
/// A thing wider than this many squares is not looked up: it is the landscape's.
static constexpr int32_t MOST_SQUARES = 12;
/// How many things are looked up in a frame at most: each goes through all that stands around it.
static constexpr unsigned MOST_LOOKED_UP = 24;
/// A thing that is further from where it was looked up is looked up again.
static constexpr float SAME_PLACE_M = 4.0f;

static ListSquares list_squares_detour;
static ListSquares* g_real_list_squares;

static const WSModGameSetting* g_least_size;

/// Written between frames, and read by the job that lists things, which each frame waits for.
static WSModViewpoints g_views;
static WSModReach g_reach;
static const uint8_t* g_scene; ///< nullptr: nothing is changed.
static bool g_installed;
/// The squares just behind the view distance: written on the main thread as they are listed, and gone through by the
/// job that lists things for the same view. Empty in between, as squares are let go then.
static const uint8_t* g_squares_behind[1024];
static size_t g_behind_count;
/// The squares that were not finished when they were last listed. Only the main thread uses these.
static WSModLateSquares g_late;

/// What a thing is part of, as it was looked up. Only the job that lists things uses these. The thing is never read
/// through this: another may be in its place by now.
typedef struct {
    const uint8_t* thing;
    uint64_t loaded; ///< The first column and row that were loaded: with others there may be more around it.
    uint32_t used; ///< The frame it was last asked for in.
    float centre[3];
    float radius;
    WSModBody whole;
} KnownThing;

static constexpr size_t KNOWN_THINGS = 4096; ///< A power of 2.
static constexpr size_t KNOWN_TRIES = 8;
static KnownThing g_known[KNOWN_THINGS];
static uint32_t g_frame;
static unsigned g_looked_up; ///< In this frame.

/// Where the game's code goes on: with its own way, and with how solid the thing is.
__attribute__((used)) static void* g_games_way;
__attribute__((used)) static void* g_solid;

/// What the hook jumps to from the middle of a function, so it has no return address and no unwind information. Of the
/// registers a call may change only xmm5 is still needed there: the game's code has just made calls, and reads the
/// others again.
void object_list_thunk();
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".globl object_list_thunk\n"
    ".def object_list_thunk; .scl 2; .type 32; .endef\n"
    "object_list_thunk:\n"
    "    subq $48, %rsp\n"
    "    movaps %xmm5, 32(%rsp)\n"
    "    movq %rbx, %rcx\n"
    "    movq %rdi, %rdx\n"
    "    call object_list_solidity\n"
    "    movaps 32(%rsp), %xmm5\n"
    "    addq $48, %rsp\n"
    "    xorps %xmm3, %xmm3\n"
    "    comiss %xmm3, %xmm0\n"
    "    jb 1f\n"
    "    movaps %xmm0, %xmm2\n"
    "    jmp *g_solid(%rip)\n"
    "1:\n"
    "    jmp *g_games_way(%rip)\n"
);

/// Reads a number of the game's.
///
/// @param object  The object.
/// @param at      Where in it.
/// @return It.
static float number_at(const uint8_t* object, const size_t at) {
    float number;
    memcpy(&number, object + at, sizeof number);
    return number;
}

/// Reads a whole number of the game's.
///
/// @param object  The object.
/// @param at      Where in it.
/// @return It.
static int32_t count_at(const uint8_t* object, const size_t at) {
    int32_t count;
    memcpy(&count, object + at, sizeof count);
    return count;
}

/// Reads the room a thing takes.
///
/// @param thing  The thing.
/// @param body   Receives it.
static void read_body(const uint8_t* thing, WSModBody* body) {
    memcpy(body->min, thing + THING_MIN, sizeof body->min);
    memcpy(body->max, thing + THING_MAX, sizeof body->max);
    memcpy(body->centre, thing + THING_CENTRE, sizeof body->centre);
    body->radius = number_at(thing, THING_RADIUS);
}

/// Finds a loaded square.
///
/// @param scene   The scene.
/// @param column  Its column.
/// @param row     And row.
/// @return It, or nullptr if it is not loaded, or not ready.
static const uint8_t* find_square(const uint8_t* scene, const int32_t column, const int32_t row) {
    int32_t loaded[4];
    int32_t size[2];
    memcpy(loaded, scene + SCENE_LOADED, sizeof loaded);
    memcpy(size, scene + SCENE_TABLE_SIZE, sizeof size);
    const uint8_t* table = wsmod_pointer_at(scene + SCENE_TABLE);
    if (!table || size[0] <= 0 || size[1] <= 0 || column < 0 || row < 0 || column < loaded[0] || row < loaded[1] ||
        column >= loaded[2] || row >= loaded[3]) {
        return nullptr;
    }
    const size_t index = (size_t)(row % size[1]) * (size_t)size[0] + (size_t)(column % size[0]);
    const uint8_t* square = wsmod_pointer_at(table + index * sizeof(void*));
    return square && !wsmod_pointer_at(square + SQUARE_LATE_BY) ? square : nullptr;
}

/// The first of a square's links to the things on it.
///
/// @param square  The square.
/// @return It, or nullptr.
static const uint8_t* first_link(const uint8_t* square) {
    const uint8_t* lists = wsmod_pointer_at(square + WSMOD_SQUARE_LISTS);
    return lists ? wsmod_pointer_at(lists + WSMOD_LISTS_PROPS) : nullptr;
}

/// Goes through what stands around a thing for the largest that it is part of.
///
/// @param scene  The scene.
/// @param thing  The thing.
/// @param body   The room it takes.
/// @param whole  Receives that of what it is part of, or its own.
static void look_up(const uint8_t* scene, const uint8_t* thing, const WSModBody* body, WSModBody* whole) {
    *whole = *body;
    const int32_t west = (int32_t)(body->min[0] / WSMOD_GROUND_SQUARE_M + (float)WSMOD_GROUND_MIDDLE);
    const int32_t east = (int32_t)(body->max[0] / WSMOD_GROUND_SQUARE_M + (float)WSMOD_GROUND_MIDDLE);
    const int32_t north = (int32_t)(body->min[2] / WSMOD_GROUND_SQUARE_M + (float)WSMOD_GROUND_MIDDLE);
    const int32_t south = (int32_t)(body->max[2] / WSMOD_GROUND_SQUARE_M + (float)WSMOD_GROUND_MIDDLE);
    if (east - west >= MOST_SQUARES || south - north >= MOST_SQUARES) {
        return;
    }
    for (int32_t row = north; row <= south; row++) {
        for (int32_t column = west; column <= east; column++) {
            const uint8_t* square = find_square(scene, column, row);
            const uint8_t* link = square ? first_link(square) : nullptr;
            for (; link; link = wsmod_pointer_at(link + WSMOD_LINK_NEXT)) {
                const uint8_t* other = wsmod_pointer_at(link + WSMOD_LINK_PROP);
                if (!other || other == thing || number_at(other, THING_RADIUS) <= whole->radius ||
                    (number_at(other, THING_SOLID) == 0.0f && number_at(other, THING_SOLID_TOO) == 0.0f)) {
                    continue;
                }
                WSModBody others;
                read_body(other, &others);
                if (wsmod_reach_is_part(body, &others)) {
                    *whole = others;
                }
            }
        }
    }
}

/// Finds a thing among those looked up, or a place for it.
///
/// @param thing  The thing.
/// @return Its place; another's, the one longest not asked for of those it can have, if it has none.
static KnownThing* find_known(const uint8_t* thing) {
    const uint64_t mixed = ((uint64_t)(uintptr_t)thing >> 4) * 0x9e3779b97f4a7c15;
    const size_t first = (size_t)(mixed >> 40);
    KnownThing* oldest = &g_known[first % KNOWN_THINGS];
    for (size_t i = 0; i < KNOWN_TRIES; i++) {
        KnownThing* known = &g_known[(first + i) % KNOWN_THINGS];
        if (known->thing == thing) {
            return known;
        }
        if (g_frame - known->used > g_frame - oldest->used) {
            oldest = known;
        }
    }
    return oldest;
}

/// Finds what a thing is part of. It is looked up once, and again when other squares are loaded.
///
/// @param scene  The scene.
/// @param thing  The thing.
/// @param body   The room it takes.
/// @return The room of what it is part of, or its own.
static const WSModBody* find_whole(const uint8_t* scene, const uint8_t* thing, const WSModBody* body) {
    uint64_t loaded;
    memcpy(&loaded, scene + SCENE_LOADED, sizeof loaded);
    KnownThing* known = find_known(thing);
    const float x = known->centre[0] - body->centre[0];
    const float y = known->centre[1] - body->centre[1];
    const float z = known->centre[2] - body->centre[2];
    const bool same = known->thing == thing && known->radius == body->radius &&
                      x * x + y * y + z * z < SAME_PLACE_M * SAME_PLACE_M;
    if ((!same || known->loaded != loaded) && g_looked_up < MOST_LOOKED_UP) {
        g_looked_up++;
        look_up(scene, thing, body, &known->whole);
        known->thing = thing;
        known->loaded = loaded;
        memcpy(known->centre, body->centre, sizeof known->centre);
        known->radius = body->radius;
    }
    else if (!same) {
        return body; // in a later frame
    }
    known->used = g_frame;
    return &known->whole;
}

/// How solid a thing is.
///
/// @param scene  The scene.
/// @param thing  The thing.
/// @return From 0, out of reach, to 1.
static float solidity(const uint8_t* scene, const uint8_t* thing) {
    WSModBody body;
    read_body(thing, &body);
    if (wsmod_reach_is_near(&g_reach, &g_views, &body)) {
        return 1.0f;
    }
    return wsmod_reach_solid(&g_reach, &g_views, find_whole(scene, thing, &body));
}

/// Whether what is listed now is the camera's view of the world, and this is on.
///
/// @param scene  The scene that is listed for.
/// @return True if so.
static bool is_ours(const uint8_t* scene) {
    return scene == g_scene && count_at(scene, SCENE_VIEW) == CAMERA_VIEW;
}

/// What object_list_thunk calls: how solid a thing is.
///
/// @param thing  The thing.
/// @param scene  The scene it is listed for.
/// @return It, or below 0 to have the game work it out.
float object_list_solidity(const uint8_t* thing, const uint8_t* scene);

/// See above. In the sun's shadow map a thing is whole as long as it is listed: the game took it out where it is gone for
/// the camera, and the shadow of a rock that floats high over the land went from all around the player with one step.
/// (What casts no shadow that shows is not listed: occlusion_cull.)
__attribute__((used)) float object_list_solidity(const uint8_t* thing, const uint8_t* scene) {
    if (scene == g_scene && wsmod_scene_view_shadow_camera(scene)) {
        return 1.0f;
    }
    return is_ours(scene) ? solidity(scene, thing) : -1.0f;
}

/// Whether a square, and what may stand out from it, is outside the view.
///
/// @param scene   The scene.
/// @param square  The square.
/// @return True if all of it is.
static bool out_of_view(const uint8_t* scene, const uint8_t* square) {
    float planes[6][4];
    float min[3];
    float max[3];
    memcpy(planes, scene + WSMOD_SCENE_PLANES, sizeof planes);
    memcpy(min, square + SQUARE_MIN, sizeof min);
    memcpy(max, square + SQUARE_MAX, sizeof max);
    for (size_t i = 0; i < 6; i++) {
        float nearest = planes[i][3];
        for (size_t j = 0; j < 3; j++) {
            const float corner = planes[i][j] > 0.0f ? min[j] - STANDS_OUT_M : max[j] + STANDS_OUT_M;
            nearest += planes[i][j] * corner;
        }
        if (nearest > 0.0f) {
            return true;
        }
    }
    return false;
}

/// Whether the ground hides a thing on a square, as FUN_1403640d0 has it.
///
/// @param scene   The scene.
/// @param square  The square.
/// @param thing   The thing.
/// @return True if so.
static bool behind_ground(const uint8_t* scene, const uint8_t* square, const uint8_t* thing) {
    if (count_at(scene, SCENE_HIDDEN_BY_GROUND) == 0) {
        return false;
    }
    const float above = number_at(thing, THING_TOP) - number_at(scene, WSMOD_SCENE_EYE + sizeof(float));
    const float counts = number_at(square, above <= 0.0f ? SQUARE_BELOW : SQUARE_ABOVE);
    return above * counts < number_at(square, SQUARE_SEEN_FROM);
}

/// Puts a thing or a square at the head of a list, or takes it off one: the links are the same.
///
/// @param head  The list's first link.
/// @param item  What to put there.
/// @param by    Where it has what links to it.
/// @param next  And its link to the next.
static void put_first(uint8_t* head, uint8_t* item, const size_t by, const size_t next) {
    uint8_t* second = wsmod_pointer_at(head);
    wsmod_set_pointer_at(item + by, head);
    wsmod_set_pointer_at(item + next, second);
    wsmod_set_pointer_at(head, item);
    if (second) {
        wsmod_set_pointer_at(second + by, item + next);
    }
}

/// Takes a square off the list.
///
/// @param square  The square.
static void take_off(uint8_t* square) {
    uint8_t* link = wsmod_pointer_at(square + SQUARE_LISTED_BY);
    uint8_t* next = wsmod_pointer_at(square + SQUARE_NEXT);
    if (link) {
        wsmod_set_pointer_at(link, next);
    }
    if (next) {
        wsmod_set_pointer_at(next + SQUARE_LISTED_BY, link);
    }
    wsmod_set_pointer_at(square + SQUARE_LISTED_BY, nullptr);
    wsmod_set_pointer_at(square + SQUARE_NEXT, nullptr);
}

/// Before the game lists the things in a view: adds, from the squares just behind the view distance, the parts of what
/// is within it. The game then leaves out what the view does not show, as it does with the others.
///
/// @param scene  The scene.
static void add_parts_behind(uint8_t* scene) {
    if (!is_ours(scene)) {
        return;
    }
    g_frame++;
    g_looked_up = 0;
    for (size_t i = 0; i < g_behind_count; i++) {
        const uint8_t* square = g_squares_behind[i];
        if (out_of_view(scene, square)) {
            continue;
        }
        for (const uint8_t* link = first_link(square); link; link = wsmod_pointer_at(link + WSMOD_LINK_NEXT)) {
            uint8_t* thing = wsmod_pointer_at(link + WSMOD_LINK_PROP);
            if (thing && number_at(thing, THING_RADIUS) >= LEAST_PART_RADIUS_M &&
                !wsmod_pointer_at(thing + THING_LISTED_BY) && count_at(thing, THING_OUT_OF_DOORS) != 0 &&
                !behind_ground(scene, square, thing) && solidity(scene, thing) > 0.0f) {
                put_first(scene + SCENE_THINGS, thing, THING_LISTED_BY, THING_NEXT);
            }
        }
    }
    g_behind_count = 0;
}

/// Notes the squares that are not finished, right after the game has finished what it could.
///
/// @param scene  The scene.
static void note_late(const uint8_t* scene) {
    wsmod_late_squares_clear(&g_late);
    const uint8_t* square = wsmod_pointer_at(scene + SCENE_LATE_SQUARES);
    for (; square; square = wsmod_pointer_at(square + SQUARE_NEXT_LATE)) {
        wsmod_late_squares_add(&g_late, count_at(square, SQUARE_COLUMN), count_at(square, SQUARE_ROW));
    }
}

/// Replacement for FUN_140359e70 (see ListSquares): has more listed, so that they are readied, and takes those behind
/// the view distance off again.
///
/// @param scene  The scene.
static void list_squares_detour(uint8_t* scene) {
    g_behind_count = 0;
    if (scene != g_scene || number_at(scene, SCENE_BY_SIZE) == 0.0f) {
        g_real_list_squares(scene);
        return;
    }
    const float view_m = number_at(scene, SCENE_VIEW_DISTANCE);
    const float listed_m = view_m + LIST_MORE_M;
    memcpy(scene + SCENE_VIEW_DISTANCE, &listed_m, sizeof listed_m);
    g_real_list_squares(scene);
    memcpy(scene + SCENE_VIEW_DISTANCE, &view_m, sizeof view_m);
    note_late(scene);

    WSModViewpoint from = {};
    memcpy(from.middle, scene + WSMOD_SCENE_MIDDLE, sizeof from.middle);
    uint8_t* next;
    for (uint8_t* square = wsmod_pointer_at(scene + SCENE_SQUARES); square; square = next) {
        next = wsmod_pointer_at(square + SQUARE_NEXT);
        WSModBody ground = {};
        memcpy(ground.min, square + SQUARE_MIN, sizeof ground.min);
        memcpy(ground.max, square + SQUARE_MAX, sizeof ground.max);
        if (wsmod_edge_distance(&from, &ground) <= view_m) {
            continue;
        }
        take_off(square);
        if (g_behind_count < sizeof g_squares_behind / sizeof g_squares_behind[0]) {
            g_squares_behind[g_behind_count] = square;
            g_behind_count++;
        }
    }
}

/// How solid the game draws a thing at least (see WSModObjectSolid), by the reach of the last frame, and not at all
/// before a square it is on is finished. While things come and go as the game has it that is not known, and it is taken
/// not to be there.
///
/// @param body  The room it takes.
/// @return It.
static float solid_of(const WSModBody* body) {
    const float solid = g_scene ? wsmod_reach_surely(&g_reach, &g_views, body) : 0.0f;
    return solid > 0.0f && wsmod_late_squares_has(&g_late, &g_views.now, g_reach.view_m, body) ? solid : 0.0f;
}

/// Checks the bytes, then hooks them.
bool wsmod_object_list_install() {
    g_least_size = wsmod_game_setting(LEAST_SIZE_RVA, LEAST_SIZE_NAME);
    g_solid = wsmod_game_image_rva_to_ptr(SOLID_RVA, 1);
    if (!g_least_size || !g_solid ||
        !wsmod_game_image_matches_pattern(SOLIDITY_RVA, SOLIDITY) ||
        !wsmod_game_image_matches_pattern(SOLID_RVA, SOLID) ||
        !wsmod_game_image_matches_pattern(LIST_SQUARES_RVA, LIST_SQUARES)) {
        wsmod_log("distance_render: the code that lists objects is not the build this knows: they come and go at once");
        return false;
    }
    // while g_scene is nullptr each does what the game's does, so some of them without the others change nothing
    if (!wsmod_hook_install(LIST_SQUARES_RVA, (void*)list_squares_detour, (void**)&g_real_list_squares) ||
        !wsmod_hook_install(SOLIDITY_RVA, (void*)object_list_thunk, &g_games_way) ||
        !wsmod_scene_view_watch_props(add_parts_behind)) {
        wsmod_log("distance_render: could not hook the listing of objects: they come and go at once");
        return false;
    }
    g_installed = true;
    wsmod_object_solid_tell(solid_of);
    return true;
}

/// How far away a thing of 1 m radius is as small on the screen as the game draws things.
///
/// @param scene  The scene.
/// @return It, or 0 if that is not known.
static float distance_per_radius(const uint8_t* scene) {
    const float scale = number_at(scene, SCENE_SCALE);
    const float percent = wsmod_game_setting_number(g_least_size);
    if (number_at(scene, SCENE_BY_SIZE) == 0.0f || !(scale > 0.0f) || !(percent > 0.0f)) {
        return 0.0f;
    }
    return 2.0f * scale / (percent * PER_PERCENT);
}

/// Notes where the scene is seen from, and from how far things are drawn.
void wsmod_object_list_frame(const uint8_t* scene) {
    const float per_radius = g_installed && scene ? distance_per_radius(scene) : 0.0f;
    if (per_radius > 0.0f) {
        g_reach.per_radius = per_radius; // else the last: another view than the camera's may have been drawn last
    }
    const float view_m = g_installed && scene ? number_at(scene, SCENE_VIEW_DISTANCE) : 0.0f;
    if (!(g_reach.per_radius > 0.0f) || !(view_m > 0.0f)) {
        g_scene = nullptr;
        g_views.count = 0;
        return;
    }
    WSModViewpoint now = {.at_ms = wsmod_clock_ms(wsmod_clock_ticks())};
    memcpy(now.middle, scene + WSMOD_SCENE_MIDDLE, sizeof now.middle);
    memcpy(now.eye, scene + WSMOD_SCENE_EYE, sizeof now.eye);
    wsmod_viewpoints_note(&g_views, &now);
    g_reach.view_m = view_m;
    g_scene = scene;
}
