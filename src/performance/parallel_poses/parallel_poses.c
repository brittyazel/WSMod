// parallel_poses.c - reading the settings, checking the game's code, the hooks, and the frame's bookkeeping (see
// parallel_poses.h)
//
// Hooks (build 16042):
//   - FUN_140459330, one entity's update in the world update's serial pass (main thread): tells a new frame (its own
//     model's scene's frame counter moved) and the group of entities it is in, and at a new frame ends the last batch
//     and starts one with the models remembered last frame;
//   - FUN_1402fb0f0, the bone lookup: claims its model (waiting if a thread is evaluating it), remembers the models
//     worth evaluating ahead next frame, and in check mode compares;
//   - FUN_140300dd0, the pose update: claims its model, so no other code evaluates a pose a thread is on;
//   - FUN_1403d90b0, one entity of the job the world update runs after each group (job system threads): counts the
//     groups, and finishes the batch before the job changes the models.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_poses.h"

#include "early_poses.h"
#include "game_model.h"
#include "model_set.h"
#include "options.h"

#include "../../core/drawn_models.h"
#include "../../core/job_system.h"
#include "../../platform/clock.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../platform/process.h"
#include "../../platform/stack_trace.h"

#include <windows.h>

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

static constexpr uint32_t ENTITY_UPDATE_RVA = 0x459330;
static constexpr uint8_t ENTITY_UPDATE_BYTES[] = {
        0x40, 0x55, 0x53, 0x56, 0x41, 0x55, 0x48, 0x8d, 0x6c, 0x24, 0xc1, 0x48, 0x81, 0xec, 0xe8, 0x00,
    };
static constexpr uint32_t LOOKUP_RVA = 0x2fb0f0;
static constexpr uint8_t LOOKUP_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83,
    };
static constexpr uint32_t POSE_RVA = 0x300dd0;
static constexpr uint8_t POSE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x05, 0x00, 0xff, 0xab, 0x00,
    };
static constexpr uint32_t GROUP_JOB_RVA = 0x3d90b0;
static constexpr uint8_t GROUP_JOB_BYTES[] = {
        0x48, 0x8b, 0x4a, 0x08, 0xf3, 0x0f, 0x10, 0x0a, 0x41, 0x8b, 0xc0, 0x48, 0x8b, 0x0c, 0xc1, 0xe9,
    };

/// An entity's own model (FUN_140459330's param_1[0x2dd]).
static constexpr size_t ENTITY_MODEL = 0x16e8;
/// How often the cost and check counts are logged.
static constexpr ULONGLONG LOG_INTERVAL_MS = 10000;

/// FUN_140459330: one entity's update. The fourth argument (r9) is not in Ghidra's signature, but the function hands
/// it on to the lookup's caller FUN_140467990, so it is passed through.
///
/// @param entity     The entity.
/// @param step       The frame's time step.
/// @param budget     A count the pass shares between its entities.
/// @param passed_on  Handed on as it came.
/// @return What the game's function returns.
typedef uint64_t EntityUpdate(void* entity, float step, uint32_t* budget, void* passed_on);

/// FUN_1402fb0f0: a bone's position on a model, evaluating the model's pose first when it is stale or `force` is set.
///
/// @param model  The model.
/// @param out    Receives the position (four floats).
/// @param bone   The bone.
/// @param force  Nonzero to evaluate the pose whatever its stamp says.
/// @return `out`.
typedef float* BoneLookup(uint8_t* model, float* out, uint32_t bone, int32_t force);

/// FUN_1403d90b0: one entity's part of the job the world update runs after a group's entity updates (a 20-byte tail
/// call into the entity's own work, FUN_14045a590, which advances its model).
///
/// @param context     The job's list of entities.
/// @param parameters  The job's parameters (the time step first).
/// @param index       Which entity.
typedef void GroupJob(void* context, const float* parameters, uint32_t index);

