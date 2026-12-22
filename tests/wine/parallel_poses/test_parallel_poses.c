// test_parallel_poses.c - tests of `parallel_poses`: the models it holds are given back before their scene closes
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: it keeps the detours the feature
// asks to install and calls them as the game would, on models and scenes that are plain memory with the few fields
// the feature reads. The feature's own code, its batches and its threads are the real ones.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_poses/parallel_poses.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/process.h"
#include "platform/stack_trace.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static constexpr size_t MODELS = 20;
static constexpr uint32_t ENTITY_UPDATE_RVA = 0x459330;
static constexpr uint32_t LOOKUP_RVA = 0x2fb0f0;
static constexpr uint32_t POSE_RVA = 0x300dd0;
static constexpr uint32_t GROUP_JOB_RVA = 0x3d90b0;
static constexpr uint32_t SCENE_CLOSE_RVA = 0x30fff0;

typedef uint64_t EntityUpdate(void* entity, float step, uint32_t* budget, void* passed_on);
typedef float* BoneLookup(uint8_t* model, float* out, uint32_t bone, int32_t force);
typedef uint64_t PoseUpdate(uint8_t* model, uint32_t flags);
typedef void GroupJob(void* context, const float* parameters, uint32_t index);
typedef void SceneClose(uint8_t* scene);
typedef uint32_t CountMethod(void* object);

/// A stand-in scene: its two frame counters.
typedef struct {
    uint8_t before[0xdc];
    uint32_t frame; ///< +0xdc
    uint32_t lookup_frame; ///< +0xe0
} Scene;

/// A stand-in model: its methods, its scene and its two stamps, and the references on it.
typedef struct {
    CountMethod* const* methods; ///< +0x00
    uint8_t before_scene[8];
    Scene* scene; ///< +0x10
    uint8_t before_stamps[0x574 - 0x18];
    uint32_t stamp; ///< +0x574
    uint32_t lookup_stamp; ///< +0x578
    uint8_t after[0x100];
    int references;
} Model;

/// A stand-in entity: its own model.
typedef struct {
    uint8_t before[0x16e8];
    Model* model; ///< +0x16e8
} Entity;

static_assert(offsetof(Scene, frame) == 0xdc && offsetof(Scene, lookup_frame) == 0xe0);
static_assert(offsetof(Model, scene) == 0x10 && offsetof(Model, stamp) == 0x574);
static_assert(offsetof(Model, lookup_stamp) == 0x578 && offsetof(Entity, model) == 0x16e8);

static Scene g_world;
static Scene g_portrait;
static Model g_models[MODELS];
static Entity g_entities[MODELS];

static int g_released_late; ///< References given back on a model whose scene had closed.
static int g_scenes_closed;
static Scene* g_close_at_release; ///< The next release closes this scene, as the game's code might.
static char g_last_log[512];

// the detours the feature asked for
static EntityUpdate* g_entity_update;
static BoneLookup* g_lookup;
static PoseUpdate* g_pose;
static GroupJob* g_group_job;
static SceneClose* g_scene_close;

/// Keeps the last line logged.
void wsmod_log(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(g_last_log, sizeof g_last_log, format, arguments);
    va_end(arguments);
}

/// The model's AddRef.
///
/// @param object  The model.
/// @return The count after.
static uint32_t add_reference(void* object) {
    Model* model = object;
    model->references++;
    return (uint32_t)model->references;
}

/// The model's Release: notes one that comes after the model's scene closed, and closes g_close_at_release once.
///
/// @param object  The model.
/// @return The count after.
static uint32_t release_reference(void* object) {
    Model* model = object;
    if (!model->scene) {
        g_released_late++;
    }
    model->references--;
    Scene* scene = g_close_at_release;
    if (scene) {
        g_close_at_release = nullptr;
        g_scene_close((uint8_t*)scene);
    }
    return (uint32_t)model->references;
}

static CountMethod* const g_model_methods[] = {add_reference, release_reference};

// the game's own functions

/// The entity update: looks up a bone of the entity's own model, as the game's does.
///
/// @param entity     The entity.
/// @param step       Unused.
/// @param budget     Unused.
/// @param passed_on  Unused.
/// @return 0.
static uint64_t game_entity_update(void* entity, [[maybe_unused]] const float step, [[maybe_unused]] uint32_t* budget,
                                   [[maybe_unused]] void* passed_on) {
    float position[4];
    const Entity* the_entity = entity;
    (void)g_lookup((uint8_t*)the_entity->model, position, 0, 0);
    return 0;
}

