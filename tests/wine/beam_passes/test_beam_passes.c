// test_beam_passes.c - test of `beam_passes`: what each pass reads and draws into, and at which draws they run
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods the passes
// call, on views and textures that are plain memory. As the real one does, it leaves a shader-resource slot empty when
// the view's texture is the target at that moment, and empties the slots of a texture that becomes it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/godrays/beam_passes.h"
#include "graphics/godrays/godrays_shaders.h"
#include "platform/d3d11/fullscreen.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/pass_state.h"
#include "platform/d3d11/textures.h"
#include "platform/d3d11/timer.h"
#include "platform/log.h"

#include <string.h>

/// A stand-in object: its methods first, as Direct3D's. A view and its texture are the same one.
typedef struct {
    const void* methods;
    const char* shader; ///< A pixel shader's name.
    UINT width;
    UINT height;
    DXGI_FORMAT format;
    UINT bind_flags;
    bool adds; ///< A blend state's.
} Thing;

static constexpr UINT WIDTH = 65;
static constexpr UINT HEIGHT = 33;
static constexpr UINT DEPTH_SLOT = 3;
static constexpr UINT MAP_SLOT = 9;
static constexpr UINT BEFORE_SLOT = 10;
static constexpr UINT AROUND_SLOT = 11;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11ShaderResourceViewVtbl g_view_methods; ///< AddRef and Release are where every object has them.
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_things[64];
static size_t g_thing_count;

static Thing g_depth = {
        .methods = &g_view_methods, .width = WIDTH, .height = HEIGHT, .bind_flags = D3D11_BIND_DEPTH_STENCIL,
    };
static Thing g_map = {.methods = &g_view_methods};
static Thing g_light = {
        .methods = &g_view_methods, .width = WIDTH, .height = HEIGHT, .format = DXGI_FORMAT_R16G16B16A16_FLOAT,
        .bind_flags = D3D11_BIND_RENDER_TARGET,
    };
static Thing g_light_target; ///< The view made to draw into g_light.
static int g_light_targets; ///< Such views made and not released.

static const Thing* g_slots[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]; ///< The pixel shader's textures.
static const Thing* g_target;
static const Thing* g_shader;
static const Thing* g_blend;
static D3D11_VIEWPORT g_viewport = {.Width = WIDTH, .Height = HEIGHT};

/// godrays.hlsl's cbuffer Beams, as last sent.
static struct {
    float strength;
    float reach_m;
    float haze;
    float none_below_m;
    float full_above_m;
    float feet_m;
    float light_kept;
    float noise;
} g_sent;

static unsigned g_sends; ///< How often.
static float g_light_share = 1.0f; ///< What the next frame goes by.
static char g_ran[128]; ///< The passes run, by name.
static const Thing* g_beams; ///< What color_ps drew into.
static int g_saved; ///< Pass states saved and not put back.
static UINT g_put_back_last; ///< The first texture slot of the one put back last.

/// A new stand-in.
///
/// @return It.
static Thing* make() {
    CHECK(g_thing_count < sizeof g_things / sizeof g_things[0]);
    Thing* thing = &g_things[g_thing_count];
    g_thing_count++;
    thing->methods = &g_view_methods;
    return thing;
}

// what the passes use of the rest of WSMod

/// Drops the line.
void wsmod_log([[maybe_unused]] const char* format, ...) {}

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

/// Counts it.
void wsmod_d3d11_pass_state_save([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] ID3D11DeviceContext1* context1, const WSModD3D11PassSlots* slots,
                                 WSModD3D11PassState* state) {
    g_saved++;
    state->slots = *slots;
}

/// Counts it, and takes our target and textures away, as putting the game's back does.
void wsmod_d3d11_pass_state_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                    [[maybe_unused]] ID3D11DeviceContext1* context1, WSModD3D11PassState* state) {
    g_saved--;
    g_put_back_last = state->slots.textures.first;
    g_target = nullptr;
    g_slots[BEFORE_SLOT] = nullptr;
    g_slots[AROUND_SLOT] = nullptr;
}

