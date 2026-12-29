// test_occlusion_cull.c - tests of `occlusion_cull` as a whole: from the depth buffer captured in one frame to what is
// left out in the next
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: it keeps what the feature asks to be
// told and the detour it installs, and renders frames through them, on a scene that is plain memory. It stands in for
// Direct3D with the few methods `depth_readback` calls, and for the graphics card: what a frame's depth buffer shows is
// shrunk here, and arrives when the test says so, in rows padded as a mapped texture's are.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/occlusion_cull/depth_readback.h"
#include "performance/occlusion_cull/occlusion_cull.h"
#include "performance/occlusion_cull/scene_depth.h"
#include "platform/d3d11/compute_state.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/readback.h"
#include "platform/d3d11/textures.h"
#include "platform/d3d11/timer.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/game/render_stage.h"
#include "platform/game/scene_view.h"
#include "platform/game/world.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/// Where the game's calls of the box test return to, less the image's start.
static constexpr uint32_t PROPS_TEST = 0x3642bc;
static constexpr uint32_t TERRAIN_TEST = 0x361740;
static constexpr uint32_t FAR_LAND_TEST = 0x362c7e;
static constexpr uint32_t ROOMS_TEST = 0x35ad52;
static constexpr uint32_t OTHER_TEST = 0x3626fd; ///< The grass's.
static constexpr uint32_t MAIN_VIEW_RVA = 0x35fc90;
static constexpr uintptr_t IMAGE = 0x140000000;

static constexpr float WALL_M = 20.0f;
static constexpr float NEAR_PLANE = 0.1f;
static constexpr float FAR_PLANE = 3072.0f;

typedef uint64_t MainView(uint8_t* scene);

// what the feature asked for
static MainView* g_main_view;
static WSModBoxHandler g_boxes;
static WSModStageReached* g_solid_drawn;
static WSModCharactersListed* g_characters_listed;
static WSModBoxHidden* g_box_hidden;
static WSModD3D11Listener g_listener;

// the game
static uint8_t g_scene[0x1a00];
static uint8_t g_other_scene[0x1a00];
static const uint8_t* g_world_scene = g_scene;
static bool g_switch_on;
static char g_last_log[1024];
static int g_stages = 1; ///< How often a render reaches the stage.

/// A thing the game tests: its box is where a prop has it.
typedef struct {
    uint8_t memory[0x500];
} Prop;

static Prop g_behind; ///< Behind the wall, in the left half of the picture.
static Prop g_in_front;
static Prop g_beside_wall; ///< As far off as g_behind, in the right half, where there is the sky.
static uint8_t g_room[0x150]; ///< A room of g_behind's, with its box.

/// What a render left out.
typedef struct {
    bool behind[4]; ///< g_behind, by the scenery's, the terrain's, the far land's, and another test.
    bool in_front;
    bool beside_wall;
    bool room;
    bool of_other_scene;
    bool asked; ///< What another feature was told of g_behind's box.
} LeftOut;

static LeftOut g_left_out;

// Direct3D and the graphics card
static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11Texture2DVtbl g_object_methods;
static ID3D11Device g_device = {.lpVtbl = &g_device_methods};
static ID3D11DeviceContext g_context = {.lpVtbl = &g_context_methods};
static ID3D11Texture2D g_depth = {.lpVtbl = &g_object_methods}; ///< The game's depth buffer.
static ID3D11Texture2D g_object = {.lpVtbl = &g_object_methods}; ///< Every object made.
static UINT g_width = 3440;
static UINT g_height = 1440;
static int g_references; ///< Taken of the depth buffer and not given back.
static int g_captures; ///< Dispatches.
static int g_textures_made;
static uint32_t g_constants[8]; ///< What reduce_cs was last given.
static bool g_arrives = true; ///< Whether grids come back.
static bool g_slots_free = true;
static int g_on_the_way; ///< Grids captured and not yet read.
static float g_mapped[(WSMOD_OCCLUSION_MAX_WIDTH * 2 + 64) * WSMOD_OCCLUSION_MAX_HEIGHT];

/// Keeps the last line logged.
void wsmod_log(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(g_last_log, sizeof g_last_log, format, arguments);
    va_end(arguments);
}

// --- the graphics card ---