/// The bone lookup: nothing to work out.
///
/// @param model  Unused.
/// @param out    Returned.
/// @param bone   Unused.
/// @param force  Unused.
/// @return `out`.
static float* game_lookup([[maybe_unused]] uint8_t* model, float* out, [[maybe_unused]] const uint32_t bone,
                          [[maybe_unused]] const int32_t force) {
    return out;
}

/// The pose update: the model's stamps become its scene's.
///
/// @param model  The model.
/// @param flags  Unused.
/// @return 0.
static uint64_t game_pose(uint8_t* model, [[maybe_unused]] const uint32_t flags) {
    Model* the_model = (Model*)model;
    the_model->stamp = the_model->scene->frame;
    the_model->lookup_stamp = the_model->scene->lookup_frame;
    return 0;
}

/// The group job: nothing to do.
///
/// @param context     Unused.
/// @param parameters  Unused.
/// @param index       Unused.
static void game_group_job([[maybe_unused]] void* context, [[maybe_unused]] const float* parameters,
                           [[maybe_unused]] const uint32_t index) {
}

/// The scene's destructor: takes the scene from every model still in it.
///
/// @param scene  The scene.
static void game_scene_close(uint8_t* scene) {
    for (size_t i = 0; i < MODELS; i++) {
        if ((uint8_t*)g_models[i].scene == scene) {
            g_models[i].scene = nullptr;
        }
    }
    g_scenes_closed++;
}

// what the feature asks of WSMod's platform

/// Every check of the game's bytes passes.
bool wsmod_game_image_matches([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    return true;
}

/// Keeps the detour and hands out the stand-in for the function at that RVA.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    switch (rva) {
    case ENTITY_UPDATE_RVA:
        g_entity_update = (EntityUpdate*)detour;
        *original = (void*)game_entity_update;
        return true;
    case LOOKUP_RVA:
        g_lookup = (BoneLookup*)detour;
        *original = (void*)game_lookup;
        return true;
    case POSE_RVA:
        g_pose = (PoseUpdate*)detour;
        *original = (void*)game_pose;
        return true;
    case GROUP_JOB_RVA:
        g_group_job = (GroupJob*)detour;
        *original = (void*)game_group_job;
        return true;
    case SCENE_CLOSE_RVA:
        g_scene_close = (SceneClose*)detour;
        *original = (void*)game_scene_close;
        return true;
    default:
        return false;
    }
}

/// Adds to the list (the feature's few hooks always fit).
void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count] = target;
    list->count++;
}

/// Installs each of the list.
bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    for (size_t i = 0; i < list->count; i++) {
        const WSModHookTarget* target = &list->targets[i];
        if (!wsmod_hook_install(target->rva, target->detour, target->original)) {
            return false;
        }
    }
    return true;
}

/// No off switch file.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, [[maybe_unused]] const char* relative,
                            [[maybe_unused]] const uint64_t interval_ms) {
    return true;
}

/// It never appears.
bool wsmod_file_switch_changed([[maybe_unused]] WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    return false;
}

/// Enough for the test's threads.
uint32_t wsmod_process_logical_cpus() {
    return 4;
}

/// Watches nothing.
bool wsmod_stack_watch_access_violations([[maybe_unused]] const char* owner,
                                         [[maybe_unused]] WSModCrashFilter* filter) {
    return true;
}

/// Puts every model in the world's scene, with the game's one reference and nothing noted.
///
/// @param frame  The world's frame counter.
static void open_world(const uint32_t frame) {
    g_world.frame = frame;
    g_world.lookup_frame = frame;
    for (size_t i = 0; i < MODELS; i++) {
        g_models[i].methods = g_model_methods;
        g_models[i].scene = &g_world;
        g_models[i].stamp = frame - 1;
        g_models[i].lookup_stamp = frame - 1;
        g_models[i].references = 1;
        g_entities[i].model = &g_models[i];
    }
    g_released_late = 0;
    g_scenes_closed = 0;
}

/// Runs the world update's serial pass once, a frame after the last.
static void run_frame() {
    g_world.frame++;
    g_world.lookup_frame++;
    for (size_t i = 0; i < MODELS; i++) {
        (void)g_entity_update(&g_entities[i], 0.01f, nullptr, nullptr);
    }
}

/// Counts the models with exactly so many references.
///
/// @param references  The number.
/// @return How many have it.
static size_t models_with(const int references) {
    size_t count = 0;
    for (size_t i = 0; i < MODELS; i++) {
        count += g_models[i].references == references;
    }
    return count;
}

