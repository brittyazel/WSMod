// renderer_copy.c - copies of the renderer, and their constant rings (see renderer_copy.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "renderer_copy.h"

#include "ring_plan.h"
#include "work_plan.h"

#include "../../platform/com.h"
#include "../../platform/game/image.h"
#include "../../platform/log.h"

#include <stdatomic.h>
#include <string.h>

/// The renderer's slots for constants (C_140b61270): Begin returns where to write, End unmaps and binds them.
static constexpr size_t VS_BEGIN_SLOT = 0x100 / 8; // FUN_14027d500
static constexpr size_t VS_END_SLOT = 0x108 / 8; // FUN_14027dd60
static constexpr size_t PS_BEGIN_SLOT = 0x110 / 8; // FUN_14027df20
static constexpr size_t PS_END_SLOT = 0x118 / 8; // FUN_14027e770

/// Fields of the renderer's own constant pools, cleared in a copy so nothing reaches the game's pools from it.
static constexpr size_t VS_CURRENT = 0x2030; // 13 pointers: the buffer each slot is writing
static constexpr size_t VS_OPEN_SLOT = 0x2098; // uint32_t: the slot being written, 13 for none
static constexpr size_t PS_CURRENT = 0x20a0;
static constexpr size_t PS_OPEN_SLOT = 0x2108;
static constexpr uint32_t CONSTANT_SLOTS = 13;
/// int: when not 0, Begin hands out at least the smallest size it is given.
static constexpr size_t PAD_TO_MINIMUM = 0x1a70;

/// The counted game objects in the state cache (their vtable: AddRef first, Release second): the texture views
/// (4 for the vertex shader, then 16 for the pixel shader), the samplers (likewise), and four shaders.
static constexpr size_t TEXTURE_VIEWS = 0x1e30;
static constexpr size_t SAMPLERS = 0x1ef8;
static constexpr size_t VIEW_AND_SAMPLER_COUNT = 20;
static constexpr size_t SHADERS[] = {0x1ff0, WSMOD_RENDERER_DEFAULT_VS, 0x2018, 0x2028};

/// AddRef or Release of a counted game object.
typedef void CountMethod(void* object);

/// How many buffers a copy's ring may grow to: 16 MB of constants per command list. They are made as they are needed. A
/// crowd's shadow pass on two recorders, with every bone of every character, may take more than 4 MB of one.
static constexpr uint32_t RING_BUFFERS = 256;

/// The room for the indices that one draw writes itself: a ribbon's take a third of what its points do, at the most.
/// (A frame of a busy city wrote 31 KB of points and 1 KB of indices in all.)
static constexpr uint32_t INDICES_BYTES = WSMOD_RENDERER_COPY_POINTS_BYTES / 2;

/// The shader stage whose constants are open.
typedef enum { STAGE_VS, STAGE_PS } Stage;

/// What Begin opened, for End.
typedef struct {
    bool open;
    Stage stage;
    UINT slot;
    ID3D11Buffer* buffer;
    UINT first;
    UINT count;
} OpenConstants;

struct WSModRendererCopy {
    alignas(16) uint8_t object[WSMOD_RENDERER_SIZE]; ///< The copy of the renderer: must come first (`this`).
    void* const* vtable; ///< What the copy's object carries.
    ID3D11Device* device;
    ID3D11DeviceContext1* context; ///< The deferred context (a reference).
    ID3D11Buffer* points; ///< What its draws write their own points into (WSMOD_RENDERER_POINTS),
    ID3D11Buffer* indices; ///< and their indices.
    uint32_t counts_at_refresh[WSMOD_RENDERER_COUNTS]; ///< The renderer's running counts when it was copied.
    ID3D11Buffer* buffers[RING_BUFFERS]; ///< The ring; made as needed and kept.
    uint32_t buffer_count;
    uint32_t current; ///< The buffer being filled.
    uint32_t used; ///< Constants used in it.
    bool written[RING_BUFFERS]; ///< Mapped since the last refresh: map with NO_OVERWRITE, not DISCARD.
    OpenConstants open;
    uint32_t failures;
    alignas(16) uint8_t scratch[WSMOD_RING_BUFFER_CONSTANTS * 16]; ///< Handed out when the ring cannot serve.
};

