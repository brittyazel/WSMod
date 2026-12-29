# How `pose_cull` works

The game works out the pose of a character bone by bone, which is some of the dearest work it does in a crowd. Much of
that, and of what hangs on it, is for characters and things that nothing on the screen will show. `pose_cull` leaves it
out.

It is on by default. It has five parts, each with an off switch and each installed by itself: where the game's code is
not the build this knows (16042), that part is left out. Ideas that were measured and dropped are in
[tried-and-dropped.md](../research/tried-and-dropped.md).

**No pose is ever shown out of date.** The game works out the pose of every character it lists for a view, after the
camera is set. What is left out here is left out until then.

## How far away a character is

In its update of each character (`FUN_140467990`) the game picks how detailed the textures are to be by the distance
from the camera. For many characters it measures to one of two bones. If nothing drew the character since the last frame,
looking the bone up works out the whole pose, on the main thread, for that one number.

`distance_poses` answers "no" where the game asks whether the model has the bone (`FUN_1402fb070`, two calls), if
looking it up would work out the pose. The game then measures to the character's middle, as it does for those without
the bone. One that is up to date is measured as ever, so a face close up keeps its detail.

## Characters out of view

`unseen_characters` works on two lists of the game's (`game/character_list`).

**The shadow map's.** It covers far more ground than the camera sees. The light has one direction for a map, so where a
shadow can fall is known (`utils/shadow_reach`): a character whose box, and the space its shadow falls through, are out
of view or farther off than shadows show, is taken off the list. The game also queues the characters whose reach the
player is in, seen or not (`FUN_140356a30`); there the ones just taken off are left out too.

**The camera's.** The game lists characters by a box with room for all their animations, 20 m across for a man. One
whose own box is beside the view is taken off.

This part needs the first: without it the distance to a character left out would bring its pose back, on the main
thread.

## Shadows of things

`unseen_props` does the same with the scenery in the shadow map, where the game asks whether a thing's box is in its
view (`game/scene_view`). Ground tiles are left in: leaving them out gained nothing.

## Faces far off

For each character drawn the game works out a second small model and carries its 83 values over to the first
(`FUN_1401e3e40`): the shape of the face, the eyes' turns, blinks. `far_faces` has that done every 500 ms for a
character more than 40 m from the camera. This is not work that cannot show, but work nobody will notice.

`face_turns` keeps when each was done last. One seen for the first time gets its face at once, and a crowd seen at once
does not come due at once. The characters in the game's windows are left alone.

## The ground under a character

Most skeletons have a bone that follows the ground, and with every pose the game asks how high the ground is there
(`FUN_14036d040`). It remembers answers by the exact place, and a bone never comes back to the same one to the last bit.

`ground_heights` keeps the answers to the poses' questions by the place to 2 cm, and 5 cm of height, for 1 to 1.5
seconds (`ground_memory`, without a lock). About 95 of 100 are found there. Giving the game's own memory a rounded place
would be less code, but the ground asked for is the one *below*: a height rounded down passes the floor one stands on.

## What it gives

Measured in Thayd on 2026-12-28 with Wine and DXVK at 3440x1440, a Radeon RX 7900 XT and eight cores. The switches were
turned every 3.5 seconds, five times each, standing still. Milliseconds a frame each part saves, and the frame rate
without it:

| | Facing a crowd (84.4 FPS with all) | The crowd behind the camera (143.8) |
|---|---|---|
| distances | 2.7 ms, 68.7 FPS | 3.1 ms, 99.7 FPS |
| characters out of view | 1.0 ms, 77.9 | 1.2 ms, 122.5 |
| faces far off | 0.6 ms, 80.1 | nothing |
| the ground | 0.4 ms, 81.8 | nothing |
| shadows of things | 0.1 ms, 82.6 of 83.4 | 0.1 ms, 136.1 of 138.0 |

One slow stretch in the second view, over three of the measurements, is left out of the figures for characters, faces,
and the ground.

`debug_log_cost` in `diagnostics.ini` logs every 10 seconds how much each part left out.

## Files

| File | What it does | Off switch (an empty file in the game folder) |
|---|---|---|
| `pose_cull` | installs the parts; once a frame looks at the switches and logs | |
| `distance_poses`, `game_model` | the distance to a character | `wsmod\skip_distance_poses_off` |
| `unseen_characters`, `model_set` | characters out of view | `wsmod\skip_unseen_off` |
| `unseen_props` | shadows of things | `wsmod\skip_unseen_shadows_off` |
| `far_faces`, `face_turns` | faces far off | `wsmod\skip_far_faces_off` |
| `ground_heights`, `ground_memory` | the ground under a character | `wsmod\reuse_ground_off` |
| `options` | the settings | |

What is hidden behind something is [`occlusion_cull`](occlusion-cull.md)'s.

## Tests

`face_turns`, `ground_memory`, `model_set`, and `options` have host tests. `tests/wine/pose_cull` runs all five parts
and their switches on stand-ins for the game, through call instructions like the game's own.
