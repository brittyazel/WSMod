// test_pose_cull.c - tests of `pose_cull`: which characters, poses, and shadows it leaves out
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: it keeps the detours the feature
// asks to install and calls them as the game would, on models and scenes that are plain memory with the few fields
// the feature reads, and through the game's own call instructions at their own offsets.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/pose_cull/pose_cull.h"
#include "platform/d3d11/hooks.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static constexpr size_t MODELS = 20;
static constexpr uint32_t SHADOW_RENDER_RVA = 0x36f190;
static constexpr uint32_t LIST_CHARACTERS_RVA = 0x35b0e0;
static constexpr uint32_t QUEUE_POSE_RVA = 0x2f64d0;
static constexpr uint32_t BOX_VISIBLE_RVA = 0x35bdf0;
/// The scenery's list's call of the box test (five bytes), and a place in the image to jump on from.
static constexpr uint32_t PROPS_CALL_RVA = 0x3642b7;
static constexpr uint32_t JUMP_RVA = 0x1000;
/// The queueing by distance's two calls (seven bytes each), and the direction to the sun.
static constexpr uint32_t DISTANCE_CALL_RVAS[] = {0x356b15, 0x356e29};
static constexpr uint32_t HAS_BONE_RVA = 0x2fb070;
static constexpr uint32_t WORK_OUT_FACE_RVA = 0x1e3e40;
/// The world's characters' call of the face step (six bytes).
static constexpr uint32_t FACE_CALL_RVA = 0x470314;
static constexpr uint32_t ASK_GROUND_RVA = 0x36d040;
/// A pose's question how high the ground is (six bytes).
static constexpr uint32_t GROUND_CALL_RVA = 0x3037c0;
/// The character update's two questions whether a model has a bone (seven bytes each).
static constexpr uint32_t QUESTION_RVAS[] = {0x467b90, 0x467be3};
static constexpr uint32_t TO_SUN_RVA = 0xc7ac50;
/// The pointer to the game's world, which keeps its scene at +0x7248.
static constexpr uint32_t WORLD_RVA = 0xc65898;
static constexpr size_t IMAGE_SIZE = 0xc80000;

typedef uint64_t ShadowRender(uint8_t* scene, const float* view, const float* inverse, const float* projection);
typedef void ListCharacters(uint8_t* scene, void* parameters, uint64_t index, void* passed_on);
typedef void QueuePose(uint8_t* model, int32_t on);
typedef uint64_t BoxVisible(const uint8_t* scene, const float* bounds);
/// The code put at a distance call: `methods` holds the function called at +0x128.
typedef void WorkOutFace(uint8_t* body, float weight);
/// The code put at the world's face call: `methods` holds the function called at +0x158.
typedef void FaceCall(uint8_t* body, float weight, const void* methods);
typedef uint64_t AskGround(uint8_t* scene, const float* at, uint8_t* answer, uint32_t wants, void* object);
/// The code put at a pose's question for the ground: `methods` holds the function called at +0x1b8.
typedef uint64_t GroundCall(uint8_t* scene, const float* at, uint8_t* answer, uint32_t wants, void* object,
                            const void* methods);
typedef uint64_t HasBone(uint8_t* model, uint32_t bone);
/// The code put at a question: `methods` holds the function called at +0x350.
typedef uint64_t Question(uint8_t* model, uint32_t bone, const void* methods);
typedef void DistanceCall(uint8_t* model, int32_t on, const void* methods);

/// A stand-in model scene: the frame counter the bone lookup compares with.
typedef struct {
    uint8_t before[0xe0];
    uint32_t lookup_frame; ///< +0xe0
} Scene;

/// A stand-in model: its scene and the stamp of its pose for the lookup.
typedef struct {
    uint8_t before_scene[0x10];
    Scene* scene; ///< +0x10
    uint8_t before_stamp[0x578 - 0x18];
    uint32_t lookup_stamp; ///< +0x578
    uint8_t after[0x100]; ///< No box around its body: all 0.
} Model;

