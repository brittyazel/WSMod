# How `godrays` works

`godrays` draws beams of sunlight in the air, where the sun comes through trees or past buildings. The game's air is
empty: sunlight comes through a canopy without a trace but on the ground.

It is on by default. `wsmod\godrays_off` turns it off while the game runs. Other ways to draw them that were tried are
in [tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game has

- **A shadow map** that says what the sun reaches. With it the lighting darkens the ground; it says as much about the
  air above.
- **Light shafts of its own** (`LightShaftPS`), drawn only when the camera is under water. They do not read the shadow
  map, but draw waves that scroll. `godrays` draws nothing there.

## When

1. **At the first lighting draw of a frame that reads the shadow map** and lights the whole picture, the beams are
   worked out. All they need is bound then: the depth, the map, the camera, and the sun. The water's and the portraits'
   lighting is passed over.
2. **Right before the finished light is first read**, by the glow's first step or the last color pass, they are added to
   it. Grass and see-through things are drawn after the lighting, and would cover beams that were added earlier.

The feature listens before `shadows` and `lighting`, so it finds the lighting as the game made it. The draws are told by
their shaders: one that compares with a shadow map, or the checksums in `game/picture_shaders`.

## The passes

In `godrays.hlsl`, in this order:

| Pass | Size | What it does |
|---|---|---|
| `march_ps` | half | looks at 48 places along the line of sight, up to 140 m, for how much of the air is sunlit |
| `blur_ps` | half | averages 4 by 4 pixels, which takes out the pattern of the first |
| `shrink_ps` | a sixteenth | makes a small copy: how much air there is, and how much of it is sunlit |
| `along_ps` | half | averages along the beams, so that their edges stay sharp |
| `across_ps`, `down_ps` | a sixteenth | soften the small copy: how sunlit the air is all around |
| `color_ps` | full | makes the light from the difference |
| `add_ps` | full | adds it to the picture |

`march_ps` starts a little further along for each of 16 pixels in a 4 by 4 pattern, so together they look at 16 times as
many places. The game has nothing that would smooth grain over time, so none may be left in a frame.

## What shows

**The difference to the air around.** All sunlit air drawn as light washed the whole view out. So a place gets light
only where its air is sunnier than that around it, both by the share of the air that is sunlit and by how much air it
is; and a little, 15%, where there is shade around. Open places stay clear, and nothing gets darker.

**Toward the sun only.** Beams are there in full up to 32 degrees from the sun, and gone at 84. Seen from the side they
were random bright streaks. Where the sun is comes from the shadow map itself, the direction in which a place in it
stays the same: the light on things can come from another side, and in some zones from behind.

**High up only.** There are none up to 8 m above the player's feet, and all of them from 26 m on. Among people and
things they were in the way. The player's height is followed slowly, so that beams do not bob with a jump.

**In the light's color and strength**, with a quarter of the color taken out. Weak light gives less than its share: a
moon's beams in proportion looked too strong to be real.

**Not from a low light.** With `skybox` the sun and moon rise and set. Beams are there in full while the light stands 38
degrees high or more, and not at all below 27, where they lay across the picture. `skybox` also makes a higher light
weaker, for the ground's sake; air has no slope, so the beams go by the light as the game had it.

## With the other features

- They need the game's own shadows: without a shadow map there are none.
- `skybox` turns the shadow map to its sun and moon only if `godrays` or `shadows` follow it (`game/sky_light`).
- `occlusion_cull` and `pose_cull` leave things out of the shadow map that cast no shadow in view. They are told how far
  shadows show in the air (`game/scene_view`), so what casts a beam's edge stays in the map. That goes only for what
  shades air higher than 8 m above the feet, within 140 m, and in view.

**Under clouds** beams are weaker by as much as the ground is: up to 60% (`under_clouds` in `godrays.hlsl`). The game's
lighting reads how much cloud is over a place from the sky's cube picture, which is bound at its draw with all that is
needed to look it up. It is asked once a pixel, for the middle of the air that is looked at: clouds are far larger than
that.

## What it does not do

What flies more than 15 m above the player leaves no streak of shade: `shadows` leaves it out of the map while beams
show, as a lone bird drew a streak across the sky.

If the map covers little ground (with the game's shadows on a low setting), air outside of it counts as sunlit. Beams
get weaker then. Ending them at the map's edge looked worse.

## What it costs

0.25 to 0.4 ms of the graphics card's time a frame at 3440x1440 on a Radeon RX 7900 XT with Wine and DXVK.
`debug_log_cost` in `diagnostics.ini` logs it.

On the processor what costs is the shadow map, which has to keep more things. In a crowd in Thayd that was 0.7 ms a
frame at first. Since only what shades high air is kept, it is about 0.2 ms: 89.5 FPS, against 91.0 without beams
(2026-12-28).

## Settings

It has none but `enabled`. How beams look is fixed in `options.c`. With `debug_tune = yes` in `diagnostics.ini` other
values are read from `wsmod\godrays_tune.txt` while the game runs.

## Files

| File | What it does |
|---|---|
| `godrays` | finds the draws at which beams are worked out and added, and by what light |
| `beam_passes`, `godrays.hlsl` | the passes |
| `beam_height` | how strong beams are by the light's height, and following the player's |
| `beam_sizes` | the sizes of the pictures, for the C code and the shaders |
| `options` | the look, and the debugging keys |

## Tests

`beam_height` and `options` have host tests. `tests/wine/godrays` checks when there are beams and by what light, and
`tests/wine/beam_passes` what each pass reads and draws into, both on stand-ins. The shaders, and how beams look, have
no automated test.
