// sky_seams.c - the boxes and their pictures, changed as they are loaded (see sky_seams.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_seams.h"

#include "box_edges.h"
#include "sky_pictures.h"

#include "../../platform/game/image.h"
#include "../../platform/game/model_points.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stdint.h>
#include <string.h>

/// FUN_1402af660: makes a texture from a file that has its pictures unpacked (the renderer's loading thread).
///
/// @param loader  The texture's loader.
/// @param job     The reading of the file, which is over.
/// @return An HRESULT.
typedef uint32_t MakePlainTexture(uint8_t* loader, void* job);
static constexpr uint32_t MAKE_PLAIN_TEXTURE_RVA = 0x2af660;
#define MAKE_PLAIN_TEXTURE_START "40 55 53 41 57 48 8D 6C 24 F0 48 81 EC 10 01 00 00 48 8B 05"
static MakePlainTexture make_plain_texture_detour;
static MakePlainTexture* g_real_make_plain_texture;

/// Where the loader has the file as it was read: an object, whose third function gives its size and whose fifth its
/// bytes.
static constexpr size_t LOADER_FILE = 0x160;
static constexpr size_t FILE_SIZE_SLOT = 2;
static constexpr size_t FILE_BYTES_SLOT = 4;

/// The boxes: a part of their files' names, and by how many points they are known.
static constexpr char EVERSTAR_BOXES[] = "sky_skybox_everstargrove_";
static constexpr uint32_t GROVE_POINTS = 3993;
static constexpr uint32_t FIRE_POINTS = 2608;
static constexpr char CRYOPLEX_BOX[] = "sky_skybox_cryoplex_";
static constexpr uint32_t CRYOPLEX_POINTS = 1304;

/// Replacement for FUN_1402af660 (see MakePlainTexture): the largest size of a picture this knows is mended first.
/// The smaller ones are left alone: the sky is only drawn larger than its pictures are.
///
/// @param loader  Passed on.
/// @param job     Passed on.
/// @return What the game's function returns.
static uint32_t make_plain_texture_detour(uint8_t* loader, void* job) {
    /// Gives a file's size.
    ///
    /// @param file  The file.
    /// @return It, in bytes.
    typedef uint64_t FileSize(void* file);
    /// Gives a file's bytes.
    ///
    /// @param file  The file.
    /// @return Them.
    typedef uint8_t* FileBytes(void* file);
    uint8_t* file = wsmod_pointer_at(loader + LOADER_FILE);
    if (file) {
        void* const* functions = (void* const*)wsmod_pointer_at(file);
        FileSize* const size_of = (FileSize*)functions[FILE_SIZE_SLOT];
        FileBytes* const bytes_of = (FileBytes*)functions[FILE_BYTES_SLOT];
        uint8_t* pixels = wsmod_sky_picture(bytes_of(file), size_of(file));
        if (pixels) {
            wsmod_box_edges_picture(pixels);
            wsmod_log("sky_seams: a picture of Everstar Grove's sky mended at its edges");
        }
    }
    return g_real_make_plain_texture(loader, job);
}

/// Has a box use its pictures right out to their edges, if it is one this knows.
///
/// @param points  Its points.
static void change_box(const WSModModelPoints* points) {
    const bool known =
            points->count == GROVE_POINTS || points->count == FIRE_POINTS || points->count == CRYOPLEX_POINTS;
    if (!known || points->size != WSMOD_BOX_POINT_BYTES) {
        wsmod_log("sky_seams: a painted sky is not the model this knows, it stays as it is");
        return;
    }
    const size_t changed = wsmod_box_edges_points(points->bytes, points->count);
    wsmod_log("sky_seams: a painted sky uses its pictures out to their edges (%zu of %u points)", changed,
              points->count);
}

/// The pictures first: without them the points would show the edges' off colors more, not less.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches_pattern(MAKE_PLAIN_TEXTURE_RVA, MAKE_PLAIN_TEXTURE_START)) {
        wsmod_log("sky_seams: the code that makes textures is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(MAKE_PLAIN_TEXTURE_RVA, (void*)make_plain_texture_detour,
                            (void**)&g_real_make_plain_texture)) {
        wsmod_log("sky_seams: hook failed, nothing changed");
        return;
    }
    if (!wsmod_model_points_change(EVERSTAR_BOXES, change_box) ||
        !wsmod_model_points_change(CRYOPLEX_BOX, change_box)) {
        wsmod_log("sky_seams: not all of the painted skies are mended where their pictures meet");
        return;
    }
    wsmod_log(
            "sky_seams: the painted skies of Everstar Grove and the Cryo-Plex are whole where their pictures meet");
}

const WSModFeature wsmod_sky_seams_feature = {
        .name = "sky_seams",
        .enabled_by_default = true,
        .description =
        "# On by default. The skies of Everstar Grove, its burned area, and the Cryo-Plex are painted on a box\n"
        "# around you, and lines showed where its sides meet: clouds were cut and shifted along them. This has the\n"
        "# sides meet as painted.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