static_assert(offsetof(WSModRendererCopy, object) == 0, "the renderer object must be the copy's first field");

// the slots' types, from the game's code: `this`, then the renderer's own parameters
/// Begin: the bytes to write, the constant buffer slot, a further amount to check room for, the smallest size.
typedef void* __attribute__((ms_abi)) ConstantsBegin(uint8_t* renderer, uint64_t bytes, uint32_t slot, int32_t extra,
                                                     uint32_t min_bytes);
/// End: unmaps what Begin opened and binds it to its slot.
typedef void __attribute__((ms_abi)) ConstantsEnd(uint8_t* renderer);

static ConstantsBegin vs_begin;
static ConstantsEnd vs_end;
static ConstantsBegin ps_begin;
static ConstantsEnd ps_end;

/// Makes a dynamic buffer that the CPU writes.
///
/// @param device  The game's device.
/// @param bytes   Its size.
/// @param bound   What it is bound as (a D3D11_BIND_FLAG).
/// @return The buffer, or nullptr if it could not be made.
static ID3D11Buffer* make_buffer(ID3D11Device* device, const UINT bytes, const UINT bound) {
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = bytes,
            .Usage = D3D11_USAGE_DYNAMIC,
            .BindFlags = bound,
            .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
        };
    ID3D11Buffer* buffer = nullptr;
    return SUCCEEDED(ID3D11Device_CreateBuffer(device, &desc, nullptr, &buffer)) ? buffer : nullptr;
}

/// Hands out room for constants in the ring, as the renderer's Begin does in its pools: maps the buffer they go in
/// (DISCARD the first time since the refresh, NO_OVERWRITE after) and notes what is open for end.
///
/// @param renderer   The copy's renderer object (the copy itself).
/// @param stage      The shader stage the constants are for.
/// @param bytes      The size asked for, in bytes.
/// @param slot       The constant buffer slot they are bound to.
/// @param min_bytes  The smallest size, used when the renderer pads to it (PAD_TO_MINIMUM).
/// @return Where to write them; on any failure the copy's scratch memory, counted as a failure.
static void* begin(uint8_t* renderer, const Stage stage, uint64_t bytes, const uint32_t slot,
                   const uint32_t min_bytes) {
    WSModRendererCopy* copy = (WSModRendererCopy*)renderer;
    int32_t pad_to_minimum;
    memcpy(&pad_to_minimum, renderer + PAD_TO_MINIMUM, sizeof pad_to_minimum); // as the renderer's own Begin
    if (pad_to_minimum != 0 && bytes < min_bytes) {
        bytes = min_bytes;
    }
    WSModRingSpot spot;
    if (copy->open.open || slot >= CONSTANT_SLOTS || !wsmod_ring_place(copy->current, copy->used, bytes, &spot) ||
        spot.buffer >= RING_BUFFERS) {
        copy->failures++;
        return copy->scratch; // what is open stays open, for its own End to unmap
    }
    if (spot.buffer >= copy->buffer_count) {
        copy->buffers[spot.buffer] = make_buffer(copy->device, WSMOD_RING_BUFFER_CONSTANTS * 16,
                                                 D3D11_BIND_CONSTANT_BUFFER);
        if (!copy->buffers[spot.buffer]) {
            copy->failures++;
            return copy->scratch;
        }
        copy->buffer_count = spot.buffer + 1;
    }
    ID3D11Buffer* buffer = copy->buffers[spot.buffer];
    const D3D11_MAP map = copy->written[spot.buffer] ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext1_Map(copy->context, (ID3D11Resource*)buffer, 0, map, 0, &mapped))) {
        copy->failures++;
        return copy->scratch;
    }
    copy->written[spot.buffer] = true;
    copy->current = spot.buffer;
    copy->used = spot.first + spot.count;
    const OpenConstants opened = {
            .open = true, .stage = stage, .slot = slot, .buffer = buffer, .first = spot.first, .count = spot.count,
        };
    copy->open = opened;
    return (uint8_t*)mapped.pData + (size_t)spot.first * 16;
}

