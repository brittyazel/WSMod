// sea_squares.c - see sea_squares.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sea_squares.h"

#include "land_file.h"
#include "sea_sizes.h"

#include "../../platform/game/ground_squares.h"
#include "../../platform/game/map_sizes.h"
#include "../../platform/game/square_layout.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <string.h>

/// Where a scene has the squares whose sea it draws in this picture: an array of pointers, and how many.
static constexpr size_t SCENE_SEA_SQUARES = 0x12d0;
static constexpr size_t SCENE_SEA_COUNT = 0x12d8;

/// What the game reads of a square to draw its sea, beside what square_layout.h has: the scene; its record in the map
/// file; whether it has the sea; the four kinds of wave, nullptr for none, and after them three pictures of how much of
/// each there is and of its tint; and the box it tests, with the middle and the radius of a ball around it.
static constexpr size_t SQUARE_SCENE = 0x00;
static constexpr size_t SQUARE_RECORD = 0x10;
static constexpr size_t SQUARE_HAS_SEA = 0x460;
static constexpr size_t SQUARE_WAVES = 0x468;
static constexpr size_t SQUARE_PICTURES = 0x488;
static constexpr size_t SQUARE_BOX = 0x4a0;
static constexpr size_t SQUARE_BYTES = 0x600;
static constexpr size_t LISTS_BYTES = 0x100; ///< More than any of its lists begins at.
static constexpr size_t WAVES_AND_PICTURES_SIZE = 7 * sizeof(void*);
static constexpr size_t PICTURES = 3;
/// A picture is a part of a larger one: where it has that (a pointer), and that where the part is (four floats).
static constexpr size_t PICTURE_PART = 0x20;
static constexpr size_t PART_PLACE = 0x20;
/// Its kinds of wave, a bit for each, when it has all four.
static constexpr uint32_t ALL_KINDS = (1 << WSMOD_CELL_WAVES) - 1;

alignas(16) static uint8_t g_square[SQUARE_BYTES]; ///< Ours.
/// The lists of what stands on it: all empty. The game's jobs that list what is in view, FUN_14035b640 and
/// FUN_14035b910, can still go through the scene's squares meanwhile, and look into each one's lists unasked.
alignas(16) static const uint8_t g_no_lists[LISTS_BYTES];
static uint8_t* g_end; ///< Where the scene's list has the pointer to the next square that is nullptr.
static const uint8_t* g_from; ///< The square of the game's whose waves ours has; nullptr: none yet.
static WSModSeaWaves g_waves; ///< Which those are. The game uses a square's memory again for others.

/// The game's squares in view whose sea has no waves, as many as it can have loaded and more: flat among the others, or
/// black without flat_water. The game's own haze hid them.
#define MOST_BARE 4096
static uint8_t* g_bare[MOST_BARE];
static size_t g_bare_count;

/// Whether a square of the game's has all its pictures.
///
/// @param square  The square.
/// @return True if so.
static bool has_pictures(const uint8_t* square) {
    for (size_t i = 0; i < PICTURES; i++) {
        if (!wsmod_pointer_at(square + SQUARE_PICTURES + i * sizeof(void*))) {
            return false;
        }
    }
    return true;
}

/// Whether the square whose waves were taken last is still loaded, in the same place.
///
/// @param scene  The scene.
/// @return True if so.
static bool still_there(const uint8_t* scene) {
    if (!g_from || wsmod_ground_square(scene, g_waves.column, g_waves.row) != g_from) {
        return false;
    }
    int32_t at[2];
    memcpy(at, g_from + WSMOD_SQUARE_COLUMN, sizeof at);
    return at[0] == g_waves.column && at[1] == g_waves.row && has_pictures(g_from);
}

/// Which kinds of wave a square of the game's has.
///
/// @param square  The square.
/// @return A bit for each.
static uint32_t kinds_of(const uint8_t* square) {
    uint32_t kinds = 0;
    for (size_t i = 0; i < WSMOD_CELL_WAVES; i++) {
        if (wsmod_pointer_at(square + SQUARE_WAVES + i * sizeof(void*))) {
            kinds |= 1u << i;
        }
    }
    return kinds;
}

