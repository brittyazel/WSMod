# How `shadows` works

`shadows` makes the sun's shadows sharper, shows them further away, and lets them darken the sky's light too. The game
goes on drawing its own shadow map. The feature adds two finer maps of what is around the player, and works the shadow
out from all three with a filter of its own.

It is on by default. `wsmod\shadows_off` turns it off while the game runs. Ideas that were measured and dropped are in
[tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game does

- It draws one shadow map a frame, before the lighting: 16-bit depth, square, seen along the light. The ground it spans
  grows with its size: about 218 m at 4096 texels, which is 5 cm a texel, and half of that at 2048.
- Its lighting (`LightSunSkyPS`) looks a point up in the map nine times and fades the shadow out with the distance from
  the camera. Where that is gone follows from the map's size alone (`FUN_14025e8c0` writes it into the lighting's
  constants), so it goes by the game's shadow option (`lod.shadowMapSize`):

| Shadow map | The game's shadows end at |
|---|---|
| 4096 | 45 m |
| 2048 | 32 m |
| 1024 | 23 m |

- What stands in the shade of something far up, as under trees hundreds of meters tall, gets no shadow at all.
- Under each character it draws a soft dark disc, the blob shadow.
- The light comes from one direction, 45 degrees up, in every zone and at every hour.

## The three maps

| Map | Texels | Ground | A texel | What is in it | Drawn |
|---|---|---|---|---|---|
| the game's | by the game's option | 218 m at 4096 | 5 cm | all that is not in the characters' map alone | every second frame |
| the scenery's | 4096 | 80 m | 2 cm | the scenery and the characters farther off, up to some 25 m above the player | in the frames between |
| the characters' | 4096 | 26 m | 6 mm | the player and the characters near them | every frame |

The two around the player take 32 MB each. They follow the player in whole texels, so that a still shadow does not
shimmer (`close_up`), and fade out along their sides.

- **A character is in one map only if all of it fits.** The rays of the sun are parallel, so a character wholly in the
  window has all of its shadow there, wherever it lands, and is taken out of the game's map. One that is partly in the
  window is in both (`near_casters`).
- **The scenery's map is cut off above the player**, or the trees would hide all that is under them from the light. So
  that the cut does not show, a shadow fades out with the height of what casts it, and near the cut. The cut stays at
  its height until the player is more than 8 m from it: it moved with every jump once, and hard lines with it.
- **What stands in the shade** is given its shadow for as long as the scenery's map is drawn (`game/scene_view`).

