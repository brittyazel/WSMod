// test_far_sea.c - test of `distance_render`'s far_sea: what it puts on the scene's list while the game's step runs,
// and which pixels its marks take for the far sea
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game, with a scene and its squares, and
// for Direct3D with the few methods the passes call. Of the picture there is the stencil alone: a pixel for each mark
// the game can leave, to which every pass does what its state says, as if the sea were at all of them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/far_sea.h"
#include "graphics/distance_render/land_ground.h"
#include "platform/d3d11/constants.h"
#include "platform/d3d11/fullscreen.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/pass_state.h"
#include "platform/d3d11/predication.h"
#include "platform/d3d11/textures.h"
#include "platform/game/image.h"
#include "platform/game/map_squares.h"
#include "platform/game/scene_view.h"
#include "platform/game/world.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "utils/fields.h"

#include <stdint.h>
#include <string.h>

/// A stand-in object: its methods first, as Direct3D's. A view and its texture are the same one.
typedef struct {
    const void* methods;
    D3D11_DEPTH_STENCIL_DESC depth; ///< A depth-stencil state's.
} Thing;

typedef uint64_t DrawWater(uint8_t* scene);

static constexpr uint32_t DRAW_DISTANCE_RVA = 0x363090;
static constexpr UINT WIDTH = 640;
static constexpr UINT HEIGHT = 360;
static constexpr size_t SQUARE_BYTES = 0x600;

/// What the stencil can say of a pixel once the game has drawn what is solid and marked its water: that something solid
/// is there, plants, water, what kind of thing it is (one of three bits, or none), and two bits for lamps and decals.
static constexpr uint8_t SOLID = 0x01;
static constexpr uint8_t WATER = 0x04;
static constexpr uint8_t KINDS[] = {0, 0x08, 0x10, 0x20};
static constexpr uint8_t OTHERS[] = {0, 0x02, 0x40, 0x80, 0xc2};
#define MARKS (2 * sizeof KINDS * sizeof OTHERS * 2)

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11ShaderResourceViewVtbl g_thing_methods; ///< Release is where every object has it.
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_picture = {.methods = &g_thing_methods};
static Thing g_things[64];
static size_t g_thing_count;

static alignas(16) uint8_t g_scene[0x1900];
static alignas(16) uint8_t g_squares[3][SQUARE_BYTES]; ///< Two with waves, and one without.
static alignas(16) uint8_t g_lists[0x100]; ///< Those of what stands on each: empty.
/// Stands for a kind of wave, or a picture of how much there is of each; and what says where that is on a larger one.
static alignas(16) uint8_t g_picture_of_shares[0x40];
static alignas(16) uint8_t g_part[0x40];
static constexpr float PART[4] = {0.0625f, 0.0625f, 0.53125f, 0.25f};
static float g_written[8]; ///< The constants of sea.hlsl.
static constexpr size_t MOST_LISTED = 8; ///< More than there are: a list that has no end is not followed for ever.
static const uint8_t* g_drawn_squares[MOST_LISTED];
static DrawWater* g_distance;
static DrawWater* g_surface;

// what the game's step met on the list
static size_t g_listed;
static size_t g_without_lists;
static size_t g_with_something; ///< Squares that are not the game's, with something on them.
static bool g_bare_had_sea;

static uint8_t g_marks[MARKS]; ///< Each pixel's.
static bool g_passed[MARKS]; ///< Whether the last pass drew there.
static const Thing* g_state;
static bool g_all_there = true; ///< The squares of the map.
static int g_uploads; ///< What is where was written anew for the graphics card.
static uint8_t g_reference;

/// A new stand-in.
///
/// @param out  Receives it.
/// @return It.
static Thing* make(void* out) {
    Thing* thing = &g_things[g_thing_count];
    CHECK(g_thing_count + 1 < sizeof g_things / sizeof g_things[0]);
    g_thing_count++;
    thing->methods = &g_thing_methods;
    memcpy(out, &thing, sizeof thing);
    return thing;
}

