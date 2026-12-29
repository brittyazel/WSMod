// test_stand_in.c - host unit tests of `lod`'s `stand_in`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/stand_in.h"

#include <math.h>
#include <string.h>

/// The kinds: the first picture and the second simple shape are ready, those next to them are not.
static constexpr uint32_t PICTURE = 0;
static constexpr uint32_t LARGE = WSMOD_PICTURE_KINDS + 3;
static constexpr uint32_t SMALL = WSMOD_PICTURE_KINDS + WSMOD_LARGE_KINDS + 5;
static constexpr uint32_t SIMPLE = WSMOD_PICTURE_KINDS + WSMOD_LARGE_KINDS + WSMOD_SMALL_KINDS + 1;
static constexpr uint32_t FINE = SIMPLE - 1 + WSMOD_SIMPLE_KINDS + 2;
static constexpr uint32_t FINEST = FINE - 2 + WSMOD_FINE_KINDS + 3;
static const bool READY[WSMOD_ALL_KINDS] = {
        [PICTURE] = true, [LARGE] = true, [SMALL] = true, [SIMPLE] = true, [FINE] = true, [FINEST] = true,
    };
static const WSModObjectType TYPE = {};
static const WSModModelReach REACH = {
        .min = {-4.0f, -1.0f, -2.0f}, .max = {3.0f, 19.0f, 2.0f}, .low = -1.0f, .high = 19.0f, .wide = 4.0f,
    };
static const uint8_t SCENE[1] = {};

static float g_solid; ///< How solid the game's own objects are.
static bool g_hidden; ///< Whether something stands before everything.
static float g_box[2][3]; ///< The last box that was asked about.
static WSModStandInsDrawn g_drawn;
static WSModViewpoints g_views; ///< Nobody has moved.

/// Tells it.
static float solid([[maybe_unused]] const WSModBody* body) {
    return g_solid;
}

/// Tells it.
static bool hidden(const uint8_t* scene, const float min[3], const float max[3]) {
    CHECK(scene == SCENE);
    memcpy(g_box[0], min, sizeof g_box[0]);
    memcpy(g_box[1], max, sizeof g_box[1]);
    return g_hidden;
}

/// Looks along the third axis from the middle of the world, as wide as it is far.
///
/// @return That view.
static WSModStandInView ahead() {
    WSModStandInView view = {
            .to_clip = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {}, {0.0f, 0.0f, 1.0f, 0.0f}},
            .far_m = 2000.0f, .landmark_m = 2300.0f, .views = &g_views, .solid = solid, .hidden = hidden,
            .scene = SCENE, .ready = READY,
        };
    wsmod_view_sides(view.to_clip, &view.sides);
    return view;
}

/// Puts an object somewhere, twice as large as its model.
///
/// @param x      How far east.
/// @param z      And south.
/// @param angle  How far it is turned about the upright axis.
/// @param kind   Its kind.
/// @return It.
static WSModStandIn object_at(const float x, const float z, const float angle, const uint32_t kind) {
    const WSModModelPlace place = {
            .at = {x, 10.0f, z}, .turn = {0.0f, sinf(angle / 2.0f), 0.0f, cosf(angle / 2.0f)}, .scale = 2.0f,
            .tint = {0.1f, 0.2f, 0.3f}, .type = &TYPE,
        };
    return wsmod_stand_in_at(&place, &REACH, kind);
}

/// Chooses from some objects, all anew.
///
/// @param view     How they are seen.
/// @param objects  Them.
/// @param count    How many.
/// @return How many pictures there are.
static size_t choose(const WSModStandInView* view, const WSModStandIn* objects, const size_t count) {
    g_drawn.picture_count = 0;
    g_drawn.simple_count = 0;
    g_drawn.fading_pictures = 0;
    g_drawn.fading_simple = 0;
    wsmod_choose_stand_ins(view, objects, count, &g_drawn);
    return g_drawn.picture_count;
}

