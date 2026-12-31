# How `weather` works

`weather` lets it rain from skies that have no rain, and turns them gray for as long. It is a trial: only in Galeras,
and only when a file says so.

It is off by default. `wsmod\weather_off` takes the weather away while the game runs.

## What the game has

The game has no weather that changes. What falls from a sky belongs to the sky's file: up to four models of particles,
from pollen to heavy rain, and no hours at which they fall. So it always rains in some places and never in others.

What it does have (build 16042):

- models of rain, light, medium, and heavy, and of snow, sandstorms, and ash (why this has a rain of its own is
  below);
- a mix of all skies there are at a place, by how much there is of each: at a border between two, in a door;
- a sky that a quest or a spell puts over the one of the place.

## Who decides, and who shows it

The code is in two folders. `zone_forecast/` decides what weather there is in a zone, `weather_effects/` shows it. The
second asks the first; the first knows nothing of the second, which `scripts/check_layering.sh` sees to.

What they share is `weather_state`, which keeps what weather there is in each region.

- **A source says what it is to be**: how gray the sky, how hard the rain, and in how many seconds it comes (0: at
  once, as for someone who comes into the rain). So far there is one, the file `wsmod\weather.txt` (`weather_file`).
- Of several sources the highest counts: the file, for trying things out, over the server, over a timetable worked out
  on the player's computer. Neither of the last two is built. A server that says the weather for a region is one more
  caller of `wsmod_weather_wish`; without a word from it the timetable would hold.
- **What shows it asks only what there is now.** Clouds come before the rain and go after it.

A region is a zone, told by how the names of its skies start (`regions`). A zone without a row there has no weather.

## In a sky

Each of the outdoors' skies is changed by itself, right after the game has worked it out (`game/sky_set`), before it
mixes them (`sky_weather`). So weather ends at a border as gradually as the sky does, and what the game or another
feature makes of the light (`lighting`, `shadows`, `godrays`, `distance_render`) follows by itself.

- **Gray** (`overcast`): the sun and its highlights are weak, the sky's light is dimmer, paler, and comes from all sides
  alike, the haze is nearer, and sun, moon, stars, and rings fade. How far goes by the rain: under a drizzle the sky is
  gray but bright, in a downpour dark and hazy.
- **Rain**: how hard it is to rain where the camera is, by how much there is of each sky.

Left alone are skies with weather of their own, and those that are the same at any hour, which were made so for their
place. The log says which it is as you come to one.

## The rain

The first version used the game's own models of rain. In the game it was too much right at the camera and nothing past
the player's character: the game keeps all drops in a cube that ends 10 m from the camera each way, as it does with
snow. Its light rain also falls every which way, 5 to 27 degrees from straight down (measured in the running game).

So the drops are drawn by a shader of our own (`rain.hlsl`), 80,000 in each of two boxes at the most:

- **Two boxes around the camera**, 80 m across and 40 m high, and one three times as large whose drops are three times
  as large too, for the veil behind it. A drop's place in its box comes from its number alone, so nothing is kept or
  sent for it. What falls out of one side comes in at the other (`rain_sizes.h` says in what steps drops may differ so
  that this shows nowhere).
- **They fall one way**, within a degree, and up to a tenth faster or slower than each other. What the rain has fallen is
  added up frame by frame (`rain_fall`, host-tested), so a change of wind or speed moves no drop from where it is.
- **None right at the camera**, and one that is narrower than a pixel is drawn as wide as one, and fainter.
- **Harder rain** is more drops, longer and faster.
- **Splashes** where drops land, up to 2,500 in 30 m around the player: a ring that widens and a few droplets, for 0.3 s.
  Each is on the highest solid thing at its spot, which the map below has: ground, rocks, crates, and roofs, but not
  grass, leaves, or characters. The shader then looks for what the camera sees within 40 cm of that height, as things are
  drawn a little otherwise than they are solid.
- **When**: right before the finished light is first read, as `godrays` does, so over see-through things too
  (`rain_drawing`). The depth of the solid world, kept from the lighting, hides what is behind something.

In Galeras in heavy rain it takes 0.11 ms of the GPU a frame at 3440x1440, splashes included, and the frame rate is
the same with and without `weather` within its noise (149.7 and 150.3 FPS; Radeon RX 7900 XT, DXVK, 2026-12-30). A
drop is as bright as what the sky lights around it: brighter ones, which the first try had by mistake, were a white
curtain. `debug_tune` reads how rain looks from `wsmod\weather_tune.txt` while the game runs, `debug_log_cost` logs
its GPU time.

## Roofs

While it rains there is a map of the highest solid thing around the player (`roof_map`, host-tested): 64 m across, in spots of
25 cm. As all rain falls one way, a spot is a line along that way, and what is highest on it keeps everything below it
dry. So slanted rain gets in on the windward side of a roof, and not on its lee. The shader looks each drop up in it, and
each splash.

It is made from the solid parts of the game's things, which the game has for collisions: roofs, walls, rocks, and
branches are among them, leaves and smoke are not (`platform/game/solid_things`, which `foliage` uses too, to keep grass
out of walls), and from the heights of the bare ground (`platform/game/ground_shape`), with its holes. These are there wherever the camera is, so a roof is there also for one who stands under it. (To have the
game draw the scene once more, from above, would have been the other way.)

`roofs` goes on with it in each frame. The main thread notes what is solid over a square of ground of 32 m, and a thread
puts it on the map from the frame's first draw to its end. There it stops wherever it is, and goes on in the next frame:
nothing of the game's is held past a frame, and no frame waits. (With one whole square a frame the main thread waited up
to 5 ms a frame near large buildings.) What reaches over several squares is put on the map once. There is a new map once
the player is 6 m from its middle, and every 4 seconds.

With a map it rains on when the camera is in a room with a sky of its own: what falls outside is seen through the door.
Without one there is no rain in rooms.

## What is missing

- Awnings and tents whose cloth is not solid keep no rain out.
- The map ends 32 m from the player: past that it rains in front of whatever the camera sees, under a roof too.
- Something that decides when it rains, and rows for the other zones.
- Wet ground, rings on water, and the sound of rain.
