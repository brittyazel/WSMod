# How `lod` works

`lod` draws cheap stand-ins for the game's objects behind the view distance. The game has no simpler versions of its
models: one costs the same however far away it is, so the game draws none there. The stand-ins are made on the player's
computer, from the player's own game files, while a world loads. They are kept in video memory only (about 350 MB):
nothing of the game's is shipped, and nothing is written to the disk.

It is on by default, and works only where `distance_render` draws the land: the two look best together, and that one
sees to it that the graphics card has the memory for both. `wsmod\lod_off` turns it off while the game runs. Ideas that
were measured and dropped are in [tried-and-dropped.md](../research/tried-and-dropped.md).

## One way for every type

A type of objects is a row in the table of `object_types`: the ending and the folder of its models' files, what their
names must not have in them, how many pixels high its objects have to be, and which forms its stand-ins have. There
are rows for buildings and pieces of them, the sails of windmills, trees, plants, bushes, overgrowth, rocks, stumps,
what else there is of nature, from strain to bones, and what else was built, from signs to ships. The first row of a
model's ending and folder decides, also that it has no stand-in. Everything after that is the same for all. To cover
another type, add a row; then look at what it does to room and loading, and at the shapes.

## The forms

What is seen through, as trees are, becomes flat pictures; what is solid becomes a shape of few triangles. Which of
the finer forms an object gets goes by how high it is, in pixels, where its stand-in takes over: at the view distance.
`forms` has the table and the limits, `lod_sizes.h` the numbers that the shaders need too.

| Form | What it is | For what | Kinds there is room for |
|---|---|---|---|
| small picture | 48 x 96 pixels, from 8 sides | under 96 pixels | 256 |
| picture | 96 x 192, from 8 sides | the others | 128 |
| large picture | four pictures, each a quarter | 400 pixels and more | 32 |
| simple shape | 96 triangles | what is solid | 1024 |
| fine shape | 8 simple shapes that together are the model | 200 pixels and more, and what cannot be simple | 512 |
| finest shape | 24 of them | types with `detailed`, from 200 pixels | 80 |

- A *kind* is a model in one look and one form. `kind_list` gives each a number; one that no object has any more makes
  room for another.
- If there is no room in a form, a kind gets the next coarser one. Some places of the finer solid forms are kept for
  models that cannot be coarser: with a short view distance more are to be fine than there is room for.
- The small pictures are as many as Direct3D 11 allows in one array. In the most crowded places a few kinds of plants
  find none with a view distance of 256 m. So a type that is solid can say that it has no pictures (`no_pictures`): what
  cannot be made simple has nothing then.

## From the map to a stand-in

`game/map_squares` opens the map's files, squares of 512 m, the nearest first. For each square, on `lod`'s own thread:

1. `placed_models` finds the objects that stand on it, and `object_types` which of them have a stand-in.
2. Each object announces its model (`kinds`). Those that are new are read by this thread and the helpers together
   (`models_ahead`): their points and triangles, and how coarse they can be. `model_sizes` remembers how large each
   model is, so that the many that are too small are read once and take no number.
3. The objects are gone through again: each gets its kind and its place (`stand_ins`, `stand_in`), in blocks of 128 m.

Then the helpers of `game/map_squares` go on with each new kind (`model_kind`): they read its textures (`kept_textures`)
and make its simple shapes. The thread that renders puts finished kinds on the graphics card, for an eighth of each
frame's time (`model_pictures` draws the pictures, `simple_shapes` has the buffer).

While a loading screen is up it waits for all this, 20 seconds at most (`game/loading_screen`), and as many threads help
as the performance features take with `auto`. While the game is played two do.