/// The world's scene closes between two frames: the batch's references and the remembered ones all come back before
/// it does. Then a new scene at the same address, at the same frame number, is a new world.
static void test_world_closes() {
    open_world(100);
    run_frame();
    CHECK(models_with(2) == MODELS); // remembered
    run_frame();
    CHECK(models_with(3) == MODELS); // in the batch, and remembered again
    g_scene_close((uint8_t*)&g_world);
    CHECK(g_scenes_closed == 1);
    CHECK(models_with(1) == MODELS);
    CHECK(g_released_late == 0);
    CHECK(strstr(g_last_log, "the world's scene closes; 40 references") != nullptr);

    open_world(101); // run_frame makes it 102, the closed world's last frame
    run_frame();
    CHECK(models_with(2) == MODELS);
    run_frame();
    CHECK(models_with(3) == MODELS);
    CHECK(g_released_late == 0);
    g_scene_close((uint8_t*)&g_world);
    CHECK(models_with(1) == MODELS && g_released_late == 0);
}

/// Another scene closes: everything is given back too, and the next frames go on as before. A close with nothing held
/// only closes.
static void test_another_scene_closes() {
    open_world(200);
    run_frame();
    run_frame();
    g_scene_close((uint8_t*)&g_portrait);
    CHECK(g_scenes_closed == 1 && models_with(1) == MODELS && g_released_late == 0);
    g_scene_close((uint8_t*)&g_portrait);
    CHECK(g_scenes_closed == 2 && models_with(1) == MODELS);
    run_frame();
    run_frame();
    CHECK(models_with(3) == MODELS);
    g_scene_close((uint8_t*)&g_world);
    CHECK(models_with(1) == MODELS && g_released_late == 0);
}

/// A release that closes a scene comes back into the feature: no reference is given back twice, whether it comes from
/// the batch's end or from the models remembered.
static void test_close_inside_a_release() {
    open_world(300);
    run_frame();
    run_frame();
    g_close_at_release = &g_portrait; // the first release: the batch's
    g_scene_close((uint8_t*)&g_world);
    CHECK(g_scenes_closed == 2 && models_with(1) == MODELS);

    open_world(400);
    run_frame(); // only remembered: no batch has models yet
    g_close_at_release = &g_portrait;
    g_scene_close((uint8_t*)&g_world);
    CHECK(g_scenes_closed == 2 && models_with(1) == MODELS);

    open_world(500);
    run_frame();
    g_models[0].scene = &g_portrait; // left the world: given back as the next frame starts
    g_entities[0].model = &g_models[1]; // (its entity has another model now)
    g_close_at_release = &g_portrait;
    run_frame();
    CHECK(g_scenes_closed == 1 && g_models[0].references == 1);
    CHECK(models_with(3) == MODELS - 1);
    g_scene_close((uint8_t*)&g_world);
    CHECK(models_with(1) == MODELS);
}

/// Closes the portrait's scene (a thread's function).
///
/// @param parameter  Unused.
/// @return 0.
static DWORD WINAPI close_portrait([[maybe_unused]] void* parameter) {
    g_scene_close((uint8_t*)&g_portrait);
    return 0;
}

/// A scene closed on another thread closes, and nothing the main thread holds is touched.
static void test_another_thread() {
    open_world(600);
    run_frame();
    run_frame();
    const HANDLE thread = CreateThread(nullptr, 0, close_portrait, nullptr, 0, nullptr);
    CHECK(thread != nullptr);
    if (thread) {
        CHECK(WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
        CloseHandle(thread);
    }
    CHECK(g_scenes_closed == 1 && models_with(3) == MODELS);
    g_scene_close((uint8_t*)&g_world);
    CHECK(models_with(1) == MODELS && g_released_late == 0);
}

/// Applies the feature with its debug log on, then runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    WSModIni ini;
    char error[160];
    if (!wsmod_ini_parse("[parallel_poses]\nthreads = 3\ndebug_log_cost = yes\n", &ini, error, sizeof error)) {
        printf("FAIL the settings: %s\n", error);
        return 1;
    }
    const WSModIniSection section = {.ini = &ini, .name = "parallel_poses"};
    wsmod_parallel_poses_feature.apply(&section);
    if (!g_entity_update || !g_lookup || !g_pose || !g_group_job || !g_scene_close) {
        printf("FAIL not every function was hooked (%s)\n", g_last_log);
        return 1;
    }
    test_world_closes();
    test_another_scene_closes();
    test_close_inside_a_release();
    test_another_thread();
    wsmod_ini_free(&ini);
    return check_report();
}
