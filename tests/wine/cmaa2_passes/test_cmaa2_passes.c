// test_cmaa2_passes.c - test of `cmaa2_passes`: what each step reads and writes, and what is bound afterward
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods the passes
// call, on objects that only count their references. Every view knows the texture or buffer it is of, so the test sees
// when one would be read and written at once, which the real Direct3D leaves out without a word.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/cmaa2/cmaa2_passes.h"
#include "graphics/cmaa2/cmaa2_shaders.h"
#include "graphics/cmaa2/fold.h"
#include "platform/d3d11/fullscreen.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/pass_state.h"

#include <math.h>
#include <string.h>

/// A stand-in object: its methods first, as Direct3D's.
typedef struct Thing {
    const void* methods;
    int references;
    struct Thing* of; ///< A view's texture or buffer, which it keeps a reference to.
    const char* shader; ///< A shader's name.
    DXGI_FORMAT format;
    UINT bytes; ///< A buffer's size.
} Thing;

static constexpr UINT WIDTH = 65;
static constexpr UINT HEIGHT = 33;
static constexpr UINT RESULT_SLOT = 10;
static constexpr UINT UAV_COUNT = 8;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11ShaderResourceViewVtbl g_thing_methods; ///< AddRef and Release are where every object has them.
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_things[2048];
static size_t g_thing_count;
static size_t g_fail_at; ///< The how many-th thing made from now on cannot be; 0: none.
static bool g_reads_bytes = true; ///< Whether shaders can read an 8-bit texture they write.

// what is bound
static Thing* g_pixel_textures[16];
static Thing* g_compute_texture;
static Thing* g_uavs[UAV_COUNT];
static Thing* g_compute_shader;
static const Thing* g_pixel_shader;
static const Thing* g_target;

static char g_ran[256]; ///< The steps run, by name and size.
static const Thing* g_edges; ///< What the edges were written to.

/// A new stand-in, or none when it is g_fail_at's turn.
///
/// @param of   What it is a view of, or nullptr.
/// @param out  Receives it, with a reference.
/// @return S_OK, or E_OUTOFMEMORY.
static HRESULT make(Thing* of, void* out) {
    if (g_fail_at > 0) {
        g_fail_at--;
        if (g_fail_at == 0) {
            return E_OUTOFMEMORY;
        }
    }
    CHECK(g_thing_count < sizeof g_things / sizeof g_things[0]);
    Thing* thing = &g_things[g_thing_count];
    g_thing_count++;
    const Thing made = {.methods = &g_thing_methods, .references = 1, .of = of};
    *thing = made;
    if (of) {
        of->references++;
    }
    memcpy(out, &thing, sizeof thing);
    return S_OK;
}

/// How many objects made since `from` still have a reference.
///
/// @param from  The first, an index into g_things.
/// @return The count.
static size_t alive(const size_t from) {
    size_t count = 0;
    for (size_t i = from; i < g_thing_count; i++) {
        count += g_things[i].references > 0 ? 1 : 0;
    }
    return count;
}

/// A shader's name, by its bytecode (the header's arrays are here a second time, at other addresses).
///
/// @param bytecode  The bytecode.
/// @param size      Its size in bytes.
/// @return The name; "?" for none of CMAA2's.
static const char* name_of(const void* bytecode, const SIZE_T size) {
    const struct {
        const char* name;
        const void* bytecode;
        size_t size;
    } known[] = {
            {"take", cmaa2_take_ps, sizeof cmaa2_take_ps}, {"give", cmaa2_give_ps, sizeof cmaa2_give_ps},
            {"soft", cmaa2_give_soft_ps, sizeof cmaa2_give_soft_ps},
            {"edges", cmaa2_edges_cs, sizeof cmaa2_edges_cs},
            {"arguments", cmaa2_arguments_cs, sizeof cmaa2_arguments_cs},
            {"candidates", cmaa2_candidates_cs, sizeof cmaa2_candidates_cs},
            {"apply", cmaa2_apply_cs, sizeof cmaa2_apply_cs},
        };
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (known[i].size == size && memcmp(known[i].bytecode, bytecode, size) == 0) {
            return known[i].name;
        }
    }
    return "?";
}

/// Adds a step to g_ran.
///
/// @param format  As printf's.
/// @param name    The step.
/// @param x       A number.
/// @param y       Another.
static void ran(const char* format, const char* name, const UINT x, const UINT y) {
    const size_t used = strlen(g_ran);
    snprintf(g_ran + used, sizeof g_ran - used, format, name, x, y);
}

