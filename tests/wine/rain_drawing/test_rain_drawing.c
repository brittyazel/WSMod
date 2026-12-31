// test_rain_drawing.c - test of `rain_drawing`: which depth it keeps, when it draws, and that it puts all back
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods the drawing
// calls, and for what it uses of the platform; what they are called with goes into a line of text.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/weather_effects/rain_drawing.h"
#include "graphics/weather/weather_effects/rain_shaders.h"
#include "platform/d3d11/constants.h"
#include "platform/d3d11/full_state.h"
#include "platform/d3d11/fullscreen.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/lighting_draw.h"
#include "platform/d3d11/textures.h"
#include "platform/d3d11/timer.h"

#include <stdio.h>
#include <string.h>

/// A stand-in object: its methods first, as Direct3D's. A view and its texture are the same one.
typedef struct {
    const void* methods;
    int references; ///< Taken and not given back.
    UINT width;
    UINT height;
    UINT bind_flags;
} Thing;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11ShaderResourceViewVtbl g_view_methods; ///< AddRef and Release are where every object has them.
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_object = {.methods = &g_view_methods}; ///< Every shader, state, and buffer.
static Thing g_target = {.methods = &g_view_methods};
static Thing g_depth = {.methods = &g_view_methods, .width = 64, .height = 32};
static Thing g_light = {
        .methods = &g_view_methods, .width = 64, .height = 32, .bind_flags = D3D11_BIND_RENDER_TARGET,
    };

static bool g_reads_depth; ///< The lighting draw reads the hardware depth,
static bool g_covers; ///< and lights the whole picture.
static char g_did[256]; ///< What was done, in order.
static WSModRainRows g_sent;
static const Thing* g_depth_bound;

/// Adds a word to what was done.
///
/// @param word  The word.
static void did(const char* word) {
    strncat(g_did, word, sizeof g_did - strlen(g_did) - 1);
    strncat(g_did, " ", sizeof g_did - strlen(g_did) - 1);
}

// the platform

/// As the test says, with a reference.
ID3D11ShaderResourceView* wsmod_lighting_draw_depth([[maybe_unused]] ID3D11DeviceContext* context,
                                                    D3D11_TEXTURE2D_DESC* desc) {
    if (!g_reads_depth) {
        return nullptr;
    }
    desc->Width = g_depth.width;
    desc->Height = g_depth.height;
    g_depth.references++;
    return (ID3D11ShaderResourceView*)&g_depth;
}

/// As the test says.
bool wsmod_lighting_draw_covers([[maybe_unused]] ID3D11DeviceContext* context, const UINT width, const UINT height) {
    CHECK(width == g_depth.width && height == g_depth.height);
    return g_covers;
}

/// The view itself, with a reference.
ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
    Thing* thing = (Thing*)view;
    const D3D11_TEXTURE2D_DESC what = {
            .Width = thing->width, .Height = thing->height, .BindFlags = thing->bind_flags, .SampleDesc = {.Count = 1},
        };
    *desc = what;
    thing->references++;
    return (ID3D11Texture2D*)view;
}

/// Checks that it is a map's.
HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
    CHECK(desc->Width == WSMOD_ROOF_TEXELS && desc->Format == DXGI_FORMAT_R32_FLOAT && data == nullptr);
    did("make");
    *texture = (ID3D11Texture2D*)&g_object;
    return S_OK;
}

/// Something to hand around.
WSModD3D11FullState* wsmod_d3d11_full_state_create() {
    return (WSModD3D11FullState*)&g_object;
}

/// Notes it.
void wsmod_d3d11_full_state_read([[maybe_unused]] WSModD3D11FullState* state,
                                 [[maybe_unused]] ID3D11DeviceContext1* from) {
    did("read");
}

/// Notes it.
void wsmod_d3d11_full_state_write([[maybe_unused]] const WSModD3D11FullState* state,
                                  [[maybe_unused]] ID3D11DeviceContext1* to, const WSModD3D11FullStateOnto onto) {
    CHECK(onto == WSMOD_D3D11_FULL_STATE_ONTO_ANY);
    did("write");
}

/// Notes it.
void wsmod_d3d11_full_state_clear([[maybe_unused]] WSModD3D11FullState* state) {
    did("clear");
}