static_assert(offsetof(Scene, lookup_frame) == 0xe0);
static_assert(offsetof(Model, scene) == 0x10 && offsetof(Model, lookup_stamp) == 0x578);

static Scene g_world;
static Model g_models[MODELS];
static char g_last_log[512];

// the detours the feature asked for
static ShadowRender* g_shadow_render;
static ListCharacters* g_list_characters;
static QueuePose* g_queue_pose;
static HasBone* g_has_bone;
static WorkOutFace* g_work_out_face;
static AskGround* g_ask_ground;
static void* g_box_visible;

// the stand-ins for the characters out of view: the game's image (only the two calls and the sun are in it), the
// world's drawing scene, and one character prop a model, the first half of them out of view
static uint8_t* g_image;
static uint8_t g_drawing_scene[0x1a00];
static uint8_t g_world_object[0x7250];
static uint8_t g_props[MODELS][0x4b0];
static int32_t g_view; ///< The kind of view the next shadow render draws: 2, or another to see it left alone.
static size_t g_listed; ///< Characters on the list when the render read it.
static unsigned g_props_kept; ///< Of the props listed for it (list_boxes), which it kept, the first the lowest bit.
static size_t g_queued; ///< Models the game's own queueing was asked to queue.

/// Keeps the last line logged.
void wsmod_log(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(g_last_log, sizeof g_last_log, format, arguments);
    va_end(arguments);
}

// the game's own functions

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

/// The game's test of a box: all are in view.
///
/// @param scene   Unused.
/// @param bounds  Unused.
/// @return 1.
static uint64_t game_box_visible([[maybe_unused]] const uint8_t* scene, [[maybe_unused]] const float* bounds) {
    return 1;
}

/// Tests three boxes: one in the camera's view, one out of it whose shadow falls in, and one out of it for good.
///
/// @param scene  The scene.
/// @param test   What tests them.
/// @return Which were kept, the first the lowest bit.
static unsigned list_boxes(const uint8_t* scene, BoxVisible* test) {
    static const float BOXES[3][8] = {
            {0, 0, 0, 0, 1, 2, 1, 0}, {-20, 0, 0, 0, -19, 2, 1, 0}, {50, 0, 0, 0, 51, 2, 1, 0},
        };
    unsigned kept = 0;
    for (unsigned i = 0; i < 3; i++) {
        kept |= (uint32_t)test(scene, BOXES[i]) != 0 ? 1u << i : 0;
    }
    return kept;
}

/// The scenery's test of a box, through the game's own call.
///
/// @param scene  The scene.
/// @return As list_boxes.
static unsigned list_props(const uint8_t* scene) {
    uint8_t* code = g_image + PROPS_CALL_RVA - 4;
    return list_boxes(scene, (BoxVisible*)code);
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
    g_props_kept = list_props(scene);
    CHECK(list_boxes(scene, (BoxVisible*)g_box_visible) == 0b111); // another call than the scenery's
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
    if (on != 0) {
        g_queued++;
    }
}

/// Whether a model has a bone: it has 46 and not 21.
///
/// @param model  Unused.
/// @param bone   The bone.
/// @return 1 or 0.
static uint64_t game_has_bone([[maybe_unused]] uint8_t* model, const uint32_t bone) {
    return bone == 46;
}

static size_t g_faces; ///< Faces the game worked out.

/// Works out a face: notes the weight, as the game does.
///
/// @param body    The body.
/// @param weight  The weight.
static void game_work_out_face(uint8_t* body, const float weight) {
    memcpy(body + 0xc68, &weight, sizeof weight);
    g_faces++;
}

static size_t g_ground_looks; ///< Times the game looked for the ground.
static float g_ground = -797.5f; ///< How high it is.
static bool g_ground_there = true; ///< Whether there is any.
static void* g_ground_object; ///< The object it was asked with last.