/// What the depth buffer holds of something so far ahead.
///
/// @param meters  The distance.
/// @return The value.
static float depth_at(const float meters) {
    return (FAR_PLANE * meters - NEAR_PLANE * FAR_PLANE) / ((FAR_PLANE - NEAR_PLANE) * meters);
}

/// IUnknown's.
static ULONG STDMETHODCALLTYPE add_reference(ID3D11Texture2D* object) {
    g_references += object == &g_depth ? 1 : 0;
    return 1;
}

/// IUnknown's.
static ULONG STDMETHODCALLTYPE release(ID3D11Texture2D* object) {
    g_references -= object == &g_depth ? 1 : 0;
    return 1;
}

/// The depth buffer's description.
static void STDMETHODCALLTYPE get_desc(ID3D11Texture2D* texture, D3D11_TEXTURE2D_DESC* desc) {
    CHECK(texture == &g_depth);
    const D3D11_TEXTURE2D_DESC is = {
            .Width = g_width, .Height = g_height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS,
            .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_DEPTH_STENCIL,
        };
    *desc = is;
}

/// The device's.
static D3D_FEATURE_LEVEL STDMETHODCALLTYPE get_feature_level([[maybe_unused]] ID3D11Device* device) {
    return D3D_FEATURE_LEVEL_11_0;
}

/// Hands out the one object.
static HRESULT STDMETHODCALLTYPE create_shader([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const void* code,
                                               [[maybe_unused]] SIZE_T size, [[maybe_unused]] ID3D11ClassLinkage* link,
                                               ID3D11ComputeShader** out) {
    *out = (ID3D11ComputeShader*)&g_object;
    return S_OK;
}

/// Hands out the one object.
static HRESULT STDMETHODCALLTYPE create_buffer([[maybe_unused]] ID3D11Device* device, const D3D11_BUFFER_DESC* desc,
                                               [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* data,
                                               ID3D11Buffer** out) {
    CHECK(desc->ByteWidth == sizeof g_constants);
    *out = (ID3D11Buffer*)&g_object;
    return S_OK;
}

/// Hands out the one object.
static HRESULT STDMETHODCALLTYPE create_view([[maybe_unused]] ID3D11Device* device,
                                             [[maybe_unused]] ID3D11Resource* resource,
                                             [[maybe_unused]] const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                             ID3D11ShaderResourceView** out) {
    *out = (ID3D11ShaderResourceView*)&g_object;
    return S_OK;
}

/// Hands out the one object.
static HRESULT STDMETHODCALLTYPE create_write_view([[maybe_unused]] ID3D11Device* device,
                                                   [[maybe_unused]] ID3D11Resource* resource,
                                                   [[maybe_unused]] const D3D11_UNORDERED_ACCESS_VIEW_DESC* desc,
                                                   ID3D11UnorderedAccessView** out) {
    *out = (ID3D11UnorderedAccessView*)&g_object;
    return S_OK;
}

/// Keeps the constants.
static void STDMETHODCALLTYPE update([[maybe_unused]] ID3D11DeviceContext* context,
                                     [[maybe_unused]] ID3D11Resource* resource, [[maybe_unused]] UINT subresource,
                                     [[maybe_unused]] const D3D11_BOX* box, const void* data,
                                     [[maybe_unused]] UINT row, [[maybe_unused]] UINT slice) {
    memcpy(g_constants, data, sizeof g_constants);
}

/// Does nothing.
static void STDMETHODCALLTYPE copy([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] ID3D11Resource* to,
                                   [[maybe_unused]] ID3D11Resource* from) {}

/// Does nothing.
static void STDMETHODCALLTYPE set_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                         [[maybe_unused]] ID3D11ComputeShader* shader,
                                         [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                         [[maybe_unused]] UINT count) {}

/// Does nothing.
static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                            [[maybe_unused]] UINT count,
                                            [[maybe_unused]] ID3D11Buffer* const* buffers) {}

/// Does nothing.
static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                           [[maybe_unused]] UINT count,
                                           [[maybe_unused]] ID3D11ShaderResourceView* const* views) {}

/// Does nothing.
static void STDMETHODCALLTYPE set_write_views([[maybe_unused]] ID3D11DeviceContext* context,
                                              [[maybe_unused]] UINT first, [[maybe_unused]] UINT count,
                                              [[maybe_unused]] ID3D11UnorderedAccessView* const* views,
                                              [[maybe_unused]] const UINT* counts) {}

