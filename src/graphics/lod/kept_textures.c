// kept_textures.c - see kept_textures.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kept_textures.h"

#include "model_kind.h"

#include "../../platform/game/game_file.h"
#include "../../platform/game/picture_file.h"

#include <windows.h>

#include <stdlib.h>
#include <string.h>

/// How large a texture is, as it is read.
static constexpr size_t TEXTURE_BYTES = (size_t)WSMOD_MODEL_TEXTURE_SIDE * WSMOD_MODEL_TEXTURE_SIDE * 4;

/// What every byte is of one that cannot be read: plain gray.
static constexpr uint8_t GRAY = 128;

/// A texture as it was read.
typedef struct {
    uint16_t name[WSMOD_MODEL_NAME_MAX];
    uint8_t* pixels; ///< nullptr: there is nothing here.
    bool readable; ///< It could be read; else the pixels are gray.
    uint32_t used; ///< When it last was.
    bool reading; ///< A thread is at it: only that one touches the pixels.
} Kept;

static SRWLOCK g_lock = SRWLOCK_INIT; ///< Of the three below.
static CONDITION_VARIABLE g_read = CONDITION_VARIABLE_INIT; ///< Woken when one was read.
/// There are over 700 around a place, and what is far apart shares some: with 16 each was read three times. They take
/// 64 MB until all is read.
static Kept g_kept[256];
static uint32_t g_reads;

/// Finds a texture among those kept. The lock is held.
///
/// @param name  Its file's name.
/// @return It, or nullptr.
static Kept* find(const uint16_t* name) {
    for (size_t i = 0; i < sizeof g_kept / sizeof g_kept[0]; i++) {
        if (g_kept[i].pixels && _wcsicmp((const wchar_t*)g_kept[i].name, (const wchar_t*)name) == 0) {
            return &g_kept[i];
        }
    }
    return nullptr;
}

/// Finds the place for another: an empty one, or of those no thread is at the one longest not used. The lock is held.
///
/// @return It, with room for the pixels, or nullptr if there is none.
static Kept* find_room() {
    Kept* oldest = nullptr;
    for (size_t i = 0; i < sizeof g_kept / sizeof g_kept[0]; i++) {
        Kept* kept = &g_kept[i];
        if (!kept->pixels) {
            kept->pixels = malloc(TEXTURE_BYTES);
            return kept->pixels ? kept : nullptr;
        }
        if (!kept->reading && (!oldest || kept->used < oldest->used)) {
            oldest = kept;
        }
    }
    return oldest;
}

/// Kept, or read in place of another.
uint8_t* wsmod_kept_texture(const uint16_t* name, bool* read) {
    uint8_t* pixels = malloc(TEXTURE_BYTES);
    if (!pixels) {
        return nullptr;
    }
    AcquireSRWLockExclusive(&g_lock);
    Kept* kept = find(name);
    while (kept && kept->reading) {
        SleepConditionVariableSRW(&g_read, &g_lock, INFINITE, 0);
        kept = find(name);
    }
    if (!kept) {
        kept = find_room();
        if (!kept) {
            ReleaseSRWLockExclusive(&g_lock);
            free(pixels);
            return nullptr;
        }
        wcsncpy((wchar_t*)kept->name, (const wchar_t*)name, WSMOD_MODEL_NAME_MAX - 1);
        kept->reading = true;
        ReleaseSRWLockExclusive(&g_lock);
        memset(kept->pixels, GRAY, TEXTURE_BYTES);
        const WSModGameFile file = wsmod_game_file_open(name);
        kept->readable = wsmod_picture_file_read(&file, WSMOD_MODEL_TEXTURE_SIDE, kept->pixels); // else it stays gray
        wsmod_game_file_close(&file);
        AcquireSRWLockExclusive(&g_lock);
        kept->reading = false;
        WakeAllConditionVariable(&g_read);
    }
    g_reads++;
    kept->used = g_reads;
    memcpy(pixels, kept->pixels, TEXTURE_BYTES);
    *read = kept->readable;
    ReleaseSRWLockExclusive(&g_lock);
    return pixels;
}

/// All that no thread is at.
void wsmod_kept_textures_forget() {
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < sizeof g_kept / sizeof g_kept[0]; i++) {
        if (!g_kept[i].reading) {
            free(g_kept[i].pixels);
            g_kept[i].pixels = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}