/// Looks for the ground: its height goes to +0x20 of the answer.
///
/// @param scene   Unused.
/// @param at      Unused.
/// @param answer  Receives it.
/// @param wants   Unused.
/// @param object  Kept, to see it handed on.
/// @return 5 if there is ground, else 0.
static uint64_t game_ask_ground([[maybe_unused]] uint8_t* scene, [[maybe_unused]] const float* at, uint8_t* answer,
                                [[maybe_unused]] const uint32_t wants, void* object) {
    g_ground_looks++;
    g_ground_object = object;
    if (!g_ground_there) {
        return 0;
    }
    memcpy(answer + 0x20, &g_ground, sizeof g_ground);
    return 5;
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

static uint32_t g_unknown; ///< The one place whose bytes are not what is expected; 0: none.

/// Every check of the game's bytes passes, but for that place.
bool wsmod_game_image_matches(const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    return rva != g_unknown;
}

static WSModD3D11Listener g_listener;

/// Keeps the listener.
bool wsmod_d3d11_listen([[maybe_unused]] const char* name, const WSModD3D11Listener* listener) {
    g_listener = *listener;
    return true;
}

/// The game shows a finished frame.
static void end_frame() {
    g_listener.before_present(nullptr);
}

/// Keeps the detour and hands out the stand-in for the function at that RVA.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    switch (rva) {
    case SHADOW_RENDER_RVA:
        g_shadow_render = (ShadowRender*)detour;
        *original = (void*)game_shadow_render;
        return true;
    case LIST_CHARACTERS_RVA:
        g_list_characters = (ListCharacters*)detour;
        *original = (void*)game_list_characters;
        return true;
    case WORK_OUT_FACE_RVA:
        g_work_out_face = (WorkOutFace*)detour;
        *original = (void*)game_work_out_face;
        return true;
    case ASK_GROUND_RVA:
        g_ask_ground = (AskGround*)detour;
        *original = (void*)game_ask_ground;
        return true;
    case HAS_BONE_RVA:
        g_has_bone = (HasBone*)detour;
        *original = (void*)game_has_bone;
        return true;
    case BOX_VISIBLE_RVA:
        g_box_visible = detour;
        *original = (void*)game_box_visible;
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

/// Keeps the file's name.
bool wsmod_file_switch_init(WSModFileSwitch* file_switch, const char* relative) {
    snprintf(file_switch->path, sizeof file_switch->path, "%s", relative);
    return true;
}

static const char* g_switch_file; ///< The one off switch file there is, or nullptr.

/// Whether the switch's file is there is whether g_switch_file names it.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool there = g_switch_file && strcmp(g_switch_file, file_switch->path) == 0;
    const bool changed = there != file_switch->on;
    file_switch->on = there;
    return changed;
}

/// Makes the stand-in image: at each distance call `sub rsp, 40`, the game's own `call [r8 + 0x128]` at its own
/// address, `add rsp, 40`, and `ret`; and the direction to the sun.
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
    for (size_t i = 0; i < 2; i++) {
        // call [r8 + 0x350] at each question
        uint8_t question[sizeof CODE];
        memcpy(question, CODE, sizeof CODE);
        question[7] = 0x50;
        question[8] = 0x03;
        memcpy(g_image + QUESTION_RVAS[i] - 4, question, sizeof question);
    }
    // sub rsp, 40; mov rax, r8; call [rax + 0x158]; add rsp, 40; ret
    static constexpr uint8_t FACE_CODE[] = {
            0x48, 0x83, 0xec, 0x28, 0x4c, 0x89, 0xc0, 0xff, 0x90, 0x58, 0x01, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x28, 0xc3,
        };
    memcpy(g_image + FACE_CALL_RVA - 7, FACE_CODE, sizeof FACE_CODE);
    // sub rsp, 56; the fifth argument passed on; rax = the sixth; call [rax + 0x1b8]; add rsp, 56; ret
    static constexpr uint8_t GROUND_CODE[] = {
            0x48, 0x83, 0xec, 0x38, 0x48, 0x8b, 0x44, 0x24, 0x60, 0x48, 0x89, 0x44, 0x24, 0x20, 0x48, 0x8b, 0x44, 0x24,
            0x68, 0xff, 0x90, 0xb8, 0x01, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x38, 0xc3,
        };
    memcpy(g_image + GROUND_CALL_RVA - 19, GROUND_CODE, sizeof GROUND_CODE);
    // sub rsp, 40; call JUMP_RVA; add rsp, 40; ret; and there: jmp [rip], with the box test's address after it (set
    // once it is known)
    uint8_t props_code[] = {0x48, 0x83, 0xec, 0x28, 0xe8, 0, 0, 0, 0, 0x48, 0x83, 0xc4, 0x28, 0xc3};
    const int32_t to_jump = (int32_t)JUMP_RVA - (int32_t)(PROPS_CALL_RVA + 5);
    memcpy(props_code + 5, &to_jump, sizeof to_jump);
    memcpy(g_image + PROPS_CALL_RVA - 4, props_code, sizeof props_code);
    static constexpr uint8_t JUMP[] = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
    memcpy(g_image + JUMP_RVA, JUMP, sizeof JUMP);
    const float to_sun[3] = {-0.5f, 0.70710677f, -0.5f};
    memcpy(g_image + TO_SUN_RVA, to_sun, sizeof to_sun);
    put_pointer(g_image + WORLD_RVA, g_world_object);
    put_pointer(g_world_object + 0x7248, g_drawing_scene);
    return true;
}