// declared through the types, so the compiler checks that each detour matches the function it replaces
static EntityUpdate entity_update_detour;
static BoneLookup lookup_detour;
static PoseUpdate pose_detour;
static GroupJob group_job_detour;

static EntityUpdate* g_real_entity_update;
static BoneLookup* g_real_lookup;
static PoseUpdate* g_real_pose;
static GroupJob* g_real_group_job;

static WSModParallelPosesOptions g_options;
/// wsmod\parallel_poses_off: nothing evaluated ahead while it is there.
static WSModFileSwitch g_off_switch;

// the frame, kept by the main thread's entity updates
static DWORD g_main_thread; ///< The thread of the first entity update; the bookkeeping is only done on it.
static void* g_entity; ///< The entity being updated.
static uint32_t g_entity_depth; ///< Entity updates under way (only lookups inside one are the pass's).
static const uint8_t* g_scene; ///< The world's scene: the one the entities' own models are in.
static uint32_t g_frame; ///< Its frame counter at the frame's first entity update.
static bool g_have_frame;
static atomic_ullong g_group_jobs; ///< Group job calls so far (any thread).
static uint64_t g_group_jobs_seen; ///< g_group_jobs at the last entity update.
static size_t g_group; ///< The frame's group of entities, from 0.

/// The models to evaluate ahead next frame, each with a reference.
static uint8_t* g_next[WSMOD_EARLY_POSES_MAX_MODELS];
static size_t g_next_count;
/// The models looked up so far this frame, to tell a first lookup.
static WSModModelSet g_seen;
static uint32_t g_seen_frame;

// debug_log_visibility: the frame's pose updates (any thread), each with its model and time, then sorted at the
// next frame's start by what the frame's recorded passes drew (drawn_models)
/// One call of the game's pose update that did work (through its own calls: the pool's, evaluated ahead, are not
/// counted). A call that did work moved the pose's stamp, or took at least MIN_POSE_WORK_MS: the stamp moves only at a
/// model's first evaluation in a frame, and later ones for other flags leave it; a call that finds the pose current
/// returns in ~0.1 us.
typedef struct {
    const void* model;
    int64_t ticks;
    bool main; ///< on the main thread
} PoseRecord;

static constexpr size_t MAX_POSE_RECORDS = 65536;
static constexpr double MIN_POSE_WORK_MS = 0.001;
static int64_t g_min_pose_ticks = 1; ///< MIN_POSE_WORK_MS in the clock's ticks
static PoseRecord g_pose_records[MAX_POSE_RECORDS];
static atomic_size_t g_pose_record_count;
static atomic_ullong g_pose_records_lost; ///< updates past MAX_POSE_RECORDS in a frame
static thread_local uint32_t t_pose_depth; ///< pose updates under way on this thread (an inner one is the outer's)
/// What the frame's pose updates' models were drawn in.
typedef enum {
    SEEN_MAIN, ///< the main scene's pass
    SEEN_SHADOW, ///< only the shadow map's
    SEEN_NEITHER,
    SEEN_KINDS,
} Seen;

static uint64_t g_seen_frames; ///< frames whose passes were recorded (their models known)
static uint64_t g_unseen_frames; ///< frames whose main pass was not recorded: their updates are not sorted
static uint64_t g_seen_updates[SEEN_KINDS];
static int64_t g_seen_ticks[SEEN_KINDS]; ///< on any thread
static int64_t g_seen_main_ticks[SEEN_KINDS]; ///< on the main thread
static uint64_t g_seen_drawn[WSMOD_DRAWN_PASSES]; ///< models the passes drew