/// Unmaps what begin opened and binds it at its offset, as the renderer's End does on its D3D11.1 path (first
/// unbinding the slot when WSMOD_RENDERER_CBUFFER_REBIND is 0). Nothing when begin handed out scratch memory.
///
/// @param renderer  The copy's renderer object (the copy itself).
/// @param stage     The shader stage whose End was called.
static void end(uint8_t* renderer, const Stage stage) {
    WSModRendererCopy* copy = (WSModRendererCopy*)renderer;
    if (!copy->open.open || copy->open.stage != stage) {
        return; // begin handed out scratch memory: nothing to bind
    }
    const OpenConstants open = copy->open;
    copy->open.open = false;
    ID3D11DeviceContext1_Unmap(copy->context, (ID3D11Resource*)open.buffer, 0);
    int32_t rebind;
    memcpy(&rebind, renderer + WSMOD_RENDERER_CBUFFER_REBIND, sizeof rebind);
    ID3D11Buffer* none = nullptr;
    if (stage == STAGE_VS) {
        if (rebind == 0) {
            ID3D11DeviceContext1_VSSetConstantBuffers(copy->context, open.slot, 1, &none);
        }
        ID3D11DeviceContext1_VSSetConstantBuffers1(copy->context, open.slot, 1, &open.buffer, &open.first,
                                                   &open.count);
    }
    else {
        if (rebind == 0) {
            ID3D11DeviceContext1_PSSetConstantBuffers(copy->context, open.slot, 1, &none);
        }
        ID3D11DeviceContext1_PSSetConstantBuffers1(copy->context, open.slot, 1, &open.buffer, &open.first,
                                                   &open.count);
    }
}

/// The renderer's render-target pushes (slots 63 and 64), which a copy must never make: render_queue draws the
/// batches that would (the model draw's offscreen branch) on the thread that renders. A copy's slots log, once, if
/// one is made anyway, then do what the game's would.
static constexpr size_t TARGETS_PUSH_SLOT = 0x1f8 / 8; // FUN_140280320
static constexpr size_t TARGETS_PUSH_2_SLOT = 0x200 / 8; // FUN_140280360

/// A render-target push: takes only the renderer.
typedef void __attribute__((ms_abi)) TargetsPush(uint8_t* renderer);

static atomic_bool g_said_push;

/// Calls the game's slot `slot` after logging, once, that a copy reached it.
///
/// @param renderer  The copy's renderer object.
/// @param slot      The render-target push's slot.
static void push_anyway(uint8_t* renderer, const size_t slot) {
    if (!atomic_exchange(&g_said_push, true)) {
        wsmod_log("parallel_draws: a recorded draw pushed the render-target state (slot %zu): a batch that should "
                  "have been drawn by the game was recorded (logged once)", slot);
    }
    TargetsPush* const* vtable = wsmod_game_image_rva_to_ptr(WSMOD_RENDERER_VTABLE_RVA,
                                                             WSMOD_RENDERER_SLOTS * sizeof(void*));
    vtable[slot](renderer);
}

/// Slot 63 of a copy, in place of FUN_140280320: push_anyway.
///
/// @param renderer  The copy's renderer object.
static void __attribute__((ms_abi)) targets_push(uint8_t* renderer) {
    push_anyway(renderer, TARGETS_PUSH_SLOT);
}

/// Slot 64 of a copy, in place of FUN_140280360: push_anyway.
///
/// @param renderer  The copy's renderer object.
static void __attribute__((ms_abi)) targets_push_2(uint8_t* renderer) {
    push_anyway(renderer, TARGETS_PUSH_2_SLOT);
}

/// Slot 32 of a copy, in place of the vertex shader's constants Begin (FUN_14027d500): begin.
///
/// @param renderer   The copy's renderer object.
/// @param bytes      The size asked for, in bytes.
/// @param slot       The constant buffer slot.
/// @param extra      A further amount the game's Begin checks room for; not needed by the ring.
/// @param min_bytes  The smallest size.
/// @return Where to write the constants.
static void*__attribute__((ms_abi)) vs_begin(uint8_t* renderer, const uint64_t bytes, const uint32_t slot,
                                             const int32_t extra, const uint32_t min_bytes) {
    (void)extra;
    return begin(renderer, STAGE_VS, bytes, slot, min_bytes);
}