/// The shrinking: groups enough for every cell.
static void STDMETHODCALLTYPE dispatch([[maybe_unused]] ID3D11DeviceContext* context, const UINT across,
                                       const UINT down, [[maybe_unused]] const UINT deep) {
    CHECK(across * 8 >= g_constants[2] && down * 8 >= g_constants[3]);
    g_captures++;
}

// --- what depth_readback uses of the platform ---

/// Counts it.
HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device,
                                      [[maybe_unused]] const D3D11_TEXTURE2D_DESC* desc,
                                      [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** out) {
    g_textures_made++;
    *out = &g_object;
    return S_OK;
}

/// None.
ID3D11DeviceContext1* wsmod_d3d11_context1([[maybe_unused]] ID3D11DeviceContext* context) {
    return nullptr;
}

/// As for the game's format.
DXGI_FORMAT wsmod_d3d11_depth_view_format(const DXGI_FORMAT format) {
    return format == DXGI_FORMAT_R24G8_TYPELESS ? DXGI_FORMAT_R24_UNORM_X8_TYPELESS : DXGI_FORMAT_UNKNOWN;
}

/// The same.
D3D11_TEXTURE2D_DESC wsmod_d3d11_texture_like(const D3D11_TEXTURE2D_DESC* desc, [[maybe_unused]] const UINT bind) {
    return *desc;
}

/// Does nothing.
void wsmod_d3d11_compute_state_save([[maybe_unused]] ID3D11DeviceContext* context,
                                    [[maybe_unused]] ID3D11DeviceContext1* context1,
                                    [[maybe_unused]] const WSModD3D11ComputeSlots* slots,
                                    [[maybe_unused]] WSModD3D11ComputeState* state) {}

/// Does nothing.
void wsmod_d3d11_compute_state_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                       [[maybe_unused]] ID3D11DeviceContext1* context1,
                                       [[maybe_unused]] WSModD3D11ComputeState* state) {}

/// No timing.
WSModGpuTimer* wsmod_gpu_timer_create([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] size_t slots,
                                      [[maybe_unused]] const char* name) {
    return nullptr;
}

/// No timing.
int wsmod_gpu_timer_begin([[maybe_unused]] WSModGpuTimer* timer, [[maybe_unused]] ID3D11DeviceContext* context) {
    return WSMOD_GPU_TIMER_NONE;
}

/// No timing.
void wsmod_gpu_timer_end([[maybe_unused]] WSModGpuTimer* timer, [[maybe_unused]] ID3D11DeviceContext* context,
                         [[maybe_unused]] int slot) {}

/// No timing.
void wsmod_gpu_timer_collect([[maybe_unused]] WSModGpuTimer* timer, [[maybe_unused]] ID3D11DeviceContext* context,
                             [[maybe_unused]] WSModGpuTimed* timed, [[maybe_unused]] void* user) {}

/// The one ring; what was on its way is dropped.
WSModD3D11Readback* wsmod_d3d11_readback_create_textures([[maybe_unused]] ID3D11Device* device,
                                                         const D3D11_TEXTURE2D_DESC* desc,
                                                         [[maybe_unused]] size_t slots) {
    CHECK(desc->Width <= WSMOD_OCCLUSION_MAX_WIDTH && desc->Height <= WSMOD_OCCLUSION_MAX_HEIGHT);
    g_on_the_way = 0;
    return (WSModD3D11Readback*)&g_object;
}

/// Drops what is on its way.
void wsmod_d3d11_readback_destroy([[maybe_unused]] WSModD3D11Readback* readback) {
    g_on_the_way = 0;
}

/// The one slot, unless the test says all are taken.
int wsmod_d3d11_readback_begin([[maybe_unused]] WSModD3D11Readback* readback) {
    return g_slots_free ? 0 : WSMOD_D3D11_READBACK_NONE;
}

/// Something to copy into.
ID3D11Resource* wsmod_d3d11_readback_resource([[maybe_unused]] const WSModD3D11Readback* readback,
                                              [[maybe_unused]] int slot) {
    return (ID3D11Resource*)&g_object;
}

