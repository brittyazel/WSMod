/* mod_loader - loads mod DLLs from <game folder>\wsmod\mods and hands them the WsModApi. */
#ifndef WSMOD_MOD_LOADER_H
#define WSMOD_MOD_LOADER_H

#include <stddef.h>

/* Loads every *.dll in wsmod\mods (alphabetical order) and calls its WsModInit.
 * Returns how many initialised successfully. A missing folder is not an error. */
size_t wsmod_mods_load_all(void);

#endif