/// Draws over the whole picture, as the state that is bound has it.
static void draw() {
    const D3D11_DEPTH_STENCIL_DESC* desc = &g_state->depth;
    const D3D11_DEPTH_STENCILOP_DESC* face = &desc->FrontFace;
    CHECK(desc->StencilEnable && memcmp(face, &desc->BackFace, sizeof *face) == 0);
    for (size_t i = 0; i < MARKS; i++) {
        const bool same = (g_marks[i] & desc->StencilReadMask) == (g_reference & desc->StencilReadMask);
        CHECK(face->StencilFunc == D3D11_COMPARISON_EQUAL || face->StencilFunc == D3D11_COMPARISON_NOT_EQUAL);
        g_passed[i] = same == (face->StencilFunc == D3D11_COMPARISON_EQUAL);
        if (g_passed[i] && face->StencilPassOp != D3D11_STENCIL_OP_KEEP) {
            const uint8_t written = face->StencilPassOp == D3D11_STENCIL_OP_REPLACE ? g_reference : 0;
            g_marks[i] = (uint8_t)((g_marks[i] & ~desc->StencilWriteMask) | (written & desc->StencilWriteMask));
        }
    }
}

/// Fills the picture with every mark the game can leave: the first half without its water, the second half with it.
static void fill_marks() {
    for (size_t i = 0; i < MARKS; i++) {
        const size_t rest = i % (MARKS / 2);
        const uint8_t kind = KINDS[rest / 2 % sizeof KINDS];
        const uint8_t solid = rest % 2 != 0 || kind != 0 ? SOLID : 0;
        const uint8_t water = i >= MARKS / 2 ? WATER : 0;
        g_marks[i] = (uint8_t)(solid | kind | water | OTHERS[rest / 2 / sizeof KINDS]);
    }
}

/// The game's first step. It has the squares with the sea of those listed drawn; and as if two of its jobs were late,
/// each one's lists are looked into as FUN_14035b640 and FUN_14035b910 do.
static uint64_t games_distance(uint8_t* scene) {
    uint64_t count = 0;
    g_listed = 0;
    g_without_lists = 0;
    g_with_something = 0;
    g_bare_had_sea = g_squares[2][0x460] & 1;
    uint8_t* square = wsmod_pointer_at(scene + 0x920);
    for (; square && g_listed < MOST_LISTED; square = wsmod_pointer_at(square + 0x590)) {
        g_listed++;
        const uint8_t* lists = wsmod_pointer_at(square + 0x18);
        if (!lists) {
            g_without_lists++; // the client would have crashed
        }
        else if (wsmod_pointer_at(lists + 0x48) || wsmod_pointer_at(lists + 0x50)) {
            g_with_something++;
        }
        if (square[0x460] & 1) {
            g_drawn_squares[count] = square;
            count++;
        }
    }
    const uint8_t* all = (const uint8_t*)g_drawn_squares;
    wsmod_set_pointer_at(scene + 0x12d0, all);
    memcpy(scene + 0x12d8, &count, sizeof count);
    return 7;
}

/// And its second.
static uint64_t games_surface([[maybe_unused]] uint8_t* scene) {
    return 8;
}

// Direct3D

static ULONG STDMETHODCALLTYPE release([[maybe_unused]] ID3D11ShaderResourceView* object) {
    return 1;
}

