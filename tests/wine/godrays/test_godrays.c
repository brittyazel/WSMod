// test_godrays.c - test of when `godrays` has beams worked out and added, and by what, on stand-ins for its passes and
// for the game
//
// A Windows program, run under Wine by run_wine_test.sh.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/godrays/beam_passes.h"
#include "graphics/godrays/godrays.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/marks.h"
#include "platform/files.h"
#include "platform/game/outdoor_light.h"
#include "platform/game/picture_shaders.h"
#include "platform/game/scene_view.h"
#include "platform/game/sky_light.h"
#include "platform/game/world.h"
#include "platform/log.h"
#include "utils/shader_scan.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static WSModD3D11Listener g_listener;

// the game's shaders, told by their bytecode's first letter: one that lights, one that reads the light, another
static const char LIGHTS[] = "lights";
static const char READS[] = "reads";
static const char OTHER[] = "other";
static uint32_t g_roles[3]; ///< What was noted on each; 0: nothing.
static uint32_t* g_drawn; ///< That of the shader the next draw is made with.

// the game
static alignas(16) uint8_t g_scene[0x1000];
static float g_light[WSMOD_SUN_BLOCK_FLOATS];
static const uint8_t* g_player = g_scene; ///< nullptr: not in the world.
static float g_feet = 10.0f;
static bool g_moved; ///< skybox has put the light elsewhere: so high, and with so much of the game's kept.
static float g_up;
static float g_kept;
static float g_share = 1.0f; ///< How much light it gives, as one hands over to the other.

// what the feature did
static unsigned g_worked_out;
static unsigned g_added;
static WSModBeamFrame g_frame;
static float g_air_m;
static float g_air_above;
static bool g_map = true; ///< The light is drawn by the sun's shadow map.
static bool g_follows;
static bool g_off; ///< The off switch's file is there.

/// Drops the line.
void wsmod_log([[maybe_unused]] const char* format, ...) {}

/// Keeps it.
bool wsmod_d3d11_listen([[maybe_unused]] const char* name, const WSModD3D11Listener* listener) {
    g_listener = *listener;
    return true;
}

/// None.
ID3D11DeviceContext1* wsmod_d3d11_context1([[maybe_unused]] ID3D11DeviceContext* context) {
    return nullptr;
}

/// On the shader, which is its place in g_roles.
bool wsmod_d3d11_mark_set(ID3D11DeviceChild* object, [[maybe_unused]] const GUID* guid, const void* value,
                          const UINT size) {
    CHECK(size == sizeof(uint32_t));
    memcpy(object, value, size);
    return true;
}

/// As noted on the shader drawn with.
bool wsmod_d3d11_mark_drawn([[maybe_unused]] WSModD3D11MarkCache* cache, [[maybe_unused]] ID3D11DeviceContext* context,
                            [[maybe_unused]] const GUID* guid, void* value, const UINT size) {
    memcpy(value, g_drawn, size);
    return *g_drawn != 0;
}

/// By the letter.
bool wsmod_shader_scan_compares(const void* bytecode, [[maybe_unused]] const size_t size) {
    return *(const char*)bytecode == 'l';
}

/// By the letter.
WSModPictureShader wsmod_picture_shader(const void* bytecode, [[maybe_unused]] const size_t size) {
    return *(const char*)bytecode == 'r' ? WSMOD_PICTURE_BLOOM : WSMOD_PICTURE_NONE;
}

/// The file's name is not looked at: there is one switch.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, [[maybe_unused]] const char* relative) {
    return true;
}

/// As g_off says.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_off;
    file_switch->on = g_off;
    return changed;
}

/// There is no file.
bool wsmod_file_text_init([[maybe_unused]] WSModFileText* file, [[maybe_unused]] const char* relative) {
    return true;
}

/// There is no file.
bool wsmod_file_text_changed([[maybe_unused]] WSModFileText* file, [[maybe_unused]] const uint64_t now_ms) {
    return false;
}

/// The scene.
const uint8_t* wsmod_world_scene() {
    return g_player ? g_scene : nullptr;
}

/// The player.
const uint8_t* wsmod_world_player() {
    return g_player;
}

/// So high.
bool wsmod_world_player_place(float at[3]) {
    at[1] = g_feet;
    return g_player != nullptr;
}

/// Its light.
const float* wsmod_outdoor_light_of(const uint8_t* scene) {
    CHECK(scene == g_scene);
    return g_light;
}

/// It is the build it knows.
bool wsmod_scene_view_known() {
    return true;
}

/// Keeps it.
void wsmod_scene_view_set_air_distance(const float meters, const float above) {
    g_air_m = meters;
    g_air_above = above;
}

/// Keeps it.
void wsmod_sky_light_follow(const WSModSkyLightFollower follower, const bool follows) {
    CHECK(follower == WSMOD_SKY_LIGHT_BEAMS);
    g_follows = follows;
}

/// As the test says.
float wsmod_sky_light_share() {
    return g_share;
}

/// As the test says.
bool wsmod_sky_light_cast_from(float to_light[3]) {
    to_light[1] = g_up;
    return g_moved;
}

/// As the test says.
bool wsmod_sky_light_games([[maybe_unused]] float to_light[3], float* strength) {
    *strength = g_kept;
    return g_moved;
}

/// Makes nothing.
void wsmod_beam_passes_device_made([[maybe_unused]] ID3D11Device* device,
                                   [[maybe_unused]] ID3D11DeviceContext1* context1, [[maybe_unused]] bool log_cost) {}