/// Makes nothing.
bool wsmod_d3d11_fullscreen_make([[maybe_unused]] ID3D11Device* device,
                                 [[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {
    return true;
}

/// Releases nothing.
void wsmod_d3d11_fullscreen_release([[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {}

/// Sets the viewport.
void wsmod_d3d11_fullscreen_size([[maybe_unused]] ID3D11DeviceContext* context, const UINT width, const UINT height) {
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)width, .Height = (FLOAT)height, .MaxDepth = 1.0f};
    g_viewport = viewport;
}

/// Binds nothing but the viewport.
void wsmod_d3d11_fullscreen_bind(ID3D11DeviceContext* context,
                                 [[maybe_unused]] const WSModD3D11Fullscreen* fullscreen, const UINT width,
                                 const UINT height) {
    wsmod_d3d11_fullscreen_size(context, width, height);
}

/// A pass: checks what it reads, and that its viewport is its target's size.
void wsmod_d3d11_fullscreen_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    CHECK(g_shader && g_target);
    const char* shader = g_shader->shader;
    strcat(g_ran, shader);
    strcat(g_ran, " ");
    CHECK((g_slots[BEFORE_SLOT] != nullptr) == (strcmp(shader, "march") != 0));
    if (strcmp(shader, "add") == 0) {
        CHECK(g_target == &g_light_target && g_slots[BEFORE_SLOT] == g_beams && g_slots[0] != &g_light);
        return;
    }
    CHECK(g_viewport.Width == (float)g_target->width && g_viewport.Height == (float)g_target->height);
    CHECK(g_slots[DEPTH_SLOT] == &g_depth && g_slots[MAP_SLOT] == &g_map && g_blend == nullptr);
    if (strcmp(shader, "color") == 0) {
        CHECK(g_slots[AROUND_SLOT] != nullptr && g_slots[AROUND_SLOT] != g_slots[BEFORE_SLOT]);
        CHECK(g_target->width == WIDTH && g_target->height == HEIGHT);
        g_beams = g_target;
    }
}

/// Names the shader by its code.
HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    const struct {
        const void* code;
        size_t size;
        const char* name;
    } known[] = {
            {godrays_march_ps, sizeof godrays_march_ps, "march"},
            {godrays_blur_ps, sizeof godrays_blur_ps, "blur"},
            {godrays_along_ps, sizeof godrays_along_ps, "along"},
            {godrays_shrink_ps, sizeof godrays_shrink_ps, "shrink"},
            {godrays_across_ps, sizeof godrays_across_ps, "across"},
            {godrays_down_ps, sizeof godrays_down_ps, "down"},
            {godrays_color_ps, sizeof godrays_color_ps, "color"},
            {godrays_add_ps, sizeof godrays_add_ps, "add"},
        };
    Thing* made = make();
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (known[i].size == size && memcmp(known[i].code, bytecode, size) == 0) {
            made->shader = known[i].name;
        }
    }
    CHECK(made->shader != nullptr);
    *shader = (ID3D11PixelShader*)made;
    return S_OK;
}

/// One stand-in is the target and the view.
bool wsmod_d3d11_make_drawn([[maybe_unused]] ID3D11Device* device, const DXGI_FORMAT format, const UINT width,
                            const UINT height, ID3D11RenderTargetView** target, ID3D11ShaderResourceView** view) {
    Thing* made = make();
    made->format = format;
    made->width = width;
    made->height = height;
    *target = (ID3D11RenderTargetView*)made;
    *view = (ID3D11ShaderResourceView*)made;
    return true;
}

/// The stand-in's.
void wsmod_d3d11_view_size(ID3D11View* view, UINT* width, UINT* height) {
    *width = ((const Thing*)view)->width;
    *height = ((const Thing*)view)->height;
}

/// g_light_target is of g_light, any other of itself.
bool wsmod_d3d11_view_is_of(ID3D11View* view, const void* resource) {
    const void* of = (const void*)view == &g_light_target ? (const void*)&g_light : (const void*)view;
    return view && of == resource;
}

/// The view itself.
ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
    const Thing* thing = (const Thing*)view;
    if (thing) {
        const D3D11_TEXTURE2D_DESC what = {
                .Width = thing->width, .Height = thing->height, .Format = thing->format,
                .BindFlags = thing->bind_flags, .SampleDesc = {.Count = 1},
            };
        *desc = what;
    }
    return (ID3D11Texture2D*)view;
}

/// Empties the slots the target is in.
void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                             ID3D11RenderTargetView* const* targets, [[maybe_unused]] ID3D11DepthStencilView* depth) {
    CHECK(count == 1);
    g_target = (const Thing*)targets[0];
    for (size_t i = 0; i < sizeof g_slots / sizeof g_slots[0]; i++) {
        if (g_slots[i] == g_target || (g_target == &g_light_target && g_slots[i] == &g_light)) {
            g_slots[i] = nullptr;
        }
    }
}

// the methods

static ULONG STDMETHODCALLTYPE add_ref([[maybe_unused]] ID3D11ShaderResourceView* view) {
    return 1;
}

static ULONG STDMETHODCALLTYPE release(ID3D11ShaderResourceView* view) {
    if ((const Thing*)view == &g_light_target) {
        g_light_targets--;
    }
    return 1;
}