// counts since the last log (main thread, except the atomic one)
static ULONGLONG g_next_log;
static uint64_t g_frames;
static uint64_t g_lookups; ///< On the main thread, of models in the world's scene,
static uint64_t g_lookups_by_claim[WSMOD_EARLY_CLAIMS]; ///< by what the claim found (WSModEarlyClaim).
static uint64_t g_lookups_outside; ///< On the main thread outside an entity update: only claimed.
static uint64_t g_frames_at_lookup; ///< Frames whose start a lookup saw before an entity update did.
static uint64_t g_other_scene; ///< Remembered models no longer in the world's scene when the frame began.
/// Lookups not remembered for next frame, by the first reason found.
static uint64_t g_not_first; ///< The model was looked up earlier this frame.
static uint64_t g_not_own; ///< Another entity's model.
static uint64_t g_later_group; ///< Not in the frame's first group.
static uint64_t g_borrows_pose; ///< Its pose comes from a parent model.
static uint64_t g_no_room; ///< The list was full.
static uint64_t g_remembered;
static atomic_ullong g_closed_at_group_job; ///< Batches the first group job had to close.
static uint64_t g_checked;
static uint64_t g_differed;
static double g_largest_difference;

/// Set once a crash has been logged, so only the first is.
static atomic_bool g_crash_logged;

/// A vectored exception handler: logs the first access violation on a thread evaluating poses ahead, with its stack,
/// then lets the exception go on as it would have. (`exception` is not const: the handler must match
/// PVECTORED_EXCEPTION_HANDLER, which AddVectoredExceptionHandler takes.)
///
/// @param exception  The exception and the thread's registers.
/// @return EXCEPTION_CONTINUE_SEARCH, always.
static LONG WINAPI log_crash(EXCEPTION_POINTERS* exception) {
    const EXCEPTION_RECORD* record = exception->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || !wsmod_early_poses_evaluating() ||
        atomic_exchange(&g_crash_logged, true)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    char where[WSMOD_MAX_PATH + 64];
    wsmod_stack_describe_access_violation(record, where, sizeof where);
    wsmod_log("parallel_poses: access violation at %s on thread %lu, evaluating a pose ahead", where,
              GetCurrentThreadId());
    wsmod_stack_log_context("parallel_poses: the stack at the access violation", exception->ContextRecord);
    return EXCEPTION_CONTINUE_SEARCH;
}

/// Gives back the references on the models remembered for next frame.
static void drop_next() {
    for (size_t i = 0; i < g_next_count; i++) {
        wsmod_game_model_release(g_next[i]);
    }
    g_next_count = 0;
}