/// The room is that of the model's box, turned; the picture stands in the middle of the cylinder around it.
static void test_room() {
    const WSModStandIn upright = object_at(100.0f, 50.0f, 0.0f, PICTURE);
    CHECK(near(upright.body.min[0], 92.0f, 0.01f) && near(upright.body.max[0], 106.0f, 0.01f));
    CHECK(near(upright.body.min[2], 46.0f, 0.01f) && near(upright.body.max[2], 54.0f, 0.01f));
    CHECK(near(upright.body.min[1], 8.0f, 0.01f) && near(upright.body.max[1], 48.0f, 0.01f));
    CHECK(near(upright.body.center[0], 99.0f, 0.01f));
    CHECK(upright.height == 40.0f && upright.half == 8.0f && near(upright.foot[1], 8.0f, 0.01f));
    CHECK(upright.foot[0] == 100.0f && upright.foot[2] == 50.0f);
    CHECK(near(upright.body.radius, 2.0f * sqrtf(116.0f), 0.01f));
    const WSModStandIn turned = object_at(100.0f, 50.0f, 1.5707963f, PICTURE); // a quarter around
    CHECK(near(turned.body.max[0], 104.0f, 0.01f) && near(turned.body.max[2], 58.0f, 0.01f));
    const WSModModelPlace lying = {
            .turn = {0.0f, 0.0f, -sqrtf(0.5f), sqrtf(0.5f)}, .scale = 1.0f, .type = &TYPE,
        };
    const WSModStandIn log = wsmod_stand_in_at(&lying, &REACH, PICTURE);
    CHECK(near(log.body.min[0], -1.0f, 0.01f) && near(log.body.max[0], 19.0f, 0.01f));
    CHECK(near(log.body.max[1], 4.0f, 0.01f) && near(log.body.max[2], 2.0f, 0.01f));
}

/// Those in the picture, near enough, of a kind that is ready.
static void test_chosen() {
    const WSModStandInView view = ahead();
    const WSModStandIn objects[] = {
            object_at(0.0f, 1000.0f, 0.0f, PICTURE), object_at(0.0f, 1000.0f, 0.0f, PICTURE + 1),
            object_at(0.0f, -1000.0f, 0.0f, PICTURE), object_at(1100.0f, 1000.0f, 0.0f, PICTURE),
            object_at(1005.0f, 1000.0f, 0.0f, PICTURE), object_at(0.0f, 2001.0f, 0.0f, PICTURE),
        };
    CHECK(choose(&view, objects, 6) == 2 && g_drawn.simple_count == 0);
    const WSModStandInDrawn* first = &g_drawn.pictures[0];
    CHECK(first->foot[0] == 0.0f && near(first->foot[1], 8.0f, 0.01f) && first->foot[2] == 1000.0f);
    CHECK(first->opacity == 1.0f && first->half == 8.0f && first->height == 40.0f && first->tint[1] == 0.2f);
    CHECK(g_drawn.pictures[1].foot[0] == 1005.0f);
}

/// It goes as the game's own comes, and stays whole until that is half there.
static void test_solid() {
    const WSModStandInView view = ahead();
    const WSModStandIn object = object_at(0.0f, 500.0f, 0.0f, PICTURE);
    g_solid = 0.5f;
    CHECK(choose(&view, &object, 1) == 1 && g_drawn.pictures[0].opacity == 1.0f);
    g_solid = 0.75f;
    CHECK(choose(&view, &object, 1) == 0 && g_drawn.fading_pictures == 1); // from the end
    CHECK(g_drawn.pictures[WSMOD_MOST_PICTURES - 1].opacity == 0.5f);
    g_solid = 1.0f;
    CHECK(choose(&view, &object, 1) == 0);
    g_solid = 0.0f;
}

/// A solid kind is a simple shape, where the object is and turned as it is.
static void test_simple() {
    WSModStandInView view = ahead();
    view.middle[0] = 100.0f;
    const WSModStandIn objects[] = {
            object_at(130.0f, 700.0f, 1.0f, SIMPLE - 1), object_at(130.0f, 700.0f, 1.0f, SIMPLE),
        };
    CHECK(choose(&view, objects, 2) == 0 && g_drawn.simple_count == 1);
    const WSModSimpleDrawn* one = &g_drawn.simple[0];
    CHECK(one->at[0] == 30.0f && one->at[1] == 10.0f && one->at[2] == 700.0f && one->scale == 2.0f);
    CHECK(near(one->turn[1], sinf(0.5f), 0.001f) && near(one->turn[3], cosf(0.5f), 0.001f));
    CHECK(one->shape == 1.0f && one->opacity == 1.0f && one->tint[2] == 0.3f);
    CHECK(near(one->off, 0.2f * sqrtf(116.0f), 0.01f));
}

