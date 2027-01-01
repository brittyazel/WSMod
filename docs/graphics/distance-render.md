# How `distance_render` works

In the game the world fades into the color of the sky up to the view distance, under a haze that is complete soon
after. Behind it there are only the shapes of the land, filled with the sky's colors. `distance_render` takes the wall
of haze away and draws the land and the sea behind the view distance in their own colors. What stands on that land is
drawn by [`lod`](lod.md): the two look best together.

It is on by default. `wsmod\distance_render_off` brings the game's own distance back while the game runs. Ideas that
were measured and dropped are in [tried-and-dropped.md](../research/tried-and-dropped.md).

## A frame

| When | What | Where |
|---|---|---|
| the game lists its squares of ground and what stands on them | objects come and go in half a second | `object_list` |
| its step for the sea's distance (`FUN_140363090`) | the far sea is put into its pictures and marked | `far_sea` |
| its step for the far land (`FUN_140362750`) | left out | `far_land` |
| all its haze is laid (`game/render_stage`) | our land, then what others draw on it (`game/far_view`) | `far_land`, `land_drawing` |
| its step for the sea's surface (`FUN_1403638c0`) | the waves are drawn once more, on the far sea | `far_sea` |

The land has to wait until all the haze is laid. The game lays the haze of each area with a light of its own first and
the outdoors' last, so ground blended before that would get it twice. And the sky's own lights, an aurora's say, are
drawn right after the game's far land wherever nothing solid is: they would fall on our land and not on the near
ground.

## The haze

`haze_hook` hooks `FUN_140262750`, which writes the haze for all that has it, and gives it a copy of the scene's block
with a thin haze and without the fade that hides the edge of the drawn world (the last quarter of the view distance).
What stays as it is (`haze`):

- a fog that belongs to a place, told by the middle of its two distances, from 250 to 350 m;
- the haze under water;
- that of a room with a light of its own, unless there is land behind the view distance: then a cave's mouth would be a
  flat patch in a clear mountain.

## Objects that come and go

With land behind it a tree half faded in is seen through, and without a fade things pop up. So objects fade by time
(`game/object_arrival`): one is as solid as the share of the way of the last half second that it was in reach for.
Turning the camera changes nothing, whoever stops has everything whole, and after a jump of over 150 m nothing fades.

- **In reach** is what the game draws within the view distance (`object_reach`).
- **Things of several parts.** What looks like one thing is often several objects that the map files do not link: a
  windmill's tower and its sails. An object that touches a larger one, up to three times its size, comes and goes with
  that at the view distance. It is looked up once for each object near that limit, 24 a frame at most. What gets too
  small on the screen goes by itself, as in the game: a cup need not be drawn for as long as the table it stands on is.
- **Squares that are not loaded yet.** The game lists a square only once all that stands on it is loaded.
  `late_squares` keeps those that are not, so that `game/object_solid` does not say an object is there before it is.

`object_list` hooks `FUN_140359e70`, to have the squares one further out listed as well and to take them off again; the
listing of a view's scenery (`game/scene_view`), to add from those squares the parts of what is within the view
distance; and `FUN_1403640d0` at `0x36462f`, in the middle, where it begins to work out how solid an object is.

## The land

**Its ground** is read from the game's own map files, the 10 x 10 squares of 512 m around the player
(`game/map_squares`), in the background and already while a world loads. `land_file` reads a square, `land_pictures`
makes its pictures ready in all their sizes, `ground_layer` gets the ground's textures through the game's own
functions, and `land_textures` puts one square a frame (up to 8 while a loading screen is up) into textures that wrap around. `land_ground` is the thread
between them. Until all within 2,048 m is there the far land is the game's.

**Its shape** is patches on a grid fixed in the world, with a step of 4 m up to 1 km and 8 m further on
(`land_patches`). A patch outside the picture, or one that `occlusion_cull` says is hidden, is left out, by a box from
the lowest and highest ground of each 64 m (`land_ranges`).

