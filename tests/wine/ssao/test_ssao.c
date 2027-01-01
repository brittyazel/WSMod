// test_ssao.c - test of when `ssao` works the occlusion out, uses it again, and puts it where, on stand-ins for its
// passes and for the game's draws
//
// A Windows program, run under Wine by run_wine_test.sh. Each step is noted as a letter:
//   c the lit image copied, W the occlusion worked out and put into the G-buffer's copy (w: the plants'), A put in
//   again without being worked out, R the copy made again first, b the draw given the copy, * drawn with the partner
//   of its shader, O the round's light darkened at its end, S the occlusion shown
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_switch.h"
#include "graphics/ssao/lit_copy.h"
#include "graphics/ssao/occlusion_passes.h"
#include "graphics/ssao/sky_variants.h"
#include "graphics/ssao/ssao.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/lighting_draw.h"
#include "platform/d3d11/lighting_gbuffer.h"
#include "platform/d3d11/marks.h"
#include "platform/d3d11/textures.h"
#include "platform/d3d11/timer.h"

#include <stdint.h>
#include <string.h>

static constexpr UINT WIDTH = 640;
static constexpr UINT HEIGHT = 360;

/// A stand-in object: its methods first, as Direct3D's.
typedef struct {
    const void* methods;
    int references; ///< Those handed out and not given back.
    UINT width;
} Thing;

static ID3D11RenderTargetViewVtbl g_methods; ///< AddRef and Release are where every object has them.
static ID3D11DeviceContextVtbl g_context_methods;
static Thing g_context = {.methods = &g_context_methods};
static Thing g_scene = {.methods = &g_methods, .width = WIDTH}; ///< The scene's lit image, and that with the plants.
static Thing g_new_scene = {.methods = &g_methods, .width = WIDTH}; ///< Another in place of the scene's.
static Thing g_clutter = {.methods = &g_methods, .width = WIDTH};
static Thing g_depth = {.methods = &g_methods, .width = WIDTH};
static Thing g_other_depth = {.methods = &g_methods, .width = WIDTH};
static Thing g_shader = {.methods = &g_methods};
static Thing g_colors = {.methods = &g_methods, .width = WIDTH}; ///< The surfaces', at t0.
static bool g_noted_light; ///< What the lighting multiplies them by was kept.
static Thing g_partner = {.methods = &g_methods};
static Thing g_copy; ///< Only by address, as the next.
static Thing g_normals;

static WSModD3D11Listener g_listener;
static WSModLightingGbufferPutAgain* g_put_again;
static char g_did[128];

// the draw being made
static WSModLightingShader g_drawn;
static Thing* g_target;
static Thing* g_read_depth;
static float g_viewport = WIDTH;

// the G-buffer's copy, as platform/d3d11/lighting_gbuffer has it
static unsigned g_changes = 1; ///< The game's draws into its normals.
static unsigned g_copied; ///< Of these the copy has seen; 0: it is to be made again.
static unsigned g_version;

static bool g_renewed; ///< The passes' textures are new.
static bool g_broken;
static bool g_no_copy; ///< The lit image cannot be copied.

/// Notes a step.
///
/// @param step  Its letter.
static void did(const char step) {
    const size_t length = strlen(g_did);
    CHECK(length + 1 < sizeof g_did);
    g_did[length] = step;
    g_did[length + 1] = '\0';
}

/// Keeps it.
bool wsmod_d3d11_listen([[maybe_unused]] const char* name, const WSModD3D11Listener* listener) {
    g_listener = *listener;
    return true;
}

/// None.
ID3D11DeviceContext1* wsmod_d3d11_context1([[maybe_unused]] ID3D11DeviceContext* context) {
    return nullptr;
}

/// Logs nothing.
void wsmod_d3d11_log_cost() {}

/// Notes nothing: which shader a draw is made with is in g_drawn.
bool wsmod_d3d11_mark_set([[maybe_unused]] ID3D11DeviceChild* object, [[maybe_unused]] const GUID* guid,
                          [[maybe_unused]] const void* value, [[maybe_unused]] const UINT size) {
    return true;
}

/// g_drawn.
bool wsmod_d3d11_mark_drawn([[maybe_unused]] WSModD3D11MarkCache* cache, [[maybe_unused]] ID3D11DeviceContext* context,
                            [[maybe_unused]] const GUID* guid, void* value, const UINT size) {
    CHECK(size == sizeof g_drawn);
    memcpy(value, &g_drawn, size);
    return g_drawn.role != WSMOD_LIGHTING_NONE;
}

/// The stand-in's.
void wsmod_d3d11_view_size(ID3D11View* view, UINT* width, UINT* height) {
    *width = ((const Thing*)view)->width;
    *height = HEIGHT;
}