/// Makes nothing.
bool wsmod_d3d11_fullscreen_make([[maybe_unused]] ID3D11Device* device,
                                 [[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {
    return true;
}

/// Checks the size.
void wsmod_d3d11_fullscreen_bind([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] const WSModD3D11Fullscreen* fullscreen, const UINT width,
                                 const UINT height) {
    CHECK(width == g_light.width && height == g_light.height);
    did("bind");
}

/// Checks the code.
HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    const bool of_drops = size == sizeof rain_ps && memcmp(bytecode, rain_ps, size) == 0;
    CHECK(of_drops || (size == sizeof splash_ps && memcmp(bytecode, splash_ps, size) == 0));
    *shader = (ID3D11PixelShader*)&g_object;
    return S_OK;
}

/// Checks the code.
HRESULT wsmod_d3d11_create_vertex_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode,
                                         const SIZE_T size, ID3D11VertexShader** shader) {
    const bool of_drops = size == sizeof rain_vs && memcmp(bytecode, rain_vs, size) == 0;
    CHECK(of_drops || (size == sizeof splash_vs && memcmp(bytecode, splash_vs, size) == 0));
    *shader = (ID3D11VertexShader*)&g_object;
    return S_OK;
}

/// Checks the size: Windows' Direct3D refuses others.
HRESULT wsmod_d3d11_constants_make([[maybe_unused]] ID3D11Device* device, const size_t size, ID3D11Buffer** buffer) {
    CHECK(size % 16 == 0);
    *buffer = (ID3D11Buffer*)&g_object;
    return S_OK;
}

/// Keeps them.
bool wsmod_d3d11_constants_write([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] ID3D11Buffer* buffer,
                                 const void* data, const size_t size) {
    CHECK(size == sizeof g_sent);
    memcpy(&g_sent, data, sizeof g_sent);
    return true;
}

/// Notes whether it is the light or none.
void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                             ID3D11RenderTargetView* const* targets, ID3D11DepthStencilView* depth) {
    CHECK(depth == nullptr);
    CHECK(count == 0 || (const Thing*)targets[0] == &g_target);
    did(count == 0 ? "none" : "light");
}

/// Notes how much.
void wsmod_d3d11_draw([[maybe_unused]] ID3D11DeviceContext* context, const UINT count, const UINT first) {
    CHECK(first == 0 && g_depth_bound == &g_depth);
    char word[32];
    snprintf(word, sizeof word, "draw%u", count);
    did(word);
}

/// Times nothing.
WSModGpuTimer* wsmod_gpu_timer_create([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] size_t slots,
                                      [[maybe_unused]] const char* name) {
    return nullptr;
}

/// Times nothing.
int wsmod_gpu_timer_begin([[maybe_unused]] WSModGpuTimer* timer, [[maybe_unused]] ID3D11DeviceContext* context) {
    return WSMOD_GPU_TIMER_NONE;
}

/// Times nothing.
void wsmod_gpu_timer_end([[maybe_unused]] WSModGpuTimer* timer, [[maybe_unused]] ID3D11DeviceContext* context,
                         [[maybe_unused]] int slot) {}

/// Times nothing.
void wsmod_gpu_timer_collect([[maybe_unused]] WSModGpuTimer* timer, [[maybe_unused]] ID3D11DeviceContext* context,
                             [[maybe_unused]] WSModGpuTimed* timed, [[maybe_unused]] void* user) {}

// the methods

/// Counts it.
///
/// @param view  The object.
/// @return 1.
static ULONG STDMETHODCALLTYPE release(ID3D11ShaderResourceView* view) {
    ((Thing*)view)->references--;
    return 1;
}

/// Says nothing of note.
///
/// @param view  The view.
/// @param desc  Receives its format.
static void STDMETHODCALLTYPE view_desc([[maybe_unused]] ID3D11ShaderResourceView* view,
                                        D3D11_SHADER_RESOURCE_VIEW_DESC* desc) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC what = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    *desc = what;
}

/// The view itself, with a reference.
///
/// @param view      The view.
/// @param resource  Receives it.
static void STDMETHODCALLTYPE view_resource(ID3D11ShaderResourceView* view, ID3D11Resource** resource) {
    ((Thing*)view)->references++;
    *resource = (ID3D11Resource*)view;
}

