// test_grass_lean.c - host unit tests of `foliage`'s `grass_lean`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/grass_lean.h"

#include <math.h>
#include <stddef.h>

static constexpr float DEGREES = 57.29578f;

/// Puts a model's point where the game does.
///
/// @param plant  The placed plant.
/// @param point  The point, in the model's coordinates.
/// @param world  Receives it.
static void put_point(const WSModPlacedPlant* plant, const float point[3], float world[3]) {
    const float* n = plant->up;
    const float x[3] = {cosf(plant->turn), 0.0f, -sinf(plant->turn)};
    float c[3] = {x[1] * n[2] - x[2] * n[1], x[2] * n[0] - x[0] * n[2], x[0] * n[1] - x[1] * n[0]};
    const float length = sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
    for (size_t i = 0; i < 3; i++) {
        c[i] /= length;
    }
    const float a[3] = {n[1] * c[2] - n[2] * c[1], n[2] * c[0] - n[0] * c[2], n[0] * c[1] - n[1] * c[0]};
    for (size_t i = 0; i < 3; i++) {
        world[i] = plant->position[i] + plant->scale * (point[0] * a[i] + point[1] * n[i] + point[2] * c[i]);
    }
}

/// Tips up a tuft and checks its root and the angle of its blades.
///
/// @param lean   How its model lies.
/// @param plant  The tuft as the game placed it.
/// @return The angle of its blades from the ground's normal, in degrees.
static float raised_angle(const WSModGrassLean* lean, const WSModPlacedPlant plant) {
    const float root[3] = {lean->towards_x * lean->root, 0.0f, lean->towards_z * lean->root};
    const float reach = lean->root + sinf(lean->lean);
    const float tip[3] = {lean->towards_x * reach, cosf(lean->lean), lean->towards_z * reach};
    WSModPlacedPlant raised = plant;
    wsmod_grass_lean_raise(lean, &raised);
    float before[3];
    float after[3];
    float top[3];
    put_point(&plant, root, before);
    put_point(&raised, root, after);
    put_point(&raised, tip, top);
    float placed[3];
    wsmod_grass_lean_place(&raised, tip, placed);
    CHECK(fabsf(placed[0] - top[0]) + fabsf(placed[1] - top[1]) + fabsf(placed[2] - top[2]) < 0.001f);
    float height = 0.0f;
    for (size_t i = 0; i < 3; i++) {
        CHECK(fabsf(before[i] - after[i]) < 0.001f); // the root stays
        height += (top[i] - after[i]) * plant.up[i];
    }
    CHECK(raised.turn == plant.turn && raised.scale == plant.scale);
    return acosf(height / plant.scale) * DEGREES;
}

/// Runs the checks: which models are listed, and that tufts on flat and sloping ground, turned any way, end up within 5
/// degrees of 45 (6 on a steep slope), use that whole width, and do so alike each time.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(wsmod_grass_lean_of(u"Art\\Terrain\\_Galeras\\Clutter\\Clutter_Galeras_Grass_002.m3") != nullptr);
    CHECK(wsmod_grass_lean_of(u"clutter_galeras_grass_000.M3") != nullptr);
    CHECK(wsmod_grass_lean_of(u"Art\\Clutter_Galeras_Grass_Withered_000.m3") != nullptr);
    CHECK(wsmod_grass_lean_of(u"Art\\Clutter_Algoroc_DeadGrass_000.m3") == nullptr); // straw
    CHECK(!wsmod_grass_lean_of(u"Art\\Clutter_Ellevar_Grass_000.m3")->follows_ground);
    CHECK(wsmod_grass_lean_of(u"Art\\Clutter_Galeras_Grass_004.m3") == nullptr);
    CHECK(wsmod_grass_lean_of(u"Art\\Clutter_Galeras_Grass_000.m3x") == nullptr && wsmod_grass_lean_of(u"") == nullptr);

    static const uint16_t* const PATHS[] = {
            u"a\\Clutter_Galeras_Grass_000.m3", u"a\\Clutter_Galeras_Grass_001.m3", u"a\\Clutter_Galeras_Grass_002.m3",
            u"a\\Clutter_Galeras_Grass_003.m3", u"a\\Clutter_Ellevar_Grass_001.m3",
            u"a\\Clutter_Grass_SoftShortDirectional_Frosty_NWilds_001.m3", u"a\\Whitevale_GrassyField_grass_001.m3",
        };
    static const float UPS[][3] = {{0.0f, 1.0f, 0.0f}, {0.6f, 0.8f, 0.0f}, {-0.36f, 0.8f, 0.48f}};
    float least = 90.0f;
    float most = 0.0f;
    for (unsigned i = 0; i < 2100; i++) {
        const WSModGrassLean* lean = wsmod_grass_lean_of(PATHS[i % 7]);
        const float* up = UPS[i % 3];
        const float length = hypotf(lean->towards_x, lean->towards_z);
        CHECK(length > 0.998f && length < 1.002f);
        const WSModPlacedPlant plant = {
                .position = {(float)i * 0.37f, 5.0f, 100.0f - (float)i * 0.21f},
                .up = {up[0], up[1], up[2]},
                .turn = (float)(i % 63) * 0.1f - 3.1f,
                .scale = 0.5f + (float)(i % 7) * 0.25f,
            };
        const float angle = raised_angle(lean, plant);
        // on a steep slope the game's way of turning a plant adds a little
        const float over = i % 3 == 0 ? 0.05f : 1.0f;
        CHECK(angle > 40.0f - over && angle < 50.0f + over);
        CHECK(raised_angle(lean, plant) == angle);
        least = angle < least ? angle : least;
        most = angle > most ? angle : most;
    }
    CHECK(least < 40.5f && most > 49.5f);
    return check_report();
}