// the objects' own methods

/// Counts it.
static ULONG STDMETHODCALLTYPE add_reference(ID3D11ShaderResourceView* object) {
    Thing* made = (Thing*)object;
    made->references++;
    return (ULONG)made->references;
}

/// Counts it; the last takes the view's own to its texture along.
static ULONG STDMETHODCALLTYPE release(ID3D11ShaderResourceView* object) {
    Thing* thing = (Thing*)object;
    CHECK(thing->references > 0);
    thing->references--;
    if (thing->references == 0 && thing->of) {
        (void)release((ID3D11ShaderResourceView*)thing->of);
    }
    return (ULONG)thing->references;
}

// the device's

/// A buffer: its size is kept.
static HRESULT STDMETHODCALLTYPE create_buffer([[maybe_unused]] ID3D11Device* device, const D3D11_BUFFER_DESC* desc,
                                               const D3D11_SUBRESOURCE_DATA* initial, ID3D11Buffer** buffer) {
    CHECK(!initial || desc->ByteWidth <= 64); // as many zeros as there are
    const HRESULT result = make(nullptr, buffer);
    if (SUCCEEDED(result)) {
        ((Thing*)*buffer)->bytes = desc->ByteWidth;
    }
    return result;
}

static WSModFold g_fold; ///< What was written of how the picture is folded,
static UINT g_steps; ///< How many steps what is drawn into has.
static int g_folds; ///< how often,
static int g_fold_bound; ///< and how often it was bound.

/// Keeps it.
static void STDMETHODCALLTYPE update([[maybe_unused]] ID3D11DeviceContext* context,
                                     [[maybe_unused]] ID3D11Resource* resource,
                                     [[maybe_unused]] UINT part, [[maybe_unused]] const D3D11_BOX* box,
                                     const void* data, [[maybe_unused]] UINT row, [[maybe_unused]] UINT slice) {
    memcpy(&g_fold, data, sizeof g_fold);
    g_folds++;
}

/// In fold.hlsl's slot.
static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                            const UINT count, ID3D11Buffer* const* buffers) {
    CHECK(first == 11 && count == 1 && buffers[0]);
    g_fold_bound++;
}

/// A view to write.
static HRESULT STDMETHODCALLTYPE create_uav([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                            [[maybe_unused]] const D3D11_UNORDERED_ACCESS_VIEW_DESC* desc,
                                            ID3D11UnorderedAccessView** view) {
    return make((Thing*)resource, view);
}

/// A view to read: its format is kept.
static HRESULT STDMETHODCALLTYPE create_srv([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                            const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                            ID3D11ShaderResourceView** view) {
    const HRESULT result = make((Thing*)resource, view);
    if (SUCCEEDED(result)) {
        ((Thing*)*view)->format = desc->Format;
    }
    return result;
}

/// A view to draw into.
static HRESULT STDMETHODCALLTYPE create_rtv([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                            [[maybe_unused]] const D3D11_RENDER_TARGET_VIEW_DESC* desc,
                                            ID3D11RenderTargetView** view) {
    return make((Thing*)resource, view);
}

/// A compute shader, named by its bytecode.
static HRESULT STDMETHODCALLTYPE create_compute_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode,
                                                       const SIZE_T size,
                                                       [[maybe_unused]] ID3D11ClassLinkage* linkage,
                                                       ID3D11ComputeShader** shader) {
    const HRESULT result = make(nullptr, shader);
    if (SUCCEEDED(result)) {
        ((Thing*)*shader)->shader = name_of(bytecode, size);
    }
    return result;
}

/// Whether an 8-bit texture that is written can be read: g_reads_bytes.
static HRESULT STDMETHODCALLTYPE check_support([[maybe_unused]] ID3D11Device* device, const D3D11_FEATURE feature,
                                               void* data, [[maybe_unused]] UINT size) {
    CHECK(feature == D3D11_FEATURE_FORMAT_SUPPORT2);
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2* support = data;
    CHECK(support->InFormat == DXGI_FORMAT_R8_UINT);
    support->OutFormatSupport2 = g_reads_bytes ? D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD : 0;
    return S_OK;
}

// the context's

/// Binds the pixel shader's textures.
static void STDMETHODCALLTYPE set_pixel_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                                 const UINT count, ID3D11ShaderResourceView* const* views) {
    memcpy(&g_pixel_textures[first], views, count * sizeof *views);
}

/// Hands them out, each with a reference.
static void STDMETHODCALLTYPE get_pixel_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                                 const UINT count, ID3D11ShaderResourceView** views) {
    memcpy(views, &g_pixel_textures[first], count * sizeof *views);
    for (UINT i = 0; i < count; i++) {
        if (views[i]) {
            add_reference(views[i]);
        }
    }
}