/// Reads where on the game's pictures of how much of each kind of wave there is those of a square are. The game reads
/// both by the place of the first.
///
/// @param square  The square; it has all its pictures.
/// @param place   Receives it (WSModSeaWaves).
static void read_place(const uint8_t* square, float place[4]) {
    static constexpr float WHOLE[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    const uint8_t* part = wsmod_pointer_at(wsmod_pointer_at(square + SQUARE_PICTURES) + PICTURE_PART);
    memcpy(place, part ? (const void*)(part + PART_PLACE) : WHOLE, sizeof WHOLE);
    if (!(place[0] > 0.0f) || !(place[1] > 0.0f)) {
        memcpy(place, WHOLE, sizeof WHOLE);
    }
}

/// Goes through the squares in view: finds the end of their list, and one to take the waves of, unless there is one
/// with all kinds: that with the most kinds, and of those the one furthest from the player. Notes those without waves:
/// they are to have those as well. On some maps none has waves: then the far sea is as flat as the game's, which is
/// left alone.
///
/// @param scene   The scene.
/// @param middle  Where the player is, in the world.
/// @return Where the pointer to the next square is that is nullptr.
static uint8_t* go_through(uint8_t* scene, const float middle[3]) {
    if (!still_there(scene)) {
        g_from = nullptr;
        g_waves.kinds = 0;
    }
    const bool look = g_waves.kinds != ALL_KINDS;
    g_bare_count = 0;
    float furthest = -1.0f;
    uint8_t* end = scene + WSMOD_SCENE_SQUARES;
    for (uint8_t* square = wsmod_pointer_at(end); square; square = wsmod_pointer_at(end)) {
        end = square + WSMOD_SQUARE_NEXT;
        if (!(square[SQUARE_HAS_SEA] & 1)) {
            continue;
        }
        const uint32_t kinds = kinds_of(square);
        if (kinds <= WSMOD_NO_WAVES && g_bare_count < MOST_BARE) {
            g_bare[g_bare_count] = square;
            g_bare_count++;
        }
        if (!look || !has_pictures(square)) {
            continue;
        }
        const int more = __builtin_popcount(kinds) - __builtin_popcount(g_waves.kinds);
        int32_t at[2];
        memcpy(at, square + WSMOD_SQUARE_COLUMN, sizeof at);
        const float x = (float)((at[0] - WSMOD_GROUND_MIDDLE) * WSMOD_GROUND_SQUARE_M) - middle[0];
        const float z = (float)((at[1] - WSMOD_GROUND_MIDDLE) * WSMOD_GROUND_SQUARE_M) - middle[2];
        if (more > 0 || (more == 0 && furthest >= 0.0f && x * x + z * z > furthest)) {
            furthest = x * x + z * z;
            g_from = square;
            g_waves.kinds = kinds;
            g_waves.column = at[0];
            g_waves.row = at[1];
        }
    }
    if (g_waves.kinds <= WSMOD_NO_WAVES) {
        g_bare_count = 0;
    }
    return end;
}

/// Has the game leave out the sea of the squares without waves, or draw it again. What it leaves out ours takes the
/// place of.
///
/// @param has  Whether they are to have the sea.
static void set_bare(const bool has) {
    for (size_t i = 0; i < g_bare_count; i++) {
        g_bare[i][SQUARE_HAS_SEA] = (uint8_t)((g_bare[i][SQUARE_HAS_SEA] & ~1) | has);
    }
}

/// Makes our square: with the waves, the pictures, and the record of g_from, and nothing that stands on it; always in
/// view by its box, and never seen, as it lies further away than the camera sees.
///
/// @param scene   The scene.
/// @param middle  Where the player is, in the world.
static void make_square(uint8_t* scene, const float middle[3]) {
    static constexpr float FAR_AWAY = 1.0e6f;
    static constexpr int32_t OUT_OF_SIGHT = 400; // cells
    const int32_t at[2] = {
            (int32_t)middle[0] / WSMOD_GROUND_SQUARE_M + WSMOD_GROUND_MIDDLE + OUT_OF_SIGHT,
            (int32_t)middle[2] / WSMOD_GROUND_SQUARE_M + WSMOD_GROUND_MIDDLE + OUT_OF_SIGHT,
        };
    const float box[13] = {
            -FAR_AWAY, WSMOD_SEA_LEVEL_M, -FAR_AWAY, 0.0f, FAR_AWAY, WSMOD_SEA_LEVEL_M, FAR_AWAY, 0.0f,
            0.0f, WSMOD_SEA_LEVEL_M, 0.0f, 0.0f, 2.0f * FAR_AWAY,
        };
    static_assert(SQUARE_PICTURES == SQUARE_WAVES + 4 * sizeof(void*));
    memset(g_square, 0, sizeof g_square);
    memcpy(g_square + SQUARE_SCENE, &scene, sizeof scene);
    memcpy(g_square + WSMOD_SQUARE_COLUMN, at, sizeof at);
    memcpy(g_square + SQUARE_RECORD, g_from + SQUARE_RECORD, sizeof(void*));
    wsmod_set_pointer_at(g_square + WSMOD_SQUARE_LISTS, g_no_lists);
    g_square[SQUARE_HAS_SEA] = 1;
    memcpy(g_square + SQUARE_WAVES, g_from + SQUARE_WAVES, WAVES_AND_PICTURES_SIZE);
    memcpy(g_square + SQUARE_BOX, box, sizeof box);
}

/// The list is gone through, and ours made; the game sees nothing of that yet.
bool wsmod_sea_squares_choose(uint8_t* scene, const float middle[3]) {
    g_end = go_through(scene, middle);
    if (!g_from) {
        return false;
    }
    make_square(scene, middle);
    read_place(g_from, g_waves.place);
    return true;
}

/// Of the square chosen last.
const WSModSeaWaves* wsmod_sea_squares_waves() {
    return &g_waves;
}

/// At the end of the list, so that it is drawn last.
void wsmod_sea_squares_add() {
    wsmod_set_pointer_at(g_end, g_square);
    set_bare(false);
}

/// The other way around.
void wsmod_sea_squares_take_back() {
    set_bare(true);
    wsmod_set_pointer_at(g_end, nullptr);
}

/// By the scene's list of those it draws.
bool wsmod_sea_squares_ours_is_last(const uint8_t* scene) {
    uint64_t count;
    memcpy(&count, scene + SCENE_SEA_COUNT, sizeof count);
    const uint8_t* squares = wsmod_pointer_at(scene + SCENE_SEA_SQUARES);
    return count > 0 && squares && wsmod_pointer_at(squares + (count - 1) * sizeof(void*)) == g_square;
}