/// Logs the counts since the last log, per frame, and starts them again.
static void log_counts() {
    WSModEarlyCounts early;
    wsmod_early_poses_take_counts(&early);
    const uint64_t closed = atomic_exchange_explicit(&g_closed_at_group_job, 0, memory_order_relaxed);
    if (g_frames == 0) {
        return;
    }
    const double frames = (double)g_frames;
    if (g_options.debug_log_cost) {
        wsmod_log("parallel_poses: per frame (%llu frames): %.1f models ahead: %.1f by the pool, %.1f by threads "
                  "finishing the batch, %.1f left to the game, %.1f not needed (the lookup would not evaluate them); a "
                  "batch settled %.3f ms after its start, the pool busy %.3f ms; %.1f claims waited for a model, "
                  "%.3f ms; finishing waited %.3f ms (%llu times, %llu at the first group job)",
                  (unsigned long long)g_frames, (double)early.models / frames, (double)early.by_pool / frames,
                  (double)early.by_helpers / frames, (double)early.left / frames, (double)early.not_needed / frames,
                  wsmod_clock_ms(early.batch_ticks) / frames, wsmod_clock_ms(early.pool_ticks) / frames,
                  (double)early.waits / frames, wsmod_clock_ms(early.wait_ticks) / frames,
                  wsmod_clock_ms(early.finish_ticks) / frames, (unsigned long long)early.finishes_open,
                  (unsigned long long)closed);
        wsmod_log("parallel_poses: per frame: %.1f lookups in the entity pass: %.1f found their pose ready, %.1f "
                  "waited for it, %.1f were left to the game, %.1f were of models not needed, %.1f found no open "
                  "batch holding their model; %.1f lookups on the main thread outside it; %llu frames seen first at "
                  "a lookup; %llu remembered models left the scene", (double)g_lookups / frames,
                  (double)g_lookups_by_claim[WSMOD_EARLY_READY] / frames,
                  (double)g_lookups_by_claim[WSMOD_EARLY_WAITED] / frames,
                  (double)g_lookups_by_claim[WSMOD_EARLY_LEFT] / frames,
                  (double)g_lookups_by_claim[WSMOD_EARLY_NOT_NEEDED] / frames,
                  (double)g_lookups_by_claim[WSMOD_EARLY_NOT_HELD] / frames, (double)g_lookups_outside / frames,
                  (unsigned long long)g_frames_at_lookup, (unsigned long long)g_other_scene);
        wsmod_log("parallel_poses: per frame: %.1f lookups remembered for next frame; not: %.1f looked up before this "
                  "frame, %.1f another entity's model, %.1f a later group, %.1f a parent's pose, %.1f no room",
                  (double)g_remembered / frames, (double)g_not_first / frames, (double)g_not_own / frames,
                  (double)g_later_group / frames, (double)g_borrows_pose / frames, (double)g_no_room / frames);
    }
    if (g_options.debug_log_visibility) {
        const double seen = g_seen_frames ? (double)g_seen_frames : 1.0;
        wsmod_log("parallel_poses: visibility, per frame (%llu frames, %llu more without the main pass recorded): "
                  "pose updates of models drawn in the main pass %.1f (%.3f ms, %.3f of it on the main thread), only "
                  "in the shadow map %.1f (%.3f ms, %.3f), in neither %.1f (%.3f ms, %.3f); the passes drew %.0f and "
                  "%.0f models; %llu updates not noted (no room)", (unsigned long long)g_seen_frames,
                  (unsigned long long)g_unseen_frames, (double)g_seen_updates[SEEN_MAIN] / seen,
                  wsmod_clock_ms(g_seen_ticks[SEEN_MAIN]) / seen, wsmod_clock_ms(g_seen_main_ticks[SEEN_MAIN]) / seen,
                  (double)g_seen_updates[SEEN_SHADOW] / seen, wsmod_clock_ms(g_seen_ticks[SEEN_SHADOW]) / seen,
                  wsmod_clock_ms(g_seen_main_ticks[SEEN_SHADOW]) / seen, (double)g_seen_updates[SEEN_NEITHER] / seen,
                  wsmod_clock_ms(g_seen_ticks[SEEN_NEITHER]) / seen,
                  wsmod_clock_ms(g_seen_main_ticks[SEEN_NEITHER]) / seen,
                  (double)g_seen_drawn[WSMOD_DRAWN_MAIN] / seen, (double)g_seen_drawn[WSMOD_DRAWN_SHADOW] / seen,
                  (unsigned long long)atomic_exchange_explicit(&g_pose_records_lost, 0, memory_order_relaxed));
        g_seen_frames = 0;
        g_unseen_frames = 0;
        memset(g_seen_updates, 0, sizeof g_seen_updates);
        memset(g_seen_ticks, 0, sizeof g_seen_ticks);
        memset(g_seen_main_ticks, 0, sizeof g_seen_main_ticks);
        memset(g_seen_drawn, 0, sizeof g_seen_drawn);
    }
    if (g_options.debug_check) {
        wsmod_log("parallel_poses: check: %llu first lookups of a pose evaluated ahead compared with the game's own "
                  "evaluation, %llu differed (largest difference %.6f)", (unsigned long long)g_checked,
                  (unsigned long long)g_differed, g_largest_difference);
    }
    g_frames = 0;
    g_lookups = 0;
    memset(g_lookups_by_claim, 0, sizeof g_lookups_by_claim);
    g_lookups_outside = 0;
    g_frames_at_lookup = 0;
    g_other_scene = 0;
    g_not_first = 0;
    g_not_own = 0;
    g_later_group = 0;
    g_borrows_pose = 0;
    g_no_room = 0;
    g_remembered = 0;
    g_checked = 0;
    g_differed = 0;
    g_largest_difference = 0;
}