/// A fine shape is all its simple ones, in the same place.
static void test_fine() {
    const WSModStandInView view = ahead();
    const WSModStandIn object = object_at(0.0f, 700.0f, 1.0f, FINE);
    CHECK(choose(&view, &object, 1) == 0 && g_drawn.simple_count == WSMOD_FINE_PARTS);
    for (size_t i = 0; i < WSMOD_FINE_PARTS; i++) {
        const WSModSimpleDrawn* one = &g_drawn.simple[i];
        CHECK(one->shape == (float)(WSMOD_SIMPLE_KINDS + 2 * WSMOD_FINE_PARTS + i));
        CHECK(one->at[2] == 700.0f && one->scale == 2.0f && one->opacity == 1.0f);
    }
    g_drawn.simple_count = WSMOD_MOST_SHAPES - WSMOD_FINE_PARTS + 1; // not even one is drawn of what has no room
    wsmod_choose_stand_ins(&view, &object, 1, &g_drawn);
    CHECK(g_drawn.simple_count == WSMOD_MOST_SHAPES - WSMOD_FINE_PARTS + 1 && g_drawn.left_out > 0);
    g_drawn.left_out = 0;
}

/// So is the finest, of more, after all those of the others.
static void test_finest() {
    const WSModStandInView view = ahead();
    const WSModStandIn object = object_at(0.0f, 700.0f, 1.0f, FINEST);
    CHECK(choose(&view, &object, 1) == 0 && g_drawn.simple_count == WSMOD_FINEST_PARTS);
    for (size_t i = 0; i < WSMOD_FINEST_PARTS; i++) {
        const size_t shape = WSMOD_SIMPLE_KINDS + WSMOD_FINE_KINDS * WSMOD_FINE_PARTS + 3 * WSMOD_FINEST_PARTS + i;
        CHECK(g_drawn.simple[i].shape == (float)shape && shape < WSMOD_SIMPLE_SHAPES);
    }
}

/// A large picture is all its parts, which know which they are.
static void test_large() {
    const WSModStandInView view = ahead();
    const WSModStandIn both[] = {object_at(0.0f, 700.0f, 0.0f, LARGE), object_at(0.0f, 700.0f, 0.0f, PICTURE)};
    const size_t parts = WSMOD_FINE_ACROSS * WSMOD_FINE_ACROSS;
    CHECK(choose(&view, both, 2) == parts + 1 && g_drawn.pictures[parts].part == 0.0f);
    const float side = g_drawn.pictures[parts].picture;
    for (size_t i = 0; i < parts; i++) {
        const WSModStandInDrawn* one = &g_drawn.pictures[i];
        const size_t place = WSMOD_PICTURE_KINDS + 3 * parts + i;
        CHECK(one->part == (float)(i + 1) && one->picture == (float)(place * WSMOD_PICTURE_SIDES) + side);
        CHECK(one->height == 40.0f && one->half == 8.0f && one->foot[2] == 700.0f);
    }
    g_drawn.picture_count = WSMOD_MOST_PICTURES - parts + 1;
    wsmod_choose_stand_ins(&view, both, 1, &g_drawn);
    CHECK(g_drawn.picture_count == WSMOD_MOST_PICTURES - parts + 1 && g_drawn.left_out > 0);
    g_drawn.left_out = 0;
}

/// A small picture is one as any other, counted after them all.
static void test_small_picture() {
    const WSModStandInView view = ahead();
    const WSModStandIn both[] = {object_at(0.0f, 700.0f, 0.0f, SMALL), object_at(0.0f, 700.0f, 0.0f, PICTURE)};
    CHECK(choose(&view, both, 2) == 2 && g_drawn.simple_count == 0);
    const float side = g_drawn.pictures[1].picture;
    CHECK(g_drawn.pictures[0].picture == (float)((WSMOD_PICTURES + 5) * WSMOD_PICTURE_SIDES) + side);
    CHECK(g_drawn.pictures[0].part == 0.0f && g_drawn.pictures[0].height == g_drawn.pictures[1].height);
}

/// What is too small to be missed is not there, and nothing is half there while nobody moves.
static void test_small() {
    const WSModStandInView view = ahead();
    WSModStandIn object = object_at(0.0f, 900.0f, 0.0f, PICTURE);
    float away = 0.0f;
    for (size_t axis = 0; axis < 3; axis++) {
        away += object.body.center[axis] * object.body.center[axis];
    }
    away = sqrtf(away);
    object.body.radius = away / 274.0f;
    CHECK(choose(&view, &object, 1) == 1 && g_drawn.pictures[0].opacity == 1.0f);
    object.body.radius = away / 276.0f;
    CHECK(choose(&view, &object, 1) == 0 && g_drawn.fading_pictures == 0);
}

