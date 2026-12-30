// report_sender - an error the game finds is reported without the game standing still for the sending
//
// The game writes a report of an error it finds (FUN_140192440), and sends it before it goes on: nothing is drawn until
// the server has it all and has answered. It is for a unit with a look that the client does not have, say, and took
// 0.35 s of a freeze of 0.9 s on a fast connection (the rest is the writing). Now the game only puts together what is
// sent, and a thread sends it.
//
// A crash is reported as before, as the game ends right after it: it has to wait for that one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_REPORT_SENDER_H
#define WSMOD_CUSTOM_SERVER_REPORT_SENDER_H

/// Call once the game's code is there, after wsmod_request_limit_install. If it cannot be, that is logged and the game
/// sends its reports itself.
void wsmod_report_sender_install();

#endif