**Two passes** (`land_drawing`, `distance_render.hlsl`): the land's depth alone, then each pixel once, for the nearest
land there. That goes over the light where nothing solid is, and over the world's ground from three quarters of the
view distance on. What is more than a meter or so off the ground stands on it, and stays: the game fades that out
itself. The ground is mixed as the game's own LandPS mixes it, and on steep land its textures are projected from the
side. The land goes over into the sky from 1,800 to 2,048 m, where the haze has all but hidden it.

**Clouds** cast their shadows on it, and on what `lod` draws there, as the game has them on the near land (`under_clouds`
in `far_view.hlsl`): how much cloud is over a place is in the last channel of the sky's cube picture, 500 m up along one
way that is the same in every zone. The arithmetic is the game's own, so that no line shows where the near land ends.

Depths are turned into meters by the projection alone (`far_camera`): worked out of the matrix from the world to the
screen they were up to 3.5 m off at 600 m, another way for each angle.

## The sea

The game draws the sea flat at -1000 m, by squares of ground of 32 m, on those it has loaded. It ended in an edge at
the view distance. Now it goes on to 3,070 m, the end of what the camera sees.

1. **Where it is** (`sea_map`): the map files say it for each square of ground. Past a map's edge, or in a part left
   out of it, it goes on from the squares beside. It is worked out anew when squares of the map have come, once all are
   there.
2. **Its distance** (`sea_drawing`, `sea.hlsl`): right after the game has put its own into its pictures and marked it
   in the stencil. Where a pixel's line of sight meets the plane is worked out for each pixel: squares seen edge on
   from far away are less than a pixel high, and get depths at random.
3. **Among the far land**: the sea is in the land's depth before the land is, so its bed is not drawn. Then the marks
   are taken away where the land, or what stands on it, is in front.
4. **Its waves** are drawn by the game's own shader, with all that is bound for its last square. So the water's fog,
   its light, and the haze before it are the game's.

**A square of ours.** The game draws nothing of the sea without a square that has it. So one of ours is at the end of
the scene's list during the first step (`sea_squares`), out of sight, with the waves of one of the game's. Two of the
game's jobs can still go through that list meanwhile, so it has to be whole: with the lists of what stands on it, all
empty.

**The marks.** The game marks water with 4. Ours is that and 0x38: three bits that say what kind of solid thing is at a
pixel, of which the game sets one at most. No bit is free, and the lamps go by those three after the sea is marked.

**The waves' kinds.** A square has up to four kinds of wave. One square is taken for all of the far sea; how much of
each kind there is comes from the map files, for each square of ground. A square without waves is given those of the
nearest with some. The game has such squares itself, far out, where its own haze hid them: it is made to leave their
sea out, and ours takes its place. (`flat_water` alone makes them flat.)

The game keeps the shares of many squares on one picture, and its shader goes from a place in a square to that square's
part of it. It does the same to the place on our map of the shares, by the part of the square taken last. So that is
undone beforehand (`sea.hlsl`, `shares_place`): without it the whole far sea has the waves of one spot kilometers away.

Rivers and lakes are meshes of their own, and still end at the view distance.

## What it costs

At a shore in Western at 3440x1440, on a Radeon RX 7900 XT under Wine and DXVK, all of it took 0.6 ms of the graphics
card's time a frame (2026-12-27); the passes of the sea are about 0.1 ms of that. Facing mountains no difference could
be measured before there was a far sea, as the game no longer draws a far land of its own. A square of the map that
comes in takes up to a millisecond of the thread that renders, once for all that come together.

It uses about 75 MB of video memory for the land and 20 MB more at 3440x1440, and `lod` 350 MB. A card with less than
5 GB of its own gets neither (`has_room` in `distance_render.c`): the game takes 4 GB in a city as it is, and the land
is bare without what stands on it. The haze and the distance are the game's then, and no map is read, so `lod` makes
nothing.

## Tests

On the host: `haze`, `object_reach`, `late_squares`, `land_file`, `ground_layer`, `land_pictures`, `land_patches`,
`land_ranges`, `sea_map`, and `game/ground_squares`. Under Wine: `tests/wine/distance_render` (when the distance is
changed, and on which cards), `tests/wine/object_list` (how solid things are), and `tests/wine/far_sea` (what is on the
game's list, which pixels the marks take, and when the sea is worked out anew).
What the passes draw is in no test.

It has not been tried on Windows yet.