When the view distance changes while the game is played (or the field of view, or the window's size), other forms and
other props are right. Once the setting has stood for a second all squares are read again; those there are stay until
all of what comes in a square's place is on the graphics card. The kinds of both need places meanwhile, so some keep a
coarser form than they would have after a loading screen.

| Threads | What they do |
|---|---|
| the one that renders | puts squares and kinds in, chooses, draws |
| `lod`'s own | goes through the squares; the only one that touches `kind_list` and `model_sizes` |
| the helpers | open files, read models and textures, make shapes |

`kinds` and `models_ahead` hold what they share, under a lock each. A number can go to another kind while a thread is
still at the last one: `turn` counts the kinds that had it, and what was begun for an earlier one is dropped.

## Reading the files

- `model_shape` reads models (`.m3`): points, triangles, and the layers of texture each part mixes. `building_shape`
  reads buildings (`.i3`), only the part that is seen from outside, in the look the map says, also those that are placed
  with their furniture (`.dgn`). `model_file` has what both share.
- `outside_only` takes out of a building what is not seen from any side: made simple, a wall that goes on under a roof
  came through it.
- Parts whose material is laid over what is behind it (its way of drawing, at `+0x14` of its record, is above 2: lights,
  webs) are left out. A layer's alpha is only holes if its record says so at `+0x08` (5: it is not).
- **What glows by itself** keeps its light in the solid forms. A layer's record says what tells how much of it glows
  (`+0x10`): a strength alone (`+0x60`), its texture's last channel, or the red or the blue of its second texture, the
  one with the way the surface faces; and in what color (`+0x108`). 63% of the buildings have such a layer and about
  half of what else was built: windows, strips, lanterns. Each corner of a simple shape has its share of it, so it is a
  soft patch of light and no window. It is drawn with the light it has in all close by, its halo counted
  (`game/far_glow`). The pictures of trees and plants have none.
- The points of a model with a skeleton are stored as they were fastened to its bones. `model_pose` puts them where the
  bones are at rest, if that fills the box in the file's head better. **A model that is far larger than that box was not
  understood and has no stand-in**: one such had left pieces of 250 m in the sky.
- The game's own loaders make objects that are tied to its streaming, so these readers are ours. The files themselves
  come through the game's function (`game/game_file`), and packed textures are read by `game/picture_file`.

## Making a simple shape

`simple_shape` draws pairs of points together, those first that change the surface least, until few enough triangles
are left. The textures become a color of each point.

- It is tried first without the textures. A model that is not as high or wide any more, or has less than 65% of its
  surface left, as a walkway of boards does, gets the finer form whatever its size. If that does not do either, as with
  sheets with holes, it gets pictures.
- Some surfaces are there twice in a model, once for each side. One is kept, and it shows both.

## Each frame

`stand_in` chooses, first by blocks: those that are too far, outside the picture, or hidden (`game/scene_view`, which
`occlusion_cull` answers) are left out. Then one by one: an object is drawn if it is in the picture, not too small to be
missed (nearer than 275 of its radii), not past the end of what is seen (1900 m), and as far as the game does not draw
it itself (`game/object_solid`), so that one goes as the other comes. The game draws nothing of a square of 32 m before
all that stands on it is loaded, which whoever travels fast is ahead of: until then the stand-in stays, however near. To
ask for each object whether it is hidden costs more than it saves.

What comes into reach at that end, or by its size, comes up in half a second, and goes in as long
(`game/object_arrival`, as `distance_render` has the game's own objects do): so whoever stands still has everything
whole. By distance, over the last 250 m, a tower stood there half gone, with the sky behind it showing through. What
touches a larger thing goes by the middle of that (`find_wholes`, as the squares are read, within each), or half a
building would be there.

A tower or a spire, over 300 m high and half as high again as wide, is a landmark. It is seen up to 2250 m away, as far
as the squares around are sure to be there, and the haze hides at most 80% of it: with all of it hidden it was a flat
patch that did not have the color of the sky behind it. Cliffs and crater walls look and end as the land they stand in.

`stand_in_drawing` draws them on the land (`game/far_view`), in two draws: all simple shapes as they lie, then all
pictures, upright and facing the camera, tested against the land's depth and the world's. Those that are coming or going
are drawn after them: first their depths, then only what is nearest at each pixel, or the parts of one thing would show
through each other.

## Tests

Most of it is pure C with host tests on files made up there. `kinds`, with the parts that threads share, runs under
ThreadSanitizer on what `tests/support/windows` has of Windows, and so does `game/map_squares`. No test draws anything.
None has the game's files either: after a change to a reader or to `simple_shape`, go through all models of a real
installation, and compare their sizes with the boxes in their files and their outlines before and after.