/// Checks that the light's alpha stays the game's.
///
/// @param device  Not used.
/// @param desc    What to make.
/// @param blend   Receives something.
/// @return S_OK.
static HRESULT STDMETHODCALLTYPE make_blend([[maybe_unused]] ID3D11Device* device, const D3D11_BLEND_DESC* desc,
                                            ID3D11BlendState** blend) {
    CHECK((desc->RenderTarget[0].RenderTargetWriteMask & D3D11_COLOR_WRITE_ENABLE_ALPHA) == 0);
    CHECK(desc->RenderTarget[0].BlendEnable);
    *blend = (ID3D11BlendState*)&g_object;
    return S_OK;
}

/// The view to draw into the light, with a reference.
///
/// @param device    Not used.
/// @param resource  The light.
/// @param desc      Not used.
/// @param target    Receives it.
/// @return S_OK.
static HRESULT STDMETHODCALLTYPE make_target([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                             [[maybe_unused]] const D3D11_RENDER_TARGET_VIEW_DESC* desc,
                                             ID3D11RenderTargetView** target) {
    CHECK((const Thing*)resource == &g_light);
    g_target.references++;
    *target = (ID3D11RenderTargetView*)&g_target;
    return S_OK;
}

/// Nothing to note.
///
/// @param context    Not used.
/// @param shader     Not used.
/// @param instances  Not used.
/// @param count      Not used.
static void STDMETHODCALLTYPE set_vertex_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                                [[maybe_unused]] ID3D11VertexShader* shader,
                                                [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                                [[maybe_unused]] UINT count) {}

/// Nothing to note.
///
/// @param context    Not used.
/// @param shader     Not used.
/// @param instances  Not used.
/// @param count      Not used.
static void STDMETHODCALLTYPE set_pixel_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                               [[maybe_unused]] ID3D11PixelShader* shader,
                                               [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                               [[maybe_unused]] UINT count) {}

/// Checks the slot, which is the shader's b11.
///
/// @param context  Not used.
/// @param first    The slot.
/// @param count    1.
/// @param buffers  Not used.
static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                            const UINT count, [[maybe_unused]] ID3D11Buffer* const* buffers) {
    CHECK(first == 11 && count == 1);
}