/// Keeps the models remembered for next frame that are still in the world's scene and gives the others back: the
/// references keep the models alive, not their scenes, and after a zone change the old scene may be gone.
static void keep_current_scene() {
    size_t kept = 0;
    for (size_t i = 0; i < g_next_count; i++) {
        uint8_t* model = g_next[i];
        if (wsmod_game_model_scene(model) == g_scene) {
            g_next[kept] = model;
            kept++;
        }
        else {
            wsmod_game_model_release(model);
            g_other_scene++;
        }
    }
    g_next_count = kept;
}

/// With debug_log_visibility, at a new frame: ends the last frame's drawn models and sorts its pose updates by what
/// its recorded passes drew. A frame whose main pass was not recorded is only counted.
static void sort_poses_by_visibility() {
    const size_t noted = atomic_exchange_explicit(&g_pose_record_count, 0, memory_order_acq_rel);
    const size_t count = noted < MAX_POSE_RECORDS ? noted : MAX_POSE_RECORDS;
    wsmod_drawn_models_end_frame();
    if (wsmod_drawn_models_count(WSMOD_DRAWN_MAIN) == 0) {
        g_unseen_frames++;
        return;
    }
    g_seen_frames++;
    for (size_t i = 0; i < WSMOD_DRAWN_PASSES; i++) {
        g_seen_drawn[i] += wsmod_drawn_models_count((WSModDrawnPass)i);
    }
    for (size_t i = 0; i < count; i++) {
        const PoseRecord* r = &g_pose_records[i];
        const Seen seen = wsmod_drawn_models_contains(WSMOD_DRAWN_MAIN, r->model)
                              ? SEEN_MAIN
                              : wsmod_drawn_models_contains(WSMOD_DRAWN_SHADOW, r->model)
                              ? SEEN_SHADOW
                              : SEEN_NEITHER;
        g_seen_updates[seen]++;
        g_seen_ticks[seen] += r->ticks;
        if (r->main) {
            g_seen_main_ticks[seen] += r->ticks;
        }
    }
}

/// When a new frame is seen (at its first entity update, or a lookup inside one): the first group starts, the last
/// batch ends, and last frame's models still in the world's scene start this frame's.
///
/// @param frame  The world's scene's frame counter.
static void begin_frame(const uint32_t frame) {
    if (g_options.debug_log_visibility) {
        sort_poses_by_visibility();
    }
    g_have_frame = true;
    g_frame = frame;
    g_group = 0;
    g_group_jobs_seen = atomic_load_explicit(&g_group_jobs, memory_order_relaxed);
    wsmod_early_poses_end();
    if (g_off_switch.on) {
        drop_next();
    }
    else {
        keep_current_scene();
        wsmod_early_poses_start(g_next, g_next_count); // the batch takes the references
        g_next_count = 0;
    }
    g_frames++;
}