static HRESULT STDMETHODCALLTYPE create_view([[maybe_unused]] ID3D11Device* device,
                                             [[maybe_unused]] ID3D11Resource* resource,
                                             [[maybe_unused]] const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                             ID3D11ShaderResourceView** view) {
    make(view);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE create_sampler([[maybe_unused]] ID3D11Device* device,
                                                [[maybe_unused]] const D3D11_SAMPLER_DESC* desc,
                                                ID3D11SamplerState** sampler) {
    make(sampler);
    return S_OK;
}

/// Keeps what it is like.
static HRESULT STDMETHODCALLTYPE create_depth_state([[maybe_unused]] ID3D11Device* device,
                                                    const D3D11_DEPTH_STENCIL_DESC* desc,
                                                    ID3D11DepthStencilState** state) {
    make(state)->depth = *desc;
    return S_OK;
}

static void STDMETHODCALLTYPE get_device([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Device** device) {
    g_device_methods.Release = (void*)release;
    *device = (ID3D11Device*)&g_device;
}

static void STDMETHODCALLTYPE update([[maybe_unused]] ID3D11DeviceContext* context,
                                     [[maybe_unused]] ID3D11Resource* resource,
                                     [[maybe_unused]] UINT part, [[maybe_unused]] const D3D11_BOX* box,
                                     [[maybe_unused]] const void* data, [[maybe_unused]] UINT row,
                                     [[maybe_unused]] UINT slice) {
    g_uploads++;
}

/// The game's pictures of the water and its depth, all one here.
static void STDMETHODCALLTYPE get_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                                          ID3D11RenderTargetView** targets, ID3D11DepthStencilView** depth) {
    for (UINT i = 0; i < count; i++) {
        targets[i] = (ID3D11RenderTargetView*)&g_picture;
    }
    *depth = (ID3D11DepthStencilView*)&g_picture;
}

static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                           [[maybe_unused]] UINT count,
                                           [[maybe_unused]] ID3D11ShaderResourceView* const* views) {}

static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                            [[maybe_unused]] UINT count,
                                            [[maybe_unused]] ID3D11Buffer* const* buffers) {}

static void STDMETHODCALLTYPE set_samplers([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                           [[maybe_unused]] UINT count,
                                           [[maybe_unused]] ID3D11SamplerState* const* samplers) {
}

static void STDMETHODCALLTYPE set_pixel_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                               [[maybe_unused]] ID3D11PixelShader* shader,
                                               [[maybe_unused]] ID3D11ClassInstance* const* classes,
                                               [[maybe_unused]] UINT count) {}

static void STDMETHODCALLTYPE set_vertex_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                                [[maybe_unused]] ID3D11VertexShader* shader,
                                                [[maybe_unused]] ID3D11ClassInstance* const* classes,
                                                [[maybe_unused]] UINT count) {}

static void STDMETHODCALLTYPE set_layout([[maybe_unused]] ID3D11DeviceContext* context,
                                         [[maybe_unused]] ID3D11InputLayout* layout) {}

static void STDMETHODCALLTYPE set_topology([[maybe_unused]] ID3D11DeviceContext* context,
                                           [[maybe_unused]] D3D11_PRIMITIVE_TOPOLOGY topology) {}

static void STDMETHODCALLTYPE set_raster([[maybe_unused]] ID3D11DeviceContext* context,
                                         [[maybe_unused]] ID3D11RasterizerState* state) {}

static void STDMETHODCALLTYPE set_blend([[maybe_unused]] ID3D11DeviceContext* context,
                                        [[maybe_unused]] ID3D11BlendState* state,
                                        [[maybe_unused]] const FLOAT factor[4], [[maybe_unused]] UINT mask) {}

static void STDMETHODCALLTYPE set_depth_state([[maybe_unused]] ID3D11DeviceContext* context,
                                              ID3D11DepthStencilState* state, const UINT reference) {
    g_state = (const Thing*)state;
    g_reference = (uint8_t)reference;
}

// what far_sea has of WSMod's own

/// Whether all squares of the map are there, as the test has it.
WSModSquaresThere wsmod_map_squares_there() {
    const WSModSquaresThere there = {.known = true, .in_reach = true, .all = g_all_there};
    return there;
}

/// The sea of the squares around.
WSModSeaMap* wsmod_land_ground_sea() {
    static WSModSeaMap map;
    return &map;
}