/// Puts the first half of the characters at x = 50 and the rest in the middle.
static void place_characters() {
    for (size_t i = 0; i < MODELS; i++) {
        const float x = i < MODELS / 2 ? 50.0f : 0.0f;
        const float min[3] = {x, 0.0f, 0.0f};
        const float max[3] = {x + 1.0f, 2.0f, 1.0f};
        memcpy(g_props[i] + 0x100, min, sizeof min);
        memcpy(g_props[i] + 0x110, max, sizeof max);
        put_pointer(g_props[i] + 0x20, &g_models[i]);
    }
}

/// Renders the world's shadow map with the camera seeing x and z from -10 to 10: the shadows of the first half of the
/// characters fall away from the view.
///
/// @return How many characters the render drew.
static size_t render_shadows() {
    static const float VIEW[6][4] = {
            {1, 0, 0, -10}, {-1, 0, 0, -10}, {0, 1, 0, -20}, {0, -1, 0, -5}, {0, 0, 1, -10}, {0, 0, -1, -10},
        };
    memcpy(g_drawing_scene + 0x690, VIEW, sizeof VIEW);
    place_characters();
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
    g_world.lookup_frame = 600;
    Model* model = &g_models[0];
    model->lookup_stamp = 599; // out of date
    CHECK(ask(0, model, 46) == 0 && ask(1, model, 21) == 0 && ask(1, model, 46) == 0);
    CHECK(g_has_bone((uint8_t*)model, 46) == 1);
    model->lookup_stamp = 600;
    CHECK(ask(0, model, 46) == 1 && ask(1, model, 21) == 0 && ask(1, model, 46) == 1);
}

/// The unseen half is left out of the shadow map and of the queueing by distance, never of a view's; another view,
/// another scene, and a sun not set leave nothing out.
static void test_unseen() {
    g_view = 2;
    CHECK(queue_by_distance(0) == MODELS); // no shadow map yet
    CHECK(render_shadows() == MODELS / 2);
    CHECK(queue_by_distance(0) == MODELS / 2 && queue_by_distance(1) == MODELS / 2);
    CHECK(queue_for_view() == MODELS);
    g_view = 3; // neither the shadow map's nor the camera's
    CHECK(render_shadows() == MODELS);
    CHECK(queue_by_distance(0) == MODELS); // the last render left none out
    g_view = 2;
    float to_sun_up;
    memcpy(&to_sun_up, g_image + TO_SUN_RVA + 4, sizeof to_sun_up);
    memset(g_image + TO_SUN_RVA + 4, 0, sizeof to_sun_up);
    CHECK(render_shadows() == MODELS && queue_by_distance(0) == MODELS);
    memcpy(g_image + TO_SUN_RVA + 4, &to_sun_up, sizeof to_sun_up);
    CHECK(render_shadows() == MODELS / 2);
    // another scene's shadow map, then the camera's own listing, outside a shadow render
    put_pointer(g_world_object + 0x7248, &g_world);
    CHECK(render_shadows() == MODELS);
    put_pointer(g_world_object + 0x7248, g_drawing_scene);
    g_list_characters(g_drawing_scene, nullptr, 0, nullptr);
    CHECK(get_pointer(g_drawing_scene + 0x14a8) == g_props[0]);
}