/// Replacement for FUN_140459330 (see EntityUpdate). On the main thread: the switch, the log, the group and the
/// frame, before the game's own update.
///
/// @param entity     The entity.
/// @param step       The frame's time step.
/// @param budget     A count the pass shares between its entities.
/// @param passed_on  Handed on as it came.
/// @return What the game's function returns.
static uint64_t entity_update_detour(void* entity, const float step, uint32_t* budget, void* passed_on) {
    if (g_main_thread == 0) {
        g_main_thread = GetCurrentThreadId();
    }
    if (GetCurrentThreadId() != g_main_thread) {
        return g_real_entity_update(entity, step, budget, passed_on);
    }
    void* previous_entity = g_entity;
    g_entity = entity;
    const uint64_t jobs = atomic_load_explicit(&g_group_jobs, memory_order_relaxed);
    if (jobs != g_group_jobs_seen) {
        g_group_jobs_seen = jobs;
        g_group++; // a group's job ran since the last entity update: this is the next group
    }
    const ULONGLONG now = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now)) {
        wsmod_log("parallel_poses: %s", g_off_switch.on ? "off (nothing evaluated ahead)" : "on again");
        if (g_off_switch.on) {
            wsmod_early_poses_end();
            drop_next();
        }
    }
    if ((g_options.debug_log_cost || g_options.debug_check || g_options.debug_log_visibility) && now >= g_next_log) {
        g_next_log = now + LOG_INTERVAL_MS;
        log_counts();
    }
    // the frame, from the scene of the entity's own model (read so that nothing gone meanwhile can fault)
    const uint8_t* model = nullptr;
    const uint8_t* scene = nullptr;
    uint32_t frame = 0;
    const uint64_t model_field = (uint64_t)(uintptr_t)entity + ENTITY_MODEL;
    const bool have = wsmod_memory_read(model_field, &model, sizeof model) &&
        wsmod_game_model_frame_checked(model, &scene, &frame);
    if (have) {
        g_scene = scene;
        if (!g_have_frame || frame != g_frame) {
            begin_frame(frame);
        }
    }
    g_entity_depth++;
    const uint64_t result = g_real_entity_update(entity, step, budget, passed_on);
    g_entity_depth--;
    g_entity = previous_entity; // an update inside another (if the game makes one) gives its entity back
    return result;
}

/// In check mode: the bone position from the pose evaluated ahead (read into a copy) is compared with one from the
/// pose evaluated again as the game would have (its stamp put back by one, then the lookup forced). The game keeps
/// the second, so it runs as without this.
///
/// @param model  The model.
/// @param out    Receives the position from the pose evaluated again (four floats).
/// @param bone   The bone.
/// @param force  The game's `force`, for the first lookup.
/// @return What the game's lookup returns: `out`.
static float* check_lookup(uint8_t* model, float* out, const uint32_t bone, const int32_t force) {
    float ahead[4];
    (void)g_real_lookup(model, ahead, bone, force);
    wsmod_game_model_set_stamp(model, wsmod_game_model_stamp(model) - 1);
    float* result = g_real_lookup(model, out, bone, 1);
    g_checked++;
    double largest = 0;
    for (size_t i = 0; i < 4; i++) {
        const double difference = fabs((double)out[i] - (double)ahead[i]);
        largest = difference > largest ? difference : largest;
    }
    if (largest > 0) {
        g_differed++;
        g_largest_difference = largest > g_largest_difference ? largest : g_largest_difference;
    }
    return result;
}

