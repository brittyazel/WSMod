// test_shaders.c - host unit tests of shaders of ours, as they are compiled (support/shader_run.h)
//
// What is here are mostly faults that were there once: a halo looked up in the wrong pixels, beams that did not know of
// clouds. Where it says "the card's", a Radeon RX 7900 XT gave that number for the same shader and values.
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/shader_run.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#include "graphics/cmaa2/cmaa2_shaders.h"
#include "graphics/godrays/godrays_shaders.h"
#include "graphics/lighting/hdr_look.h"
#include "graphics/lighting/hdr_shaders.h"
#include "graphics/lighting/hdr_sizes.h"
#include "graphics/lighting/lighting_shaders.h"
#include "graphics/lighting/options.h"
#include "graphics/lod/lod_shaders.h"
#include "graphics/shadows/shadow_filter_shaders.h"
#include "graphics/ssao/ssao_shaders.h"
#pragma GCC diagnostic pop

#include <math.h>
#include <string.h>

/// Runs a shader, which must be known.
#define RUN(shader, setup, result) CHECK(shader_run(shader, sizeof(shader), setup, result))

/// Puts an input in its register.
///
/// @param setup   Receives it.
/// @param shader  The shader.
/// @param size    Its size.
/// @param number  Which TEXCOORD.
/// @param values  Its numbers.
/// @param count   How many.
static void put_in(ShaderRunSetup* setup, const void* shader, const size_t size, const uint32_t number,
                   const float values[], const size_t count) {
    int first = 0;
    const int row = shader_run_input(shader, size, "TEXCOORD", number, &first);
    CHECK(row >= 0);
    memcpy(&setup->in[row < 0 ? 0 : row][first], values, count * sizeof *values);
}

// lighting's first step of the bloom: the light is the same all over, and the surfaces glow in four pixels

static float g_light[4]; ///< The light all over.
static float g_mark; ///< How much of the surfaces is glow, in the pixels that have any.
static bool g_everywhere; ///< They all have.

/// The light.
static void light_picture([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    memcpy(out, g_light, sizeof g_light);
}

/// The surfaces: of the color of the light, and glowing from the second to the third pixel each way.
static void surfaces_picture(const float at[3], const bool pixel, float out[4]) {
    CHECK(pixel);
    const bool inside = at[0] >= 2.0f && at[0] <= 3.0f && at[1] >= 2.0f && at[1] <= 3.0f;
    memcpy(out, g_light, sizeof g_light);
    out[3] = inside || g_everywhere ? g_mark : 0.0f;
}

/// Runs it for the pixel that is those four.
///
/// @param halo  How many times as bright the bloom is given what glows.
/// @param off   How far from the place the four meet at the card's rounding puts it.
/// @param out   Receives the light it hands on.
static void bloom(const float halo, const float off, float out[3]) {
    const float settings[12] = {65536.0f, 2.0f, 1.0f, 0.2f, 0.0f, 1.0f, 0.6f, 1.0f, halo};
    ShaderRunSetup setup = {
            .buffers[12] = settings, .buffer_rows[12] = 3, .textures = {[0] = light_picture, [12] = surfaces_picture},
            .sizes = {[0] = {8.0f, 8.0f}, [12] = {8.0f, 8.0f}},
        };
    const float uv[2] = {1.5f / 4.0f + off, 1.5f / 4.0f + off};
    put_in(&setup, lighting_bloom_ps, sizeof lighting_bloom_ps, 0, uv, 2);
    ShaderRunResult result;
    RUN(lighting_bloom_ps, &setup, &result);
    const float scale = result.out[0][3] * 3.0f + 1.0f; // as the game's next step takes it apart
    for (size_t i = 0; i < 3; i++) {
        out[i] = result.out[0][i] * scale;
    }
}

/// What glows is handed on brighter, found in its own four pixels whichever way the card rounds; a wall is not.
static void test_halos() {
    static const float neon[4] = {0.1f, 0.3f, 0.7f, 1.0f};
    memcpy(g_light, neon, sizeof neon);
    g_mark = 1.0f;
    float out[3];
    static const float offs[] = {0.0f, 1e-6f, -1e-6f};
    for (size_t i = 0; i < 3; i++) {
        bloom(2.0f, offs[i], out);
        CHECK(near(out[0], 0.2f, 1e-4f) && near(out[1], 0.6f, 1e-4f) && near(out[2], 1.4f, 1e-4f)); // the card's
    }
    bloom(1.0f, 0.0f, out);
    CHECK(near(out[2], 0.7f, 1e-5f));
    g_mark = 0.0f;
    bloom(2.0f, 0.0f, out);
    CHECK(near(out[2], 0.7f, 1e-5f));
    static const float white[4] = {1.5f, 1.5f, 1.5f, 1.0f}; // past the most that the rest is given, twice white
    memcpy(g_light, white, sizeof white);
    g_mark = 1.0f;
    bloom(2.0f, 0.0f, out);
    CHECK(near(out[0], 3.0f, 1e-4f)); // the card's
}

/// The last color pass: without HDR what glows is as all else, and with it 2.5 times the light, in the picture's steps.
static void test_glow_in_hdr() {
    static const float amber[4] = {0.5f, 0.3f, 0.1f, 1.0f};
    memcpy(g_light, amber, sizeof amber);
    g_everywhere = true;
    static const float world[12] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f, 1.0f};
    float shown[2][2];
    for (int hdr = 0; hdr < 2; hdr++) {
        for (int glows = 0; glows < 2; glows++) {
            g_mark = glows ? 1.0f : 0.0f;
            const float settings[12] = {65536.0f, 2.0f, 1.0f, 0.2f, (float)hdr, 1.6f, 0.6f, 2.5f, 1.0f};
            ShaderRunSetup setup = {
                    .buffers = {[0] = world, [12] = settings}, .buffer_rows = {[0] = 3, [12] = 3},
                    .textures = {[0] = light_picture, [12] = surfaces_picture}, .sizes[12] = {8.0f, 8.0f},
                };
            const float uv[2] = {0.3f, 0.3f};
            put_in(&setup, lighting_world_ps, sizeof lighting_world_ps, 0, uv, 2);
            ShaderRunResult result;
            RUN(lighting_world_ps, &setup, &result);
            shown[hdr][glows] = result.out[0][0];
        }
    }
    CHECK(near(shown[0][0], 0.5f, 1e-4f) && shown[0][1] == shown[0][0]);
    CHECK(near(shown[1][0], 0.5f, 1e-4f) && near(shown[1][1], 0.5f * powf(2.5f, 1.0f / 2.2f), 1e-3f));
    g_everywhere = false;
}

