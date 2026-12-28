// map_squares - the game's map files of the land around the player, read once for all who want something of them
//
// A map is made of squares of 512 m, each with a file of its own of some megabytes: the ground, and what stands on it.
// Those around the player are read, the nearest first. Each reader has a thread of its own that hands it one square
// after the other, helpers open the next files meanwhile, and what the readers make of a square is handed back to them
// on the thread that renders, a square a frame, or several while a loading screen is up. Features do not
// know of each other's.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_MAP_SQUARES_H
#define WSMOD_GAME_MAP_SQUARES_H

#include "land_squares.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stddef.h>
#include <stdint.h>

/// How many readers there can be.
constexpr size_t WSMOD_MOST_SQUARE_READERS = 4;

/// Someone who reads the squares.
typedef struct {
    /// Runs once on the thread that renders, before any square is read: makes what it needs.
    ///
    /// @param context  The game's immediate context.
    /// @return False if it cannot: it is not asked again.
    bool (*start)(ID3D11DeviceContext* context);
    /// Runs on the reader's own thread, for each square that has a file, on one after the other.
    ///
    /// @param file    The file.
    /// @param size    Its size in bytes.
    /// @param square  Which square it is.
    /// @return What it makes of it, for put; nullptr: nothing.
    void* (*read)(const void* file, size_t size, WSModSquare square);
    /// Runs on that thread or the one that renders instead of put, if the square is not wanted any more.
    ///
    /// @param made  What read returned; never nullptr.
    void (*drop)(void* made);
    /// Runs on the thread that renders: the square is there from now on. If it was read again
    /// (wsmod_map_squares_read_again) what was made of it before still is, and this takes its place.
    ///
    /// @param place   Its place, below WSMOD_SQUARES (wsmod_square_place).
    /// @param square  Which it is.
    /// @param made    What read returned; never nullptr. It is the reader's to free.
    void (*put)(size_t place, WSModSquare square, void* made);
    /// Runs on the thread that renders: there is no square in a place any more. Also for one that was never put.
    ///
    /// @param place  The place.
    void (*clear)(size_t place);
    /// Goes on with one thing that read left for later. Runs on helpers at any time, also while read does, and on the
    /// threads that read while no square waits: on several at once. Can be nullptr.
    ///
    /// @return False if there was nothing to do.
    bool (*read_more)();
    /// Runs on the reader's own thread when no square waits and read_more had nothing to do, before it waits. The
    /// helpers can still be at something. Can be nullptr.
    void (*rest)();
} WSModSquareReader;

/// Call from a feature's apply to have the squares read for it.
///
/// @param reader  What it does; kept.
/// @return False if there are too many (logged).
[[nodiscard]] bool wsmod_map_squares_read_for(const WSModSquareReader* reader);

/// Call on any thread, once a reader's start has run, when there is something for read_more to do.
void wsmod_map_squares_more();

/// Call on the thread that renders to have a reader read every square again, as it would make something else of them
/// now. Those that are there stay until each is put anew; for one of which it makes nothing now, clear runs.
///
/// @param reader  It.
void wsmod_map_squares_read_again(const WSModSquareReader* reader);

/// Call from a feature's apply to have more threads help with read_more. A few do at any time; the others only while a
/// loading screen is up (wsmod_map_squares_hurry), as while the game is played they would take the time of its own.
///
/// @param threads  How many there are to be, the readers' own counted; not fewer than without this.
void wsmod_map_squares_threads(uint32_t threads);

/// Call in each frame in which all are to help, from a loading screen. Several squares a frame are handed out then.
void wsmod_map_squares_hurry();

/// Which squares are there.
typedef struct {
    bool known; ///< It is known where the scene is seen from, and it has a map with far land.
    bool in_reach; ///< All that are within WSMOD_LAND_END_M.
    bool all; ///< All around.
    uint32_t map; ///< Counts the maps.
    const uint16_t* name; ///< The map's.
} WSModSquaresThere;

/// Call at the end of each frame, on the thread that renders, while the player's character is in the world: has the
/// squares around where the scene is seen from read, and hands out one that was, or several
/// (wsmod_map_squares_hurry). At the first call it starts the readers, and the threads.
///
/// @param context  The game's immediate context.
/// @param scene    The world's scene; nullptr while there is none.
void wsmod_map_squares_update(ID3D11DeviceContext* context, const uint8_t* scene);

/// Call instead when the player is not in the world: nothing more is read, and nothing is there, until the next update.
void wsmod_map_squares_pause();

/// Call to learn which are there, as of the last update.
///
/// @return That.
[[nodiscard]] WSModSquaresThere wsmod_map_squares_there();

#endif