/// Goes to a place, and says where that was half a second ago.
///
/// @param view    How things are seen; its middle is put there.
/// @param from_z  How far south it was.
/// @param to_z    And is.
static void go(WSModStandInView* view, const float from_z, const float to_z) {
    view->middle[2] = to_z;
    g_views = (WSModViewpoints){};
    g_views.before.middle[2] = from_z;
    g_views.before.eye[2] = from_z;
    g_views.moved = fabsf(to_z - from_z);
}

/// What comes to the end of all that is seen is whole or not there while nobody moves; it comes up and goes by time.
static void test_end() {
    WSModStandInView view = ahead();
    const WSModStandIn object = object_at(0.0f, 2100.0f, 0.0f, SIMPLE);
    const float reached = object.whole[2] - view.far_m; // from here on it is in reach
    for (int meter = -60; meter <= 60; meter++) {
        go(&view, reached + (float)meter, reached + (float)meter);
        (void)choose(&view, &object, 1);
        CHECK(g_drawn.fading_simple == 0);
        CHECK(meter == 0 || g_drawn.simple_count == (meter > 0 ? 1 : 0));
    }
    // 20 m in the half second, of which it was in reach for the last 5, and then the other way
    go(&view, reached - 15.0f, reached + 5.0f);
    (void)choose(&view, &object, 1);
    CHECK(g_drawn.simple_count == 0 && g_drawn.fading_simple == 1);
    CHECK(near(g_drawn.simple[WSMOD_MOST_SHAPES - 1].opacity, 0.25f, 0.02f));
    go(&view, reached + 5.0f, reached - 15.0f);
    (void)choose(&view, &object, 1);
    CHECK(g_drawn.fading_simple == 1 && near(g_drawn.simple[WSMOD_MOST_SHAPES - 1].opacity, 0.25f, 0.02f));
    // its block is not left out as long as any of it is there
    WSModStandIn one = object;
    WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
    wsmod_stand_ins_sort(&one, 1, blocks);
    bool shows = false;
    for (size_t block = 0; block < sizeof blocks / sizeof blocks[0]; block++) {
        shows = shows || wsmod_stand_in_block_shows(&view, &blocks[block]);
    }
    CHECK(shows);
    g_views = (WSModViewpoints){};
}

/// What touches a larger thing goes by that, as the parts of a tower do, and so does what touches that part; a tree and
/// what stands by itself do not.
static void test_parts() {
    enum { TOWER, SAIL, TIP, TREE, HUT, COUNT };
    WSModStandIn objects[COUNT] = {
            object_at(100.0f, 100.0f, 0.0f, SIMPLE), object_at(112.0f, 100.0f, 0.0f, SIMPLE),
            object_at(122.0f, 100.0f, 0.0f, SIMPLE), object_at(100.0f, 105.0f, 0.0f, PICTURE),
            object_at(300.0f, 300.0f, 0.0f, SIMPLE),
        };
    objects[TOWER].body.radius = 40.0f;
    objects[SAIL].body.radius = 20.0f;
    objects[TIP].body.radius = 10.0f;
    float tower[3];
    memcpy(tower, objects[TOWER].body.center, sizeof tower);
    WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
    wsmod_stand_ins_sort(objects, COUNT, blocks);
    size_t with_tower = 0;
    for (size_t i = 0; i < COUNT; i++) {
        const WSModStandIn* object = &objects[i];
        const bool own = memcmp(object->whole, object->body.center, sizeof tower) == 0;
        const bool towers = memcmp(object->whole, tower, sizeof tower) == 0;
        if (object->solid && towers) {
            with_tower++;
        }
        CHECK(own || (towers && object->solid));
    }
    CHECK(with_tower == 3);
    // so all are there or none is, from wherever they are seen
    WSModStandInView view = ahead();
    for (int meter = 0; meter < 60; meter++) {
        view.middle[0] = 100.0f - 2000.0f + 1.0f * (float)meter;
        view.middle[2] = 100.0f;
        size_t parts = 0;
        for (size_t i = 0; i < COUNT; i++) {
            WSModStandInView all_around = view;
            memset(&all_around.sides, 0, sizeof all_around.sides);
            (void)choose(&all_around, &objects[i], 1);
            if (objects[i].body.min[0] < 200.0f && g_drawn.simple_count > 0) {
                parts++;
            }
        }
        CHECK(parts == 0 || parts == 3);
    }
}

