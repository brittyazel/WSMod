/*
 * textutil.h - string helpers for the parsers
 *
 * Tiny helpers shared by the text-file parsers (manifest, server config). Pure C.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_TEXTUTIL_H
#define WSMOD_TEXTUTIL_H

/* Trims leading and trailing whitespace in place; returns the first kept character. */
char *wsmod_trim(char *text);

/* Cuts the line at the first '#' or ';' (comment start). */
void wsmod_strip_comment(char *line);

#endif
