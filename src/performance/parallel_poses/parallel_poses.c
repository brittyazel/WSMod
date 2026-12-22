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
//     groups, and finishes the batch before the job changes the models;
//   - FUN_14030fff0, a scene's destructor: every model held here is given back before the scene goes.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_poses.h"

#include "distance_poses.h"
#include "early_poses.h"
#include "game_model.h"
#include "model_set.h"
#include "options.h"
#include "unseen_characters.h"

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
#include <stdio.h>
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
static constexpr uint32_t SCENE_CLOSE_RVA = 0x30fff0;
// (up to the vtable it stores: the first 16 bytes are a prologue many functions have)
static constexpr uint8_t SCENE_CLOSE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57,
        0x48, 0x83, 0xec, 0x30, 0x33, 0xed, 0x48, 0x8d, 0x05, 0x73, 0x41, 0x85, 0x00, 0x48, 0x8b, 0xd9,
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

/// FUN_14030fff0: a scene's destructor (class C_140b64180), called when its last reference goes. It takes the scene
/// from every model still in it (+0x10 set to nullptr); such a model freed later makes the game report an error.
///
/// @param scene  The scene.
typedef void SceneClose(uint8_t* scene);

// declared through the types, so the compiler checks that each detour matches the function it replaces
static EntityUpdate entity_update_detour;
static BoneLookup lookup_detour;
static PoseUpdate pose_detour;
static GroupJob group_job_detour;
static SceneClose scene_close_detour;

static EntityUpdate* g_real_entity_update;
static BoneLookup* g_real_lookup;
static PoseUpdate* g_real_pose;
static GroupJob* g_real_group_job;
static SceneClose* g_real_scene_close;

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

/// Claims, for the crash log, an access violation on a thread evaluating a pose ahead.
///
/// @param detail       Receives what the thread was doing.
/// @param detail_size  Size of `detail`, in bytes.
/// @return True if it is parallel_poses' to log.
static bool is_evaluating_crash(char* detail, const size_t detail_size) {
    if (!wsmod_early_poses_evaluating()) {
        return false;
    }
    snprintf(detail, detail_size, "evaluating a pose ahead");
    return true;
}