/// Lists a scene's characters for the camera, which sees x from -13 to 7: half of them stand at x = 50.
///
/// @param scene  The scene.
/// @return How many are left on the list.
static size_t list_for_camera(uint8_t* scene) {
    // from inside a room the planes are narrowed to the doorway: nobody is in these
    static const float DOORWAY[4] = {1.0f, 0.0f, 0.0f, 1000.0f};
    memcpy(scene + 0x690, DOORWAY, sizeof DOORWAY);
    float to_clip[4][4] = {};
    to_clip[0][0] = 0.1f;
    to_clip[3][0] = 0.3f;
    to_clip[1][1] = 0.001f;
    to_clip[3][3] = 1.0f;
    memcpy(scene + 0x5c0, to_clip, sizeof to_clip);
    g_list_characters(scene, nullptr, 0, nullptr);
    size_t listed = 0;
    for (const uint8_t* prop = get_pointer(scene + 0x14a8); prop; prop = get_pointer(prop + 0x448)) {
        listed++;
    }
    return listed;
}

/// Characters beside the camera's view are taken off its list, also before any shadow map is drawn (the game's shadows
/// may be off) and from inside a room; not off another scene's, or another view's.
static void test_beside() {
    place_characters();
    const int32_t camera = 1;
    const int32_t other = 3;
    memcpy(g_drawing_scene + 0x1818, &camera, sizeof camera);
    CHECK(list_for_camera(g_drawing_scene) == MODELS / 2);
    CHECK(get_pointer(g_drawing_scene + 0x14a8) == g_props[MODELS / 2]);
    memcpy(g_drawing_scene + 0x1818, &other, sizeof other);
    CHECK(list_for_camera(g_drawing_scene) == MODELS);
    memcpy(g_drawing_scene + 0x1818, &camera, sizeof camera);
    put_pointer(g_world_object + 0x7248, &g_world);
    CHECK(list_for_camera(g_drawing_scene) == MODELS);
    put_pointer(g_world_object + 0x7248, g_drawing_scene);
    g_switch_file = "wsmod\\skip_unseen_off";
    end_frame();
    CHECK(list_for_camera(g_drawing_scene) == MODELS);
    g_switch_file = nullptr;
    end_frame();
    CHECK(list_for_camera(g_drawing_scene) == MODELS / 2);
}

/// Of the scenery the prop whose shadow cannot show is left out of the world's shadow map, and nothing while the switch
/// is on, of another view or another scene, or outside a shadow map.
static void test_props() {
    g_view = 2;
    (void)render_shadows();
    CHECK(g_props_kept == 0b011);
    CHECK(list_props(g_drawing_scene) == 0b111);
    g_view = 3;
    (void)render_shadows();
    CHECK(g_props_kept == 0b111);
    g_view = 2;
    put_pointer(g_world_object + 0x7248, &g_world);
    (void)render_shadows();
    CHECK(g_props_kept == 0b111);
    put_pointer(g_world_object + 0x7248, g_drawing_scene);
    g_switch_file = "wsmod\\skip_unseen_shadows_off";
    end_frame();
    CHECK(strstr(g_last_log, "skip_unseen_shadows off") != nullptr);
    CHECK(render_shadows() == MODELS / 2 && g_props_kept == 0b111); // the characters are not its business
    g_switch_file = nullptr;
    end_frame();
    (void)render_shadows();
    CHECK(g_props_kept == 0b011);
}