/// Slot 33 of a copy, in place of the vertex shader's constants End (FUN_14027dd60): end.
///
/// @param renderer  The copy's renderer object.
static void __attribute__((ms_abi)) vs_end(uint8_t* renderer) {
    end(renderer, STAGE_VS);
}

/// Slot 34 of a copy, in place of the pixel shader's constants Begin (FUN_14027df20): begin.
///
/// @param renderer   The copy's renderer object.
/// @param bytes      The size asked for, in bytes.
/// @param slot       The constant buffer slot.
/// @param extra      A further amount the game's Begin checks room for; not needed by the ring.
/// @param min_bytes  The smallest size.
/// @return Where to write the constants.
static void*__attribute__((ms_abi)) ps_begin(uint8_t* renderer, const uint64_t bytes, const uint32_t slot,
                                             const int32_t extra, const uint32_t min_bytes) {
    (void)extra;
    return begin(renderer, STAGE_PS, bytes, slot, min_bytes);
}

/// Slot 35 of a copy, in place of the pixel shader's constants End (FUN_14027e770): end.
///
/// @param renderer  The copy's renderer object.
static void __attribute__((ms_abi)) ps_end(uint8_t* renderer) {
    end(renderer, STAGE_PS);
}

/// Fills a static table with the constants' Begin and End and the render-target pushes.
void* const* wsmod_renderer_copy_replacements() {
    static void* table[WSMOD_RENDERER_SLOTS];
    table[VS_BEGIN_SLOT] = (void*)vs_begin;
    table[VS_END_SLOT] = (void*)vs_end;
    table[PS_BEGIN_SLOT] = (void*)ps_begin;
    table[PS_END_SLOT] = (void*)ps_end;
    table[TARGETS_PUSH_SLOT] = (void*)targets_push;
    table[TARGETS_PUSH_2_SLOT] = (void*)targets_push_2;
    return table;
}

/// The factories, FUN_14027aa50 (slot 4) to FUN_14027c930 (slot 25), build 16042. Each allocates an object and gives
/// it `this`: the texture kinds' (slots 10-15) and shader sets' (20, 21) keep it at +0x10, and their loads make a
/// loader (FUN_140279ed0) whose steps (FUN_140279d70 -> FUN_1402ae410) append work to that renderer's list at +0x1aa8
/// under its lock at +0x1a80, for the game's drain (FUN_140279ba0) on its own renderer. Made on a copy, an object's
/// loads queue on the copy's list, which nothing drains and every refresh overwrites: the first use of such a texture
/// then waits for the load with no time limit, holding game_locks' lock (seen as a hang when the texture filtering was
/// changed while threads recorded the terrain). The factories take the renderer's lock, as the game's loading threads
/// call them too.
static constexpr size_t FACTORY_FIRST_SLOT = 0x20 / 8;
static constexpr size_t FACTORY_LAST_SLOT = 0xc8 / 8;

/// Fills a static table: true for FACTORY_FIRST_SLOT to FACTORY_LAST_SLOT.
const bool* wsmod_renderer_copy_game_only() {
    static bool table[WSMOD_RENDERER_SLOTS];
    for (size_t slot = FACTORY_FIRST_SLOT; slot <= FACTORY_LAST_SLOT; slot++) {
        table[slot] = true;
    }
    return table;
}

/// Frees a copy that could not be made whole.
///
/// @param copy  The copy.
static void free_copy(WSModRendererCopy* copy) {
    WSMOD_RELEASE(copy->points);
    WSMOD_RELEASE(copy->indices);
    _aligned_free(copy);
}