/// The view of the map of roofs.
///
/// @param device    Not used.
/// @param resource  The map.
/// @param desc      None.
/// @param view      Receives something.
/// @return S_OK.
static HRESULT STDMETHODCALLTYPE make_view([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                           const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                           ID3D11ShaderResourceView** view) {
    CHECK((const Thing*)resource == &g_object && desc == nullptr);
    *view = (ID3D11ShaderResourceView*)&g_object;
    return S_OK;
}

/// Checks that whole rows are sent.
///
/// @param context      Not used.
/// @param resource     The map.
/// @param subresource  0.
/// @param box          None: all of it.
/// @param data         The heights.
/// @param row          How many bytes a row has.
/// @param slice        Not used.
static void STDMETHODCALLTYPE update([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Resource* resource,
                                     const UINT subresource, const D3D11_BOX* box, const void* data, const UINT row,
                                     [[maybe_unused]] UINT slice) {
    CHECK((const Thing*)resource == &g_object && subresource == 0 && box == nullptr);
    CHECK(row == WSMOD_ROOF_TEXELS * 4 && *(const float*)data == 2.5f);
    did("send");
}

/// Keeps what the shader's t10 is; t11 is the map of roofs.
///
/// @param context  Not used.
/// @param first    The slot.
/// @param count    1.
/// @param views    The view.
static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView* const* views) {
    CHECK((first == 10 || first == 11) && count == 1);
    if (first == 10) {
        g_depth_bound = (const Thing*)views[0];
    }
}

/// Nothing to note.
///
/// @param context  Not used.
/// @param blend    Not used.
/// @param factor   Not used.
/// @param mask     Not used.
static void STDMETHODCALLTYPE set_blend([[maybe_unused]] ID3D11DeviceContext* context,
                                        [[maybe_unused]] ID3D11BlendState* blend,
                                        [[maybe_unused]] const FLOAT factor[4], [[maybe_unused]] UINT mask) {}

/// A lighting draw.
///
/// @param reads_depth  It reads the hardware depth.
/// @param covers       It lights the whole picture.
static void light(const bool reads_depth, const bool covers) {
    g_reads_depth = reads_depth;
    g_covers = covers;
    wsmod_rain_drawing_keep_depth((ID3D11DeviceContext*)&g_context);
}

/// A draw that reads the light.
///
/// @param drops  How many drops to draw, and a splash for every second.
/// @return The height the rain is told.
static UINT reads_light(const uint32_t drops) {
    ID3D11ShaderResourceView* view = (ID3D11ShaderResourceView*)&g_light;
    const UINT height = wsmod_rain_drawing_ready(view);
    if (height != 0) {
        const WSModRainRows rows = {.opacity = 0.25f};
        const WSModRainAmount amount = {.drops = drops, .splashes = drops / 2};
        wsmod_rain_drawing_draw((ID3D11DeviceContext*)&g_context, view, &rows, amount);
    }
    return height;
}

/// Ends a frame, and checks that nothing of the game's is held.
///
/// @return What was done in it.
static const char* end_frame() {
    static char done[sizeof g_did];
    wsmod_rain_drawing_frame_end((ID3D11DeviceContext*)&g_context);
    CHECK(g_depth.references == 0 && g_light.references == 0 && g_target.references == 0);
    memcpy(done, g_did, sizeof done);
    g_did[0] = '\0';
    return done;
}

/// Runs the frames.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_view_methods.Release = release;
    g_view_methods.GetDesc = view_desc;
    g_view_methods.GetResource = view_resource;
    g_device_methods.CreateBlendState = make_blend;
    g_device_methods.CreateRenderTargetView = make_target;
    g_device_methods.CreateShaderResourceView = make_view;
    g_context_methods.UpdateSubresource = update;
    g_context_methods.VSSetShader = set_vertex_shader;
    g_context_methods.PSSetShader = set_pixel_shader;
    g_context_methods.VSSetConstantBuffers = set_constants;
    g_context_methods.PSSetConstantBuffers = set_constants;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.VSSetShaderResources = set_textures;
    g_context_methods.OMSetBlendState = set_blend;
    wsmod_rain_drawing_device_made((ID3D11Device*)&g_device, (ID3D11DeviceContext1*)&g_context, false);

    // the light is let go of as a target before the game's state is put back, or it could not be read again
    static const char ONCE[] = "read bind light draw30 draw60 none write clear ";
    light(true, true);
    light(true, true); // the plants'
    CHECK(reads_light(10) == g_light.height);
    CHECK(g_sent.opacity == 0.25f);
    CHECK(reads_light(10) == 0); // the last color pass: once a frame
    CHECK(strcmp(end_frame(), ONCE) == 0);

    // a portrait, and the water: neither has the picture's depth
    light(true, false);
    light(false, true);
    CHECK(reads_light(10) == 0 && strcmp(end_frame(), "") == 0);
    // and once more as it should be
    light(true, false);
    light(true, true);
    CHECK(reads_light(10) == g_light.height && strcmp(end_frame(), ONCE) == 0);

    // nothing to draw, and a frame that ends without the light being read
    light(true, true);
    CHECK(reads_light(0) == g_light.height && strcmp(end_frame(), "") == 0);
    light(true, true);
    CHECK(strcmp(end_frame(), "") == 0);

    // the map of roofs: its texture is made once
    static WSModRoofMap roofs;
    roofs.heights[0] = 2.5f;
    CHECK(wsmod_rain_drawing_take_roofs((ID3D11DeviceContext*)&g_context, &roofs));
    CHECK(wsmod_rain_drawing_take_roofs((ID3D11DeviceContext*)&g_context, &roofs));
    CHECK(strcmp(end_frame(), "make send send ") == 0);

    // a light of another size, and one that cannot be drawn into
    g_light.width = 32;
    light(true, true);
    CHECK(reads_light(10) == 0 && strcmp(end_frame(), "") == 0);
    g_light.width = 64;
    g_light.bind_flags = 0;
    light(true, true);
    CHECK(reads_light(10) == 0 && strcmp(end_frame(), "") == 0);
    return check_report();
}
