// test_parallel_poses.c - tests of `parallel_poses`: the models it holds are given back before their scene closes, and
// skip_unseen leaves out the characters it should and no others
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
static constexpr uint32_t SHADOW_RENDER_RVA = 0x36f190;
static constexpr uint32_t LIST_CHARACTERS_RVA = 0x35b0e0;
static constexpr uint32_t QUEUE_POSE_RVA = 0x2f64d0;
/// The queueing by distance's two calls (seven bytes each), and the direction to the sun.
static constexpr uint32_t DISTANCE_CALL_RVAS[] = {0x356b15, 0x356e29};
static constexpr uint32_t HAS_BONE_RVA = 0x2fb070;
/// The character update's two questions whether a model has a bone (seven bytes each).
static constexpr uint32_t QUESTION_RVAS[] = {0x467b90, 0x467be3};
static constexpr uint32_t TO_SUN_RVA = 0xc7ac50;
/// The pointer to the game's world, which keeps its scene at +0x7248.
static constexpr uint32_t WORLD_RVA = 0xc65898;
static constexpr size_t IMAGE_SIZE = 0xc80000;

typedef uint64_t EntityUpdate(void* entity, float step, uint32_t* budget, void* passed_on);
typedef float* BoneLookup(uint8_t* model, float* out, uint32_t bone, int32_t force);
typedef uint64_t PoseUpdate(uint8_t* model, uint32_t flags);
typedef void GroupJob(void* context, const float* parameters, uint32_t index);
typedef void SceneClose(uint8_t* scene);
typedef uint32_t CountMethod(void* object);
typedef uint64_t ShadowRender(uint8_t* scene, const float* view, const float* inverse, const float* projection);
typedef void ListCharacters(uint8_t* scene, void* parameters, uint64_t index, void* passed_on);
typedef void QueuePose(uint8_t* model, int32_t on);
/// The code put at a distance call: `methods` holds the function called at +0x128.
typedef uint64_t HasBone(uint8_t* model, uint32_t bone);
/// The code put at a question: `methods` holds the function called at +0x350.
typedef uint64_t Question(uint8_t* model, uint32_t bone, const void* methods);
typedef void DistanceCall(uint8_t* model, int32_t on, const void* methods);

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
static ShadowRender* g_shadow_render;
static ListCharacters* g_list_characters;
static QueuePose* g_queue_pose;
static HasBone* g_has_bone;