/// On its way: only the newest counts here.
void wsmod_d3d11_readback_end([[maybe_unused]] WSModD3D11Readback* readback,
                              [[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] int slot) {
    g_on_the_way = 1;
}

/// The grid arrived: a wall in the left half of the picture, the sky in the right.
int wsmod_d3d11_readback_map(WSModD3D11Readback* readback, [[maybe_unused]] ID3D11DeviceContext* context,
                             D3D11_MAPPED_SUBRESOURCE* mapped) {
    if (!readback || !g_arrives || g_on_the_way == 0) {
        return WSMOD_D3D11_READBACK_NONE;
    }
    const uint32_t width = g_constants[2];
    const uint32_t pitch = width * 2 + 37; // in floats: rows are padded
    for (uint32_t i = 0; i < pitch * g_constants[3]; i++) {
        const uint32_t column = i % pitch / 2;
        g_mapped[i] = column < width / 2 ? depth_at(WALL_M) : 1.0f;
        if (i % pitch >= width * 2) {
            g_mapped[i] = 0.0f; // the padding
        }
    }
    mapped->pData = g_mapped;
    mapped->RowPitch = pitch * (UINT)sizeof(float);
    return 0;
}

/// Read.
void wsmod_d3d11_readback_unmap([[maybe_unused]] WSModD3D11Readback* readback,
                                [[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] int slot) {
    g_on_the_way = 0;
}

// --- what the feature asks of the game and the platform ---

/// The game's own image, which is not there.
uintptr_t wsmod_game_image_base() {
    return IMAGE;
}

/// The build it knows.
bool wsmod_game_image_matches([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    return true;
}

/// The scene the world has now.
const uint8_t* wsmod_world_scene() {
    return g_world_scene;
}

/// The depth buffer, with a reference.
ID3D11Texture2D* wsmod_scene_depth_now() {
    g_references++;
    return &g_depth;
}

/// Known.
bool wsmod_scene_view_known() {
    return true;
}

/// Where the scenery's test returns to.
uintptr_t wsmod_scene_view_props_test() {
    return IMAGE + PROPS_TEST;
}

/// Keeps the handler.
bool wsmod_scene_view_handle_boxes(const WSModBoxHandler* handler) {
    g_boxes = *handler;
    return true;
}

/// Keeps the function.
void wsmod_scene_view_set_box_hidden(WSModBoxHidden* hidden) {
    g_box_hidden = hidden;
}

/// Keeps the function.
bool wsmod_scene_view_watch_characters(WSModCharactersListed* listed) {
    g_characters_listed = listed;
    return true;
}

/// Keeps the function.
bool wsmod_render_stage_watch(const WSModStageStep step, WSModStageReached* reached) {
    CHECK(step == WSMOD_STAGE_SOLID_DRAWN);
    g_solid_drawn = reached;
    return true;
}

/// Keeps the listener.
bool wsmod_d3d11_listen([[maybe_unused]] const char* name, const WSModD3D11Listener* listener) {
    g_listener = *listener;
    return true;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, [[maybe_unused]] const char* relative) {
    return true;
}

/// Follows g_switch_on.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_switch_on;
    file_switch->on = g_switch_on;
    return changed;
}

/// Asks about a box as the game's test does.
///
/// @param scene    The scene.
/// @param bounds   The box.
/// @param test     Which test: where it returns to.
/// @param in_view  The game's answer.
/// @return Whether it is left out.
static bool left_out(const uint8_t* scene, const uint8_t* bounds, const uint32_t test, const bool in_view) {
    return g_boxes.leave_out(g_boxes.context, scene, (const float*)bounds, IMAGE + test, in_view);
}

/// The box of g_behind, asked for by another feature.
///
/// @return What it is told.
static bool ask_for_box() {
    const float* box = (const float*)(g_behind.memory + 0x270);
    return g_box_hidden(g_scene, box, box + 4);
}

/// The game's render for the camera: tests what there is, then reaches the stage after the opaque things.
///
/// @param scene  The scene.
/// @return 7, to see it handed on.
static uint64_t game_main_view(uint8_t* scene) {
    const uint8_t* behind = g_behind.memory + 0x270;
    CHECK(!left_out(scene, behind, PROPS_TEST, false)); // out of view already: not for us to say
    g_left_out.behind[0] = left_out(scene, behind, PROPS_TEST, true);
    g_left_out.behind[1] = left_out(scene, behind, TERRAIN_TEST, true);
    g_left_out.behind[2] = left_out(scene, behind, FAR_LAND_TEST, true);
    g_left_out.behind[3] = left_out(scene, behind, OTHER_TEST, true);
    g_left_out.in_front = left_out(scene, g_in_front.memory + 0x270, PROPS_TEST, true);
    g_left_out.beside_wall = left_out(scene, g_beside_wall.memory + 0x270, PROPS_TEST, true);
    g_left_out.room = left_out(scene, g_room + 0x20, ROOMS_TEST, true);
    g_left_out.of_other_scene = left_out(g_other_scene, behind, PROPS_TEST, true);
    g_left_out.asked = ask_for_box();
    g_characters_listed(scene);
    for (int i = 0; i < g_stages; i++) {
        g_solid_drawn();
    }
    return 7;
}

/// Keeps the detour.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == MAIN_VIEW_RVA);
    g_main_view = (MainView*)detour;
    *original = (void*)game_main_view;
    return true;
}

// --- the test ---

/// Sets a scene to a camera at the origin that looks along +z, 90 degrees up and down.
///
/// @param scene  The scene.
static void set_camera(uint8_t* scene) {
    float to_clip[4][4] = {};
    to_clip[0][0] = (float)g_height / (float)g_width;
    to_clip[1][1] = 1.0f;
    to_clip[2][2] = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    to_clip[2][3] = 1.0f;
    to_clip[3][2] = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    memcpy(scene + WSMOD_SCENE_TO_CLIP, to_clip, sizeof to_clip);
}

/// Writes a box of 2 m.
///
/// @param at     Where.
/// @param x      Its middle, to the right.
/// @param ahead  And ahead.
static void put_box(uint8_t* at, const float x, const float ahead) {
    const float box[8] = {x - 1.0f, -1.0f, ahead - 1.0f, 0.0f, x + 1.0f, 1.0f, ahead + 1.0f, 0.0f};
    memcpy(at, box, sizeof box);
}

static int32_t g_frame = 100;

/// Renders the world for the camera.
///
/// @return What was left out.
static LeftOut render() {
    g_frame++;
    memcpy(g_scene + 0x350, &g_frame, sizeof g_frame);
    memset(&g_left_out, 0, sizeof g_left_out);
    CHECK(g_main_view((uint8_t*)g_world_scene) == 7);
    CHECK(g_references == 0);
    CHECK(!ask_for_box() && !left_out(g_scene, g_behind.memory + 0x270, PROPS_TEST, true)); // only while it renders
    return g_left_out;
}

/// The frame a prop was last kept in, as the game notes it.
///
/// @param prop  The prop.
/// @return The frame.
static int32_t kept_in(const Prop* prop) {
    int32_t frame;
    memcpy(&frame, prop->memory + 0x46c, sizeof frame);
    return frame;
}

/// Whether a render left out nothing.
///
/// @return True if so.
static bool nothing_left_out() {
    const LeftOut out = render();
    return !out.behind[0] && !out.behind[1] && !out.behind[2] && !out.room && !out.asked && !out.in_front;
}

/// Whether a render left out what is behind the wall, and only that.
///
/// @return True if so.
static bool hidden_left_out() {
    const LeftOut out = render();
    return out.behind[0] && out.behind[1] && out.behind[2] && !out.behind[3] && out.room && out.asked &&
        !out.in_front && !out.beside_wall && !out.of_other_scene;
}

/// Nothing is left out before a grid is back; then what is behind the wall is, by the four tests it has a say over, and a
/// prop left out is noted as kept.
static void test_hiding() {
    CHECK(nothing_left_out() && g_captures == 1);
    CHECK(kept_in(&g_behind) == 0);
    CHECK(hidden_left_out() && g_captures == 2);
    CHECK(kept_in(&g_behind) == g_frame && kept_in(&g_in_front) == 0 && kept_in(&g_beside_wall) == 0);
    // 3440x1440 in cells of 18 pixels
    CHECK(g_constants[0] == 3440 && g_constants[1] == 1440 && g_constants[2] == 192 && g_constants[3] == 80 &&
        g_constants[4] == 18);
    put_box(g_behind.memory + 0x270, -10.0f, 10.0f); // the building in front of the wall: its room, behind, stays too
    CHECK(!render().room);
    put_box(g_behind.memory + 0x270, -40.0f, 60.0f);
}

/// The depth is captured once in a render, at the stage, and not outside of one.
static void test_capture() {
    int before = g_captures;
    g_solid_drawn();
    CHECK(g_captures == before);
    g_stages = 3;
    (void)render();
    CHECK(g_captures == before + 1);
    g_stages = 0;
    before = g_captures;
    CHECK(hidden_left_out() && g_captures == before); // by the last grid
    g_stages = 1;
    g_slots_free = false; // the card is behind
    CHECK(hidden_left_out() && g_captures == before);
    g_slots_free = true;
}

/// A grid that is too old, or another scene's, hides nothing; nor does one from before the switch was turned on.
static void test_old_grids() {
    CHECK(hidden_left_out());
    g_arrives = false;
    CHECK(hidden_left_out()); // a moment later it is still good
    Sleep(260);
    CHECK(nothing_left_out());
    g_arrives = true;
    CHECK(hidden_left_out());
    g_switch_on = true;
    const int before = g_captures;
    CHECK(nothing_left_out() && g_captures == before);
    g_switch_on = false;
    CHECK(hidden_left_out());
    // the world's scene is another now: the grid on its way is the old one's
    g_world_scene = g_other_scene;
    (void)g_main_view(g_other_scene);
    CHECK(!g_left_out.behind[0]);
    (void)g_main_view(g_other_scene);
    CHECK(g_left_out.behind[0]);
    (void)g_main_view(g_scene); // no longer the world's
    CHECK(!g_left_out.behind[0]);
    g_world_scene = g_scene;
    CHECK(nothing_left_out() && hidden_left_out());
}

/// Another size of picture: the textures are made again, once, and the last column may reach past its edge.
static void test_other_size() {
    const int before = g_textures_made;
    g_width = 2309;
    g_height = 953;
    set_camera(g_scene);
    (void)render();
    CHECK(g_textures_made == before + 2);
    CHECK(g_constants[2] == 178 && g_constants[3] == 74 && g_constants[4] == 13);
    CHECK(hidden_left_out() && g_textures_made == before + 2);
}

/// Without a device everything is left to the game.
static void test_device_lost() {
    g_listener.device_lost();
    const int before = g_captures;
    CHECK(nothing_left_out() && g_captures == before);
}

/// Applies the feature, makes the device, then runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_object_methods.AddRef = add_reference;
    g_object_methods.Release = release;
    g_object_methods.GetDesc = get_desc;
    g_device_methods.GetFeatureLevel = get_feature_level;
    g_device_methods.CreateComputeShader = create_shader;
    g_device_methods.CreateBuffer = create_buffer;
    g_device_methods.CreateShaderResourceView = create_view;
    g_device_methods.CreateUnorderedAccessView = create_write_view;
    g_context_methods.UpdateSubresource = update;
    g_context_methods.CopyResource = copy;
    g_context_methods.CSSetShader = set_shader;
    g_context_methods.CSSetConstantBuffers = set_constants;
    g_context_methods.CSSetShaderResources = set_textures;
    g_context_methods.CSSetUnorderedAccessViews = set_write_views;
    g_context_methods.Dispatch = dispatch;
    set_camera(g_scene);
    set_camera(g_other_scene);
    put_box(g_behind.memory + 0x270, -40.0f, 60.0f);
    put_box(g_in_front.memory + 0x270, -5.0f, 10.0f);
    put_box(g_beside_wall.memory + 0x270, 40.0f, 60.0f);
    put_box(g_room + 0x20, -41.0f, 61.0f);
    const uint8_t* building = g_behind.memory;
    memcpy(g_room + 0x08, &building, sizeof building);

    WSModIni ini;
    char error[160];
    if (!wsmod_ini_parse("[occlusion_cull]\nenabled = yes\n", &ini, error, sizeof error)) {
        printf("FAIL the settings: %s\n", error);
        return 1;
    }
    const WSModIniSection section = {.ini = &ini, .name = "occlusion_cull"};
    wsmod_occlusion_cull_feature.apply(&section);
    if (!g_main_view || !g_boxes.leave_out || !g_solid_drawn || !g_characters_listed || !g_box_hidden ||
        !g_listener.device_made || !g_listener.device_lost) {
        printf("FAIL the feature did not start (%s)\n", g_last_log);
        return 1;
    }
    (void)g_main_view(g_scene); // before there is a device
    CHECK(!g_left_out.behind[0] && g_captures == 0);
    g_listener.device_made(&g_device, &g_context);
    test_hiding();
    test_capture();
    test_old_grids();
    test_other_size();
    test_device_lost();
    wsmod_ini_free(&ini);
    return check_report();
}
