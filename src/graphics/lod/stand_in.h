// stand_in - which stand-ins are drawn, and how
//
// A solid object is drawn as a simple shape, where and as it stands. Any other is a flat picture that stands upright
// and faces the camera. There is one of its kind from each of WSMOD_PICTURE_SIDES sides, and the one nearest to how it
// is seen is taken. While the game's own model is there the picture is not. What comes into reach or leaves it, at the
// end of what is seen or by its size, does so in half a second (game/object_arrival): nothing stays half there, or the
// sky would be seen through it. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_STAND_IN_H
#define WSMOD_LOD_STAND_IN_H

#include "lod_sizes.h"
#include "placed_models.h"

#include "../../platform/game/object_arrival.h"
#include "../../platform/game/object_solid.h"
#include "../../utils/view_sides.h"

#include <stddef.h>
#include <stdint.h>

/// How far a kind of model reaches (WSModModelShape).
typedef struct {
    float min[3];
    float max[3];
    float low;
    float high;
    float wide;
} WSModModelReach;

/// An object in the world.
typedef struct {
    WSModBody body; ///< The room it takes.
    float whole[3]; ///< The center of what it is part of, or its own: they come and go together.
    float foot[3]; ///< Where its picture's lower edge has its middle.
    float height; ///< How high its picture is, in meters...
    float half; ///< ...and half how wide.
    float east[2]; ///< Its model's first and third axis along the ground: how far each points east and south.
    float south[2];
    float at[3]; ///< Where its model's middle is, how that is turned, and how large it is.
    float turn[4];
    float scale;
    float tint[3];
    uint32_t kind;
    uint32_t slot; ///< The first of its kind's, among all pictures or all simple shapes (forms).
    uint16_t slots; ///< How many follow each other.
    bool solid; ///< They are simple shapes.
    bool landmark; ///< It is, or is part of, a tower that is seen from further away than all else.
} WSModStandIn;

/// One that is drawn, as lod.hlsl reads it.
typedef struct {
    float foot[3]; ///< Relative to the middle.
    float height;
    float half;
    float picture; ///< Its place among all pictures, those from all sides counted.
    float opacity;
    float unused;
    float tint[3];
    float part; ///< 0: it is all of it; else 1 and so many more: a part of a large one, row by row from above.
} WSModStandInDrawn;

static_assert(sizeof(WSModStandInDrawn) == WSMOD_STAND_IN_ROWS * 4 * sizeof(float));

/// A simple shape that is drawn, as lod.hlsl reads it.
typedef struct {
    float at[3]; ///< Relative to the middle.
    float scale;
    float turn[4];
    float tint[3];
    float opacity;
    float shape; ///< Its place among the simple shapes.
    float off; ///< How far its surface can be from the real one's, in meters.
    float most_haze; ///< How much of it the haze hides at most, 0 to 1.
    float unused;
} WSModSimpleDrawn;

static_assert(sizeof(WSModSimpleDrawn) == WSMOD_SIMPLE_DRAWN_ROWS * 4 * sizeof(float));

/// How many pictures and how many simple shapes are drawn at most. In the most crowded places there are 4,600 and
/// 12,500 in the picture if nothing is hidden, and with the shortest view distance, 256 m, 5,800 and 25,600.
#define WSMOD_MOST_PICTURES 8192
#define WSMOD_MOST_SHAPES 32768

/// Those that are drawn. The whole ones are from the first place on, and those that come up or go from behind the last
/// one down: they are drawn after all others, in another way.
typedef struct {
    size_t picture_count;
    size_t simple_count;
    size_t fading_pictures;
    size_t fading_simple;
    size_t left_out; ///< How many objects there was no room for.
    WSModStandInDrawn pictures[WSMOD_MOST_PICTURES];
    WSModSimpleDrawn simple[WSMOD_MOST_SHAPES];
} WSModStandInsDrawn;

/// Tells whether a box is hidden behind something.
///
/// @param scene  The scene that is seen.
/// @param min    The box's smallest corner, in the world.
/// @param max    Its largest.
/// @return True if nothing of it can show.
typedef bool WSModStandInHidden(const uint8_t* scene, const float min[3], const float max[3]);

/// How models are seen.
typedef struct {
    float middle[3]; ///< What places are relative to.
    float eye[3]; ///< The camera, relative to the middle.
    float to_clip[4][4]; ///< From a place relative to the middle to the screen.
    float far_m; ///< Nothing that has its middle further than this from ours, along the ground, is drawn.
    float landmark_m; ///< The same for landmarks.
    const WSModViewpoints* views; ///< Where they were seen from until now.
    WSModObjectSolid* solid; ///< Tells how solid the game draws an object itself.
    WSModStandInHidden* hidden;
    const uint8_t* scene; ///< Handed to it.
    const bool* ready; ///< For each kind whether it can be drawn.
    WSModViewSides sides; ///< Of to_clip.
} WSModStandInView;

/// Call to learn how large an object is.
///
/// @param reach  Its kind's.
/// @param scale  The object's.
/// @return The radius of the sphere around it, in meters.
[[nodiscard]] float wsmod_stand_in_radius(const WSModModelReach* reach, float scale);

/// Call to put an object into the world.
///
/// @param place  Where it stands.
/// @param reach  Its kind's.
/// @param kind   Its kind.
/// @return The object.
[[nodiscard]] WSModStandIn wsmod_stand_in_at(const WSModModelPlace* place, const WSModModelReach* reach, uint32_t kind);

/// How many blocks a square is divided into in each direction.
#define WSMOD_BLOCKS_ACROSS 4

/// The objects in a block of a square: what holds for the block need not be asked of each.
typedef struct {
    float min[3]; ///< The room they and their stand-ins take together, in the world.
    float max[3];
    float whole_min[2]; ///< Where what they are part of has its middles, along the ground.
    float whole_max[2];
    bool landmark; ///< Some are.
    size_t first; ///< Among the square's.
    size_t count;
} WSModStandInBlock;

/// Call to sort a square's objects into blocks, and to find which are part of others.
///
/// @param objects  The objects; their order changes.
/// @param count    How many.
/// @param blocks   Receives the blocks; some can be empty.
void wsmod_stand_ins_sort(WSModStandIn* objects, size_t count,
                          WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS]);

/// Call to learn whether any of a block's stand-ins can be drawn.
///
/// @param view   How they are seen.
/// @param block  The block.
/// @return False if all are too far away, outside the picture, or hidden.
[[nodiscard]] bool wsmod_stand_in_block_shows(const WSModStandInView* view, const WSModStandInBlock* block);

/// Call to choose from some objects those that are drawn.
///
/// @param view     How they are seen.
/// @param objects  The objects.
/// @param count    How many.
/// @param drawn    Those that are, as far as there is room, are added to it.
void wsmod_choose_stand_ins(const WSModStandInView* view, const WSModStandIn* objects, size_t count,
                            WSModStandInsDrawn* drawn);

#endif