// godrays' light at full size, in a scene of one depth

static float g_cloud; ///< How much cloud there is, all around; below 0: another for each way (cloud_at).

/// Nothing solid is near.
static void far_depth([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = 0.0f;
}

/// How much of the air is sunlit, how far it was looked, and how much air that is.
static void marched([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    static const float here[4] = {0.9f, 100.0f, 0.8f, 0.0f};
    memcpy(out, here, sizeof here);
}

/// The same all around.
static void around([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = 0.2f;
    out[1] = 0.8f;
}

/// How much cloud there is one way, where it is another for each.
///
/// @param way  The way, in the cube's space.
/// @return It.
static float cloud_at(const float way[3]) {
    const float length = sqrtf(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
    return 0.5f + (0.3f * way[0] + 0.15f * way[2]) / length;
}

/// The sky's cube.
static void sky_cube(const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[3] = g_cloud >= 0.0f ? g_cloud : cloud_at(at);
}

/// Turns a way in the world into the view's space.
///
/// @param view  The view's axes.
/// @param way   The way.
/// @param out   Receives it.
static void to_view(const float view[3][3], const float way[3], float out[3]) {
    for (size_t k = 0; k < 3; k++) {
        out[k] = view[k][0] * way[0] + view[k][1] * way[1] + view[k][2] * way[2];
    }
}

/// The view, turned twice.
static const float view[3][3] = {{0.8f, 0.0f, -0.6f}, {0.168f, 0.96f, 0.224f}, {0.576f, -0.28f, 0.768f}};
static const float way[3] = {-0.5f, 0.70710678f, -0.5f}; ///< The game's way to the clouds.
static const float from[3] = {30.0f, -12.0f, 55.0f}; ///< Where their shadows are measured from, in the view's space.

/// The cloud over the middle of the air the beam goes through, worked out in the world.
///
/// @return How much there is.
static float cloud_over_beam() {
    // (pixel 2, 2: the ray is 0 to both sides. The air is looked along for 100 m)
    const float middle[3] = {-from[0], -from[1], -50.0f - from[2]};
    float there[3];
    for (size_t axis = 0; axis < 3; axis++) {
        there[axis] = view[0][axis] * middle[0] + view[1][axis] * middle[1] + view[2][axis] * middle[2];
    }
    const float along = (500.0f - there[1]) / way[1];
    for (size_t axis = 0; axis < 3; axis++) {
        there[axis] += way[axis] * along;
    }
    there[2] = -there[2]; // the cube has north and south the other way around
    return cloud_at(there);
}

/// How bright a beam is.
///
/// @param clouds  How much cloud there is, all around.
/// @param cube    There is a picture of it.
/// @return Its red.
static float beam(const float clouds, const bool cube) {
    // the lighting's constants, as FUN_14025e420 and FUN_14025e8c0 write them
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    float camera[17][4] = {{0.25f, 0.25f}, {0.02f, 0.02f, -0.01f, -0.01f}, {100.0f, 0.0f, 1.0f}};
    float view_way[3];
    float view_up[3];
    to_view(view, way, view_way);
    to_view(view, up, view_up);
    for (size_t k = 0; k < 3; k++) {
        camera[10][k] = view[k][0];
        camera[11][k] = view[k][1];
        camera[12][k] = -view[k][2];
        camera[13][k] = -view_up[k] / way[1];
        camera[14][k] = view_way[k];
    }
    camera[13][3] = 500.0f / way[1];
    const float light[15][4] = {
            [7] = {0.0f, 0.0f, -1.0f}, [8] = {1.0f, 1.0f, 1.0f}, [10] = {from[0], from[1], from[2], 0.6f},
            [11] = {0.0f, 0.01f}, [12] = {0.01f}, [13] = {0.0f, -0.001f},
        };
    static const float beams[8] = {1.0f, 140.0f, 0.15f, 8.0f, 20.0f, 0.0f, 1.0f, 0.0f};
    g_cloud = clouds;
    ShaderRunSetup setup = {
            .buffers = {camera[0], light[0], beams}, .buffer_rows = {17, 15, 2},
            .textures = {[3] = far_depth, [7] = cube ? sky_cube : nullptr, [10] = marched, [11] = around},
            .sizes = {[3] = {4.0f, 4.0f}, [10] = {4.0f, 4.0f}, [11] = {4.0f, 4.0f}},
        };
    const int place = shader_run_input(godrays_color_ps, sizeof godrays_color_ps, "SV_Position", 0, nullptr);
    CHECK(place >= 0);
    setup.in[place][0] = 2.5f;
    setup.in[place][1] = 2.5f;
    ShaderRunResult result;
    RUN(godrays_color_ps, &setup, &result);
    return result.out[0][0];
}

/// Beams are as much weaker under a cloud as the ground is, and the cloud is the one the game looks up.
static void test_beams_under_clouds() {
    const float clear = beam(0.0f, true);
    CHECK(near(clear, 1.4424f, 1e-3f)); // the card's
    CHECK(near(beam(1.0f, true) / clear, 0.4f, 1e-4f) && near(beam(0.5f, true) / clear, 0.7f, 1e-4f));
    CHECK(near(beam(-1.0f, true) / clear, 1.0f - 0.6f * cloud_over_beam(), 1e-4f));
    CHECK(beam(1.0f, false) == clear);
}

// ssao's last pass: a surface, the light that was there, and how open the place is

static float g_surface[4];
static float g_open;

/// The surface.
static void surface([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    memcpy(out, g_surface, sizeof g_surface);
}

/// What was there before.
static void before([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = 0.05f;
}

/// How open it is.
static void open_sky([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = g_open;
}

/// What a surface keeps of the light a round put on it.
///
/// @param glow  How much of its color is glow.
/// @param open  How open the place is.
/// @return Its share.
static float kept(const float glow, const float open) {
    static const float settings[4] = {0.2f};
    static const float scale[4] = {1.0f};
    g_surface[0] = 0.8f;
    g_surface[3] = glow;
    g_open = open;
    const ShaderRunSetup setup = {
            .buffers = {settings, scale}, .buffer_rows = {1, 1}, .textures = {surface, before, open_sky},
            .sizes = {{4.0f, 4.0f}, {4.0f, 4.0f}, {4.0f, 4.0f}},
        };
    ShaderRunResult result;
    RUN(ssao_direct_ps, &setup, &result);
    const float lit = 0.05f + 0.8f * glow + 0.8f * (1.0f - glow) * 0.5f;
    return (result.out[0][0] + lit * result.out[0][3]) / lit; // as it is blended
}

/// A lamp is as bright in a corner as in the open, and a wall is not.
static void test_glow_in_corners() {
    CHECK(near(kept(1.0f, 1.0f), 1.0f, 1e-4f) && near(kept(0.0f, 1.0f), 1.0f, 1e-4f));
    CHECK(near(kept(1.0f, 0.1f), 1.0f, 1e-4f));
    CHECK(kept(0.0f, 0.1f) < 0.9f);
}

// lod's simple shapes

static constexpr size_t FAR_ROWS = 31; ///< Of far_view.hlsl's constants, and where some are.
static constexpr size_t FAR_SUN = 9;
static constexpr size_t FAR_TO_SUN = 10;
static constexpr size_t FAR_AXES = 11;
static constexpr size_t FAR_GLOW = 27;
static constexpr size_t FAR_CLOUDS = 28;
static constexpr size_t FAR_CLOUDS_WAY = 29;
static constexpr size_t FAR_CLOUDS_PLANE = 30;

/// The detailed world has nothing there.
static void no_world([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = 1.0f;
}

/// What a far surface that faces the sun looks like.
///
/// @param color   Its color.
/// @param glow    What it glows.
/// @param clouds  How much cloud there is.
/// @param bloom   From what light on the bloom adds to it, and how much.
/// @return Its red.
static float far_surface(const float color, const float glow, const float clouds, const float bloom[2]) {
    float far[31][4] = {};
    static_assert(sizeof far / sizeof far[0] == FAR_ROWS);
    far[FAR_SUN][0] = 1.0f;
    far[FAR_TO_SUN][1] = 1.0f;
    for (size_t axis = 0; axis < 3; axis++) {
        far[FAR_AXES + axis][axis] = 1.0f;
    }
    far[FAR_GLOW][0] = 2.5f;
    memcpy(&far[FAR_GLOW][1], bloom, 2 * sizeof *bloom);
    far[FAR_CLOUDS][3] = 0.6f;
    far[FAR_CLOUDS_WAY][1] = 1.0f;
    far[FAR_CLOUDS_PLANE][1] = -1.0f;
    far[FAR_CLOUDS_PLANE][3] = 500.0f;
    g_cloud = clouds;
    ShaderRunSetup setup = {
            .buffers[11] = far[0], .buffer_rows[11] = FAR_ROWS, .textures = {[18] = sky_cube, [25] = no_world},
            .sizes[25] = {4.0f, 4.0f},
        };
    const void* shader = lod_simple_ps;
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    static const float one = 1.0f;
    put_in(&setup, shader, sizeof lod_simple_ps, 1, up, 3);
    put_in(&setup, shader, sizeof lod_simple_ps, 2, &color, 1);
    put_in(&setup, shader, sizeof lod_simple_ps, 3, &one, 1);
    put_in(&setup, shader, sizeof lod_simple_ps, 7, &glow, 1);
    ShaderRunResult result;
    RUN(lod_simple_ps, &setup, &result);
    CHECK(!result.discarded);
    return result.out[0][0];
}

/// Far things are darker under clouds but for what they glow, and that is so bright that with what the bloom adds it is as
/// many times its light as was asked for.
static void test_far_surfaces() {
    static const float no_bloom[2] = {};
    static const float bloom[2] = {0.2f, 0.8f};
    CHECK(near(far_surface(1.0f, 0.0f, 0.0f, no_bloom), 0.83f, 1e-4f));
    CHECK(near(far_surface(1.0f, 0.0f, 1.0f, no_bloom), 0.83f * 0.4f, 1e-4f));
    CHECK(near(far_surface(0.0f, 0.04f, 1.0f, bloom), 0.1f, 1e-4f)); // too dim for the bloom: it has all of it itself
    const float bright = far_surface(0.0f, 0.4f, 1.0f, bloom);
    CHECK(bright < 1.0f && near(bright + (bright - 0.2f) * 0.8f, 1.0f, 1e-4f));
}

/// A corner's rows, and how the object is drawn.
static float g_corner[3][4];

/// The one.
static void corners(const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    memcpy(out, g_corner[(size_t)at[0] % 3], 4 * sizeof *out);
}

/// The other: at the middle, one in size, not turned, and not tinted.
static void drawn(const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    static const float rows[4][4] = {{[3] = 1.0f}, {[3] = 1.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {}};
    memcpy(out, rows[(size_t)at[0] % 4], 4 * sizeof *out);
}

/// What a corner glows comes out of its one number as simple_shape.c packs it.
static void test_packed_glow() {
    static const float roots[3] = {255.0f, 51.0f, 128.0f};
    g_corner[1][3] = (roots[0] * 256.0f + roots[1]) * 256.0f + roots[2];
    static const float far[31][4] = {};
    const ShaderRunSetup setup = {
            .buffers[11] = far[0], .buffer_rows[11] = FAR_ROWS, .textures = {[27] = drawn, [28] = corners},
            .sizes = {[27] = {1e9f, 1e9f}, [28] = {1e9f, 1e9f}},
        };
    ShaderRunResult result;
    RUN(lod_simple_vs, &setup, &result);
    bool found = false;
    for (size_t row = 0; row < SHADER_RUN_VALUES; row++) {
        const float* out = result.out[row];
        found = found || (near(out[0], 4.0f, 1e-3f) && near(out[1], 0.16f, 1e-3f) &&
            near(out[2], 4.0f * (128.0f / 255.0f) * (128.0f / 255.0f), 1e-3f));
    }
    CHECK(found);
}

// cmaa2's last step, on a line one pixel wide and on the edge of something larger

static float g_wide; ///< How wide what is bright is, in pixels.

/// Dark, and bright from the fourth row on.
static void bright_rows(const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    const bool bright = at[1] >= 4.0f && at[1] < 4.0f + g_wide;
    out[0] = out[1] = out[2] = bright ? 0.8f : 0.1f;
    out[3] = 1.0f;
}

/// What it makes of a pixel in the fourth row.
///
/// @param wide  How wide what is bright is.
/// @return Its red.
static float given(const float wide) {
    g_wide = wide;
    static const float fold[4] = {1.0f, 1.0f, 1.0f, 0.0f}; // a picture that ends at white
    ShaderRunSetup setup = {
            .buffers[11] = fold, .buffer_rows[11] = 1, .textures = {[0] = bright_rows, [10] = bright_rows},
            .sizes = {[0] = {16.0f, 16.0f}, [10] = {16.0f, 16.0f}},
        };
    const int place = shader_run_input(cmaa2_give_ps, sizeof cmaa2_give_ps, "SV_Position", 0, nullptr);
    setup.in[place < 0 ? 0 : place][0] = 8.5f;
    setup.in[place < 0 ? 0 : place][1] = 4.5f;
    ShaderRunResult result;
    RUN(cmaa2_give_ps, &setup, &result);
    return result.out[0][0];
}

/// A bright line one pixel thin is softened, and the edge of a surface stays as sharp as it is.
static void test_thin_lines() {
    CHECK(given(1.0f) < 0.7f && given(1.0f) > 0.3f);
    CHECK(near(given(8.0f), 0.8f, 1e-5f));
}

// the finished frame in HDR

static float g_drawn; ///< The picture, all over.

/// It.
static void picture([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = out[1] = out[2] = g_drawn;
    out[3] = 1.0f;
}

/// How bright a pixel of the picture is shown, in nits.
///
/// @param drawn  It, in the picture's steps.
/// @param white  How bright white is.
/// @param room   How far past that the monitor goes.
/// @return So bright.
static float nits(const float drawn, const float white, const float room) {
    g_drawn = drawn;
    const WSModHdrLook display = {.way = WSMOD_SHOWN_HDR10, .white_nits = white, .room = room};
    const ShaderRunSetup setup = {
            .buffers[0] = (const float*)&display, .buffer_rows[0] = 1, .textures[0] = picture, .sizes[0] = {4.0f, 4.0f},
        };
    ShaderRunResult result;
    RUN(hdr_show_ps, &setup, &result);
    const float root = powf(result.out[0][0], 1.0f / 78.84375f); // PQ, turned around
    return 10000.0f * powf(fmaxf(root - 0.8359375f, 0.0f) / (18.8515625f - 18.6875f * root), 1.0f / 0.1593017578125f);
}

/// The same in scRGB: 1 is 80 nits.
///
/// @param drawn  It, in the picture's steps.
/// @param white  How bright white is.
/// @param room   How far past that the monitor goes.
/// @return So bright.
static float nits_in_scrgb(const float drawn, const float white, const float room) {
    g_drawn = drawn;
    const WSModHdrLook display = {.way = WSMOD_SHOWN_SCRGB, .white_nits = white, .room = room};
    const ShaderRunSetup setup = {
            .buffers[0] = (const float*)&display, .buffer_rows[0] = 1, .textures[0] = picture, .sizes[0] = {4.0f, 4.0f},
        };
    ShaderRunResult result;
    RUN(hdr_show_ps, &setup, &result);
    return result.out[0][0] * 80.0f;
}

/// White is as bright as it is set, half a picture's step as the system shows it, and the brightest light stays below the
/// monitor's most.
static void test_nits() {
    CHECK(near(nits(1.0f, 203.0f, 1.2167f), 203.0f, 3.0f));
    CHECK(near(nits(0.5f, 203.0f, 1.2167f), 203.0f * powf(0.5f, 2.2f), 1.5f));
    const float most = nits(8.0f, 203.0f, 1.2167f);
    CHECK(most > 430.0f && most < 456.0f);
    static const float DRAWN[] = {0.2f, 0.5f, 1.0f, 1.4f, 8.0f}; // as bright in either format
    for (size_t i = 0; i < sizeof DRAWN / sizeof DRAWN[0]; i++) {
        const float light = nits(DRAWN[i], 203.0f, 1.2167f);
        CHECK(near(nits_in_scrgb(DRAWN[i], 203.0f, 1.2167f), light, 1.0f + light * 0.02f));
    }
    CHECK(nits_in_scrgb(0.0f, 203.0f, 1.2167f) == 0.0f);
}

// the last color pass over many lights and colors: without HDR the picture is the game's own range, as it was before
// there was HDR, and with it what is brighter is shown brighter

static float g_glare[4]; ///< What the bloom adds.
/// The game's constants: gamma, saturation, contrast, and so on.
static const float WORLD[12] = {1.1f, 1.15f, 1.08f, 1.05f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f, 0.9f};
/// The same without contrast, which takes dark colors below 0, where the game shows them as if they were above.
static const float PLAIN_WORLD[12] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f, 1.0f};
static const float EYE[3] = {0.2125f, 0.7154f, 0.0721f}; ///< The game's weights.

/// The bloom.
static void glare([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    memcpy(out, g_glare, sizeof g_glare);
}

/// A table that grades colors: a power, each channel its own.
static void grading(const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    for (size_t i = 0; i < 3; i++) {
        out[i] = powf(fmaxf((at[i] - 0.03125f) / 0.9375f, 0.0f), 1.05f);
    }
}

/// A number from 0 to 1, the next of a fixed row of them.
///
/// @param state  Where in the row; changed.
/// @return It.
static float next_number(uint32_t* state) {
    *state = *state * 1664525u + 1013904223u;
    return (float)(*state >> 8) / 16777216.0f;
}

/// What the last color pass makes of g_light and g_glare.
///
/// @param world      The game's constants.
/// @param constants  What the feature gives it.
/// @param graded     With the table.
/// @param out        Receives the pixel.
static void last_pass(const float world[12], const WSModLightingConstants* constants, const bool graded, float out[4]) {
    ShaderRunSetup setup = {
            .buffers = {[0] = world, [12] = (const float*)constants}, .buffer_rows = {[0] = 3, [12] = 3},
            .textures = {[0] = light_picture, [1] = glare, [2] = grading, [12] = surfaces_picture},
            .sizes[12] = {8.0f, 8.0f},
        };
    const float uv[2] = {0.3f, 0.3f};
    ShaderRunResult result;
    if (graded) {
        put_in(&setup, lighting_world_graded_ps, sizeof lighting_world_graded_ps, 0, uv, 2);
        RUN(lighting_world_graded_ps, &setup, &result);
    }
    else {
        put_in(&setup, lighting_world_ps, sizeof lighting_world_ps, 0, uv, 2);
        RUN(lighting_world_ps, &setup, &result);
    }
    memcpy(out, result.out[0], 4 * sizeof *out);
}

/// What it was before there was HDR (0.4.1), worked out here. Against that version's own shaders it was the same for
/// 40,000 pixels (2027-01-01).
///
/// @param keep_hue  How much of its hue a color past white keeps.
/// @param graded    With the table.
/// @param out       Receives the color.
static void as_before_hdr(const float keep_hue, const bool graded, float out[3]) {
    float color[3];
    float luminance = 0.0f;
    for (size_t i = 0; i < 3; i++) {
        color[i] = powf(fmaxf(g_light[i], 0.0f), WORLD[11]) + g_glare[i];
        luminance += color[i] * EYE[i];
    }
    for (size_t i = 0; i < 3; i++) {
        const float gray = luminance * WORLD[4 + i];
        const float saturated = (color[i] - gray) * WORLD[1] + gray;
        color[i] = ((saturated - WORLD[8 + i]) * WORLD[2] + WORLD[8 + i]) * WORLD[3];
    }
    const float most = fmaxf(color[0], fmaxf(color[1], color[2]));
    const float way = fminf(fmaxf((most - 2.0f) / 6.0f, 0.0f), 1.0f);
    const float whitened = way * way * (3.0f - 2.0f * way);
    for (size_t i = 0; i < 3; i++) {
        const float as_one = color[i] / fmaxf(most, 1.0f);
        const float hue_kept = as_one + (1.0f - as_one) * whitened;
        const float cut_off = fminf(color[i], 1.0f);
        float within = cut_off + (hue_kept - cut_off) * keep_hue;
        if (graded) {
            within = powf(fmaxf(within, 0.0f), 1.05f);
        }
        out[i] = fminf(powf(fabsf(within), WORLD[0]), 1.0f);
    }
}

/// The feature's values, as they are without any setting.
///
/// @return They.
static WSModLightingOptions usual_options() {
    WSModIni ini;
    char error[160];
    WSModLightingOptions options = {};
    CHECK(wsmod_ini_parse("[lighting]\n", &ini, error, sizeof error));
    const WSModIniSection section = {.ini = &ini, .name = "lighting"};
    CHECK(wsmod_lighting_options_read(&section, &options, error, sizeof error));
    wsmod_ini_free(&ini);
    return options;
}

/// Without HDR none of what it does is in the picture, whatever glows.
static void test_same_without_hdr() {
    const WSModLightingOptions options = usual_options();
    const WSModLightingConstants constants = wsmod_lighting_constants(&options, false, 1.0f, 1.0f);
    uint32_t state = 1;
    g_everywhere = true;
    for (int i = 0; i < 4000; i++) {
        const float bright = powf(10.0f, next_number(&state) * 3.0f - 2.0f); // .01 to 10
        for (size_t k = 0; k < 3; k++) {
            g_light[k] = next_number(&state) * bright - (i % 7 == 0 ? 0.05f : 0.0f); // light draws can go below 0
            g_glare[k] = next_number(&state) * 0.3f;
        }
        g_mark = next_number(&state);
        const bool graded = i % 2 == 1;
        float now[4];
        float before_hdr[3];
        last_pass(WORLD, &constants, graded, now);
        as_before_hdr(constants.keep_hue, graded, before_hdr);
        for (size_t k = 0; k < 3; k++) {
            CHECK(near(now[k], before_hdr[k], 1e-4f));
        }
    }
    g_everywhere = false;
    memset(g_glare, 0, sizeof g_glare);
}

static float g_color[3]; ///< The picture's color, all over.

/// It.
static void color_picture([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    memcpy(out, g_color, sizeof g_color);
    out[3] = 1.0f;
}

/// Light that rises is shown brighter and brighter, to the eye, from the last color pass to the monitor, and never past
/// the monitor's most: in many colors, of things that glow and not, on monitors with much room past white and little.
static void test_light_rises() {
    static const float MONITORS[][2] = {{203.0f, 450.0f}, {203.0f, 1000.0f}, {300.0f, 450.0f}, {203.0f, 230.0f}};
    const WSModLightingOptions options = usual_options();
    uint32_t state = 7;
    g_everywhere = true;
    for (size_t monitor = 0; monitor < sizeof MONITORS / sizeof MONITORS[0]; monitor++) {
        const WSModHdrDisplay display = {
                .hdr = true, .windows = WSMOD_HDR_SWITCH_ON, .white_nits = MONITORS[monitor][0],
                .peak_nits = MONITORS[monitor][1],
            };
        const WSModHdrLook look = wsmod_hdr_look(&display, &options);
        const WSModLightingConstants constants = wsmod_lighting_constants(&options, false, 1.0f, look.room + 1.0f);
        for (int hue = 0; hue < 16; hue++) {
            const float color[3] = {next_number(&state), next_number(&state), next_number(&state)};
            g_mark = hue % 2 == 0 ? 0.0f : 1.0f;
            float last = 0.0f;
            for (float bright = 0.02f; bright < 16.0f; bright *= 1.06f) {
                for (size_t k = 0; k < 3; k++) {
                    g_light[k] = color[k] * bright;
                }
                float drawn[4];
                last_pass(PLAIN_WORLD, &constants, false, drawn);
                memcpy(g_color, drawn, sizeof g_color);
                const ShaderRunSetup setup = {
                        .buffers[0] = (const float*)&look, .buffer_rows[0] = 1, .textures[0] = color_picture,
                        .sizes[0] = {4.0f, 4.0f},
                    };
                ShaderRunResult result;
                RUN(hdr_show_ps, &setup, &result);
                const float* shown = result.out[0];
                const float to_the_eye = shown[0] * EYE[0] + shown[1] * EYE[1] + shown[2] * EYE[2];
                CHECK(to_the_eye >= last * 0.9999f);
                CHECK(fmaxf(shown[0], fmaxf(shown[1], shown[2])) * 80.0f <= MONITORS[monitor][1] * 1.001f);
                last = to_the_eye;
            }
            CHECK(last > 0.0f);
        }
    }
    g_everywhere = false;
}

// shadows' filter: level ground seen from above, with something level over all of it

static constexpr float MAP_DEPTH_PER_M = 0.001f; ///< Of height.
static constexpr float MAP_UV_PER_M = 1.0f / 218.0f;
static constexpr float LIGHT_SLANT = 2.14f; ///< Meters over the ground for each down: a moon 25 degrees up.
static float g_over_m; ///< How high what casts the shadow is.
static float g_stored; ///< The light left by the shade the game has stored in the ground: 1 is none.
static float g_said[4]; ///< What the pass before made of the block.

/// The scene's depth: the same all over.
static void level_depth([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = 0.5f;
}

/// The game's shadow map. (The ground is at half of its depth.)
static void level_map([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[0] = 0.5f - g_over_m * MAP_DEPTH_PER_M;
}

/// The surface, whose third number is the stored shade.
static void stored_shade([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    out[2] = g_stored;
}

/// The blocks.
static void said_blocks([[maybe_unused]] const float at[3], [[maybe_unused]] const bool pixel, float out[4]) {
    memcpy(out, g_said, sizeof g_said);
}

/// How much of the light is left under something, by the filter's passes one after the other.
///
/// @param over_m      How high it is.
/// @param far_gone_m  From how far over the ground nothing casts a shadow any more.
/// @param away_m      How far away the ground is.
/// @param ends_m      How far away shadows end.
/// @return From 0 to 1.
static float left_from(const float over_m, const float far_gone_m, const float away_m, const float ends_m) {
    const float camera[3][4] = {{1.0f / 64.0f, 1.0f / 64.0f}, {1.0f, 1.0f, -0.5f, -0.5f}, {away_m, 0.0f, 1.0f}};
    const float light[15][4] = {
            // (up is the third axis: the view is straight down)
            [11] = {MAP_UV_PER_M, 0.0f, MAP_UV_PER_M * LIGHT_SLANT, 0.5f + MAP_UV_PER_M * LIGHT_SLANT * away_m},
            [12] = {0.0f, MAP_UV_PER_M, 0.0f, 0.5f},
            [13] = {0.0f, 0.0f, -MAP_DEPTH_PER_M, 0.5f - away_m * MAP_DEPTH_PER_M},
            [14] = {[3] = 1.0f / (ends_m * ends_m)},
        };
    // laid out as FilterSettings (shadow_filter.c): the radius and its growth, the widest, the sunlight, ...
    const float filter[28] = {
            0.01f, 0.005f, 0.4f, 1.0f, 0.1f, 3.0f, [18] = 0.0f, [22] = 1.0f / (ends_m * ends_m), [26] = far_gone_m,
        };
    g_over_m = over_m;
    ShaderRunSetup setup = {
            .buffers = {camera[0], light[0], filter}, .buffer_rows = {3, 15, 7},
            .textures = {[2] = stored_shade, [3] = level_depth, [9] = level_map, [13] = said_blocks},
            .sizes = {[2] = {64.0f, 64.0f}, [3] = {64.0f, 64.0f}, [9] = {4096.0f, 4096.0f}, [13] = {16.0f, 16.0f}},
        };
    const int block = shader_run_input(shadows_blocks_ps, sizeof shadows_blocks_ps, "SV_Position", 0, nullptr);
    CHECK(block >= 0);
    setup.in[block][0] = 8.5f;
    setup.in[block][1] = 8.5f;
    ShaderRunResult result;
    RUN(shadows_blocks_ps, &setup, &result);
    memcpy(g_said, result.out[0], sizeof g_said);
    const int place = shader_run_input(shadows_filter_ps, sizeof shadows_filter_ps, "SV_Position", 0, nullptr);
    CHECK(place >= 0);
    setup.in[place][0] = 34.5f;
    setup.in[place][1] = 34.5f;
    RUN(shadows_filter_ps, &setup, &result);
    return result.out[0][0];
}

/// The same right below the camera, far within where shadows end.
static float left_under(const float over_m, const float far_gone_m) {
    return left_from(over_m, far_gone_m, 10.0f, 1000.0f);
}

/// Near the camera the light is what our shadows leave, whatever shade is stored in the ground; where they end it is the
/// stored shade; and on the way there it goes from one to the other without a line.
static void test_stored_shade() {
    static constexpr float ENDS_M = 70.0f;
    for (int shaded = 0; shaded < 2; shaded++) {
        const float over_m = shaded ? 20.0f : 0.0f; // (at 0 nothing is there but the ground)
        g_stored = shaded ? 1.0f : 0.0f;
        const float near_by = shaded ? 0.0f : 1.0f;
        CHECK(near(left_from(over_m, 0.0f, 10.0f, ENDS_M), near_by, 1e-3f));
        CHECK(near(left_from(over_m, 0.0f, 27.0f, ENDS_M), near_by, 1e-3f));
        CHECK(near(left_from(over_m, 0.0f, 49.0f, ENDS_M), 0.5f, 0.02f));
        CHECK(near(left_from(over_m, 0.0f, 69.9f, ENDS_M), g_stored, 1e-2f));
        float last = near_by;
        for (float away_m = 20.0f; away_m < 70.0f; away_m += 1.0f) {
            const float left = left_from(over_m, 0.0f, away_m, ENDS_M);
            CHECK(fabsf(left - last) < 0.04f); // a meter's share
            last = left;
        }
    }
    g_stored = 0.0f;
}

/// What is far off in the light's way has no shadow any more before the game takes it out of its map, and on the way
/// there its shadow fades without a step.
static void test_far_casters() {
    static constexpr float GONE_M = 520.0f; // 243 m up
    CHECK(left_under(20.0f, GONE_M) == 0.0f && left_under(190.0f, GONE_M) == 0.0f);
    CHECK(left_under(245.0f, GONE_M) == 1.0f && left_under(320.0f, GONE_M) == 1.0f);
    CHECK(near(left_under(218.7f, GONE_M), 0.5f, 0.05f));
    CHECK(left_under(320.0f, 0.0f) == 0.0f); // the view distance is not known
    float last = 0.0f;
    for (float over_m = 180.0f; over_m < 260.0f; over_m += 1.0f) {
        const float left = left_under(over_m, GONE_M);
        CHECK(left >= last && left - last < 0.04f);
        last = left;
    }
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_halos();
    test_glow_in_hdr();
    test_beams_under_clouds();
    test_glow_in_corners();
    test_far_surfaces();
    test_packed_glow();
    test_thin_lines();
    test_nits();
    test_same_without_hdr();
    test_light_rises();
    test_far_casters();
    test_stored_shade();
    return check_report();
}