/// Gives back the references on the models remembered for next frame. Each is off the list before its release, which
/// can run the game's code and, through a scene's close, come back here.
///
/// @return How many were given back.
static size_t drop_next() {
    size_t dropped = 0;
    while (g_next_count > 0) {
        g_next_count--;
        wsmod_game_model_release(g_next[g_next_count]);
        dropped++;
    }
    return dropped;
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
    if (g_options.debug_log_cost) {
        wsmod_distance_poses_log();
    }
    if (g_options.debug_log_cost && g_options.skip_unseen) {
        wsmod_unseen_characters_log();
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
/// references keep the models alive, not their scenes, and a model can leave its scene while the scene stays. (The
/// list is empty meanwhile, for a release that comes back through scene_close_detour.)
static void keep_current_scene() {
    const size_t count = g_next_count;
    g_next_count = 0;
    size_t kept = 0;
    for (size_t i = 0; i < count; i++) {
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

/// When a new frame is seen (at its first entity update, or a lookup inside one): the first group starts, the last
/// batch ends, and last frame's models still in the world's scene start this frame's.
///
/// @param frame  The world's scene's frame counter.
static void begin_frame(const uint32_t frame) {
    g_have_frame = true;
    g_frame = frame;
    g_group = 0;
    g_group_jobs_seen = atomic_load_explicit(&g_group_jobs, memory_order_relaxed);
    (void)wsmod_early_poses_end();
    wsmod_distance_poses_frame();
    // while nothing is evaluated ahead, the lookups on characters left out would all fall to the main thread
    wsmod_unseen_characters_set_on(!g_off_switch.on);
    if (g_off_switch.on) {
        (void)drop_next();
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
            (void)wsmod_early_poses_end();
            (void)drop_next();
        }
    }
    if ((g_options.debug_log_cost || g_options.debug_check) && now >= g_next_log) {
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
    if (g_seen_frame != frame) {
        // (a set never cleared is cleared by its first add)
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

/// Replacement for FUN_140300dd0 (see PoseUpdate): claims the model unless this thread is evaluating ahead.
///
/// @param model  The model.
/// @param flags  What the pose must have.
/// @return What the game's pose update returns.
static uint64_t pose_detour(uint8_t* model, const uint32_t flags) {
    if (!wsmod_early_poses_evaluating()) {
        (void)wsmod_early_poses_claim(model);
    }
    return g_real_pose(model, flags);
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

/// Replacement for FUN_14030fff0 (see SceneClose): gives back every model held here before the scene goes, whichever
/// scene it is. That a small scene (a portrait's) closes too only costs that frame its poses evaluated ahead. Scenes
/// close on the main thread (their reference count is not atomic); on another, nothing here may be touched.
///
/// @param scene  The scene.
static void scene_close_detour(uint8_t* scene) {
    if (GetCurrentThreadId() == g_main_thread) {
        const size_t in_batch = wsmod_early_poses_end();
        const size_t remembered = drop_next();
        const size_t held = in_batch + remembered;
        const bool is_world = scene == g_scene;
        if (is_world) {
            // a new scene may get this one's address and frame number
            g_scene = nullptr;
            wsmod_unseen_characters_set_on(false);
            g_have_frame = false;
            wsmod_model_set_clear(&g_seen);
        }
        if (g_options.debug_log_cost && (held > 0 || is_world)) {
            wsmod_log("parallel_poses: %s scene closes; %zu references on models given back first",
                      is_world ? "the world's" : "another", held);
        }
    }
    g_real_scene_close(scene);
}

/// Reads the settings, checks the game's code, hooks the pose update (it only claims), starts the threads, then hooks
/// the group job (it only finishes), a scene's close (it only gives back), the bone lookup and, last, the entity
/// update, which starts the batches.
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
        !wsmod_game_image_matches(GROUP_JOB_RVA, GROUP_JOB_BYTES, sizeof GROUP_JOB_BYTES) ||
        !wsmod_game_image_matches(SCENE_CLOSE_RVA, SCENE_CLOSE_BYTES, sizeof SCENE_CLOSE_BYTES)) {
        wsmod_log("parallel_poses: the world update's code is not the build this knows, nothing changed");
        return;
    }
    g_options = options;
    g_next_log = GetTickCount64() + LOG_INTERVAL_MS;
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
    if (!wsmod_stack_watch_access_violations("parallel_poses", is_evaluating_crash)) {
        wsmod_log("parallel_poses: could not watch for crashes (they would not be logged)");
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, GROUP_JOB_RVA, (void*)group_job_detour, (void**)&g_real_group_job);
    wsmod_hook_list_add(&hooks, SCENE_CLOSE_RVA, (void*)scene_close_detour, (void**)&g_real_scene_close);
    wsmod_hook_list_add(&hooks, LOOKUP_RVA, (void*)lookup_detour, (void**)&g_real_lookup);
    wsmod_hook_list_add(&hooks, ENTITY_UPDATE_RVA, (void*)entity_update_detour, (void**)&g_real_entity_update);
    if (!wsmod_hook_list_install(&hooks, "parallel_poses")) {
        wsmod_log("parallel_poses: hook failed, nothing evaluated ahead");
        return;
    }
    wsmod_log("parallel_poses: hooked the world update's bone lookups; %u threads besides the main one evaluate "
              "their poses ahead%s",
              threads, options.debug_check ? " (check mode: each is evaluated again the game's way)" : "");
    wsmod_distance_poses_install();
    if (options.skip_unseen) {
        wsmod_unseen_characters_install();
    }
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_parallel_poses_feature = {
        .name = "parallel_poses",
        .enabled_by_default = true,
        .description = WSMOD_PARALLEL_POSES_DESCRIPTION,
        .default_settings = WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_PARALLEL_POSES_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
