# How `ssao` works

`ssao` darkens creases, corners, and the ground under things (screen-space ambient occlusion), which the game's lighting
leaves as bright as open surfaces. The feature works out for every pixel how hidden it is, from the picture's depth, and
has the game's own lighting take it into account.

It is on by default. `wsmod\ssao_off` turns it off while the game runs. Ideas that were measured and dropped are in
[tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game does

- It draws the scene's depth and surfaces into a G-buffer, then lights it: `FillPS` marks a light's volume in the
  stencil, `LightSunSkyPS` adds the sun and the sky, `LightPS` the lamps. Fog, water, particles, and the interface come
  after.
- Grass and shrubs are drawn into the G-buffer after that, and the scene is lit a second time with them, into another
  picture, of which only the plants are laid over the first (`CompositePS`).
- `LightSunSkyPS` reads the alpha of one G-buffer texture, the one with the normals, as an ambient occlusion, and
  multiplies the sky's light by it, and only that. Its shaders come in pairs, of which only the odd one does so.
- The same alpha says how far each plant has faded out, when the plants are laid over the scene.

## A round

A round is the game's lighting draws into one picture through one viewport (`rounds`). It ends at the first draw that is
something else, but for one that cannot change the picture, such as a mark in the stencil. A frame has two: the
scene's, and that with the plants.

Only a round that covers its whole picture and reads the depth buffer lights the scene. Character portraits go through
a small viewport, and the water is lit from a depth of its own: both are left alone. This is decided at a round's first
`LightSunSkyPS` draw, the first that really has the depth and the normals bound.

At that draw, before it is made:

1. The picture is copied as it is (`lit_copy`), for the round's end.
2. The occlusion is worked out (`assao`) from what the draw has bound, the camera's constants included. If the round
   before had the same depth and normals, that one's is used again.
3. It is put into the alpha of a copy of the G-buffer texture (`d3d11/lighting_gbuffer`, which `shadows` puts its shadow
   into as well). The game's own texture is never written: with the occlusion in it, grass was see-through.

Each `LightSunSkyPS` draw of the round then gets the copy, and the odd shader of its pair (`sky_variants`): the game's
own, or one made from the bytecode that follows the even one in the game's copy of the shader file.

## The sun's and the lamps' light

The sky's light is a small part of a sunlit scene. So the rest gets a fifth of the occlusion too
(`WSMOD_SSAO_DIRECT_LIGHT_PERCENT`). When the round ends, the light it added is multiplied by

    m = 1 - 0.2 * (1 - occlusion)          (1 is open)

and what was in the picture before, such as the sky, is kept from the copy. As that takes from the sky's light as well,
the alpha gets occlusion / m, and the sky's light comes out at the occlusion in the end.

**What glows by itself is left as it is.** The game adds a lamp's or a sign's own glow in the same draw as the sky's light,
so this took up to a fifth of it in a corner. The G-buffer's first picture has in its alpha how much of each color is glow
(see [lighting.md](lighting.md#hdr)), and as much of that as the multiplication takes is given back.

If the picture cannot be copied, this last step is left out. That has not been seen.

## The occlusion

It is Intel's ASSAO at its high quality, cut down to that and changed for the game (`assao.hlsl`).

1. `split_ps` turns the depth into distances and deals them into four pictures of half the size, so that every pixel is
   worked out while each picture reads fast. `smaller_ps` makes three smaller sizes of each, for samples further off.
2. `look_ps` takes 24 samples around each pixel. What rises above the surface hides it, the less the further off.
3. `blur_ps`, twice, averages each picture, but not over its edges, and `apply_ps` lays the four together.

What was changed, and why:

- **Two normals.** What hides a point must rise above the G-buffer's normal and above that of the geometry, worked out
  from the depth. The first alone has the textures' bumps in it, which made flat ground shade itself in blotches; the
  second alone showed the triangles of round bodies.
- **It looks 0.6 m around.** A wider look stood a dark cloud around a character's feet and left shrubs flat.
- **Grass and shrubs are lighter**, as light comes through leaves, and are looked at over 0.35 m: with more, whole
  blades were as dark as their foot. In their round only they are worked out, as nothing else of it shows. There the
  occlusion takes the place of the alpha instead of being multiplied into it, or plants that had almost faded out would
  be left as dark shapes.
- **Leaves and blades too far off to be told apart are left alone** (`loose_part`), from 12 m on and wholly from 35 m.
  What is found between them is a dark blob that shifts with every step of the camera.
- **It reaches 300 m**, fading out from half of that. The depth is turned into a distance in an order that loses less to
  rounding than the game's own.

Nothing is kept from frame to frame. What was, stayed behind as plants swayed.

## The setting

`strength`, 250 by default. That is the look that was chosen in the game: the number is a scale from an earlier version,
kept so that players' files go on meaning what they did. On a test scene 125 darkened a little over half as much, and
400, the most, by a third more in light shade and hardly more in dark corners, where no more than a set share is taken.
How far it looks, how far it reaches, and what the direct light gets are fixed: they belong together, and with the
values of `lighting` and `shadows`.

## What it costs

0.96 to 1.22 ms of the graphics card's time a frame at 3440x1440 on a Radeon RX 7900 XT, for both rounds together, over
seven stretches of ten seconds with Wine and DXVK (2026-12-26). `debug_log_cost` in `diagnostics.ini` logs it, with how
often the occlusion was worked out and used again. `debug_show_ao` shows the occlusion alone.

## Files

| File | What it does |
|---|---|
| `ssao` | follows the game's draws, and decides when the occlusion is worked out and put in |
| `rounds` | which draws make a round, and which rounds light the scene |
| `occlusion_passes`, `ssao.hlsl` | the finished occlusion, and putting it into the picture |
| `assao`, `assao.hlsl` | working it out |
| `sky_variants` | the shaders that read the alpha |
| `lit_copy` | the copy of the picture from before a round's light |
| `options` | the settings |

`d3d11/lighting_gbuffer` and `d3d11/lighting_draw` in `src/platform/` are shared with `shadows` and `godrays`, and
`game/lighting_shaders` has the checksums the game's lighting shaders are told by.

## Tests

`rounds` and `options` have host tests. `tests/wine/ssao` stands in for the game and the passes, and follows frames step
by step: when the occlusion is worked out, used again, and put in. `tests/wine/lighting_gbuffer` looks at the shared
copy.
The passes themselves, and how the occlusion looks, have no automated test.