HRESULT wsmod_d3d11_constants_make([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const size_t size,
                                   ID3D11Buffer** buffer) {
    make(buffer);
    return S_OK;
}

bool wsmod_d3d11_constants_write([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] ID3D11Buffer* buffer,
                                 const void* data, const size_t size) {
    if (size == sizeof g_written) {
        memcpy(g_written, data, size);
    }
    return true;
}

void wsmod_log([[maybe_unused]] const char* format, ...) {}

bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// Keeps the detours, which the test calls as the game would.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    const bool distance = rva == DRAW_DISTANCE_RVA;
    *(distance ? &g_distance : &g_surface) = (DrawWater*)detour;
    *original = distance ? (void*)games_distance : (void*)games_surface;
    return true;
}

const uint8_t* wsmod_world_scene() {
    return g_scene;
}

bool wsmod_scene_view_box_hidden([[maybe_unused]] const uint8_t* scene, [[maybe_unused]] const float min[3],
                                 [[maybe_unused]] const float max[3]) {
    return false;
}

bool wsmod_d3d11_fullscreen_make([[maybe_unused]] ID3D11Device* device,
                                 [[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {
    return true;
}

void wsmod_d3d11_fullscreen_bind([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] const WSModD3D11Fullscreen* fullscreen, [[maybe_unused]] UINT width,
                                 [[maybe_unused]] UINT height) {}

void wsmod_d3d11_fullscreen_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    draw();
}

void wsmod_d3d11_draw([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT count,
                      [[maybe_unused]] UINT first) {
    draw();
}

void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT count,
                             [[maybe_unused]] ID3D11RenderTargetView* const* targets,
                             [[maybe_unused]] ID3D11DepthStencilView* depth) {}

HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const void* bytecode,
                                        [[maybe_unused]] SIZE_T size, ID3D11PixelShader** shader) {
    make(shader);
    return S_OK;
}

HRESULT wsmod_d3d11_create_vertex_shader([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const void* bytecode,
                                         [[maybe_unused]] SIZE_T size, ID3D11VertexShader** shader) {
    make(shader);
    return S_OK;
}

HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device,
                                      [[maybe_unused]] const D3D11_TEXTURE2D_DESC* desc,
                                      [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* initial,
                                      ID3D11Texture2D** texture) {
    make(texture);
    return S_OK;
}

ID3D11DeviceContext1* wsmod_d3d11_context1([[maybe_unused]] ID3D11DeviceContext* context) {
    return nullptr;
}

bool wsmod_d3d11_texture_desc(ID3D11Resource* resource, D3D11_TEXTURE2D_DESC* desc) {
    const D3D11_TEXTURE2D_DESC picture = {
            .Width = WIDTH, .Height = HEIGHT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
        };
    *desc = picture;
    return resource != nullptr;
}

ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
    (void)wsmod_d3d11_texture_desc((ID3D11Resource*)view, desc);
    return (ID3D11Texture2D*)view;
}

void wsmod_d3d11_view_size([[maybe_unused]] ID3D11View* view, UINT* width, UINT* height) {
    *width = WIDTH;
    *height = HEIGHT;
}

bool wsmod_d3d11_view_is_of(ID3D11View* view, const void* resource) {
    return view && (const void*)view == resource;
}

void wsmod_d3d11_pass_state_save([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] ID3D11DeviceContext1* c1,
                                 [[maybe_unused]] const WSModD3D11PassSlots* slots,
                                 [[maybe_unused]] WSModD3D11PassState* state) {}

void wsmod_d3d11_pass_state_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                    [[maybe_unused]] ID3D11DeviceContext1* c1,
                                    [[maybe_unused]] WSModD3D11PassState* state) {}

bool wsmod_d3d11_predication_lift([[maybe_unused]] ID3D11DeviceContext* context,
                                  [[maybe_unused]] WSModD3D11Predication* held) {
    return false;
}

void wsmod_d3d11_predication_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                     [[maybe_unused]] WSModD3D11Predication* held) {}

