/*
 * mod_loader.h - loading mod DLLs
 *
 * Loads every mod DLL from <game folder>\wsmod\mods and hands each the WsModApi table.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_MOD_LOADER_H
#define WSMOD_MOD_LOADER_H

#include <stddef.h>

/* Loads every *.dll in wsmod\mods (alphabetical order) and calls its WsModInit.
 * Returns how many initialised successfully. A missing folder is not an error. */
size_t wsmod_mods_load_all(void);

#endif