/// A tower is seen from further away than the rest and through less haze, with what is part of it; a cliff as high is
/// not.
static void test_landmarks() {
    static const WSModModelReach TOWER = {
            .min = {-90.0f, 0.0f, -90.0f}, .max = {90.0f, 700.0f, 90.0f}, .high = 700.0f, .wide = 100.0f,
        };
    static const WSModModelReach CLIFF = {
            .min = {-300.0f, 0.0f, -300.0f}, .max = {300.0f, 700.0f, 300.0f}, .high = 700.0f, .wide = 300.0f,
        };
    static const WSModModelReach BALCONY = {
            .min = {-60.0f, 0.0f, -60.0f}, .max = {60.0f, 200.0f, 60.0f}, .high = 200.0f, .wide = 85.0f,
        };
    const WSModModelPlace place = {.turn = {0.0f, 0.0f, 0.0f, 1.0f}, .scale = 1.0f, .type = &TYPE};
    WSModModelPlace beside = place;
    beside.at[0] = 120.0f;
    WSModStandIn objects[] = {wsmod_stand_in_at(&place, &TOWER, SIMPLE), wsmod_stand_in_at(&beside, &BALCONY, SIMPLE)};
    WSModStandIn cliff = wsmod_stand_in_at(&place, &CLIFF, SIMPLE);
    CHECK(!objects[1].landmark && !cliff.landmark);
    WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
    wsmod_stand_ins_sort(objects, 2, blocks);
    CHECK(objects[0].landmark && objects[1].landmark && blocks[0].landmark);
    WSModStandInView view = ahead();
    for (int far = 1950; far <= 2350; far += 10) {
        view.middle[2] = -(float)far;
        CHECK(wsmod_stand_in_block_shows(&view, &blocks[0]) == (far <= 2300));
        (void)choose(&view, objects, 2);
        CHECK(g_drawn.simple_count == (far <= 2300 ? 2 : 0) && g_drawn.fading_simple == 0);
        CHECK(far > 2300 || (g_drawn.simple[0].most_haze == 0.8f && g_drawn.simple[1].most_haze == 0.8f));
        (void)choose(&view, &cliff, 1);
        CHECK(g_drawn.simple_count == (far <= 2000 ? 1 : 0) && (far > 2000 || g_drawn.simple[0].most_haze == 1.0f));
    }
}

/// There are no more than there is room for.
static void test_room_for() {
    const WSModStandInView view = ahead();
    const WSModStandIn both[] = {object_at(0.0f, 500.0f, 0.0f, PICTURE), object_at(0.0f, 500.0f, 0.0f, SIMPLE)};
    (void)choose(&view, both, 2);
    for (size_t i = 0; i < WSMOD_MOST_SHAPES + 3; i++) {
        wsmod_choose_stand_ins(&view, both, 2, &g_drawn);
    }
    CHECK(g_drawn.picture_count == WSMOD_MOST_PICTURES && g_drawn.simple_count == WSMOD_MOST_SHAPES);
}

/// A square's objects are sorted into blocks, each with the room of all that is in it.
static void test_blocks() {
    WSModStandIn objects[40];
    for (size_t i = 0; i < 40; i++) {
        // over the square west and north of the world's middle
        const float x = -500.0f + (float)(i * 197 % 490);
        const float z = -500.0f + (float)(i * 311 % 490);
        objects[i] = object_at(x, z, (float)i, i % 2 == 0 ? PICTURE : SIMPLE);
    }
    WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
    wsmod_stand_ins_sort(objects, 40, blocks);
    size_t seen = 0;
    for (size_t block = 0; block < sizeof blocks / sizeof blocks[0]; block++) {
        CHECK(blocks[block].count == 0 || blocks[block].first == seen);
        seen += blocks[block].count;
        for (size_t i = blocks[block].first; i < blocks[block].first + blocks[block].count; i++) {
            const WSModStandIn* object = &objects[i];
            const size_t column = (size_t)((object->at[0] + 512.0f) / 128.0f);
            const size_t row = (size_t)((object->at[2] + 512.0f) / 128.0f);
            CHECK(block == row * WSMOD_BLOCKS_ACROSS + column);
            CHECK(blocks[block].min[0] <= object->body.min[0] &&
                blocks[block].min[0] <= object->foot[0] - object->half);
            CHECK(blocks[block].max[1] >= object->body.max[1] &&
                blocks[block].max[1] >= object->foot[1] + object->height);
            CHECK(blocks[block].max[2] >= object->body.max[2] &&
                blocks[block].max[2] >= object->foot[2] + object->half);
        }
    }
    CHECK(seen == 40);
    wsmod_stand_ins_sort(nullptr, 0, blocks);
    CHECK(blocks[0].count == 0 && blocks[15].count == 0);
}