/// Gives the scene a camera 12 m over the sea that looks east, along it.
static void set_camera() {
    static constexpr float MIDDLE[3] = {10.0f, WSMOD_SEA_LEVEL_M + 10.0f, 20.0f};
    static constexpr float UP = 2.0f; // the camera over the player
    static constexpr float NEAR_M = 0.1f;
    const float to_clip[4][4] = {
            // column by column, as the game has it
            {0.0f, 0.0f, 1.0f, 1.0f},
            {0.0f, 2.0f, 0.0f, 0.0f},
            {1.0f, 0.0f, 0.0f, 0.0f},
            {-MIDDLE[2], -2.0f * (MIDDLE[1] + UP), -MIDDLE[0] - NEAR_M, -MIDDLE[0]},
        };
    const float axes[4][4] = {
            {0.0f, 0.0f, 1.0f, 0.0f},
            {0.0f, 1.0f, 0.0f, 0.0f},
            {-1.0f, 0.0f, 0.0f, 0.0f},
            {MIDDLE[0], MIDDLE[1] + UP, MIDDLE[2], 1.0f},
        };
    const float projection[4][4] = {
            {1.0f}, {0.0f, 2.0f}, {0.0f, 0.0f, -1.0f, -1.0f}, {0.0f, 0.0f, -NEAR_M, 0.0f},
        };
    memcpy(g_scene + WSMOD_SCENE_MIDDLE, MIDDLE, sizeof MIDDLE);
    memcpy(g_scene + WSMOD_SCENE_TO_CLIP, to_clip, sizeof to_clip);
    memcpy(g_scene + WSMOD_SCENE_VIEW_AXES, axes, sizeof axes);
    memcpy(g_scene + WSMOD_SCENE_PROJECTION, projection, sizeof projection);
}

/// Lists three squares with the sea: two with all kinds of wave, and between them one with the first kind alone, which
/// is what the game gives a square that has none.
static void set_squares() {
    memcpy(g_part + 0x20, PART, sizeof PART);
    wsmod_set_pointer_at(g_picture_of_shares + 0x20, g_part);
    for (size_t i = 0; i < 3; i++) {
        const int32_t at[2] = {WSMOD_GROUND_MIDDLE + 4 + (int32_t)i, WSMOD_GROUND_MIDDLE};
        memcpy(g_squares[i] + 0x08, at, sizeof at);
        wsmod_set_pointer_at(g_squares[i] + 0x18, g_lists);
        g_squares[i][0x460] = 1;
        for (size_t k = 0; k < 7; k++) {
            const bool there = i < 2 || k == 0 || k >= 4;
            wsmod_set_pointer_at(g_squares[i] + 0x468 + k * sizeof(void*), there ? g_picture_of_shares : nullptr);
        }
    }
    wsmod_set_pointer_at(g_scene + 0x920, g_squares[0]);
    wsmod_set_pointer_at(g_squares[0] + 0x590, g_squares[2]);
    wsmod_set_pointer_at(g_squares[2] + 0x590, g_squares[1]);
}

/// Has the sea in every square around.
static void set_sea() {
    static WSModLandGround ground;
    static WSModSeaSquare cells;
    memset(ground.sea, true, sizeof ground.sea);
    wsmod_sea_square(&ground, &cells);
    for (int32_t i = 0; i < WSMOD_SQUARES; i++) {
        const WSModSquare square = {
                .column = WSMOD_MIDDLE_SQUARE - 5 + i % WSMOD_SQUARES_ACROSS,
                .row = WSMOD_MIDDLE_SQUARE - 5 + i / WSMOD_SQUARES_ACROSS,
            };
        wsmod_sea_map_put(wsmod_land_ground_sea(), square, &cells);
    }
}

/// While the game's step runs its jobs can still go through the scene's squares: ours has to bear that, and to be gone
/// after.
static void test_list() {
    fill_marks();
    CHECK(g_distance(g_scene) == 7);
    CHECK(wsmod_far_sea_distance() != nullptr); // it was drawn
    CHECK(g_listed == 4 && g_without_lists == 0 && g_with_something == 0);
    CHECK(!g_bare_had_sea && g_squares[2][0x460] == 1); // the one without waves is left to ours, and put back
    CHECK(wsmod_pointer_at(g_squares[1] + 0x590) == nullptr);
    // the shader is told where the shares of the square are read, which the game does to those of the far sea too
    CHECK(memcmp(&g_written[4], PART, sizeof PART) == 0);
}