// skip_unseen's stand-ins: the game's image (only the two calls and the sun are in it), the world's drawing scene and
// one character prop a model, the first half of them out of view
static uint8_t* g_image;
static uint8_t g_drawing_scene[0x1a00];
static uint8_t g_world_object[0x7250];
static uint8_t g_props[MODELS][0x4b0];
static int32_t g_view; ///< The kind of view the next shadow render draws: 2, or another to see it left alone.
static size_t g_listed; ///< Characters on the list when the render read it.
static size_t g_queued; ///< Models the game's own queueing was asked to queue.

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

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put_pointer(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Loads a pointer.
///
/// @param at  Where.
/// @return The pointer.
static uint8_t* get_pointer(const uint8_t* at) {
    uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// The job that lists a view's characters: all of them.
///
/// @param scene       The scene.
/// @param parameters  Unused.
/// @param index       Unused.
/// @param passed_on   Unused.
static void game_list_characters(uint8_t* scene, [[maybe_unused]] void* parameters,
                                 [[maybe_unused]] const uint64_t index, [[maybe_unused]] void* passed_on) {
    uint8_t* link = scene + 0x14a8;
    for (size_t i = 0; i < MODELS; i++) {
        put_pointer(link, g_props[i]);
        put_pointer(g_props[i] + 0x440, link);
        link = g_props[i] + 0x448;
    }
    put_pointer(link, nullptr);
}

/// The shadow map's render: replaces the scene's planes with the light's (which see everything), has the characters
/// listed and counts them.
///
/// @param scene       The scene.
/// @param view        Unused.
/// @param inverse     Unused.
/// @param projection  Unused.
/// @return 7, to see it handed on.
static uint64_t game_shadow_render(uint8_t* scene, [[maybe_unused]] const float* view,
                                   [[maybe_unused]] const float* inverse, [[maybe_unused]] const float* projection) {
    memset(scene + 0x690, 0, 6 * 4 * sizeof(float));
    memcpy(scene + 0x1818, &g_view, sizeof g_view);
    g_list_characters(scene, nullptr, 0, nullptr);
    g_listed = 0;
    for (const uint8_t* prop = get_pointer(scene + 0x14a8); prop; prop = get_pointer(prop + 0x448)) {
        g_listed++;
    }
    return 7;
}

/// The game's queueing: counts.
///
/// @param model  Unused.
/// @param on     Whether it is asked to queue.
static void game_queue_pose([[maybe_unused]] uint8_t* model, const int32_t on) {
    g_queued += on != 0;
}

/// Whether a model has a bone: it has 46 and not 21.
///
/// @param model  Unused.
/// @param bone   The bone.
/// @return 1 or 0.
static uint64_t game_has_bone([[maybe_unused]] uint8_t* model, const uint32_t bone) {
    return bone == 46;
}

// what the feature asks of WSMod's platform

/// The stand-in image.
uintptr_t wsmod_game_image_base() {
    return (uintptr_t)g_image;
}

/// Into the stand-in image.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    return rva + length <= IMAGE_SIZE ? g_image + rva : nullptr;
}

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
    case SHADOW_RENDER_RVA:
        g_shadow_render = (ShadowRender*)detour;
        *original = (void*)game_shadow_render;
        return true;
    case LIST_CHARACTERS_RVA:
        g_list_characters = (ListCharacters*)detour;
        *original = (void*)game_list_characters;
        return true;
    case HAS_BONE_RVA:
        g_has_bone = (HasBone*)detour;
        *original = (void*)game_has_bone;
        return true;
    case QUEUE_POSE_RVA:
        g_queue_pose = (QueuePose*)detour;
        *original = (void*)game_queue_pose;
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

/// Makes the stand-in image: at each distance call `sub rsp, 40`, the game's own `call [r8 + 0x128]` at its own
/// address, `add rsp, 40` and `ret`; and the direction to the sun.
///
/// @return False without the memory.
static bool make_image() {
    static constexpr uint8_t CODE[] = {
            0x48, 0x83, 0xec, 0x28, 0x41, 0xff, 0x90, 0x28, 0x01, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x28, 0xc3,
        };
    g_image = VirtualAlloc(nullptr, IMAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!g_image) {
        return false;
    }
    for (size_t i = 0; i < 2; i++) {
        memcpy(g_image + DISTANCE_CALL_RVAS[i] - 4, CODE, sizeof CODE);
    }
    for (size_t i = 0; i < 2; i++) { // call [r8 + 0x350] at each question
        uint8_t question[sizeof CODE];
        memcpy(question, CODE, sizeof CODE);
        question[7] = 0x50;
        question[8] = 0x03;
        memcpy(g_image + QUESTION_RVAS[i] - 4, question, sizeof question);
    }
    const float to_sun[3] = {-0.5f, 0.70710677f, -0.5f};
    memcpy(g_image + TO_SUN_RVA, to_sun, sizeof to_sun);
    put_pointer(g_image + WORLD_RVA, g_world_object);
    put_pointer(g_world_object + 0x7248, g_drawing_scene);
    return true;
}

/// Renders the world's shadow map with the camera seeing x and z from -10 to 10: the first half of the characters
/// stand at x = 50, their shadows falling away from the view, the rest in the middle of it.
///
/// @return How many characters the render drew.
static size_t render_shadows() {
    static const float VIEW[6][4] = {
            {1, 0, 0, -10}, {-1, 0, 0, -10}, {0, 1, 0, -20}, {0, -1, 0, -5}, {0, 0, 1, -10}, {0, 0, -1, -10},
        };
    memcpy(g_drawing_scene + 0x690, VIEW, sizeof VIEW);
    for (size_t i = 0; i < MODELS; i++) {
        const float x = i < MODELS / 2 ? 50.0f : 0.0f;
        const float min[3] = {x, 0.0f, 0.0f};
        const float max[3] = {x + 1.0f, 2.0f, 1.0f};
        memcpy(g_props[i] + 0x100, min, sizeof min);
        memcpy(g_props[i] + 0x110, max, sizeof max);
        put_pointer(g_props[i] + 0x20, &g_models[i]);
    }
    CHECK(g_shadow_render(g_drawing_scene, nullptr, nullptr, nullptr) == 7);
    return g_listed;
}

/// Queues every model through a distance call.
///
/// @param which  Which of the two calls.
/// @return How many the game's queueing was asked for.
static size_t queue_by_distance(const size_t which) {
    const void* methods[0x128 / 8 + 1] = {};
    methods[0x128 / 8] = (const void*)g_queue_pose;
    uint8_t* code = g_image + DISTANCE_CALL_RVAS[which] - 4;
    DistanceCall* call = (DistanceCall*)code;
    g_queued = 0;
    for (size_t i = 0; i < MODELS; i++) {
        call((uint8_t*)&g_models[i], 1, methods);
    }
    return g_queued;
}

/// Queues every model from anywhere else, as the listing for a view does.
///
/// @return How many the game's queueing was asked for.
static size_t queue_for_view() {
    g_queued = 0;
    for (size_t i = 0; i < MODELS; i++) {
        g_queue_pose((uint8_t*)&g_models[i], 1);
    }
    return g_queued;
}

/// Asks whether a model has a bone as the character update does.
///
/// @param which  Which of the two questions.
/// @param model  The model.
/// @param bone   The bone.
/// @return The answer.
static uint64_t ask(const size_t which, Model* model, const uint32_t bone) {
    const void* methods[0x350 / 8 + 1] = {};
    methods[0x350 / 8] = (const void*)g_has_bone;
    uint8_t* code = g_image + QUESTION_RVAS[which] - 4;
    Question* question = (Question*)code;
    return question((uint8_t*)model, bone, methods);
}

/// The character update is told a model has no bone exactly when finding it would work out the pose; anyone else, and
/// about a pose up to date, is told what the game says.
static void test_distances() {
    open_world(600);
    Model* model = &g_models[0];
    model->lookup_stamp = 599; // out of date
    CHECK(ask(0, model, 46) == 0 && ask(1, model, 21) == 0 && ask(1, model, 46) == 0);
    CHECK(g_has_bone((uint8_t*)model, 46) == 1);
    model->lookup_stamp = 600;
    CHECK(ask(0, model, 46) == 1 && ask(1, model, 21) == 0 && ask(1, model, 46) == 1);
}

/// The unseen half is left out of the shadow map and of the queueing by distance, never of a view's; another view,
/// another scene, a sun not set and a closed world leave nothing out.
static void test_skip_unseen() {
    open_world(700);
    g_view = 2;
    CHECK(render_shadows() == MODELS); // no world yet
    run_frame();
    CHECK(queue_by_distance(0) == MODELS);
    CHECK(render_shadows() == MODELS / 2);
    CHECK(queue_by_distance(0) == MODELS / 2 && queue_by_distance(1) == MODELS / 2);
    CHECK(queue_for_view() == MODELS);
    g_view = 1;
    CHECK(render_shadows() == MODELS);
    CHECK(queue_by_distance(0) == MODELS); // the last render left none out
    g_view = 2;
    float to_sun_up;
    memcpy(&to_sun_up, g_image + TO_SUN_RVA + 4, sizeof to_sun_up);
    memset(g_image + TO_SUN_RVA + 4, 0, sizeof to_sun_up);
    CHECK(render_shadows() == MODELS && queue_by_distance(0) == MODELS);
    memcpy(g_image + TO_SUN_RVA + 4, &to_sun_up, sizeof to_sun_up);
    CHECK(render_shadows() == MODELS / 2);
    g_scene_close((uint8_t*)&g_world);
    CHECK(queue_by_distance(0) == MODELS && render_shadows() == MODELS);
    // another scene's shadow map, then the camera's own listing, outside a shadow render
    open_world(800);
    run_frame();
    put_pointer(g_world_object + 0x7248, &g_portrait);
    CHECK(render_shadows() == MODELS);
    put_pointer(g_world_object + 0x7248, g_drawing_scene);
    g_list_characters(g_drawing_scene, nullptr, 0, nullptr);
    CHECK(get_pointer(g_drawing_scene + 0x14a8) == g_props[0]);
    g_scene_close((uint8_t*)&g_world);
}

/// Applies the feature with its debug log on, then runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    WSModIni ini;
    char error[160];
    static const char SETTINGS[] = "[parallel_poses]\nthreads = 3\nskip_unseen = yes\ndebug_log_cost = yes\n";
    if (!wsmod_ini_parse(SETTINGS, &ini, error, sizeof error)) {
        printf("FAIL the settings: %s\n", error);
        return 1;
    }
    if (!make_image()) {
        printf("FAIL no memory for the image\n");
        return 1;
    }
    const WSModIniSection section = {.ini = &ini, .name = "parallel_poses"};
    wsmod_parallel_poses_feature.apply(&section);
    if (!g_entity_update || !g_lookup || !g_pose || !g_group_job || !g_scene_close ||
        !g_shadow_render || !g_list_characters || !g_queue_pose || !g_has_bone) {
        printf("FAIL not every function was hooked (%s)\n", g_last_log);
        return 1;
    }
    test_world_closes();
    test_another_scene_closes();
    test_close_inside_a_release();
    test_another_thread();
    test_skip_unseen();
    test_distances();
    wsmod_ini_free(&ini);
    return check_report();
}