/// Allocates the copy zeroed and makes its buffers for points and indices and a deferred context, kept as its
/// ID3D11DeviceContext1; the ring's buffers are made when first needed.
WSModRendererCopy* wsmod_renderer_copy_create(ID3D11Device* device, void* const* vtable) {
    WSModRendererCopy* copy = _aligned_malloc(sizeof *copy, 16);
    if (!copy) {
        wsmod_log("parallel_draws: no memory for a copy of the renderer");
        return nullptr;
    }
    memset(copy, 0, sizeof *copy);
    copy->vtable = vtable;
    copy->device = device;
    copy->points = make_buffer(device, WSMOD_RENDERER_COPY_POINTS_BYTES, D3D11_BIND_VERTEX_BUFFER);
    copy->indices = make_buffer(device, INDICES_BYTES, D3D11_BIND_INDEX_BUFFER);
    if (!copy->points || !copy->indices) {
        wsmod_log("parallel_draws: could not make a copy's buffers for points");
        free_copy(copy);
        return nullptr;
    }
    ID3D11DeviceContext* deferred = nullptr;
    HRESULT result = ID3D11Device_CreateDeferredContext(device, 0, &deferred);
    if (SUCCEEDED(result)) {
        result = ID3D11DeviceContext_QueryInterface(deferred, &WSMOD_IID_ID3D11_DEVICE_CONTEXT1,
                                                    (void**)&copy->context);
        ID3D11DeviceContext_Release(deferred);
    }
    if (FAILED(result)) {
        wsmod_log("parallel_draws: could not make a deferred context (0x%08lx)", (unsigned long)result);
        free_copy(copy);
        return nullptr;
    }
    return copy;
}

/// Calls `slot` (0: AddRef, 1: Release) of each counted game object in the copy's state cache; with `clear`, also
/// empties each field.
///
/// @param copy   The copy.
/// @param slot   The method to call: 0 AddRef, 1 Release.
/// @param clear  Whether to empty each field after.
static void count_cached(WSModRendererCopy* copy, const size_t slot, const bool clear) {
    void* fields[2 * VIEW_AND_SAMPLER_COUNT + sizeof SHADERS / sizeof SHADERS[0]];
    size_t field_count = 0;
    for (size_t i = 0; i < VIEW_AND_SAMPLER_COUNT; i++) {
        fields[field_count] = copy->object + TEXTURE_VIEWS + i * sizeof(void*);
        field_count++;
        fields[field_count] = copy->object + SAMPLERS + i * sizeof(void*);
        field_count++;
    }
    for (size_t i = 0; i < sizeof SHADERS / sizeof SHADERS[0]; i++) {
        fields[field_count] = copy->object + SHADERS[i];
        field_count++;
    }
    for (size_t i = 0; i < field_count; i++) {
        void* object;
        memcpy(&object, fields[i], sizeof object);
        if (!object) {
            continue;
        }
        CountMethod* const* methods = *(CountMethod* const* const*)object;
        methods[slot](object);
        if (clear) {
            memset(fields[i], 0, sizeof object);
        }
    }
}

/// Releases each counted game object in the state cache and empties its field.
void wsmod_renderer_copy_drop_references(WSModRendererCopy* copy) {
    count_cached(copy, 1, true);
}

/// Compares the copy's counts now with those noted at its refresh (wsmod_work_add_growth).
void wsmod_renderer_copy_count_growth(const WSModRendererCopy* copy, uint32_t growth[WSMOD_RENDERER_COUNTS]) {
    uint32_t now[WSMOD_RENDERER_COUNTS];
    memcpy(now, copy->object + WSMOD_RENDERER_COUNTS_AT, sizeof now);
    wsmod_work_add_growth(growth, now, copy->counts_at_refresh, WSMOD_RENDERER_COUNTS);
}

/// Adds count by count, in uint32_t.
void wsmod_renderer_copy_add_counts(void* renderer, const uint32_t growth[WSMOD_RENDERER_COUNTS]) {
    uint8_t* const at = (uint8_t*)renderer + WSMOD_RENDERER_COUNTS_AT;
    for (size_t i = 0; i < WSMOD_RENDERER_COUNTS; i++) {
        uint32_t count;
        memcpy(&count, at + i * sizeof count, sizeof count);
        count += growth[i];
        memcpy(at + i * sizeof count, &count, sizeof count);
    }
}

/// Copies the three 0x28-byte map headers one way or the other.
void wsmod_renderer_copy_sync_maps(WSModRendererCopy* copy, void* renderer, const WSModMapsDirection direction) {
    for (size_t i = 0; i < WSMOD_RENDERER_STATE_MAP_COUNT; i++) {
        uint8_t* ours = copy->object + WSMOD_RENDERER_STATE_MAPS[i];
        uint8_t* theirs = (uint8_t*)renderer + WSMOD_RENDERER_STATE_MAPS[i];
        if (direction == WSMOD_MAPS_TO_COPY) {
            memcpy(ours, theirs, WSMOD_RENDERER_STATE_MAP_SIZE);
        }
        else {
            memcpy(theirs, ours, WSMOD_RENDERER_STATE_MAP_SIZE);
        }
    }
}