/// Replacement for FUN_1402fb0f0 (see BoneLookup). Claims the model first, on any thread; on the main thread inside an
/// entity update, for a model in the world's scene, also remembers it for next frame when it is its entity's own, in
/// the frame's first group, looked up for the first time this frame, and does its own pose. In check mode it compares
/// a first lookup of a pose evaluated ahead (check_lookup).
///
/// @param model  The model.
/// @param out    Receives the position (four floats).
/// @param bone   The bone.
/// @param force  Nonzero to evaluate the pose whatever its stamp says.
/// @return What the game's lookup returns: `out`.
static float* lookup_detour(uint8_t* model, float* out, const uint32_t bone, const int32_t force) {
    WSModEarlyClaim claim = wsmod_early_poses_claim(model);
    if (GetCurrentThreadId() != g_main_thread || g_off_switch.on) {
        return g_real_lookup(model, out, bone, force);
    }
    if (g_entity_depth == 0) {
        g_lookups_outside++;
        return g_real_lookup(model, out, bone, force); // not the entity pass's
    }
    const uint8_t* scene = wsmod_game_model_scene(model);
    if (!scene || scene != g_scene) {
        return g_real_lookup(model, out, bone, force); // no scene, or another scene's (a portrait): left alone
    }
    const uint32_t frame = wsmod_game_scene_frame(scene);
    if (frame != g_frame) {
        g_frames_at_lookup++;
        begin_frame(frame); // the frame moved on inside an entity update whose own model told nothing
        claim = wsmod_early_poses_claim(model); // the new batch may hold it: claimed before going on
    }
    if (g_seen_frame != frame || g_seen.mark == 0) {
        wsmod_model_set_clear(&g_seen);
        g_seen_frame = frame;
    }
    const bool first = wsmod_model_set_add(&g_seen, model, 0);
    uint8_t* own = nullptr;
    if (g_entity) {
        memcpy(&own, (const uint8_t*)g_entity + ENTITY_MODEL, sizeof own);
    }
    // another entity's model may be changed by its owner's update earlier in the pass, and a later group's by the job
    // run after an earlier group: only these are evaluated ahead
    if (!first) {
        g_not_first++;
    }
    else if (own != model) {
        g_not_own++;
    }
    else if (g_group != 0) {
        g_later_group++;
    }
    else if (wsmod_game_model_borrows_pose(model)) {
        g_borrows_pose++;
    }
    else if (g_next_count >= WSMOD_EARLY_POSES_MAX_MODELS) {
        g_no_room++;
    }
    else {
        wsmod_game_model_add_ref(model);
        g_next[g_next_count] = model;
        g_next_count++;
        g_remembered++;
    }
    g_lookups++;
    g_lookups_by_claim[claim]++;
    // the game evaluates a pose at a model's first lookup in a frame and later lookups reuse it: only a first lookup
    // is compared
    const bool evaluated_ahead = claim == WSMOD_EARLY_READY || claim == WSMOD_EARLY_WAITED;
    if (g_options.debug_check && first && evaluated_ahead && wsmod_game_model_stamp(model) == frame) {
        return check_lookup(model, out, bone, force);
    }
    return g_real_lookup(model, out, bone, force);
}

/// Replacement for FUN_140300dd0 (see PoseUpdate): claims the model unless this thread is evaluating ahead, and with
/// debug_log_visibility notes each outermost call that did work (see PoseRecord) with its model and time.
///
/// @param model  The model.
/// @param flags  What the pose must have.
/// @return What the game's pose update returns.
static uint64_t pose_detour(uint8_t* model, const uint32_t flags) {
    if (!wsmod_early_poses_evaluating()) {
        (void)wsmod_early_poses_claim(model);
    }
    if (!g_options.debug_log_visibility) {
        return g_real_pose(model, flags);
    }
    const bool outermost = t_pose_depth++ == 0;
    const uint32_t stamp = outermost ? wsmod_game_model_stamp(model) : 0;
    const int64_t start = outermost ? wsmod_clock_ticks() : 0;
    const uint64_t result = g_real_pose(model, flags);
    t_pose_depth--;
    const int64_t ticks = outermost ? wsmod_clock_ticks() - start : 0;
    // only a call that did work: most find the pose current and return at once
    if (outermost && (wsmod_game_model_stamp(model) != stamp || ticks >= g_min_pose_ticks)) {
        const size_t index = atomic_fetch_add_explicit(&g_pose_record_count, 1, memory_order_relaxed);
        if (index < MAX_POSE_RECORDS) {
            g_pose_records[index] = (PoseRecord){
                    .model = model, .ticks = ticks, .main = GetCurrentThreadId() == g_main_thread,
                };
        }
        else {
            atomic_fetch_add_explicit(&g_pose_records_lost, 1, memory_order_relaxed);
        }
    }
    return result;
}

/// Replacement for FUN_1403d90b0 (see GroupJob): counts the group, and has the batch settled before the job changes
/// the models.
///
/// @param context     The job's list of entities.
/// @param parameters  The job's parameters (the time step first).
/// @param index       Which entity.
static void group_job_detour(void* context, const float* parameters, const uint32_t index) {
    atomic_fetch_add_explicit(&g_group_jobs, 1, memory_order_relaxed);
    if (wsmod_early_poses_finish()) {
        atomic_fetch_add_explicit(&g_closed_at_group_job, 1, memory_order_relaxed);
    }
    g_real_group_job(context, parameters, index);
}