/// No block is left out of which something would be drawn, and those that are far off to the side are.
static void test_block_shows() {
    WSModStandInView view = ahead();
    view.middle[0] = 40.0f;
    view.middle[2] = -30.0f;
    size_t left_out = 0;
    for (int row = -20; row < 20; row++) {
        for (int column = -20; column < 20; column++) {
            WSModStandIn object = object_at((float)column * 128.0f + 60.0f, (float)row * 128.0f + 60.0f, 0.4f, PICTURE);
            WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
            wsmod_stand_ins_sort(&object, 1, blocks);
            bool shows = false;
            for (size_t block = 0; block < sizeof blocks / sizeof blocks[0]; block++) {
                shows = shows || wsmod_stand_in_block_shows(&view, &blocks[block]);
            }
            if (!shows) {
                left_out++;
            }
            // one whose picture is all outside can still have its sphere reach in
            const float across = fabsf(object.at[0] - view.middle[0]);
            const float along = object.at[2] - view.middle[2];
            CHECK(shows || across > along || choose(&view, &object, 1) == 0);
        }
    }
    CHECK(left_out > 1100 && left_out < 1600);
    WSModStandIn object = object_at(40.0f, 700.0f, 0.0f, PICTURE);
    WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
    wsmod_stand_ins_sort(&object, 1, blocks);
    const WSModStandInBlock* block = blocks;
    while (block->count == 0) {
        block++;
    }
    CHECK(wsmod_stand_in_block_shows(&view, block));
    CHECK(memcmp(g_box[0], block->min, sizeof g_box[0]) == 0 && memcmp(g_box[1], block->max, sizeof g_box[1]) == 0);
    g_hidden = true;
    CHECK(!wsmod_stand_in_block_shows(&view, block));
    g_hidden = false;
}

/// A block that is partly in the picture shows, over each of its edges.
static void test_block_on_edge() {
    WSModStandInView view = ahead();
    for (int side = 0; side < 4; side++) {
        // the edge goes through the middle of a block that is 100 m wide and high
        const float out = side % 2 == 0 ? 1.0f : -1.0f;
        WSModStandInBlock block = {.min = {-50.0f, -50.0f, 900.0f}, .max = {50.0f, 50.0f, 910.0f}, .count = 1};
        const size_t across = (size_t)side / 2;
        block.min[across] += out * 905.0f;
        block.max[across] += out * 905.0f;
        CHECK(wsmod_stand_in_block_shows(&view, &block));
        block.min[across] += out * 60.0f;
        block.max[across] += out * 60.0f;
        CHECK(!wsmod_stand_in_block_shows(&view, &block));
    }
    // and one that the camera is in
    const WSModStandInBlock around = {.min = {-9.0f, -9.0f, -60.0f}, .max = {9.0f, 9.0f, 60.0f}, .count = 1};
    CHECK(wsmod_stand_in_block_shows(&view, &around));
}

/// The side that is seen: that of the model's own direction to the camera.
static void test_sides() {
    WSModStandInView view = ahead();
    constexpr float eighth = 0.78539816f;
    for (int side = 0; side < WSMOD_PICTURE_SIDES; side++) {
        for (int turned = 0; turned < WSMOD_PICTURE_SIDES; turned++) {
            const float angle = eighth * (float)turned;
            const WSModStandIn object = object_at(0.0f, 500.0f, angle, PICTURE);
            // the model's direction to this side, turned as the object is
            const float way[2] = {cosf(eighth * (float)side), sinf(eighth * (float)side)};
            view.eye[0] = 100.0f * (way[0] * cosf(angle) + way[1] * sinf(angle));
            view.eye[2] = 500.0f + 100.0f * (way[1] * cosf(angle) - way[0] * sinf(angle));
            CHECK(choose(&view, &object, 1) == 1 && g_drawn.pictures[0].picture == (float)side);
        }
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_room();
    test_chosen();
    test_solid();
    test_simple();
    test_fine();
    test_finest();
    test_large();
    test_small_picture();
    test_small();
    test_end();
    test_parts();
    test_landmarks();
    test_room_for();
    test_blocks();
    test_block_shows();
    test_block_on_edge();
    test_sides();
    return check_report();
}