static void STDMETHODCALLTYPE view_desc(ID3D11ShaderResourceView* view, D3D11_SHADER_RESOURCE_VIEW_DESC* desc) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC what = {.Format = ((const Thing*)view)->format};
    *desc = what;
}

static HRESULT STDMETHODCALLTYPE make_buffer([[maybe_unused]] ID3D11Device* device, const D3D11_BUFFER_DESC* desc,
                                             [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* data,
                                             ID3D11Buffer** buffer) {
    CHECK(desc->ByteWidth % 16 == 0); // Windows' Direct3D refuses others
    *buffer = (ID3D11Buffer*)make();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE make_sampler([[maybe_unused]] ID3D11Device* device,
                                              [[maybe_unused]] const D3D11_SAMPLER_DESC* desc,
                                              ID3D11SamplerState** sampler) {
    *sampler = (ID3D11SamplerState*)make();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE make_blend([[maybe_unused]] ID3D11Device* device, const D3D11_BLEND_DESC* desc,
                                            ID3D11BlendState** blend) {
    const D3D11_RENDER_TARGET_BLEND_DESC* first = &desc->RenderTarget[0];
    CHECK((first->RenderTargetWriteMask & D3D11_COLOR_WRITE_ENABLE_ALPHA) == 0); // the light's alpha is the game's
    Thing* made = make();
    made->adds = first->BlendEnable && first->SrcBlend == D3D11_BLEND_ONE && first->DestBlend == D3D11_BLEND_ONE;
    *blend = (ID3D11BlendState*)made;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE make_target([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                             const D3D11_RENDER_TARGET_VIEW_DESC* desc,
                                             ID3D11RenderTargetView** target) {
    CHECK((const Thing*)resource == &g_light && desc->Format == g_light.format);
    g_light_target = g_light;
    g_light_targets++;
    *target = (ID3D11RenderTargetView*)&g_light_target;
    return S_OK;
}

static void STDMETHODCALLTYPE get_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           [[maybe_unused]] const UINT count, ID3D11ShaderResourceView** views) {
    views[0] = (ID3D11ShaderResourceView*)g_slots[first];
}

static void STDMETHODCALLTYPE get_viewports([[maybe_unused]] ID3D11DeviceContext* context, UINT* count,
                                            D3D11_VIEWPORT* viewports) {
    *count = 1;
    viewports[0] = g_viewport;
}

static void STDMETHODCALLTYPE set_viewports([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT count,
                                            const D3D11_VIEWPORT* viewports) {
    g_viewport = viewports[0];
}

static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView* const* views) {
    for (UINT i = 0; i < count; i++) {
        const Thing* view = (const Thing*)views[i];
        g_slots[first + i] = view == g_target ? nullptr : view;
    }
}

static void STDMETHODCALLTYPE set_shader([[maybe_unused]] ID3D11DeviceContext* context, ID3D11PixelShader* shader,
                                         [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                         [[maybe_unused]] UINT count) {
    g_shader = (const Thing*)shader;
}

static void STDMETHODCALLTYPE set_samplers([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           [[maybe_unused]] UINT count,
                                           [[maybe_unused]] ID3D11SamplerState* const* samplers) {
    CHECK(first != MAP_SLOT); // the game's own stays
}

static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                            [[maybe_unused]] UINT count,
                                            [[maybe_unused]] ID3D11Buffer* const* buffers) {
    CHECK(first > 1); // the lighting's own two stay
}

static void STDMETHODCALLTYPE set_blend([[maybe_unused]] ID3D11DeviceContext* context, ID3D11BlendState* blend,
                                        [[maybe_unused]] const FLOAT factor[4], [[maybe_unused]] UINT mask) {
    g_blend = (const Thing*)blend;
}

static void STDMETHODCALLTYPE update([[maybe_unused]] ID3D11DeviceContext* context,
                                     [[maybe_unused]] ID3D11Resource* resource, [[maybe_unused]] UINT subresource,
                                     [[maybe_unused]] const D3D11_BOX* box, const void* data,
                                     [[maybe_unused]] UINT row, [[maybe_unused]] UINT slice) {
    memcpy(&g_sent, data, sizeof g_sent);
    g_sends++;
}

/// One of the game's lighting draws, then one that reads the finished light.
///
/// @param depth   What the lighting has as t3.
/// @param map     And as t9.
/// @param width   How much of the picture it lights, from the left.
/// @param feet_m  How high the player stands.
/// @return The passes that ran.
static const char* frame(const Thing* depth, const Thing* map, const UINT width, const float feet_m) {
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_context;
    g_ran[0] = '\0';
    g_slots[DEPTH_SLOT] = depth;
    g_slots[MAP_SLOT] = map;
    const D3D11_VIEWPORT lit = {.Width = (float)width, .Height = HEIGHT};
    const WSModBeamFrame by = {.feet_m = feet_m, .light_share = g_light_share, .light_kept = 0.75f};
    g_viewport = lit;
    // whatever the light's strength
    CHECK(wsmod_beam_passes_sees_map(context) == (depth == &g_depth && map != nullptr && width == WIDTH));
    wsmod_beam_passes_work_out(context, &by);
    CHECK(g_saved == 0);
    g_viewport = lit;
    wsmod_beam_passes_work_out(context, &by); // the frame's second lighting draw: nothing more
    g_slots[0] = &g_light;
    wsmod_beam_passes_add(context, (ID3D11ShaderResourceView*)&g_light);
    g_slots[0] = &g_light;
    wsmod_beam_passes_add(context, (ID3D11ShaderResourceView*)&g_light); // nor at the second that reads the light
    CHECK(g_saved == 0 && g_light_targets == 0); // no hold on the game's texture
    wsmod_beam_passes_frame_end(context);
    return g_ran;
}

/// Fills the stand-ins' methods and runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_view_methods.AddRef = add_ref;
    g_view_methods.Release = release;
    g_view_methods.GetDesc = view_desc;
    g_device_methods.CreateBuffer = make_buffer;
    g_device_methods.CreateSamplerState = make_sampler;
    g_device_methods.CreateBlendState = make_blend;
    g_device_methods.CreateRenderTargetView = make_target;
    g_context_methods.PSGetShaderResources = get_textures;
    g_context_methods.RSGetViewports = get_viewports;
    g_context_methods.RSSetViewports = set_viewports;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.PSSetShader = set_shader;
    g_context_methods.PSSetSamplers = set_samplers;
    g_context_methods.PSSetConstantBuffers = set_constants;
    g_context_methods.OMSetBlendState = set_blend;
    g_context_methods.UpdateSubresource = update;
    static const char every[] = "march blur shrink along across down color add ";

    wsmod_beam_passes_device_made((ID3D11Device*)&g_device, nullptr, false);
    WSModBeamLook look = {.strength = 1, .reach_m = 100, .none_below_m = 5, .haze = 0.5f, .full_above_m = 20};
    wsmod_beam_passes_set_look(&look);
    // none at a lighting draw without a shadow map, of the water (its depth is no depth buffer), or of a portrait
    const Thing water = {.methods = &g_view_methods, .width = WIDTH, .height = HEIGHT};
    CHECK(strcmp(frame(&g_depth, nullptr, WIDTH, 0), "") == 0);
    CHECK(strcmp(frame(&water, &g_map, WIDTH, 0), "") == 0);
    CHECK(strcmp(frame(&g_depth, &g_map, WIDTH / 2, 0), "") == 0);
    // each pass once a frame, added to the light; the light's own slot is put back last, once it is no target
    CHECK(strcmp(frame(&g_depth, &g_map, WIDTH, -3), every) == 0);
    CHECK(g_blend && g_blend->adds && g_put_back_last == 0);
    CHECK(g_sent.strength == 1 && g_sent.reach_m == 100 && g_sent.haze == 0.5f && g_sent.none_below_m == 5);
    CHECK(g_sent.full_above_m == 20 && g_sent.feet_m == -3 && g_sent.light_kept == 0.75f && g_sent.noise == 0);
    const unsigned sends = g_sends;
    CHECK(strcmp(frame(&g_depth, &g_map, WIDTH, -3), every) == 0 && g_sends == sends); // the same: sent once
    // another look in half the light; a picture in 8 bits gets noise
    look.strength = 2;
    wsmod_beam_passes_set_look(&look);
    g_light_share = 0.5f;
    g_light.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    CHECK(strcmp(frame(&g_depth, &g_map, WIDTH, -4), every) == 0);
    CHECK(g_sent.strength == 1 && g_sent.feet_m == -4 && g_sent.noise > 0 && g_blend->adds);
    // with a light that makes no beams, or a look without, nothing is drawn
    g_light_share = 0.0f;
    CHECK(strcmp(frame(&g_depth, &g_map, WIDTH, -3), "") == 0);
    g_light_share = 1.0f;
    look.strength = 0;
    wsmod_beam_passes_set_look(&look);
    CHECK(strcmp(frame(&g_depth, &g_map, WIDTH, -3), "") == 0);
    look.strength = 2;
    wsmod_beam_passes_set_look(&look);
    // light of another size (the bloom's, a window's) is left alone
    g_light.width = WIDTH / 2;
    CHECK(strcmp(frame(&g_depth, &g_map, WIDTH, -3), "march blur shrink along across down color ") == 0);
    return check_report();
}
