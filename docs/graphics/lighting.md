# How `lighting` works

`lighting` makes light come from somewhere. It gives the sun the light that the game has in the sky, has lamps and rooms
go by the light outdoors, and keeps light that is brighter than white. It draws nothing more: the game's own lights get
other numbers, and a few of its passes other shaders.

It is on by default. `wsmod\lighting_off` brings the game's light back while the game runs, and
`wsmod\lighting_room_glow_off` only the glow in rooms. Ideas that were measured and dropped are in
[tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game does

- A scene is lit by one sun and by its sky. Both are in one block of numbers: the sun's color and direction, and the
  sky's light as nine spherical-harmonic numbers for each color.
- The sky's light holds much of the sun's. In Celestion the sun gives 0.26, and the sky 0.64 on average, but 1.15 on
  what faces the sun and 0.45 on what faces away. A shadow takes only the sun's part away, so it is about a tenth darker
  than the ground around it.
- A room can have a block of its own. It is the same by day and by night.
- Lamps are added one by one, whatever light is on the ground already.
- All of it is added up in three pictures of 8 bits a color, which cut light off at white. The passes on either side
  were written for more: the sky can be 1.5 times white, and the glow (bloom) takes light up to 4 times white.

## The sun gets its light back

Once a frame the game copies the block and turns it into the camera's space (`FUN_140262c40`). All that is drawn reads that
copy: what is solid, glass, particles, and ribbons. `light_balance` changes it right there, for each color:

1. It finds how strong a source where the sun is would have to be to make the sky as lopsided as it is.
2. By day it takes half of that source out of the sky's nine numbers.
3. It gives the sun what a surface facing it has lost.

So what the sun shines on stays about as bright, and the shade gets darker. Indoors, where the game's "sun" is a light
from straight above without shadows, nothing is changed.

**With `skybox`** the sun stands elsewhere, but the sky's light is still brightest from where the game had it. The light
is taken there (`game/sky_light` says where that is), and the sun gets as much less of it as `skybox` made it weaker.
Taken where the sun is now, there was hardly any in the afternoon: at 16:00 Celestion's shade had 0.88 of the light on
sunlit ground, and has 0.71 this way. With the game's own sun it is 0.74.

**At night** the sun gets nothing from the sky. A bright night sky is dimmed, but never below 0.2 on average, so dark
nights stay as they are and shadows in bright moonlight are dark. All colors are dimmed alike, so the night is as blue
as the game has it. Until 2027-01-01 moonlight kept only a tenth of its blue, as leaves were a flat blue in Celestion:
moonlit ground was gray then beside shade that was blue, and the maintainer chose the game's in Galeras.

**A place that is always dark has no night.** A sky that looks the same at every hour was made for its mood: nothing in it
is dimmed, however dark it is. Judged by its light alone it was taken for a night until 2026-12-31.

**How much of a day it is** comes from the clock (`game/day_clock`) in a sky that has a day and a night, and from the
light itself in one that always looks the same. While one sky turns into another, `world_skies` adds them up by how much
there is of each.

## Lamps and rooms

Both go by the light there is, not by the hour.

- **A lamp outdoors** (`FUN_1402605a0`) is as strong as the ground can take: with the light that is on level ground
  already, it brings none of the three colors past white. It has at most 125% of the game's strength and at least 25%,
  and reaches 15% further. Bright grass is nearly pure green, and lost all its detail under a lamp that was simply made
  stronger.
- **A lamp in a room** goes by the light on the room's floor in the same way, but is never stronger than the game's and
  reaches as far. Which area a lamp is drawn for comes from the game's own list (`FUN_140390390`); one in a doorway is
  drawn for both sides.
- **A room** with more light on its floor than the shade outdoors has comes half way down to that, all of its light
  alike, so it keeps its colors. A darker one stays as it is.

## The glow in rooms

A room can have a small sky of its own. Once the camera is inside, the game takes the look of the whole picture from it:
colors, contrast, and from what light on things glow. In many rooms that is very low, 5% of white in one mine where the
outdoors around it has 50%, so nearly everything glows, and a cave that was dim from outside got bright around the
player.

`world_skies` raises that number in the room's sky to what it is outdoors at that hour. As it is changed in the sky, the
game's own fade between the skies brings it in and out. The rest of the room's look stays.

## The sky

- **A bright sky is dimmed** by 15% by day. The game's is as bright as white, so the clouds on it hardly showed. The
  brighter a bit of sky is, the more of this it gets. The game's two sky shaders (`SkyPS`) are drawn with ours for it.
- **The suns are four times as bright**, so that they shine. They are models, told by their files' names
  (`game/sky_things`), and their color is multiplied each time the game has set it.
- **A painted sky gets some haze** by day. Celestion's is a picture of treetops, and at least 30% of haze hides its
  coarse pixels. Over any other sky the haze only dimmed what is in it.

## Light above white

`light_targets` changes the format of the three pictures as the game makes them (`FUN_14027b1d0`, for the three calls in
`FUN_140254810`), from 8 bits a color to 16-bit float. Then two of the game's passes have to do what the old pictures
did by themselves, so they are drawn with shaders of ours (`game_passes`, `lighting.hlsl`):

- **The last color pass** (`WorldPS`) brings colors past white back to it. Each of the three colors is cut off by
  itself, so that ground whose red is far past white keeps what its green and blue show. A fifth of the same color
  scaled down as a whole is mixed in, which keeps some of the hue; the very brightest, from 2 to 8 times white, goes to
  white.
- **The glow's first step** (`Downsample1_2PS#1`) takes light up to twice white, where the game's shader would take four
  times.
- **Halos around what glows by itself** come from that same step: it is given such things twice as bright, and up to four
  times white. The bloom's next step (`BrightPassPS`) takes off what does not glow yet, and of a colored lamp, which is
  darker than white, hardly anything was left. `surface_glow` tells them from white walls, which get no more than before.
  It is so with HDR and without, and not on the character screen.
  **Far away** the same things are drawn by `lod`, as soft patches of large surfaces: too dim for the bloom, and
  without the mark. A window lost its halo, and in HDR its brightness, where the detailed world ends. So `lighting`
  says how much light such a thing gives in all close by, with both (`game/far_glow`), and `lod` draws that much.

These two are drawn with our shaders even with the off switch: they then cut everything off at white, which is the
game's own picture. If a picture cannot be made in 16-bit float, it is made as the game asked.

## HDR

With `hdr = yes` the finished frame can go past white too (`hdr_output`):

- **The last color pass** gives back what it cuts off at white, each channel its own: a day's sky is up to a quarter past
  white all over, and that is the shading of its clouds. What is far brighter goes to white and gets its brightness alone:
  in its own color the sun was a dull yellow.
- **Bright colors below white are raised too**, white to 1.6 times its light, those up to 60% of white not at all. With
  less room between paper white and the peak it is less, 48% of the way at most, so that the sun still stands out from
  the clouds. Why raise them:
  with only what is past white shown brighter (often under 1% of the screen), HDR could not be told from without in the
  game. It goes by how bright a color is to the eye: by its brightest channel, orange ground was raised as white clouds
  are, and looked blown out. The interface is drawn after this and keeps its brightness.
- **What glows by itself is raised most**, to 2.5 times its light, or as far as there is room. The game marks it: the first
  picture of its G-buffer has in its alpha how much of a surface's color is glow, and its lighting adds that without any
  light. Lamps, signs, and screens have it, and white walls do not (`surface_glow`; an empty file `wsmod\glow_view` shows
  only that). It goes by the brightest channel, as blue neon is dark to the eye. Where something else was drawn in front
  later, the color is another, and it counts less. The game never clears that picture, so old lamps hung in the sky at
  first: it is cleared at the end of each frame. See-through things have no mark.
- **The game draws into a picture of ours**, 16-bit float, put into the renderer's object for the window in place of the
  swap chain's buffer (`game/window_layout`) just before the game would take that one (`FUN_14029dec0`). The interface is
  blended onto it as ever.
- **Before a frame is shown** `hdr.hlsl` draws that picture into the swap chain: as light, past white held below the monitor's brightest (the first 45% of the way there is left alone, so that
  clouds keep their shading), or, if the monitor is not in HDR, as it is. The monitor is
  looked at once a second (`hdr_display`), so HDR can be turned on and off, and the window moved, while the game runs.
  How bright the system's white is, which `auto` needs, and whether HDR is on in Windows are asked only when they may be
  something else, as when the player comes back to the game (looked for ten times a second): Windows goes through its monitors for it. It is asked
  because DXVK does not know: with `dxgi.enableHDR` it says of every monitor that it is in HDR.
