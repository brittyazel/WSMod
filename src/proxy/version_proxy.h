/*
 * version_proxy - makes our DLL a transparent stand-in for the system VERSION.dll.
 *
 * The game imports three VERSION.dll functions, so dropping a DLL of that name in the
 * game folder gets it loaded first. Every export forwards to the real system DLL,
 * which is loaded by full path (it can never resolve back to us).
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_VERSION_PROXY_H
#define WSMOD_VERSION_PROXY_H

#include <stdbool.h>

/* Loads the real VERSION.dll and resolves its functions. False if it cannot be loaded. */
bool wsmod_version_proxy_init(void);

#endif
