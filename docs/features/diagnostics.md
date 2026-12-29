# Diagnostics

Features for mapping the game's protocol and rendering, and for finding faults. All are off by default and none is
needed to play. Each has a section in `Client64/wsmod/diagnostics.ini`, where `enabled = yes` turns it on; the file is
read only when the game starts. The `debug_*` keys of the other features are in the same file and are described with
their feature in [settings.md](../settings.md).

**Look at what a log holds before you give it to anybody:** with `packet_log` or `event_tracer` on, `wsmod.log` can hold
what you and others write in the chat, and with `packet_log` your mail and the keys of your connections too.

## `stack_dump`

A diagnostic: while the game is hung, create an empty file `wsmod\dump_stacks` in the game folder and every thread's
call stack is written to `wsmod.log`.

## `event_tracer`

A diagnostic for mapping the protocol: every Lua event the game fires is written to `wsmod.log` with its arguments and
the number of the server message being handled when it fired. `log_messages = yes` also logs every server message;
`messages_only = yes` leaves out events that come from the interface or timers. The log can hold what others write in
the chat.

## `sender_tracer`

A diagnostic for mapping the protocol: every message the game sends to the server is written to `wsmod.log` with its
number and the address in the game's code it was sent from. `stack = yes` adds the whole call stack.

## `packet_log`

A diagnostic for mapping the protocol: hooks the game's packet decrypt and encrypt functions and writes each packet's
number, length, and first `dump_bytes` bytes, in the clear, to `wsmod.log` (`incoming`, `outgoing`, `limit` choose what
and how many; `full` lists numbers to show up to 65536 bytes of, `skip` lists numbers to leave out). The client's
bundle packet 0x038c is shown as the message inside it (`unwrap`). Each connection's key is written once (`log_keys`).
**The log then holds your chat, your mail, and those keys for all to read: do not give it to anybody.**

## `message_injector`

A diagnostic for testing the game's handling of one message: with `id` set, keeps a copy of the first message with
that number (its first `size` bytes, default 256, 16 to 4096) and writes its bytes to `wsmod.log`; with `deliver =
yes` it hands the game that copy again after `delay_seconds`, `count` times, optionally with `patch` edits
(`0x10=2a000000`). A copy that points at other data can crash the game, the log says which words look like pointers.

## `frame_probe`

A diagnostic for mapping the game's rendering: while in the game, create an empty file `wsmod\capture_frame` in the
game folder and the next `frames` frames (default 1, up to 8) are written to `wsmod.log`, one line per pass: its
shaders, render targets, textures read, viewport, blending, and depth.

`python3 tools/frame_map.py wsmod.log` names the shaders, using the game's extracted `.sho` files. `detail = yes` also
logs, for the first draw of each pass, every texture and sampler its pixel shader reads: size, format, the mips the
view shows, filter, anisotropy, and LOD bias.

## `light_probe`

A diagnostic for finding out why the game's light looks as it does: every `every_seconds` (default 10, 1 to 600), and
when an empty file `wsmod\light_snapshot` is created in the game folder, one frame's lighting is written to
`wsmod.log`: the sun's color, direction, and strength next to the sky's, a few lamps, the last color pass, the
constants behind them, and how long the graphics card took for each part. The picture is not changed. With
`wsmod\ssao_off` and `wsmod\shadows_off` there, the times are the game's own.

## `time_of_day`

A diagnostic: day or night on demand, to look at the lighting.

While the file `wsmod\time_of_day.txt` is there, the world stands at the time in it: `day` (noon), `night` (midnight),
`22`, or `22:30`; or a day runs from it: `5:00 120` starts at five and takes 120 seconds for a whole day. Delete it and
the clock goes on where it would be by now.

Only what you see changes; the server is told nothing.
