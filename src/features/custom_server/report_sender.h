// report_sender - an error the game finds is reported without the game standing still for a dump and the sending
//
// The game writes a report of an error it finds (FUN_140192440), and sends it before it goes on: nothing is drawn until
// the server has it all and has answered. A unit with a look that the client does not have, say, made it stand still for
// 0.9 s on a fast connection: 0.45 s for a dump of its memory, 0.35 s for the sending. Now the game only puts together
// what is sent, and a thread sends it. The dump is left out, its file stays empty: the report's text says what the game
// found and where, with the calls that led there, and the log is with it.
//
// A crash is reported as before, with its dump, and the game waits until it is sent: it ends right after.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_REPORT_SENDER_H
#define WSMOD_CUSTOM_SERVER_REPORT_SENDER_H

/// Call once the game's code is there, after wsmod_request_limit_install. If it cannot be, that is logged and the game
/// makes and sends its reports as it did.
///
/// @param dump_errors  Leave the dump in the reports of errors too.
void wsmod_report_sender_install(bool dump_errors);

#endif