/// Asks 100 times in a row for the face of a character `meters` along x from the camera, which is at (5, 0, 0).
///
/// @param meters  How far.
/// @param model   Whether it has a model yet.
/// @param world   Asked by the world's call; false: by another, as the game's character windows do.
/// @param riding  Whether it rides: its own place is 0, 0, 0 then, counted from the mount, which is that far.
/// @return How many times the game worked it out.
static size_t faces_of(const float meters, const bool model, const bool world, const bool riding) {
    static uint8_t bodies[16][0xc80];
    static uint8_t models[16][0x4c8];
    static uint8_t mounts[16][0x4c8];
    static size_t next;
    uint8_t* body = bodies[next]; // one not asked about yet
    const float place[3] = {5.0f + meters, 0.0f, 0.0f};
    const float eye[3] = {5.0f, 0.0f, 0.0f};
    memcpy((riding ? mounts : models)[next] + 0x80, place, sizeof place);
    put_pointer(models[next] + 0x4c0, riding ? mounts[next] : nullptr);
    put_pointer(body + 0x128, model ? models[next] : nullptr);
    memcpy(g_drawing_scene + 0x390, eye, sizeof eye);
    next++;
    g_faces = 0;
    const void* methods[0x158 / 8 + 1] = {};
    methods[0x158 / 8] = (const void*)g_work_out_face;
    uint8_t* code = g_image + FACE_CALL_RVA - 7;
    FaceCall* call = (FaceCall*)code;
    for (int i = 0; i < 100; i++) {
        if (world) {
            call(body, 1.0f, methods);
        }
        else {
            g_work_out_face(body, 1.0f);
        }
    }
    const size_t asked_alike = g_faces;
    call(body, 0.5f, methods); // another weight: not left for later
    CHECK(g_faces == asked_alike + 1);
    return asked_alike;
}

/// The same for one on foot.
///
/// @param meters  How far.
/// @param model   Whether it has a model yet.
/// @param world   Asked by the world's call.
/// @return How many times the game worked it out.
static size_t faces_at(const float meters, const bool model, const bool world) {
    return faces_of(meters, model, world, false);
}

/// A near character's face is worked out every time it is asked for, a far one's when its turn comes: the first time
/// (as the weight is new), the second (as it is not known yet), and hardly again in the moment this takes. One with no
/// model, or before there is a world, is taken for near, and so is any that another call asks for. A rider is where the
/// mount is.
static void test_faces() {
    CHECK(faces_at(39.0f, true, true) == 100);
    const size_t far_away = faces_at(41.0f, true, true);
    CHECK(far_away >= 2 && far_away <= 4);
    CHECK(faces_of(39.0f, true, true, true) == 100);
    CHECK(faces_of(41.0f, true, true, true) <= 4);
    CHECK(faces_at(41.0f, true, false) == 100);
    CHECK(faces_at(41.0f, false, true) == 100);
    put_pointer(g_image + WORLD_RVA, nullptr);
    CHECK(faces_at(41.0f, true, true) == 100);
    put_pointer(g_image + WORLD_RVA, g_world_object);
}

/// Asks 10 times in a row for the ground at a place no other call of this asked about.
///
/// @param wants   What is asked for: 1 is the height alone.
/// @param object  The object asked with.
/// @param pose    Asked by a pose's call; false: by another, as for where a unit stands.
/// @return How many times the game looked for it.
static size_t ground_looks(const uint32_t wants, void* object, const bool pose) {
    static float x;
    x += 1.0f;
    const float at[4] = {x, 0.0f, 0.0f, 1.0f};
    const void* methods[0x1b8 / 8 + 1] = {};
    methods[0x1b8 / 8] = (const void*)g_ask_ground;
    uint8_t* code = g_image + GROUND_CALL_RVA - 19;
    GroundCall* call = (GroundCall*)code;
    g_ground_looks = 0;
    for (int i = 0; i < 10; i++) {
        uint8_t answer[0x30] = {};
        const uint64_t found = pose
                                   ? call(g_drawing_scene, at, answer, wants, object, methods)
                                   : g_ask_ground(g_drawing_scene, at, answer, wants, object);
        float height;
        memcpy(&height, answer + 0x20, sizeof height);
        CHECK((found != 0) == g_ground_there && height == (g_ground_there ? g_ground : 0.0f));
    }
    return g_ground_looks;
}