- **Three ways to show it**, and all else is shared: the picture, the light, how it is held below the brightest, and the
  draw.

  | Way | When | Buffers | What the shader writes |
  |---|---|---|---|
  | without HDR | the monitor is not in HDR, or it is switched off | 10 bits | the picture as it is |
  | HDR10 | Linux, and Windows where the next cannot be had | 10 bits | light in BT.2020's colors and PQ's steps |
  | scRGB | Windows, where it says itself that HDR is on | 16-bit float | light as it is, 1 being 80 nits |

  `hdr_look` picks one, in one place. If the swap chain cannot have it, the one above it in the table is taken.
- **Why Windows gets float:** in HDR10 the game was dull and washed out on one monitor (Radeon, native Direct3D and
  DXVK) whenever it filled the screen and was in front: Windows then hands its frames on as they are. A volume
  notification over it was enough to make it right. Why HDR10 went wrong there is not known. Microsoft recommends float,
  and advises against telling Windows how bright frames are (HDR metadata): only a Linux desktop is told.
- **Steps become light** by the power 2.2, as on an ordinary monitor. Linux desktops show programs without HDR so too.
  Windows does not on a monitor in HDR: it goes by sRGB's curve, which makes dark tones lighter, and the game looked flat
  next to itself without HDR. White is as bright as Windows' own, or 203 nits where the system does not say (`hdr_look`).