/// What the draw reads, with a reference.
ID3D11ShaderResourceView* wsmod_lighting_draw_depth([[maybe_unused]] ID3D11DeviceContext* context,
                                                    D3D11_TEXTURE2D_DESC* desc) {
    if (g_read_depth) {
        g_read_depth->references++;
        if (desc) {
            const D3D11_TEXTURE2D_DESC read = {.Width = g_read_depth->width, .Height = HEIGHT};
            *desc = read;
        }
    }
    return (ID3D11ShaderResourceView*)g_read_depth;
}

/// Listens to nothing.
bool wsmod_lighting_gbuffer_install() {
    return true;
}

/// Keeps it.
void wsmod_lighting_gbuffer_first(WSModLightingGbufferPutAgain* put_again) {
    g_put_again = put_again;
}

/// The copy, made if the game has drawn into its normals since, or in another frame.
bool wsmod_lighting_gbuffer_open([[maybe_unused]] ID3D11DeviceContext* context, WSModLightingGbuffer* gbuffer) {
    if (g_copied != g_changes) {
        g_copied = g_changes;
        g_version++;
    }
    const WSModLightingGbuffer now = {
            .game = (ID3D11ShaderResourceView*)&g_normals, .copy = (ID3D11RenderTargetView*)&g_copy, .width = WIDTH,
            .height = HEIGHT, .version = g_version, .changes = g_changes,
        };
    *gbuffer = now;
    return true;
}

/// Made again.
void wsmod_lighting_gbuffer_renew([[maybe_unused]] ID3D11DeviceContext* context, const bool put_again,
                                  WSModLightingGbuffer* gbuffer) {
    CHECK(!put_again); // it is the one that is put in again itself
    did('R');
    g_version++;
    gbuffer->version = g_version;
}

/// Notes it.
void wsmod_lighting_gbuffer_bind([[maybe_unused]] ID3D11DeviceContext* context) {
    did('b');
}

/// Notes it.
void wsmod_occlusion_passes_light([[maybe_unused]] ID3D11DeviceContext* context) {
    g_noted_light = true;
}

/// Makes nothing.
void wsmod_occlusion_passes_device_made([[maybe_unused]] ID3D11Device* device,
                                        [[maybe_unused]] ID3D11DeviceContext1* context1,
                                        [[maybe_unused]] const WSModOcclusionSettings* settings) {}

/// As the test says.
bool wsmod_occlusion_passes_ready(const UINT width, const UINT height, bool* remade) {
    CHECK(width == WIDTH && height == HEIGHT);
    *remade = *remade || g_renewed;
    g_renewed = false;
    return !g_broken;
}

/// As the test says.
bool wsmod_occlusion_passes_broken() {
    return g_broken;
}

/// Notes which.
void wsmod_occlusion_passes_run([[maybe_unused]] ID3D11DeviceContext* context, const WSModOcclusionRun* run) {
    switch (run->use) {
    case WSMOD_OCCLUSION_INTO_ALPHA:
        CHECK(run->out == (ID3D11RenderTargetView*)&g_copy);
        CHECK(!run->depth || (run->depth == (ID3D11ShaderResourceView*)g_read_depth &&
            run->normals == (ID3D11ShaderResourceView*)&g_normals));
        CHECK(run->plants == (g_target == &g_clutter));
        if (!run->depth) {
            did('A');
        }
        else {
            did(run->plants ? 'w' : 'W');
        }
        break;
    case WSMOD_OCCLUSION_OVER_ADDED_LIGHT:
        CHECK(run->before != nullptr);
        CHECK(run->surfaces == (ID3D11ShaderResourceView*)&g_colors && g_noted_light); // what glows is left alone
        g_noted_light = false;
        did('O');
        break;
    case WSMOD_OCCLUSION_SHOWN:
        did('S');
        break;
    }
}

/// Makes nothing.
void wsmod_lit_copy_device_made([[maybe_unused]] ID3D11Device* device) {}

/// Notes it.
ID3D11ShaderResourceView* wsmod_lit_copy_take([[maybe_unused]] ID3D11DeviceContext* context,
                                              ID3D11RenderTargetView* lit) {
    CHECK(lit == (ID3D11RenderTargetView*)g_target);
    if (g_no_copy) {
        return nullptr;
    }
    did('c');
    return (ID3D11ShaderResourceView*)&g_copy;
}

/// Keeps nothing.
void wsmod_sky_variants_made([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] const void* bytecode,
                             [[maybe_unused]] SIZE_T size, [[maybe_unused]] int variant,
                             [[maybe_unused]] ID3D11PixelShader* shader) {}

/// There always is one.
ID3D11PixelShader* wsmod_sky_variants_partner(const int variant) {
    CHECK(variant % 2 == 0);
    return (ID3D11PixelShader*)&g_partner;
}