/// The ground a pose asks for is looked for once, and its height given again; but every time for any other caller, for
/// more than the height, with an object (which is handed on), and where there is none.
static void test_ground() {
    int object;
    CHECK(ground_looks(1, nullptr, true) == 1);
    CHECK(ground_looks(1, nullptr, false) == 10);
    CHECK(ground_looks(2, nullptr, true) == 10 && ground_looks(3, nullptr, true) == 10);
    CHECK(ground_looks(1, &object, true) == 10 && g_ground_object == &object);
    g_ground_there = false;
    CHECK(ground_looks(1, nullptr, true) == 10);
    g_ground_there = true;
}

/// The off switches are looked at as each frame ends, whether or not a shadow map is rendered.
static void test_switches() {
    g_view = 2;
    CHECK(render_shadows() == MODELS / 2 && queue_by_distance(0) == MODELS / 2);
    g_switch_file = "wsmod\\skip_unseen_off";
    end_frame();
    CHECK(queue_by_distance(0) == MODELS);
    CHECK(render_shadows() == MODELS);
    g_switch_file = "wsmod\\skip_far_faces_off";
    end_frame();
    CHECK(render_shadows() == MODELS / 2 && queue_by_distance(0) == MODELS / 2);
    CHECK(faces_at(41.0f, true, true) == 100);
    CHECK(ground_looks(1, nullptr, true) == 1);
    g_switch_file = "wsmod\\reuse_ground_off";
    end_frame();
    CHECK(ground_looks(1, nullptr, true) == 10);
    g_world.lookup_frame = 700;
    g_models[0].lookup_stamp = 699; // out of date
    CHECK(ask(0, &g_models[0], 46) == 0);
    g_switch_file = "wsmod\\skip_distance_poses_off";
    end_frame();
    CHECK(ask(0, &g_models[0], 46) == 1);
    g_switch_file = nullptr;
    end_frame();
    CHECK(ask(0, &g_models[0], 46) == 0);
    CHECK(faces_at(41.0f, true, true) <= 4 && ground_looks(1, nullptr, true) == 1);
}

/// Applies the feature, then runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    WSModIni ini;
    char error[160];
    if (!wsmod_ini_parse("[pose_cull]\ndebug_log_cost = yes\n", &ini, error, sizeof error)) {
        printf("FAIL the settings: %s\n", error);
        return 1;
    }
    if (!make_image()) {
        printf("FAIL no memory for the image\n");
        return 1;
    }
    for (size_t i = 0; i < MODELS; i++) {
        g_models[i].scene = &g_world;
    }
    const WSModIniSection section = {.ini = &ini, .name = "pose_cull"};
    // without the first part the characters' stays out too, and the others do not mind
    g_unknown = HAS_BONE_RVA;
    wsmod_pose_cull_feature.apply(&section);
    CHECK(!g_has_bone && !g_queue_pose && g_work_out_face && g_ask_ground && g_box_visible);
    end_frame();
    // without another one, all the rest are in
    g_work_out_face = nullptr;
    g_unknown = WORK_OUT_FACE_RVA;
    wsmod_pose_cull_feature.apply(&section);
    CHECK(g_has_bone && g_queue_pose && !g_work_out_face);
    g_unknown = 0;
    wsmod_pose_cull_feature.apply(&section);
    if (!g_shadow_render || !g_list_characters || !g_queue_pose || !g_has_bone ||
        !g_work_out_face || !g_ask_ground || !g_box_visible) {
        printf("FAIL not every function was hooked (%s)\n", g_last_log);
        return 1;
    }
    put_pointer(g_image + JUMP_RVA + 6, g_box_visible);
    test_beside();
    test_unseen();
    test_props();
    test_distances();
    test_faces();
    test_ground();
    test_switches();
    wsmod_ini_free(&ini);
    return check_report();
}