/// Binds the pixel shader.
static void STDMETHODCALLTYPE set_pixel_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                               ID3D11PixelShader* shader,
                                               [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                               [[maybe_unused]] UINT count) {
    g_pixel_shader = (Thing*)shader;
}

/// Not looked at.
static void STDMETHODCALLTYPE set_blend([[maybe_unused]] ID3D11DeviceContext* context,
                                        [[maybe_unused]] ID3D11BlendState* state,
                                        [[maybe_unused]] const FLOAT factor[4], [[maybe_unused]] UINT mask) {}

/// Binds the compute shader.
static void STDMETHODCALLTYPE set_compute_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                                 ID3D11ComputeShader* shader,
                                                 [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                                 [[maybe_unused]] UINT count) {
    g_compute_shader = (Thing*)shader;
}

/// Hands it out.
static void STDMETHODCALLTYPE get_compute_shader([[maybe_unused]] ID3D11DeviceContext* context,
                                                 ID3D11ComputeShader** shader,
                                                 [[maybe_unused]] ID3D11ClassInstance** instances,
                                                 [[maybe_unused]] UINT* count) {
    *shader = (ID3D11ComputeShader*)g_compute_shader;
    g_compute_shader->references++;
}

/// Binds the compute shader's texture (only slot 0 is used).
static void STDMETHODCALLTYPE set_compute_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                                   const UINT count, ID3D11ShaderResourceView* const* views) {
    CHECK(first == 0 && count == 1);
    g_compute_texture = (Thing*)views[0];
}

/// Hands it out.
static void STDMETHODCALLTYPE get_compute_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                                   const UINT count, ID3D11ShaderResourceView** views) {
    CHECK(first == 0 && count == 1);
    views[0] = (ID3D11ShaderResourceView*)g_compute_texture;
    g_compute_texture->references++;
}

