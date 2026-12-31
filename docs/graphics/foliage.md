# How `foliage` works

`foliage` makes the game's grass and small plants fuller, and mends how some of them stand. It draws nothing itself:
the game grows more of its own plants, by its own rules.

It is on by default. `wsmod\foliage_off` brings the game's own plants back while the game runs. Ideas that were measured
and dropped are in [tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game does

The game calls these plants clutter. Every ground texture (`WorldLayer.tbl`) can have up to four sets of them, and a set
(`WorldClutter.tbl`) has a density and up to six models.

The ground near the camera is divided into squares of 32 m. For each, a job grows the plants:

1. The main thread starts it (`FUN_140381300`), if one of the few places for a result is free.
2. A worker (`FUN_140381970`) tries 16 times the highest density of the square's sets, at most 8,000 times, to place a
   plant: at a random spot, of a set that grows there, and by chance, the less dense a set is the more rarely.
3. It makes room for all their points (`FUN_140389e30`) and writes them into one mesh.
4. The main thread sees that it is done and hands the mesh to the graphics card (`FUN_140381300` again).
5. When the square is too far away, its job is ended (`FUN_140383760`), or stopped if it still runs.

The job stops at 16,384 vertices or 65,536 indices. On the game's maps, only about two thirds of the plants that the
data asks for are grown, and the greenest squares lose more than half.

The random numbers start from the square's place, so the same plants stand in the same spots every time.

## More plants

`square_limits` changes four numbers in the job's code:

- the 16 becomes the density that was set (the shift by 4 is made a multiply of the same length), and the 8,000 grows
  with it;
- the limits become 65,535 vertices, as the mesh's indices are 16 bits, and 393,216 indices. With these about 98% of
  what the data asks for is grown at the game's density.

More tries come after those the game makes, so its own plants stay where they were and others are added between them.

Not everything gets all of it (`kept_sets`, `kept_lists`). A set whose density is lowered while the job starts ends up
with fewer plants, and this is used to hold back:

- **roads and floors**, which keep about the few weeds they have;
- **solid things**, such as stones, bones, crystals, and mushroom caps. The game never looks whether two of them touch.
  Each such set may get as dense as it can before half of its things stand well inside each other; many already are;
- **plants that hide the ground**, such as Algoroc's wheat: more would not show and only cost more.

## How they stand

Once the plants of a square are placed, and before their points are written, their records are changed
(`placed_plants`). It is done once for each, so drawing them costs no more.

- **Turned** (`turned_plants`). The curls of Celestion are flat pictures that all face one way, so a field of them is
  hardly there when seen from the side. They face any direction now. Other plants that the game always turns to the same
  angle, much of its grass among them, get up to 10 degrees to either side: a field still lies one way, but its tufts
  are not all alike.
- **Tipped up** (`grass_lean`). The sheets of 45 grass models lie 55 degrees or more from upright. They get 45 degrees,
  give or take 5, about the edge their blades grow from, so that the roots stay on the ground. The job ignores the
  slope for a few of these; it looks at a flag of the plant, which is set as the job starts.

How far each goes comes from its place (`place_number`), so it is the same every time.

## Plants that come out of a wall

The game places plants by the ground's texture only, and ground goes on under buildings and rocks. With more plants,
many come out through a wall. `wall_guard` leaves those out:

1. As the job starts, the main thread notes the solid triangles over the square, from the models and buildings in the
   game's own list, and holds on to these (`solid_things`).
2. Each plant is up to three lines from its root to its tips (`plant_outline`), as a tuft can be a meter wide.
3. On the worker, every triangle marks the plants near it whose line leaves through its front (`solid_shape`,
   `wall_sweep`). A plant that stands in front of a wall and leans into it stays: grass grows right up to walls.
4. The marked ones are shrunk to nothing, and as the job ends, what was held is let go.

It goes by the walls and not by the plants, as there are far fewer of them.

## The setting

`density_percent`, 300 by default, from 100 to 700: how many plants at most, in percent of the game's. The game's own
setting for the density of its clutter still applies on top.

When the density changes or `foliage_off` comes or goes, the scene's squares are emptied first, which stops their jobs.
Then the numbers are changed, and the game grows all squares again.

## What it costs

Measured with Wine and DXVK on a Radeon RX 7900 XT at 3440x1440.

Standing still, 2026-12-23. The first two rows are the game's frame rate where the processor and where the graphics card
holds it back:

| Density | 100 | 200 | 300 | 400 |
|---|---|---|---|---|
| Frames a second, held back by the processor | 137.0 | 136.8 | 136.4 | 136.5 |
| Frames a second, held back by the graphics card | 153.2 | 152.6 | 148.4 | 145.9 |
| Memory for the plants, in MB | 75 | 147 | 210 | 263 |

Riding fast through one zone, 2026-12-26, at a density of 300:

| | `foliage` | the game's own |
|---|---|---|
| Growing a square, on a worker | 5.6 to 8.9 ms | 2.2 to 2.4 ms |
| Handing it to the graphics card, on the main thread | 0.12 to 0.30 ms | 0.03 to 0.08 ms |
| Worst frame in ten seconds, for all squares | 0.8 to 1.7 ms, once 4.5 ms | 0.35 to 0.6 ms |
| Squares stopped by the limit | 3 of 372 | 121 of 344 |

`debug_log_squares` in `diagnostics.ini` logs the numbers of the second table. `debug_tune` takes the density from
`wsmod\foliage_density.txt` while the game runs.

## What it does not do

- Plants end 128 m from the camera, as in the game (its `lod.clutterDistance`).
- Bushes and larger flowers are props of the map, not clutter, and stay as they are.
- It has not been tested on Windows.

## Files

| File | What it does |
|---|---|
| `foliage` | starts the parts, and hooks the game's update of the squares for the off switch and the density |
| `square_job` | the hooks on the job: its start, when the plants are placed, and its end |
| `square_limits` | the numbers in the job's code |
| `kept_sets`, `kept_lists` | what does not get all of the density |
| `placed_plants` | changes the records of the placed plants |
| `turned_plants`, `grass_lean`, `place_number` | how far a plant is turned, or tipped up |
| `wall_guard` | leaves out what comes out of a wall |
| `plant_outline`, `wall_sweep`, and `platform/game`'s `solid_things` and `solid_shape` | the walls, the plants' lines, and where they meet |
| `plant_layout` | where the job keeps what |
| `square_log`, `density_tune` | the two debugging keys |
| `options` | the settings |

## Tests

The parts that only calculate have host tests in `tests/graphics/foliage`. `tests/wine/square_limits` stands in for the
game and its job: the numbers in the code, the off switch, the densities, how the plants stand, the walls, and the log.
How it all looks has no automated test.
