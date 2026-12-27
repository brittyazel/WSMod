// plant_layout - where the job that grows a square's plants keeps what (build 16042)
//
// What more than one part of the feature goes by; what only one does is there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_PLANT_LAYOUT_H
#define WSMOD_FOLIAGE_PLANT_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

/// A square has four ground textures with four sets of plants each, and a set up to six plants.
constexpr size_t WSMOD_SQUARE_LAYERS = 4;
constexpr size_t WSMOD_SETS_PER_LAYER = 4;
constexpr size_t WSMOD_PLANTS_PER_SET = 6;
constexpr size_t WSMOD_SQUARE_SETS = WSMOD_SQUARE_LAYERS * WSMOD_SETS_PER_LAYER;
constexpr size_t WSMOD_SQUARE_PLANTS = WSMOD_SQUARE_SETS * WSMOD_PLANTS_PER_SET;
/// Where a square has the pointers to its plant sets, each texture's together.
constexpr size_t WSMOD_SQUARE_SET_LIST = 0x200;
/// Where a square has its job's result (a pointer).
constexpr size_t WSMOD_SQUARE_RESULT = 0x370;

/// Where the result has its placed plants (a pointer) and how many there are.
constexpr size_t WSMOD_RESULT_PLACED = 0x68;
constexpr size_t WSMOD_RESULT_PLACED_COUNT = 0x70;
/// Where it has the pointers to the plants of each of the square's sets, and how far one set's are from the next's.
constexpr size_t WSMOD_RESULT_SET_PLANTS = 0x120;
constexpr size_t WSMOD_RESULT_SET_SIZE = 0x40;
/// A placed plant: its size in bytes, its position, the direction of its up, its scale, its turn, and its plant.
constexpr size_t WSMOD_PLACED_SIZE = 0x80;
constexpr size_t WSMOD_PLACED_POSITION = 0x10;
constexpr size_t WSMOD_PLACED_UP = 0x20;
constexpr size_t WSMOD_PLACED_SCALE = 0x64;
constexpr size_t WSMOD_PLACED_TURN = 0x68;
constexpr size_t WSMOD_PLACED_PLANT = 0x70;

/// Where a plant has its model's data (game/model_layout goes on from there).
constexpr size_t WSMOD_PLANT_FILE = 0x50;
/// Where a plant has its flags, and the one of a plant that stands square to the ground: the job uses the up of its
/// record.
constexpr size_t WSMOD_PLANT_FLAGS = 0x24;
constexpr uint32_t WSMOD_PLANT_FOLLOWS_GROUND = 2;

#endif