/// Binds what the compute shader writes.
static void STDMETHODCALLTYPE set_uavs([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                       const UINT count, ID3D11UnorderedAccessView* const* views,
                                       [[maybe_unused]] const UINT* counts) {
    CHECK(first + count <= UAV_COUNT);
    memcpy(&g_uavs[first], views, count * sizeof *views);
}

/// Hands them out, each with a reference.
static void STDMETHODCALLTYPE get_uavs([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                       const UINT count, ID3D11UnorderedAccessView** views) {
    memcpy(views, &g_uavs[first], count * sizeof *views);
    for (UINT i = 0; i < count; i++) {
        if (g_uavs[first + i]) {
            g_uavs[first + i]->references++;
        }
    }
}

/// Before a compute shader runs: only the last step writes the picture's copy, and none reads what it writes. All
/// but the copy is always there to write, and the copy is no target any more.
static void check_bound() {
    const bool applies = strcmp(g_compute_shader->shader, "apply") == 0;
    CHECK((g_uavs[0] != nullptr) == applies && (g_compute_texture != nullptr) == !applies);
    CHECK(!g_compute_texture || g_compute_texture->format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    CHECK(!g_target);
    for (UINT i = 1; i < UAV_COUNT; i++) {
        CHECK(g_uavs[i] != nullptr);
        CHECK(!g_compute_texture || !g_uavs[i] || g_uavs[i]->of != g_compute_texture->of);
    }
    g_edges = g_uavs[1]->of;
}

/// Notes the step and how many groups.
static void STDMETHODCALLTYPE dispatch([[maybe_unused]] ID3D11DeviceContext* context, const UINT x, const UINT y,
                                       const UINT z) {
    check_bound();
    CHECK(z == 1);
    ran("%s %ux%u, ", g_compute_shader->shader, x, y);
}

/// Notes the step; the numbers of groups come from the buffer the step before wrote.
static void STDMETHODCALLTYPE dispatch_indirect([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Buffer* arguments,
                                                const UINT at) {
    check_bound();
    CHECK(g_uavs[7] && g_uavs[7]->of == (Thing*)arguments && at == 0 && g_uavs[7]->of->bytes == 16);
    ran("%s, ", g_compute_shader->shader, 0, 0);
}

// what the passes use of the rest of WSMod

/// Not looked at.
void wsmod_d3d11_pass_state_save([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] ID3D11DeviceContext1* context1,
                                 [[maybe_unused]] const WSModD3D11PassSlots* slots,
                                 [[maybe_unused]] WSModD3D11PassState* state) {}

/// Takes our target away, as putting the game's back does.
void wsmod_d3d11_pass_state_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                    [[maybe_unused]] ID3D11DeviceContext1* context1,
                                    [[maybe_unused]] WSModD3D11PassState* state) {
    g_target = nullptr;
}

/// Nothing to make.
bool wsmod_d3d11_fullscreen_make([[maybe_unused]] ID3D11Device* device,
                                 [[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {
    return true;
}

/// The whole picture.
void wsmod_d3d11_fullscreen_bind([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] const WSModD3D11Fullscreen* fullscreen, const UINT width,
                                 const UINT height) {
    CHECK(width == WIDTH && (height == HEIGHT || height == HEIGHT * 2));
}

/// Notes the draw: it goes into a texture that is bound nowhere to read.
void wsmod_d3d11_fullscreen_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    CHECK(g_target != nullptr);
    CHECK(!g_pixel_textures[RESULT_SLOT] || g_pixel_textures[RESULT_SLOT]->of != g_target->of);
    ran("%s, ", g_pixel_shader->shader, 0, 0);
}

/// Binds the target.
void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                             ID3D11RenderTargetView* const* targets, [[maybe_unused]] ID3D11DepthStencilView* depth) {
    CHECK(count == 1);
    g_target = (Thing*)targets[0];
}

/// A pixel shader, named by its bytecode.
HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode,
                                        const SIZE_T size, ID3D11PixelShader** shader) {
    const HRESULT result = make(nullptr, shader);
    if (SUCCEEDED(result)) {
        ((Thing*)*shader)->shader = name_of(bytecode, size);
    }
    return result;
}

/// A texture: its format is kept.
HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* initial,
                                      ID3D11Texture2D** texture) {
    const HRESULT result = make(nullptr, texture);
    if (SUCCEEDED(result)) {
        ((Thing*)*texture)->format = desc->Format;
    }
    return result;
}

/// The passes on a picture, with things of the game's bound, which must be so again afterward, and no reference more
/// or less on them.
///
/// @param height      The picture's height.
/// @param brightest   How far past white it goes; 1: not at all.
/// @return The steps run; "failed" if there was nothing to draw.
static const char* frame(const UINT height, const float brightest) {
    Thing games[4];
    for (size_t i = 0; i < 4; i++) {
        const Thing game = {.methods = &g_thing_methods, .references = 1, .shader = "game"};
        games[i] = game;
    }
    Thing* picture = &games[0];
    g_pixel_textures[0] = picture;
    g_pixel_textures[RESULT_SLOT] = &games[1];
    g_compute_shader = &games[2];
    g_compute_texture = &games[3];
    memset(g_uavs, 0, sizeof g_uavs);
    g_uavs[2] = &games[3];
    g_ran[0] = '\0';

    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_context;
    const bool worked_out = wsmod_cmaa2_passes_work_out(context, (ID3D11ShaderResourceView*)picture, WIDTH, height,
                                                        brightest, g_steps);
    CHECK(g_compute_shader == &games[2] && g_compute_texture == &games[3]);
    for (UINT i = 0; i < UAV_COUNT; i++) {
        CHECK(g_uavs[i] == (i == 2 ? &games[3] : nullptr));
    }
    if (worked_out) {
        const Thing* shader = (Thing*)wsmod_cmaa2_passes_bind(context, wsmod_cmaa2_passes_result(), false);
        const Thing* result = g_pixel_textures[RESULT_SLOT];
        CHECK(strcmp(shader->shader, "give") == 0 && g_pixel_textures[0] == picture);
        CHECK(result != &games[1] && result->format == DXGI_FORMAT_R8G8B8A8_UNORM);
        wsmod_cmaa2_passes_unbind(context);
    }
    CHECK(g_pixel_textures[RESULT_SLOT] == &games[1]);
    for (size_t i = 0; i < 4; i++) {
        CHECK(games[i].references == 1);
    }
    return worked_out ? g_ran : "failed";
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_thing_methods.AddRef = add_reference;
    g_thing_methods.Release = release;
    g_device_methods.CreateBuffer = create_buffer;
    g_device_methods.CreateUnorderedAccessView = create_uav;
    g_device_methods.CreateShaderResourceView = create_srv;
    g_device_methods.CreateRenderTargetView = create_rtv;
    g_device_methods.CreateComputeShader = create_compute_shader;
    g_device_methods.CheckFeatureSupport = check_support;
    g_context_methods.UpdateSubresource = update;
    g_context_methods.PSSetConstantBuffers = set_constants;
    g_context_methods.PSSetShaderResources = set_pixel_textures;
    g_context_methods.PSGetShaderResources = get_pixel_textures;
    g_context_methods.PSSetShader = set_pixel_shader;
    g_context_methods.OMSetBlendState = set_blend;
    g_context_methods.CSSetShader = set_compute_shader;
    g_context_methods.CSGetShader = get_compute_shader;
    g_context_methods.CSSetShaderResources = set_compute_textures;
    g_context_methods.CSGetShaderResources = get_compute_textures;
    g_context_methods.CSSetUnorderedAccessViews = set_uavs;
    g_context_methods.CSGetUnorderedAccessViews = get_uavs;
    g_context_methods.Dispatch = dispatch;
    g_context_methods.DispatchIndirect = dispatch_indirect;

    CHECK(strcmp(frame(HEIGHT, 1.0f), "failed") == 0); // no device yet
    wsmod_cmaa2_passes_device_made((ID3D11Device*)&g_device, nullptr);
    // 28 pixels to a group: 65 by 33 are 3 by 2 of them
    static const char STEPS[] = "take, edges 3x2, arguments 2x1, candidates, arguments 1x2, apply, ";
    CHECK(strcmp(frame(HEIGHT, 1.0f), STEPS) == 0);
    CHECK(g_edges->format == DXGI_FORMAT_R8_UINT);
    const size_t made = g_thing_count;
    const size_t used = alive(0);
    CHECK(strcmp(frame(HEIGHT, 1.0f), STEPS) == 0);
    // one that goes past white: by the same steps, folded
    CHECK(g_folds == 1 && g_fold.slope == 1.0f && g_fold.from == 1.0f && g_fold.to == 1.0f); // as it is
    g_fold_bound = 0;
    CHECK(strcmp(frame(HEIGHT, 2.25f), "take, edges 3x2, arguments 2x1, candidates, arguments 1x2, apply, ") == 0);
    CHECK(g_folds == 2 && fabsf(g_fold.slope - wsmod_fold_for(2.25f).slope) < 0.0001f && g_fold_bound == 1);
    CHECK(strcmp(frame(HEIGHT, 2.25f), "failed") != 0 && g_folds == 2); // written again for another monitor only
    CHECK(strcmp(frame(HEIGHT, 5.0f), "failed") != 0 && g_folds == 3 && g_fold.slope < 0.5f && g_fold_bound == 3);
    // into 8 bits with grain, else without
    CHECK(g_fold.grain == 0.0f);
    g_steps = 255;
    CHECK(strcmp(frame(HEIGHT, 5.0f), "failed") != 0 && g_folds == 4 && fabsf(g_fold.grain - 1.0f / 255.0f) < 1e-6f);
    g_steps = 0;
    CHECK(strcmp(frame(HEIGHT, 5.0f), "failed") != 0 && g_folds == 5 && g_fold.grain == 0.0f);
    CHECK(g_thing_count == made); // nothing is made anew for the next frame

    // another size: all that depends on it is made anew, and as much is alive as before; 32 bits for the edges where
    // shaders cannot read 8
    g_reads_bytes = false;
    CHECK(strcmp(frame(HEIGHT * 2, 1.0f), "take, edges 3x3, arguments 2x1, candidates, arguments 1x2, apply, ") == 0);
    CHECK(g_edges->format == DXGI_FORMAT_R32_UINT);
    CHECK(g_thing_count > made && alive(0) == used);

    // whichever of them cannot be made: none is kept, and it is not tried again at every frame
    const size_t sized = alive(made);
    const size_t made_for_a_size = g_thing_count - made;
    size_t failures_seen = 0;
    for (size_t i = 1; i <= made_for_a_size; i++) {
        g_fail_at = i;
        const size_t before = g_thing_count;
        CHECK(strcmp(frame(HEIGHT, 1.0f), "failed") == 0);
        CHECK(alive(0) == used - sized);
        const size_t after = g_thing_count;
        CHECK(strcmp(frame(HEIGHT, 1.0f), "failed") == 0 && g_thing_count == after && after - before == i - 1);
        g_fail_at = 0;
        CHECK(strcmp(frame(HEIGHT * 2, 1.0f), "failed") != 0 && alive(0) == used);
        failures_seen++;
    }
    CHECK(failures_seen > 10);
    return check_report();
}