/// Not asked for: no shader of the game's is made here.
WSModLightingShader wsmod_lighting_shader([[maybe_unused]] const void* bytecode, [[maybe_unused]] const size_t size) {
    const WSModLightingShader none = {.role = WSMOD_LIGHTING_NONE, .variant = -1};
    return none;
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

static ULONG STDMETHODCALLTYPE release(ID3D11RenderTargetView* view) {
    Thing* thing = (Thing*)view;
    thing->references--;
    CHECK(thing->references >= 0);
    return 1;
}

static void STDMETHODCALLTYPE get_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                                          ID3D11RenderTargetView** targets,
                                          [[maybe_unused]] ID3D11DepthStencilView** depth) {
    CHECK(count == 1);
    g_target->references++;
    *targets = (ID3D11RenderTargetView*)g_target;
}

/// The surfaces' colors, at t0.
static void STDMETHODCALLTYPE get_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView** views) {
    CHECK(first == 0 && count == 1);
    g_colors.references++;
    views[0] = (ID3D11ShaderResourceView*)&g_colors;
}

/// The draw's viewport.
static void STDMETHODCALLTYPE get_viewports([[maybe_unused]] ID3D11DeviceContext* context, UINT* count,
                                            D3D11_VIEWPORT* viewports) {
    const D3D11_VIEWPORT viewport = {.TopLeftX = 0.5f, .TopLeftY = 0.5f, .Width = g_viewport, .Height = HEIGHT};
    *count = 1;
    viewports[0] = viewport;
}

static void STDMETHODCALLTYPE get_shader([[maybe_unused]] ID3D11DeviceContext* context, ID3D11PixelShader** shader,
                                         [[maybe_unused]] ID3D11ClassInstance** instances,
                                         [[maybe_unused]] UINT* count) {
    g_shader.references++;
    *shader = (ID3D11PixelShader*)&g_shader;
}

static void STDMETHODCALLTYPE get_blend([[maybe_unused]] ID3D11DeviceContext* context, ID3D11BlendState** blend,
                                        [[maybe_unused]] FLOAT factor[4], [[maybe_unused]] UINT* mask) {
    *blend = nullptr; // the default: everything is written
}

/// One of the game's draws.
///
/// @param role     Its shader's role.
/// @param variant  And variant.
static void draw(const WSModLightingRole role, const int variant) {
    const WSModLightingShader shader = {.role = role, .variant = variant};
    g_drawn = shader;
    ID3D11PixelShader* with = g_listener.before_draw((ID3D11DeviceContext*)&g_context);
    if (with) {
        CHECK(with == (ID3D11PixelShader*)&g_partner);
        did('*');
    }
}

/// Lights with one of LightSunSkyPS's variants that read the hardware depth.
///
/// @param target   The lit image.
/// @param variant  The variant.
static void light(Thing* target, const int variant) {
    g_target = target;
    draw(WSMOD_LIGHTING_SUN_DEPTH, variant);
}

/// A draw that is not lighting, and writes the target: it ends a round.
static void other_draw() {
    draw(WSMOD_LIGHTING_NONE, -1);
}

/// Whether these steps were taken since the last call.
///
/// @param steps  Their letters.
/// @return True if so.
static bool steps_were(const char* steps) {
    const bool same = strcmp(g_did, steps) == 0;
    if (!same) {
        printf("steps: %s, not %s\n", g_did, steps);
    }
    g_did[0] = '\0';
    return same;
}

/// The end of a frame. The next one draws its G-buffer anew.
static void end_frame() {
    g_listener.before_present(nullptr);
    g_changes++;
    CHECK(g_scene.references == 0 && g_new_scene.references == 0 && g_clutter.references == 0);
    CHECK(g_depth.references == 0 && g_other_depth.references == 0 && g_shader.references == 0);
    CHECK(g_colors.references == 0);
}

/// Starts the feature with these settings.
///
/// @param text  Its section.
static void start(const char* text) {
    static WSModIni ini;
    char error[160];
    CHECK(wsmod_ini_parse(text, &ini, error, sizeof error));
    const WSModIniSection section = {.ini = &ini, .name = "ssao"};
    wsmod_ssao_feature.apply(&section);
    g_listener.device_made(nullptr, (ID3D11DeviceContext*)&g_context);
}

/// A frame as the game draws it: the scene's round in two halves, then that with the plants.
static void test_frame() {
    g_target = &g_scene;
    draw(WSMOD_LIGHTING_FILL, -1);
    CHECK(steps_were(""));
    light(&g_scene, 52); // an even variant leaves the occlusion out: drawn with its partner
    CHECK(steps_were("cWb*"));
    light(&g_scene, 55);
    CHECK(steps_were("b"));
    draw(WSMOD_LIGHTING_POINT, -1); // lamps do not read it
    CHECK(steps_were(""));
    other_draw();
    CHECK(steps_were("O"));
    light(&g_scene, 57); // the other half: the occlusion is in the copy still
    CHECK(steps_were("cb"));
    other_draw();
    CHECK(steps_were("O"));
    other_draw();
    CHECK(steps_were("")); // only once
    g_changes++; // the plants are drawn
    light(&g_clutter, 50);
    CHECK(steps_were("cwb*"));
    other_draw();
    CHECK(steps_were("O"));
    end_frame();
}