/// Beams reach 140 m.
void wsmod_beam_passes_set_look(const WSModBeamLook* look) {
    CHECK(look->strength == 1.0f && look->reach_m == 140.0f && look->none_below_m == 8.0f &&
        look->full_above_m == 26.0f);
}

/// As the test says.
bool wsmod_beam_passes_sees_map([[maybe_unused]] ID3D11DeviceContext* context) {
    return g_map;
}

/// Notes it.
void wsmod_beam_passes_work_out([[maybe_unused]] ID3D11DeviceContext* context, const WSModBeamFrame* frame) {
    g_worked_out++;
    g_frame = *frame;
}

/// Notes it.
void wsmod_beam_passes_add([[maybe_unused]] ID3D11DeviceContext* context,
                           [[maybe_unused]] ID3D11ShaderResourceView* light) {
    g_added++;
}

/// Nothing is left to do.
void wsmod_beam_passes_frame_end([[maybe_unused]] ID3D11DeviceContext* context) {}

/// Binds no light.
static void STDMETHODCALLTYPE get_textures([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                           [[maybe_unused]] UINT count, ID3D11ShaderResourceView** views) {
    *views = nullptr;
}

/// A frame of the game: one draw with each shader. What was found at the last one's end counts.
///
/// @param worked_out  How often beams should be worked out, and added.
/// @return True if they were.
static bool frame(const unsigned worked_out) {
    static ID3D11DeviceContextVtbl methods = {.PSGetShaderResources = get_textures};
    static ID3D11DeviceContext context = {.lpVtbl = &methods};
    static bool made;
    if (!made) {
        made = true;
        g_listener.device_made(nullptr, &context);
    }
    g_listener.before_present(nullptr);
    g_worked_out = 0;
    g_added = 0;
    for (size_t i = 0; i < 3; i++) {
        g_drawn = &g_roles[i];
        CHECK(g_listener.before_draw(&context) == nullptr); // the game's shaders are kept
    }
    return g_worked_out == worked_out && g_added == worked_out;
}

/// Whether beams go by a light like this.
///
/// @param share  How strong they are by it.
/// @param kept   How much of the game's it has kept.
/// @return True if so.
static bool goes_by(const float share, const float kept) {
    return fabsf(g_frame.light_share - share) < 1e-3f && fabsf(g_frame.light_kept - kept) < 1e-6f;
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    const WSModIni ini = {};
    const WSModIniSection section = {.ini = &ini, .name = "godrays"};
    wsmod_godrays_feature.apply(&section);
    const char* const shaders[3] = {LIGHTS, READS, OTHER};
    for (size_t i = 0; i < 3; i++) {
        g_listener.pixel_shader_made(nullptr, shaders[i], 6, (ID3D11PixelShader*)&g_roles[i]);
    }
    CHECK(g_roles[0] != 0 && g_roles[1] != 0 && g_roles[0] != g_roles[1] && g_roles[2] == 0);
    const float eye = 13.0f;
    memcpy(g_scene + WSMOD_SCENE_EYE + sizeof eye, &eye, sizeof eye);

    // the game's own light, 45 degrees up: in full
    CHECK(frame(1) && goes_by(1.0f, 1.0f) && g_frame.feet_m == -3.0f);
    CHECK(g_air_m == 140.0f && g_air_above == INFINITY); // the player's height is not known yet
    CHECK(!g_follows); // nor that there is a shadow map
    // one that was put elsewhere: by how high it stands and how much light it gives, and how much it has kept is said
    g_moved = true;
    g_up = 0.9f;
    g_kept = 0.6f;
    CHECK(frame(1) && goes_by(1.0f, 0.6f) && g_follows);
    CHECK(g_air_m == 140.0f && g_air_above == 18.0f); // 8 m over the feet, which are at 10
    g_share = 0.25f; // while it hands over
    CHECK(frame(1) && goes_by(0.25f, 0.6f));
    g_up = sinf(32.5f * 3.14159265f / 180.0f);
    CHECK(frame(1) && goes_by(0.125f, 0.6f));
    g_share = 1.0f;
    g_up = 0.4226f; // 25 degrees: there are none, and nothing has to stay in the shadow map for them
    CHECK(frame(1) && goes_by(0.0f, 0.6f) && g_air_m == 0.0f && g_follows);
    g_moved = false;

    // under water the game has its own
    g_light[WSMOD_SUN_BLOCK_UNDER_WATER] = 0.5f;
    (void)frame(0);
    Sleep(1100);
    (void)frame(0);
    (void)frame(0);
    CHECK(g_worked_out == 0 && g_follows); // the light on things still comes from the sun
    g_light[WSMOD_SUN_BLOCK_UNDER_WATER] = -2.0f;
    CHECK(frame(1));

    // none with the off switch, nor outside the world
    g_off = true;
    CHECK(frame(0) && g_air_m == 0.0f && !g_follows);
    g_off = false;
    CHECK(frame(1) && g_air_m == 140.0f && g_follows);
    g_player = nullptr;
    CHECK(frame(0) && g_air_m == 0.0f);
    g_player = g_scene;
    CHECK(frame(1));

    // the light is followed only while the game draws shadows, and not let go for a frame without them
    g_map = false;
    (void)frame(1);
    (void)frame(1);
    CHECK(g_follows);
    Sleep(1100);
    (void)frame(1);
    CHECK(!g_follows);
    g_map = true;
    (void)frame(1);
    (void)frame(1);
    CHECK(g_follows);

    g_listener.device_lost();
    CHECK(g_air_m == 0.0f && !g_follows);
    return check_report();
}