/// Reads the settings, checks the game's code, hooks the pose update (it only claims), starts the threads, then hooks
/// the group job (it only finishes), the bone lookup and, last, the entity update, which starts the batches.
///
/// @param settings  The [parallel_poses] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModParallelPosesOptions options;
    char error[160];
    if (!wsmod_parallel_poses_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("parallel_poses: [parallel_poses] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_game_image_matches(ENTITY_UPDATE_RVA, ENTITY_UPDATE_BYTES, sizeof ENTITY_UPDATE_BYTES) ||
        !wsmod_game_image_matches(LOOKUP_RVA, LOOKUP_BYTES, sizeof LOOKUP_BYTES) ||
        !wsmod_game_image_matches(POSE_RVA, POSE_BYTES, sizeof POSE_BYTES) ||
        !wsmod_game_image_matches(GROUP_JOB_RVA, GROUP_JOB_BYTES, sizeof GROUP_JOB_BYTES)) {
        wsmod_log("parallel_poses: the world update's code is not the build this knows, nothing changed");
        return;
    }
    g_options = options;
    g_next_log = GetTickCount64() + LOG_INTERVAL_MS;
    if (options.debug_log_visibility) {
        wsmod_drawn_models_want(); // parallel_draws notes its passes' models
        const double tick_ms = wsmod_clock_ms(1);
        const int64_t ticks = tick_ms > 0.0 ? (int64_t)ceil(MIN_POSE_WORK_MS / tick_ms) : 1;
        g_min_pose_ticks = ticks > 0 ? ticks : 1;
    }
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\parallel_poses_off", 1000);
    // the main thread counted: it evaluates what the pool has not started when it needs a pose
    const uint32_t threads = wsmod_job_system_threads(options.threads_auto, options.threads,
                                                      wsmod_process_logical_cpus()) - 1;
    if (threads == 0) {
        wsmod_log("parallel_poses: threads = 1 is the main thread alone, which evaluates nothing ahead; nothing "
                  "changed");
        return;
    }
    if (!wsmod_hook_install(POSE_RVA, (void*)pose_detour, (void**)&g_real_pose)) {
        wsmod_log("parallel_poses: hook failed, nothing changed");
        return;
    }
    // the pose hook only claims, and nothing is claimed until a batch starts: harmless if the rest fails
    if (!wsmod_early_poses_init(threads, g_real_pose)) {
        wsmod_log("parallel_poses: no threads, nothing evaluated ahead");
        return;
    }
    if (!AddVectoredExceptionHandler(1, log_crash)) {
        wsmod_log("parallel_poses: could not watch for crashes (they would not be logged)");
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, GROUP_JOB_RVA, (void*)group_job_detour, (void**)&g_real_group_job);
    wsmod_hook_list_add(&hooks, LOOKUP_RVA, (void*)lookup_detour, (void**)&g_real_lookup);
    wsmod_hook_list_add(&hooks, ENTITY_UPDATE_RVA, (void*)entity_update_detour, (void**)&g_real_entity_update);
    if (!wsmod_hook_list_install(&hooks, "parallel_poses")) {
        wsmod_log("parallel_poses: hook failed, nothing evaluated ahead");
        return;
    }
    wsmod_log("parallel_poses: hooked the world update's bone lookups; %u threads besides the main one evaluate "
              "their poses ahead%s",
              threads, options.debug_check ? " (check mode: each is evaluated again the game's way)" : "");
}

const WSModFeature wsmod_parallel_poses_feature = {
        .name = "parallel_poses",
        .enabled_by_default = false,
        .description = WSMOD_PARALLEL_POSES_DESCRIPTION,
        .default_settings = WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_PARALLEL_POSES_KEYS,
        .apply = apply,
    };