/// The game has made its lit image anew, as when its size is changed: the frame's first is the scene's still, not the
/// plants'.
static void test_new_target() {
    light(&g_scene, 55);
    other_draw();
    end_frame();
    CHECK(steps_were("cWbO"));
    light(&g_new_scene, 55);
    other_draw();
    g_changes++;
    light(&g_clutter, 55);
    other_draw();
    CHECK(steps_were("cWbOcwbO"));
    end_frame();
}

/// What was worked out is used again only while it holds.
static void test_used_again() {
    // shadows has the copy made again in the middle of a round: put in, not worked out again
    light(&g_scene, 55);
    CHECK(steps_were("cWb"));
    g_version++;
    WSModLightingGbuffer gbuffer = {.copy = (ID3D11RenderTargetView*)&g_copy, .version = g_version};
    g_put_again((ID3D11DeviceContext*)&g_context, &gbuffer);
    CHECK(steps_were("A"));
    other_draw();
    light(&g_scene, 55);
    CHECK(steps_were("Ocb")); // the next half finds it in that copy
    other_draw();
    CHECK(steps_were("O"));
    // between rounds nothing is put in; the next round does it
    g_version++;
    gbuffer.version = g_version;
    g_put_again((ID3D11DeviceContext*)&g_context, &gbuffer);
    CHECK(steps_were(""));
    light(&g_scene, 55);
    CHECK(steps_were("cAb"));
    other_draw();
    // another depth, or textures that are new: worked out again, into a copy without the last
    g_read_depth = &g_other_depth;
    light(&g_scene, 55);
    CHECK(steps_were("OcRWb"));
    g_read_depth = &g_depth;
    other_draw();
    end_frame();
    light(&g_scene, 55);
    other_draw();
    CHECK(steps_were("OcWbO"));
    g_renewed = true;
    light(&g_scene, 55);
    other_draw();
    CHECK(steps_were("cRWbO"));
    // in another frame too, though the game drew nothing into its normals
    g_listener.before_present(nullptr);
    light(&g_scene, 55);
    other_draw();
    CHECK(steps_were("cRWbO"));
    end_frame();
}

/// What does not light the scene is left alone: a portrait, the water, a depth of another size.
static void test_left_alone() {
    g_viewport = 64;
    light(&g_scene, 49);
    g_viewport = WIDTH;
    light(&g_scene, 55); // straight on into the scene's
    CHECK(steps_were("cWb"));
    other_draw();
    CHECK(steps_were("O"));
    g_read_depth = nullptr;
    light(&g_scene, 14);
    other_draw();
    g_read_depth = &g_depth;
    CHECK(steps_were(""));
    end_frame();
    g_depth.width = WIDTH / 2;
    light(&g_scene, 55);
    other_draw();
    CHECK(steps_were(""));
    g_depth.width = WIDTH;
    end_frame();
}

/// Without a copy of the lit image the round's end is left out; with the off switch, and once something could not be
/// made, everything is.
static void test_without() {
    g_no_copy = true;
    light(&g_scene, 52);
    other_draw();
    CHECK(steps_were("Wb*"));
    g_no_copy = false;
    end_frame();
    stand_in_switch_put(true);
    end_frame();
    light(&g_scene, 52);
    other_draw();
    CHECK(steps_were(""));
    stand_in_switch_put(false);
    end_frame();
    light(&g_scene, 55);
    g_broken = true; // in the middle of a round: its target is given back
    light(&g_scene, 55);
    other_draw();
    CHECK(steps_were("cWb"));
    end_frame();
    g_broken = false;
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_methods.Release = release;
    g_context_methods.OMGetRenderTargets = get_targets;
    g_context_methods.PSGetShaderResources = get_textures;
    g_context_methods.RSGetViewports = get_viewports;
    g_context_methods.PSGetShader = get_shader;
    g_context_methods.OMGetBlendState = get_blend;
    g_read_depth = &g_depth;
    start("[ssao]\n");
    test_frame();
    test_frame();
    test_new_target();
    test_used_again();
    test_left_alone();
    test_without();
    test_frame();
    // debug_show_ao: the occlusion over the picture at each round's end, and the light as it is
    start("[ssao]\ndebug_show_ao = yes\n");
    light(&g_scene, 52);
    other_draw();
    CHECK(steps_were("Wb*S"));
    end_frame();
    return check_report();
}