/// The marks the game has made stay as they are, and of all it can make none is taken for the far sea's.
static void test_marks() {
    fill_marks();
    uint8_t before[MARKS];
    memcpy(before, g_marks, sizeof before);
    CHECK(g_distance(g_scene) == 7);
    for (size_t i = 0; i < MARKS; i++) {
        const bool games = (before[i] & WATER) != 0;
        CHECK(g_passed[i] == !games && (g_marks[i] & WATER) != 0);
        CHECK(!games || g_marks[i] == before[i]);
        CHECK((g_marks[i] & (SOLID | 0xc2)) == (before[i] & (SOLID | 0xc2))); // other steps go by these
    }
    // the waves, on the far sea alone
    memset(g_passed, 0, sizeof g_passed);
    CHECK(g_surface(g_scene) == 8);
    for (size_t i = 0; i < MARKS; i++) {
        CHECK(g_passed[i] == !(before[i] & WATER));
    }
    // where the far land is in front of all of it, only the game's water is left
    wsmod_far_sea_unmark((ID3D11ShaderResourceView*)&g_picture);
    for (size_t i = 0; i < MARKS; i++) {
        const bool games = (before[i] & WATER) != 0;
        CHECK(games ? g_marks[i] == before[i] : (g_marks[i] & WATER) == 0);
    }
    CHECK(g_surface(g_scene) == 8);
    for (size_t i = 0; i < MARKS; i++) {
        CHECK(!g_passed[i]);
    }
}

/// Has a square of the map come.
static void put_square() {
    static WSModSeaSquare cells;
    const WSModSquare square = {.column = WSMOD_MIDDLE_SQUARE + 4, .row = WSMOD_MIDDLE_SQUARE};
    wsmod_sea_map_put(wsmod_land_ground_sea(), square, &cells);
}

/// While more squares are to come the sea is not worked out for each, but once they are there.
static void test_waits() {
    g_uploads = 0;
    g_all_there = false;
    for (int i = 0; i < 5; i++) {
        put_square();
        CHECK(g_distance(g_scene) == 7 && wsmod_far_sea_distance() != nullptr); // drawn as it was
    }
    CHECK(g_uploads == 0);
    g_all_there = true;
    CHECK(g_distance(g_scene) == 7 && g_uploads == 2); // where it is, and its waves
    CHECK(g_distance(g_scene) == 7 && g_uploads == 2);
    // on a long way there are always more to come: then from time to time
    g_all_there = false;
    put_square();
    Sleep(600);
    CHECK(g_distance(g_scene) == 7 && g_uploads == 4);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_thing_methods.Release = release;
    g_device_methods.CreateShaderResourceView = create_view;
    g_device_methods.CreateSamplerState = create_sampler;
    g_device_methods.CreateDepthStencilState = create_depth_state;
    g_context_methods.GetDevice = get_device;
    g_context_methods.UpdateSubresource = update;
    g_context_methods.OMGetRenderTargets = get_targets;
    g_context_methods.OMSetBlendState = set_blend;
    g_context_methods.OMSetDepthStencilState = set_depth_state;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.PSSetConstantBuffers = set_constants;
    g_context_methods.PSSetSamplers = set_samplers;
    g_context_methods.PSSetShader = set_pixel_shader;
    g_context_methods.VSSetConstantBuffers = set_constants;
    g_context_methods.VSSetShader = set_vertex_shader;
    g_context_methods.IASetInputLayout = set_layout;
    g_context_methods.IASetPrimitiveTopology = set_topology;
    g_context_methods.RSSetState = set_raster;

    set_camera();
    set_squares();
    set_sea();
    CHECK(wsmod_far_sea_install());
    CHECK(wsmod_far_sea_init((ID3D11Device*)&g_device, (ID3D11DeviceContext*)&g_context));
    wsmod_far_sea_set(true);
    test_list();
    test_marks();
    test_waits();
    return check_report();
}