- **When the game copies its frame** (`FUN_1402ad410`, for a screenshot) it is given one in 8 bits.

`cmaa2` is told how far past white the monitor shows the picture (`game/picture_range`), and smooths it folded into its 8 bits
([cmaa2.md](cmaa2.md)).

With `debug_tune` the values can be changed in `lighting_tune.txt` while the game runs (`hdr_expand_percent` and the
others in `options.c`), and an empty file `wsmod\hdr_capture` has the picture
written into `wsmod\hdr_picture.raw` once: width and height, then four 16-bit floats a pixel. The log says how much of it
is past white. That waits for the graphics card, which is a short hitch.

## What stays the game's

- The character screen, and characters in windows. The character screen is lit by strong colored lamps close by, which
  made faces a flat pink when they were made stronger.
- The clouds and the rest of the sky's models: they are lit by the sky itself.

## How it looks is not a setting

The values were chosen together, and with those of `shadows` and `ssao`. They are in one table, `LOOK` in `options.c`.
With `debug_tune = yes` in `diagnostics.ini` others are read from `wsmod\lighting_tune.txt` while the game runs, a
`key = value` line for each.

As the block itself is changed, the far land of `distance_render` is lit alike: it reads the same one
(`game/outdoor_light`).

## What it costs

Video memory at 3440x1440: about 60 MB for the larger pictures, 20 MB for the copy of what glows, and 80 MB more with
HDR, for the picture the game draws into and `cmaa2`'s finer last frame.

Sharing out a scene's light took 65 ns outside the game, and a lamp 28 ns. In a crowd in Thayd, turning it on and off
made no difference that could be told from the noise (2026-12-28, Wine and DXVK, Radeon RX 7900 XT).

| 3440x1440, Radeon RX 7900 XT, DXVK | Graphics card's time a frame |
|---|---|
| The copy of what glows | 0.017 ms |
| The bloom's first step, without and with halos | 0.008 and 0.014 ms |
| HDR: showing the finished frame | 0.04 ms |
| HDR in all, with `cmaa2`'s part | 0.17 ms |

The first two were measured outside the game, with HDR in it (2026-12-31 and 2027-01-01).

## Files

| File | What it does |
|---|---|
| `lighting` | the switches, and when the light is ours |
| `light_balance` | sharing the light out: the sun, the sky, rooms, and lamps |
| `game_lights` | the hooks through which the game's lights are changed |
| `world_skies` | the skies of a frame added up, and the glow in rooms |
| `sky_suns` | the suns, and which skies are painted |
| `light_targets` | the pictures in 16-bit float |
| `game_passes`, `lighting.hlsl` | the game's passes with our shaders |
| `hdr_output`, `hdr.hlsl` | the finished frame in HDR |
| `hdr_look` | which of the three ways the frame is shown, and how bright |
| `hdr_display`, `hdr_windows` | what is known of the monitor: by DXGI, and by Windows itself |
| `hdr_swap_chain` | the swap chain set up for a way: its format and color space |
| `surface_glow` | what glows by itself, kept for the bloom and the last color pass |
| `hdr_capture` | what the picture holds, for `debug_tune` |
| `options`, `tune_file` | the values, and reading others while the game runs |

## Tests

`light_balance`, `sky_suns`, `options`, and `hdr_look` have host tests. So have the shaders: `tests/graphics/shaders`
runs the bloom's first step, the last color pass, and the finished frame as they are compiled, without a graphics card
(`tests/support/shader_run`).

`tests/wine/hdr_output` stands in for the swap chain and the monitor, and checks what the game draws into, and how and
in which color space frames are shown. `tests/wine/game_lights` stands in for the game's functions and checks which
lights are changed, and the glow in rooms; `tests/wine/surface_glow`, when what glows is copied. `light_targets`,
`game_passes`, and how it all looks have no automated test.
