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

`light_balance` works on a copy of the block as the game hands it to its renderer (`FUN_14025e8c0`), for each color:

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
nights stay as they are and shadows in bright moonlight are dark. Moonlight keeps a tenth of its strong blue. It is told
by being blue, not by being dim: many zones have a dim golden or orange sun all day, and it keeps its color.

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

These two are drawn with our shaders even with the off switch: they then cut everything off at white, which is the
game's own picture. If a picture cannot be made in 16-bit float, it is made as the game asked.

## What stays the game's

- The character screen, and characters in windows. The character screen is lit by strong colored lamps close by, which
  made faces a flat pink when they were made stronger.
- See-through things and particles. Their shaders get the sun and the sky another way.

## How it looks is not a setting

The values were chosen together, and with those of `shadows` and `ssao`. They are in one table, `LOOK` in `options.c`.
With `debug_tune = yes` in `diagnostics.ini` others are read from `wsmod\lighting_tune.txt` while the game runs, a
`key = value` line for each.

The light that `lighting` makes of the outdoors is also said to `game/outdoor_light`, so that the far land of
`distance_render` is lit alike.

## What it costs

About 60 MB of video memory at 3440x1440, for the larger pictures. No draws are added. Sharing out a scene's light took
65 ns outside the game, and a lamp 28 ns. In a crowd in Thayd, turning it on and off made no difference that could be
told from the noise (2026-12-28, Wine and DXVK, Radeon RX 7900 XT). The graphics card's time was not measured by itself.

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
| `options`, `tune_file` | the values, and reading others while the game runs |

## Tests

`light_balance`, `sky_suns`, and `options` have host tests. `tests/wine/game_lights` stands in for the game's functions
and checks which lights are changed, and the glow in rooms. The shaders, `light_targets`, `game_passes`, and how it all
looks have no automated test.