- **What is far off casts a weaker shadow**, in the game's map. The game takes a thing out of it once it is as far away
  as the view distance. With a low moon a rock that floats 300 m up and 600 m away shaded all around the player, and a
  single step took that shadow away. So a shadow fades with how far over the ground what casts it is (its height times
  the light's slant), from four fifths of the view distance less how far shadows show, to nothing at that. It goes by the thing
  and the ground alone, so nothing changes as the player walks.

## Every second frame

The game's map is drawn in one frame and used again in the next (`shadow_reuse`, `reuse_rule`). It lies still in the
world, so shadows stay in place as the camera moves; only what moves itself has its shadow a frame late. In the frame
between, the game's own render runs for what is around the player alone: the characters into their map, all else into
the scenery's. Crisp shadows drawn every second frame showed twice as their characters ran, which is why the characters'
map is drawn every time.

The map is drawn anew at once when the camera turned by more than 20 degrees since, moved by more than a meter, or
changed its field of view, as at a cut to another view. After ten of those in a row it is used again once, for the
scenery's map.

A lift that goes down would lie in its own shadow in every second frame, as one of the two maps drawn in turn is always
a frame old. `sinking` keeps how high each large character was as each map was drawn (a lift is one to the game), and
the filter allows a map for as far as one that is in it has sunk since.

## Leaving out what does not show

What casts a shadow only past where shadows show, or only out of view, is left out of the game's map: `shadows` says how
far that is, and `pose_cull` leaves it out. While `godrays` is on, shadows show in the air up to 140 m away, but only from
8 m above the player's feet: past where those on the ground end, what stays is what casts one through air that high, in
view and near enough (`utils/shadow_reach`). With everything up to 140 m in the map, the crowd in Thayd cost 0.5 ms a
frame more. And what flies more than 15 m above the player is left out: a lone bird drew a streak of shade across the
sky.

The blob shadows are left out while the game draws its shadow map (`blob_draws`). With shadows turned off in the game's
options there is none, and they are drawn as ever.

## The filter

The game's lighting takes its shadow as a mix of its own lookup and a value from the G-buffer, by the distance, and does
not look the shadow up where only that value counts. So the shadow is worked out before such a draw and put into that
value, in a copy of the G-buffer's texture (`d3d11/lighting_gbuffer`, which `ssao` puts its part into as well), and the
draw gets constants that say that everything is far away (`shadow_lighting`). No shader of the game's is changed.

`shadow_filter` runs these passes (`shadow_filter.hlsl`):

1. `blocks_ps`: for each 4 x 4 pixels, whether each map leaves them all lit, shades them all, or neither. `settle_ps`
   carries what is neither a little further. About nine blocks in ten need no more.
2. `filter_ps`, for the rest: it looks for what casts the shadow, and averages over a disk that grows with the distance
   from it. So a shadow is sharp where it meets what casts it and softer further off, as the sun's own are.
3. `compose_ps`: puts the result into the copy, and averages out the pattern of the wide disks.

The darkest of the three maps counts. Each lookup allows for the slope of the surface, or steep faces would shade
themselves in stripes.

A shadow also takes a tenth of the sky's light, through the ambient-occlusion slot: fully only with `ssao` on, which has
the shaders that read it everywhere. In the game's map only what casts from within 3 m of the surface does so, or every
canopy and roof would dim the whole place; in the scenery's up to 14 m, fading out by 22; in the characters' at any
height. A character's takes a fifth where it stands in the shade, as there is no sun there for it to take.

## How far shadows show

`shadow_distance_m`, 70 by default, 45 to 90. It costs no texels, as the game's map covers more ground than the game
uses, and shadows are as sharp at any distance. But they end where the game's map does, and fade out over a tenth of it:

- at 4096, 96 m or more ahead of the camera, whichever way it looks (on a 21:9 screen);
- at 2048, 50 m (on a 16:9 screen), so more than that needs the game's largest map.

Beyond that the ground has the shade that the game has stored in it, made for its own light and never turned. With a sun
or moon that moves the two do not agree, and where one went over into the other in the last few meters a line in the
grass went along with the camera. So ours go over into it from 28 m to 70 m, at the default. The characters' do not: they
have no stored shade, and show as far as ever.

On water the game's own lookup stays: shadows on its surface end at the game's distance, and the characters near the
player cast none on it, only on the ground under it.

## What it costs, and what it saved

Measured in one city spot facing the crowd, with Wine and DXVK, as each part was made:

| | Frames a second |
|---|---|
| the blob shadows left out | 58.1 to 61.8 |
| what casts too far off to show left out | 61.8 to 66.3 |
| the map drawn every second frame | 68 to 73 (before the characters' map was drawn every frame) |
| both maps drawn in every frame instead of in turn | 69.0 to 62.2, so it is not done |

`debug_log_cost` in `diagnostics.ini` logs the time the graphics card takes for the game's shadow pass, the filter,
putting the shadow in, and the whole frame, and how often the map was used again.

## Files

| File | What it does |
|---|---|
| `shadows` | follows the game's shaders, targets, and draws, and hands each on |
| `shadow_pass` | the game's shadow pass, split between the maps: the order of it all |
| `near_maps` | the two maps around the player: where they lie, and when they can be used |
| `near_casters` | which characters go into which map |
| `near_draws` | drawing into them, on several threads for the scenery with `parallel_draws` |
| `close_up`, `pass_items`, `raster_states` | the arithmetic of a map's place; the game's list of draws; its states with our depth bias |
| `shadow_reuse`, `reuse_rule`, `sinking` | in which frames the map is used again, and what is allowed for then |
| `shadow_filter`, `shadow_filter.hlsl` | the passes, and when they have to run again |
| `shadow_lighting` | the lighting's constants with the game's lookup left out |
| `blob_draws` | the blob shadows |
| `shadow_switch`, `shadow_cost`, `options` | the off switch, the timing, the settings |
| `shadow_sizes.h` | the numbers the C code and the shaders share |

`game/scene_view`, `game/pass_run`, and `game/sky_light` in `src/platform/` hold the hooks this needs, and turn the
light when `skybox` moves the sun.

| Off switch (an empty file in the game folder) | What comes back |
|---|---|
| `wsmod\shadows_off` | the game's own shadows |
| `wsmod\reuse_shadow_map_off` | the game's map drawn every frame (and no scenery map) |
| `wsmod\skip_far_shadows_off` | what casts too far off to show |
| `wsmod\skip_blobs_off` | the blob shadows |

## Tests

`close_up`, `pass_items`, `reuse_rule`, `sinking`, and `options` have host tests. `tests/wine/shadow_pass` stands in for
the game and looks at who is drawn into which map and when the two are used; `tests/wine/shadow_filter` at what the
passes have bound; `tests/wine/blob_draws` at when the blobs are left out. How a shadow looks has no automated test.
