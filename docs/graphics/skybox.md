# How `skybox` works

`skybox` makes the sky go around: the sun by day and the moon by night, each on a circle of its own, with a planet, the
stars, the nebulas, and Nexus's rings. `shadows` and `godrays` follow the one that is up.

It is on by default. `wsmod\skybox_off` brings the game's sky back while the game runs, except for what was changed as
it was loaded (the inner ring and the nebulas' pictures).

## What the game does

- A sky is a list of models around the viewer: suns, moons, planets, rings, stars, clouds, and mountains. The sky's file
  has two angles, a color, and how solid it is for each, by the hour.
- Each frame `FUN_1407d3560` works out where each model stands at that hour, its color, and the light the sky gives.
- The sun comes up, stops, and goes down again on the same side. The moon is up by day too, and the stars stand still.
- The night is short, from 22:00 to 2:00 on the world's clock.
- All shadows are cast from one direction, 45 degrees up, whatever the sky shows.

## The circles

`orbit` has the circles and works out where something on one stands at an hour.

| What | Where it goes | How fast |
|---|---|---|
| Sun | from the west to the east, 65 degrees high at noon | up from 6 to 18 |
| Moon | from the south to the north, 65 degrees high at midnight | up from 18 to 6 |
| Outer ring | along the moon's circle, as the moon is in it | with the moon |
| Inner ring | on a circle of its own, in front of the moon | 1.3 times the moon |
| Planet | on the sun's circle | 0.9 times the sun |
| Stars and nebulas | on the sun's circle | a quarter of the sun |

It is Nexus that turns, so what is far off goes around as the sun does, but the farther the slower, which gives depth.
The sun and moon never stand straight overhead, where things would have no shadow beside them. A second sun or moon
follows an hour or two behind, on a circle a little lower.

The stars are above the ground all day, so they cannot be brought back unseen: by day they turn back to where they were
at sunset. Brought back at once, they leapt by 90 degrees at noon.

## The clock

The game's skies are light for 20 hours of 24. `game/day_clock` gives the world's scene another hour (`FUN_140367de0`):
6 to 18 is stretched over the game's 2 to 22, and 18 to 6 over its 22 to 2. The colors of the sky and the lamps go by
that hour, so they get dark together with the sun. The clock that players see, and the server's, stay as they are.

## Putting things in their places

Around the game's working out of a sky (`game/sky_set`), `sky_orbits` decides whether it goes around, and `sky_places`
puts each thing in its place. What a model is comes from its file's name (`game/sky_things`).

- **Most things** get other angles.
- **The usual sun moves inside its own model**, by an animation. Where its disc is there is measured from its bone each
  frame (`sun_disc`), and the model is turned so that the disc stands where it should.
  It is measured against the model's first bone, in the same pose. The game does not pose a sun anew in every frame, and
  measured against where the model is now, one with an old pose was turned further in each frame, and flashed all over
  the sky.
- **Rings, nebulas, and stars** need more than two angles: these cannot say how far a thing has turned around itself.
  They get a whole matrix, through a hook on the function that gives a model its own (`FUN_1402f5fc0`,
  `model_matrices`).
- **What is in front of what** is said by each model's layer, a number the game takes from the sky's file and sorts by.
  What goes around gets layers between the files' suns and their mist, clouds, and mountains.
- **The planet and the inner ring are more solid at night**; the game's were so faint that stars showed through. The
  nebulas come once the last light is gone.
- **Moons that are never shown.** 12 skies, Wilderrun's among them, have a moon that is clear at every hour. At night
  the light came from where nothing was to be seen, so there the moon is shown.
- **Skies without a moon.** 26 skies have none in their file: Whitevale's, parts of Ellevar, most of Dreadmoor, and some
  single places. 21 of them are given one (`added_moon`): as the game unpacks a sky's file, the moon is put at the end of
  its list of models, and the game loads and gives it back as its own. It is the model and color of the one sky of
  Whitevale that has a moon, near the gate to Arcterra. It is listed as clear at every hour, so it is shown at night as
  the moons above are, and not at all while `skybox` is off.

Some skies are left alone: one without a sun, as in a cave, and one that is the same at midnight as at noon
(`game/sky_day`), as 241 of the 336 skies with a sun that zones use are.

## What is changed as it is loaded

- **The inner ring** is a band all around the viewer, painted on one half only and far narrower there. It would have
  been gone half of the time. `ring_shape` makes it as wide everywhere, 7 degrees, and solid all around.
- **The usual sun** is a quarter of a disc shown four times, mirrored, from a picture packed into 3 KB. Where the four
  meet there was a cross, and the disc had blotches. Both are brighter than white, so only HDR showed them. Its picture is
  made the same all around as it is loaded (`nebula`).
- **Algoroc's two nebulas** are pictures of 512 by 256 pixels over a large part of the sky, packed in squares that
  showed. `nebula` smooths them, up to about 50 ms each, once, on the thread that loads textures. They are drawn at 0.42
  of their size, which hides their pixels.

## The light

`skybox` says where the sun or moon stands (`game/sky_light`), and `shadows` and `godrays` say whether they follow.
While one does, and the game draws shadows, the shadow map is turned to it and the light on things comes from there.

- **Never lower than 25 degrees** for the shadows: the lower the light, the nearer to the camera the shadow map ends.
- **From the sun to the moon** the light would leap to another side. So it goes out over 4 seconds, the map is turned in
  the dark, and it comes up again. When the clock is set, everything is taken over at once.
- **A higher light is weaker.** The game's colors were made for a sun low in the sky, which hardly touches level ground.
  From higher up it washed everything out. So it is made weaker by the square root of how much more squarely it now
  shines on level ground.
- **The sky's own light is not turned.** `lighting` is told where the game had the sun, and goes by that.

## What it does not do

- 5 of the skies that go around have no moon: Ellevar's storm and its rain, Walatiki Temple at Shade's Eve, a part of
  Wilderrun, and one of the Isle of Time. Their clouds or canopy are drawn before the moon is, so it would stand in front
  of them.
- The pink haze of some skies hides the sun and the moon. That is how they were made.
- Nothing is told to the server.

## What it costs

It was not measured by itself. It draws nothing more than the game does. Each frame it goes through the few dozen models
of the skies that are there, and the hook on the models' matrices compares each model the game places with a list of at
most 32.

## Files

| File | What it does |
|---|---|
| `skybox` | the world's hour, the off switch, and saying where the light is |
| `orbit` | the circles, and what follows from them: directions, angles, and matrices |
| `sky_orbits` | which skies go around, and turning their light |
| `sky_places` | where each thing goes, how solid it is, and its layer: one table with a row for each kind |
| `added_moon` | the moon that skies without one are given |
| `sky_file` | how a sky's file lists its models |
| `sun_disc` | where the disc is on a sun's model |
| `model_matrices` | the models that get a matrix of ours |
| `ring_shape` | the inner ring made whole |
| `nebula` | the nebulas' and the sun's pictures smoothed |

## Tests

Every part but `skybox` itself has a host test; `sky_orbits` and `sky_places` are tested together, on made-up skies. How
it looks has no automated test: whole days were looked at in Algoroc, Celestion, Galeras, Whitevale, Malgrave,
Wilderrun, and a part of Ellevar.