/// Compares the address with the copy's object.
bool wsmod_renderer_copy_is(const WSModRendererCopy* copy, const void* object) {
    return object == copy->object;
}

/// Puts one of a copy's own buffers for what its draws write in the place of the renderer's, to be written from its
/// start.
///
/// @param copy    The copy.
/// @param buffer  The buffer.
/// @param bytes   Its size.
/// @param at      Where the object keeps the buffer,
/// @param next    where the next draw writes,
/// @param size    and the size.
static void put_buffer(WSModRendererCopy* copy, ID3D11Buffer* const buffer, const uint32_t bytes, const size_t at,
                       const size_t next, const size_t size) {
    memcpy(copy->object + at, &buffer, sizeof buffer);
    memset(copy->object + next, 0, sizeof(uint32_t));
    memcpy(copy->object + size, &bytes, sizeof bytes);
}

/// Copies the whole object, then puts in the copy's vtable, context, and buffers, frees the locks, clears the pools'
/// fields, notes the counts, restarts the ring, and takes a reference on each counted object in the cache.
void wsmod_renderer_copy_refresh(WSModRendererCopy* copy, const void* renderer) {
    memcpy(copy->object, renderer, WSMOD_RENDERER_SIZE);
    memcpy(copy->object, &copy->vtable, sizeof copy->vtable);
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)copy->context;
    memcpy(copy->object + WSMOD_RENDERER_CONTEXT, &context, sizeof context);
    memcpy(copy->object + WSMOD_RENDERER_CONTEXT1, &copy->context, sizeof copy->context);
    memset(copy->object + WSMOD_RENDERER_LOCK, 0, 4 * sizeof(uint64_t));
    memset(copy->object + WSMOD_RENDERER_BASE_LOCK, 0, 4 * sizeof(uint64_t));
    put_buffer(copy, copy->points, WSMOD_RENDERER_COPY_POINTS_BYTES, WSMOD_RENDERER_POINTS,
               WSMOD_RENDERER_POINTS_NEXT, WSMOD_RENDERER_POINTS_SIZE);
    put_buffer(copy, copy->indices, INDICES_BYTES, WSMOD_RENDERER_INDICES, WSMOD_RENDERER_INDICES_NEXT,
               WSMOD_RENDERER_INDICES_SIZE);
    memset(copy->object + VS_CURRENT, 0, CONSTANT_SLOTS * sizeof(void*));
    memset(copy->object + PS_CURRENT, 0, CONSTANT_SLOTS * sizeof(void*));
    memcpy(copy->object + VS_OPEN_SLOT, &CONSTANT_SLOTS, sizeof CONSTANT_SLOTS);
    memcpy(copy->object + PS_OPEN_SLOT, &CONSTANT_SLOTS, sizeof CONSTANT_SLOTS);
    memcpy(copy->counts_at_refresh, copy->object + WSMOD_RENDERER_COUNTS_AT, sizeof copy->counts_at_refresh);
    copy->current = 0;
    copy->used = 0;
    memset(copy->written, 0, sizeof copy->written);
    copy->open.open = false;
    copy->failures = 0;
    count_cached(copy, 0, false); // the copy's own references, given back by wsmod_renderer_copy_drop_references
}

/// Returns the copy's object, its first field.
void* wsmod_renderer_copy_object(WSModRendererCopy* copy) {
    return copy->object;
}

/// Returns the deferred context the copy holds.
ID3D11DeviceContext1* wsmod_renderer_copy_context(const WSModRendererCopy* copy) {
    return copy->context;
}

/// Unmaps an open slot without binding it: the draw it was for, if any, is already recorded without it.
void wsmod_renderer_copy_close(WSModRendererCopy* copy) {
    if (!copy->open.open) {
        return;
    }
    ID3D11DeviceContext1_Unmap(copy->context, (ID3D11Resource*)copy->open.buffer, 0);
    copy->open.open = false;
    copy->failures++;
}

/// Reads the copy's failure count.
uint32_t wsmod_renderer_copy_failures(const WSModRendererCopy* copy) {
    return copy->failures;
}
