# How `occlusion_cull` works

The game leaves out what is outside the camera's view, and what is small on the screen. It does not look whether a
thing is behind another: a city behind a wall is drawn. `occlusion_cull` has it leave out what is hidden too.

It is on by default. `wsmod\occlusion_cull_off` turns it off while the game runs. Ideas that were measured and dropped
are in [tried-and-dropped.md](../research/tried-and-dropped.md).

## The idea

The depth buffer of a frame says how far off the nearest thing is at each pixel. Shrunk to a small grid and read back,
it tells of the next frames what stands in front. A thing whose box is wholly farther than what is drawn in front of it
cannot be seen.

Such a thing is answered "not in view" where the game asks whether its box is in the camera's view. That is a state the
game knows: the thing is as one behind the player's back. Its shadow stays, as the shadow map has a list of its own.

**Every doubt counts as seen**: no depth yet or too old, the sky or an unknown place anywhere in front of the box, a
box that reaches the camera.

## A frame

1. **The map** (`occlusion_map`). As the game's render for the camera begins (`FUN_14035fc90`), the newest grid that
   has come back is turned into a map for the camera of now.
2. **The questions.** While the game lists and draws, the boxes it finds in view are held against the map.
3. **The capture** (`depth_readback`). Once the opaque world is drawn, and before glass, water, and light
   (`game/render_stage`), the depth buffer is copied, shrunk, and sent back for a later frame.

The grid is one to three frames old when it is used. It is never waited for.

## The depth buffer

The game's renderer keeps what it draws into, and is asked for it (`scene_depth`). Watching what is bound on the
immediate context does not do: where `parallel_draws` records every draw of the pass, nothing is bound there in time.

`reduce_cs` (`occlusion_cull.hlsl`) shrinks it to at most 192x112 cells, the nearest and the farthest depth of each. The
copy takes about 0.03 ms of the graphics card and the shrinking 0.07, at 3440x1440.

## The map

- Each cell's farthest point is put back in front of the camera that drew it, and taken to the camera of now. How that
  goes is worked out once, in double precision, from the two cameras; the cells then go four at a time in floats. The
  world's coordinates run to thousands of meters and the near plane is at 0.1 m, so floats must not go through them.
- A cell of the map keeps the farthest point that lands in it. Where none lands, nothing is hidden.
- Each cell then takes the farthest of the 3x3 around it, so that a gap or an edge hides nothing beside it.
- Levels, each half as large as the one before, let a box of any size be looked up in four cells at most.

A box is hidden if its nearest corner is farther than the farthest of its cells by 2% and half a meter. The map takes
0.07 ms of the main thread, and a box about 30 ns.

A grid older than 200 ms, or of another scene, is not used (`grid_age`). The camera's movement is worked out, so only
what moves in the world speaks against an old one, and that goes by time. When none is good for 5 seconds the log says
so: nothing looks wrong then, as everything is drawn.

## What is asked

`FUN_14035bdf0` tells whether a box is in a scene's view. `game/scene_view` owns the hook on it, and says where a call
came from. Four calls count:

| What | Listed by | Call returns to |
|---|---|---|
| scenery (props) | `FUN_1403640d0` | `0x3642bc` |
| rooms of buildings | `FUN_14035ac20` | `0x35ad52` |
| terrain tiles | `FUN_1403613f0` | `0x361740` |
| the game's far land | `FUN_140362750` | `0x362c7e` |

`distance_render` and `lod` ask of what they draw themselves (`wsmod_scene_view_box_hidden`).

**Props.** One left out is still noted as kept in this frame (`+0x46c`), as the game does with those in view: things
ask that, and icons over things vanished while the thing was hidden.

**Buildings** (`hidden_rooms`). The game lists a building as rooms, its outside among them. For each room listed the
scenery's list has the room's part of the building drawn, and puts the building's own prop back without a test. So
leaving out the prop did nothing; the room is left out, if its box and its building's are both hidden. Indoors the game
lists only the rooms it sees through doorways, and does not ask.

**Characters** (`hidden_characters`) are listed apart, by a job whose list is gone through when it is done. Their box is
the body's own with 2.5 m around it (`game/character_list`). One left out is *not* noted as drawn: the game would work
out its face, and its whole pose for the place of its name plate.

## What it gives

Measured in Thayd on 2026-12-28 with Wine and DXVK at 3440x1440, a Radeon RX 7900 XT and eight cores. The switches were
turned every 3.5 seconds, five times each, standing still:

| | Everything on | Characters drawn | All of it off | Hidden, of what is in view |
|---|---|---|---|---|
| facing a crowd | 83.4 FPS | 82.5 | 79.4 | 18 of 276 characters, 22% of the props |
| the crowd behind the camera | 138.0 | 127.9 | 118.6 | 34 of 71, 51% |
| facing a wall, the crowd behind it | 167.5 | 110.5 | 83.9 | 264 of 266, 98% |

Leaving out buildings, measured by itself: 165.2 to 169.0 FPS facing that wall, nothing measurable facing the crowd, and
nothing to leave out inside a ship.

`debug_log_counts` in `diagnostics.ini` logs every 10 seconds how much was in view and hidden, how old the depth was,
and what the map took. `debug_count_only` counts and leaves out nothing.

## What belongs elsewhere

Characters beside the view, and characters and props whose shadows cannot show, need no depth: `pose_cull` leaves them
out.

## Files

| File | What it does |
|---|---|
| `occlusion_cull` | the hooks, the frame, the questions, and the log |
| `scene_depth` | the depth buffer, from the renderer |
| `depth_readback`, `occlusion_cull.hlsl` | the copy, the shrinking, and the way back |
| `grid_age` | how old a grid may be, and the word in the log |
| `occlusion_map` | the map and the test of a box |
| `hidden_rooms`, `hidden_characters` | the buildings and the characters |
| `options` | the settings |

| Off switch (an empty file in the game folder) | What is drawn though it is hidden |
|---|---|
| `wsmod\occlusion_cull_off` | everything |
| `wsmod\hide_rooms_off` | buildings |
| `wsmod\hide_characters_off` | characters |

## Tests

`occlusion_map` is held against a map worked out the plain way, and its fast test of a box against a plain one;
`grid_age` and `options` have host tests too. Under Wine, `tests/wine/occlusion_cull` renders frames through the whole
feature on stand-ins for the game and Direct3D, `tests/wine/scene_depth` asks a stand-in renderer, and
`tests/wine/scene_view` has the characters and rooms. The shader has no test.
