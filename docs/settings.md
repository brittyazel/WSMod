# Settings

What every feature does, and its settings. For playing nothing here has to be changed.

`Client64/wsmod/settings.ini` configures every feature you play with. Each feature has a `[section]` named after it, and
every section starts with `enabled = yes` or `enabled = no` to switch it on or off. The sections come in five groups,
each under a banner: server, graphics, gameplay, performance, and fixes. The game reads the file only when it starts.

What is only for finding out how the game works or for debugging, the diagnostic features and every feature's `debug_*`
keys, is in `diagnostics.ini` next to it, made the same way the first time the game starts; nothing there is needed to
play. The diagnostic features are in [diagnostics.md](features/diagnostics.md).

The generated `settings.ini` has a comment above each setting saying what it does. A section looks like this:

```
[foliage]
enabled = yes
density_percent = 300
```

## The file

- The file is created on the first start with every feature's defaults; its first line says which version of WSMod
  made it (`# WSMod <version> settings`), so keep that line. A feature that is missing from it keeps its default, on
  or off. Delete the file to get a fresh one.
- **After an update.** The first time a new version of WSMod starts, it renames `settings.ini` and `diagnostics.ini`
  to `settings.ini.<old version>.bak` and `diagnostics.ini.<old version>.bak` (`.unversioned.bak` for files from
  before 0.2.0, whose first line has no version) and makes new ones with every new setting. Each value you changed in
  the old files is carried over, unless the setting is gone. A value that was only the old default, where the new
  version changed that default, takes the new default instead: in 0.2.0, the performance features that were off by
  default are now on, even in an older file that says `enabled = no`, and so is `lighting` in 0.4.0. A feature that
  has another name now keeps what you set under the old one (`terrain_fine_detail` is `terrain_detail` since 0.4.0).
  To keep one off, set it to `no` again in the new file. `wsmod.log` says what was kept.
- Lines starting with `#` are comments. Yes/no values accept `yes`, `no`, `true`, `false`, `1`, and `0`.
- A mistake in a key name or section name is warned about in `wsmod.log` and ignored. A syntax error rejects the whole
  file: features then run with their defaults, except the custom server, which does nothing.

## Switching a feature off while the game runs

Many features can be turned off without a restart, to compare: create an empty file with the name given below in the
`wsmod` folder, and delete it to turn the feature on again.

All features below are on by default.

## Server

### `custom_server`

Says where the game finds all that a server provides: supplies its command-line arguments, and leads the web addresses
the game has of its own to the server (see [custom-server.md](features/custom-server.md)). In `diagnostics.ini`,
`debug_dump_errors = yes` leaves the dump of the game's memory in the reports of errors that the game goes on after.

### `args_fixer`

Removes the program name from the front of the command line, which the game needs to start. It has no settings.

### `patch_times`

Lets the game start whatever the dates of the files in its `Patch` folder are. The game compares the date of each
`Patch\*.index` file with the one noted in `Patch\Patch.index`. If they are more than two seconds apart, as they can be
after copying or unpacking the game, it opens the old launcher, which looks for a patch server that is gone: "Patch
failed. Failed to connect to patch server. (a02f0067)". This leaves out the comparison of the dates only. The game still
checks the size and the content (by its SHA-1) of each file, and the files are not changed. It has no settings.

## Graphics

### `shadows`

Sharper sun shadows that show further away. The game spreads one shadow map over so much ground that its shadows come
out soft. This gives what is near you finer maps of its own: the characters around you, whose shadows get a crisp
edge, and the scenery within about 40 m, that in the shade of tall trees too, which the game gives no shadow.

Every shadow's edge is smoothed, sharp where it meets what casts it and softer further away. Shadows also take away a
tenth of the sky's light, so they still show where the sun is weak (fully only with `ssao` on).

`shadow_distance_m` (default 70, 45 to 90) sets how far from the camera shadows show; they are as sharp at any
distance. The game's own end at 45 m with its highest shadow option, and at 32 or 23 m with lower ones. Ours cannot go
further than the game's map does: with a lower option they can end sooner than you ask for, at about 50 m with a map
of 2048 texels.

The soft dark disc the game draws under each character is left out, but drawn as before if you turn shadows off in the
game's options. The game's map is drawn only every second frame, and what casts a shadow too far off to show is left
out of it: both save time in a crowd.

An empty file `wsmod\shadows_off` in the game folder turns the feature off while the game runs; deleting it turns it
on again. Its parts have such files too (`reuse_shadow_map_off`, `skip_far_shadows_off`, `skip_blobs_off`).

With `skybox` on, shadows come from its sun and moon.

How it works, what each part costs, and the diagnostics: [shadows.md](graphics/shadows.md)

### `ssao`

Ambient occlusion, which the game does not have: creases, corners, and the ground under things get darker. The sky's
light gets all of it, through the game's own ambient-occlusion slot, and the sun's and lamps' light gets a fifth of
it; fog, water, particles, and the interface are not touched.

`strength` sets how dark: 250, the default, is the look that was chosen, and 125 is a little over half as much; it
looks 0.6 m around each point and reaches 300 m from the camera, but leaves and grass too far away to be told apart
(from 12 m, wholly from 35 m) are left alone, where it only made shifting dark blobs.

It is worked out with Intel's ASSAO for every pixel, which takes about 0.6 ms of a Radeon RX 7900 XT at 3440x1440,
twice a frame.

How it works: [ssao.md](graphics/ssao.md).

For checking it, and not for play: `debug_show_ao = yes` shows only the occlusion (the scene goes gray), and
`debug_log_cost = yes` logs its GPU time.

### `cmaa2`

Smooths jagged edges with Intel's [CMAA2](https://github.com/GameTechDev/CMAA2) in place of the game's FXAA, and calms
the flicker of grass, twigs, and far things as you move. CMAA2 follows each edge, of color as well as of brightness,
and changes only the pixels it runs through. As that alone flickers more than FXAA does, a part of the last frame is
mixed in: half of it near by and 65% far away, from where the camera's movement says each thing was.

Measured on screenshots moved by parts of a pixel, near things flicker 19 to 30% less than with FXAA and far ones 41
to 45% less; far things look a little softer. What moves by itself can leave a short, faint trail.

It takes 0.22 ms of a Radeon RX 7900 XT a frame at 3440x1440, where FXAA takes 0.13, and about 95 MB of the graphics
card's memory at that size.

Keep FXAA on in the game's settings: CMAA2 takes its place (its level then makes no difference), and with it off there
is no smoothing at all. It works too where the game draws the world smaller than the screen, as with its setting
"Low". The interface is not touched. It has no settings; an empty file `wsmod\cmaa2_off` in the game folder brings
FXAA back while the game runs, to compare.

How it works: [cmaa2.md](graphics/cmaa2.md).

### `terrain_detail`

Fine grain on the ground up close. The game stretches each ground texture over 1 to 128 m, so near the camera the
ground looks blurred next to everything else, though the textures are already used at full size.

Where the ground is that close, this adds the fine detail of the same texture, read again 8.5 times smaller, to its
color and bumps, and where it is stretched the most, as on many cliffs, a second, still finer one. Distant ground,
the textures' colors, and where each one shows are left as they were. Rocks and other things that stand on the ground
are not changed.

An empty file `wsmod\terrain_detail_off` in the game folder turns it off while it is there, to compare.

How it works: [terrain-detail.md](graphics/terrain-detail.md).

For checking it: `debug_show_detail = yes` tints the ground green where it is drawn with the grain, red by how much,
and blue by how much of the second one.

### `foliage`

Fuller grass and small plants. The game grows them itself on the ground near the camera, but sparsely, and stops at a
fixed size, so the greenest places lose more than half of theirs.

This grows up to `density_percent` of the game's number (default 300, from 100 to 700) and raises that size. The
game's own plants stay where they were, and more are added by the same rules: hardly any on roads, stones and other
solid things only as many as fit, and no more where grass already hides the ground.

Celestion's flat curls, which all face one way in the game, face any direction, grass whose tufts all lie alike varies
a little, and grass that lies nearly flat stands up more. Plants that come out through a wall, a rock, or a floor are
left out. More plants cost the graphics card time and memory.

An empty file `wsmod\foliage_off` in the game folder brings the game's own plants back while it is there, to compare.

How it works: [foliage.md](graphics/foliage.md).

For checking it: `debug_log_squares = yes` logs how much was grown and how long it took, and `debug_tune = yes` takes
the density from the file `wsmod\foliage_density.txt` while the game runs.

### `lighting`

Light that comes from somewhere. In the game most of the light comes from the whole sky, even most of the sun's, so a
shadow is hardly darker than the ground around it. This gives the sun some of that light back, so that shadows are
darker than what the sun shines on, and lamps are stronger in the dark and weaker on bright ground.

Half of the sunlight in the sky's light goes to the sun by day (none at night). Where the night sky's own light is
bright, about half of it goes, so that shadows in the moonlight are dark; a zone whose nights are dark already keeps
it. The night is as blue as in the game.

A lamp outdoors is as strong as the ground can take without losing its detail, between 25% and 125% of the game's
strength, and reaches 15% further; inside the same goes for the light on the room's floor, but no lamp there is made
stronger than the game's. A room, or a cave, with more light on its floor than the shade outdoors has comes half way
down to that; a darker one stays as it is.

A bright sky is a little darker behind its clouds: in the game it is as bright as white, so they hardly show; and over
Celestion's, which is a painting of treetops, a soft haze hides its coarse pixels by day. The suns are four times as
bright, so that they shine. On the character screen the light is the game's own.

See-through things and particles keep the game's light. Bright things also keep their shading and color.

The game adds up its light in 8-bit pictures, which cut off everything brighter than white, so a bright sky, the sun,
lit screens, and glints go flat, and their color shifts. This makes those pictures 16-bit float and gives colors past
white back a fifth of the hue that is lost when red, green, and blue are each cut off at white; the very brightest go
to white. Colors up to white are left as they were. The glow around bright things takes light up to twice white, so
the sun, screens, and glints glow more.

How it looks is not a setting: its values were chosen together, and with those of `shadows` and `ssao`, which it looks
best with.

To compare, put an empty file named `lighting_off` in the `wsmod` folder while playing: the light is the game's own
until you delete it.

It uses more video memory (about 60 MB at 3440x1440) and some GPU time.

**HDR** (`hdr`, off by default, experimental): on an HDR monitor, what is brighter than white (the sun, glints, lit
screens) is shown brighter than white, and everything in finer steps, so slow changes of color show fewer bands. White
things in the world, such as clouds, are shown up to 1.6 times as bright as without HDR, less if paper white is near the
peak. Lamps, signs, and screens, which the game marks as glowing by themselves, are raised most, colored ones too.
Darker tones, strong colors such as orange ground, and the interface stay as they are, or nearly.

- Turn HDR on in the system first. With DXVK on Windows, put `dxgi.enableHDR = True` into `dxvk.conf` too; Windows' own
  Direct3D needs nothing more. On Linux the game must run on Wine's Wayland driver, with DXVK's HDR allowed
  (`DXVK_HDR=1`; Bottles and Proton have a setting for each), on a desktop that can show HDR.
- Play in a window or borderless: the game's exclusive full screen cannot show HDR.
- `hdr_paper_white_nits` (`auto`) is how bright plain white is, and with it the whole picture and the interface. Raise it in a
  bright room and lower it in a dark one. The nearer it is to the peak, the less the sun and lights stand out. `auto`
  takes what Windows shows other programs' white with, and 203 nits under Wine, the standard's: then the game is as
  bright as without HDR.
- `hdr_peak_nits` (`auto`) is the brightest your monitor can show; its maker or a review says it. Too high, and the sun and
  bright clouds lose their detail; too low, and they are dull. `auto` takes what the monitor says, 1000 nits at most, but
  some say too much. Where it is not known, as mostly under Wine, `auto` is 450.
- `wsmod.log` says whether frames are shown in HDR, or why not. Where they cannot be, the game looks as without it.
- To compare, put an empty file named `lighting_hdr_off` in the `wsmod` folder while playing.

In `diagnostics.ini`, `debug_tune = yes` reads other values for the light from `wsmod\lighting_tune.txt` while the
game runs, for working on them.

How it works: [lighting.md](graphics/lighting.md).

### `distance_render`

Looks best together with `lod`, without which the distant land is bare. Distant mountains instead of a wall of white.
In the game the world fades into the color of the sky before your view distance, and behind it there are only flat
shapes in that color.

With this the land goes on for about 2 km: made of the same rock, snow, and grass as close by, mixed the same way, and
lit by the sun, the moon, and the sky like everything else, but in less detail without buildings, and with trees only
if `lod` is on. So your view distance is how far you see those and the ground in detail, not where the world ends.

Over its last quarter the ground goes over into the far land little by little, so that it does not change all at once
as you walk; trees and buildings fade in and out within half a second as they come into reach and leave it, all parts
of a building together, and are whole in between, not half see-through. Haze hides the land more and more, and over
its last 250 m it fades into the sky. A light haze lies over the distance; the thick fog some places have of their own
stays, and so does the haze under water.

The sea goes on to the horizon, also past the edge of a map; rivers and lakes still end at your view distance.

The land is read from the game's own files in the background, already while a world loads; until it is there, and
where a map has none, the distance is the game's.

It uses about 75 MB of video memory for the land and 20 MB more at 3440x1440 (on a graphics card with less than 5 GB
of its own it stays off, and `lod` with it: `wsmod.log` says so), and little of the graphics card's time: on the
maintainer's computer (a Radeon RX 7900 XT) nothing that could be measured facing mountains, as the game no longer
draws a far land of its own, and 0.6 ms a frame at a shore with the far sea in view. With `occlusion_cull` on, land
hidden behind walls or hills is not drawn.

So far looked at in Algoroc, Galeras, Western, and a city, on foot and from taxis, and once on Windows.

How it works: [distance-render.md](graphics/distance-render.md).

An empty file `wsmod\distance_render_off` in the game folder brings the game's own distance back while it is there.

### `lod`

Only with `distance_render`, and the two look best together: trees, plants, rocks, coral, bones, buildings, and large
props on the distant mountains. The game draws nothing behind the view distance, and has no simpler versions of its
models that could be drawn there cheaply.

This makes some: flat pictures of each kind of tree and plant from eight sides, and simple shapes of rocks, canyon
walls, buildings, and what else is large (signs, ships, bridges), both finer for the largest ones, made on your
computer from your own game files while a world loads (none are shipped, and none are written to the disk).

They stand where the real ones stand, up to 2 km away, and each goes as the game's own comes up. The game leaves small
things out long before the view distance, and those have theirs from there on. The loading screen stays until they are
there.

It takes about 350 MB of video memory, and like `distance_render` it needs a graphics card with 5 GB or more.

### `godrays`

Beams of sunlight in the air where the sun comes through trees or past buildings.

They show when you look toward the sun, and high up: none up to 8 m above your feet, in full from 26 m. Light is only
ever added, and only where the air is sunnier than around it, so open places stay clear. None under water.

Needs the game's own shadows turned on. 0.25 to 0.4 ms of the graphics card's time a frame at 3440x1440 on a Radeon RX
7900 XT, and in a crowd in Thayd, where the processor is the limit, about 0.2 ms of the frame (89.5 against 91 FPS).

Seen in Celestion and Algoroc, by day and by moonlight, under Wine and DXVK; on Windows it was run once. What flies
more than 15 m above you leaves no streak of shade in them (nor, farther than about 40 m off, a shadow on the ground).

With `skybox` on they come from its sun and moon, in full while that stands at least 38 degrees high and not at all
below 27.

How it works: [godrays.md](graphics/godrays.md).

### `skybox`

A sky that goes around. The game's sun comes up, stops, and goes down again on the same side, and its moon is up by day.
With this the sun goes from the west to the east from 6 to 18 on the world's clock and the moon from the south to the
north from 18 to 6, so day and night are as long as each other (about 1 hour 45 minutes each), and the sky gets light
and dark with them.

A planet, the stars, and the nebulas go around as the sun does, the farther the slower. The rings are those of Nexus
itself, seen from the ground: the moon goes around with the one it is in, and the nearer one passes in front of them, a
little faster.

`shadows` and `godrays` follow the sun and moon while this is on, and the light on things comes from there too if one
of the two is on and so are the game's own shadows; without it shadows come from one direction, 45 degrees up, as in
the game. Where the sun hands over to the moon the light goes out for a few seconds and comes up from the other side.

Algoroc's two nebulas, small pictures over a large part of the sky, are smoothed and drawn smaller. Some skies, as
Wilderrun's, have a moon that the game never shows: here it is seen at night, where the light comes from.

A sky without a sun, as in a cave, stays the game's, and so does one with a single mood, as light at midnight as at
noon, as many smaller places have.

Only what you see changes: the server is told nothing. Looked at through whole days in Algoroc, Celestion, Galeras,
Whitevale, Malgrave, Wilderrun, and a part of Ellevar.

An empty file `wsmod\skybox_off` in the game folder brings the game's own sky back while it is there.

How it works: [skybox.md](graphics/skybox.md).

## Gameplay

### `map_zoom`

The mouse wheel zooms the zone map in small steps, each a quarter larger than the last, and glides from one to the next.
What is under the mouse stays there. It goes from the whole zone to three times the size of the map's picture; the
game's closest was twice. One turn past the whole zone is the continent, as before. The buttons + and - still go from
one of the game's own sizes to the next, and keep the middle of the map in place. Which markers are shown changes at the
game's own sizes, too. After zooming with the wheel, as after moving the map with the mouse, it stays where it is when
your character walks. The game has one picture for each zone, of 2048 x 2048 pixels, so the closest zooms are larger but
not sharper. On a 4K screen, where the game's map could not be zoomed at all, it can be. Leave `wide_map` on with it:
without that the closest zooms have the game's black bars on a wide screen. It has no settings.

### `autoloot`

Off by default: set `enabled = yes` to turn it on. Takes the loot around you by itself, half a second after it drops,
as the game's own key for it does (V, if you have not changed it): items within 30 m, and cash. What you get is up to
the server, as with the key; loot that needs a roll or is given out by a master is left alone until that is settled.
Items that bind when they are picked up are taken like any others.

It waits while your bags have fewer empty places than there are items around: the key takes all at once, and a server
like Bezgelor sends what does not fit by mail. Cash alone needs no place. For loot that cannot be taken it tries again
less and less often, up to every 30 seconds.

The game's icon for loot does not come up for what is about to be taken. It does when the bags lack room, in a group
that is left alone, and for what three tries did not get, about 3.5 seconds after it fell; the key works then as ever.

| Setting | Default | |
|---|---|---|
| `in_groups` | `no` | `yes`: also in a group or a raid. Loot that is free for all goes to whoever takes it first, so ask the others |

## Performance

### `job_workers`

Four changes to how the game spreads its work over threads. The game starts one worker thread per logical CPU, and
they all take turns at one lock: this starts fewer, by default one per physical core (`workers`: `auto`, the default,
or a number from 1, capped at the logical CPUs and at 32, the game's own limit).

The main thread helps with the update of the scene's objects instead of waiting for the workers, and runs jobs it
waits for that no worker has picked up yet (an empty file `wsmod\main_helps_off` in the game folder turns that off
while it is there). And the land's squares, which it sorts from near to far for each view as a dozen tiny jobs, are
sorted whole on the thread that asks.

On an 8-core, 16-thread CPU under Wine, a busy city spot ran at 75 FPS with 8 workers and at 70 with 16 or 4.

`parallel_draws` and `texture_jobs` follow `workers`: their `threads` count the main thread, `auto` is as many as
there are workers (with `job_workers` off, one per logical CPU), and 0 is refused.

`debug_log_levels = yes` logs every 10 seconds what the main thread did of this work.

How it works, with the measurements: [job-workers.md](performance/job-workers.md)

### `parallel_draws`

Experimental. The game sends every draw to the graphics card from its main thread, which is what limits the frame
rate. This records the draws of the terrain, of the main scene's models and buildings, of what is see-through
(particles, glows, and glass), and of the shadow map on several threads at once (`threads`, the main thread counted:
`auto`, the default, as many as the game's job system has workers, or a number from 1, where 1 records nothing, capped
at the logical CPUs and 32) into Direct3D 11 command lists, which the main thread then only plays back.

Each thread draws through its own copy of the game's renderer onto its own deferred context. In one spot at a 600 m
view distance it took about 2 ms a frame off the main thread, about 13 FPS (84 to 97).

Where the graphics driver cannot record command lists itself (AMD's on Windows), playing them back costs the main
thread about what recording them saves; there the main thread records none and plays each piece back as soon as
another thread has recorded it, so the two overlap (an empty file `wsmod\parallel_draws_other_playback` in the game
folder plays them back the other way while it is there, to compare; DXVK records command lists itself, and runs
WildStar on Windows too: see [DXVK.md](DXVK.md)).

Creating an empty file `wsmod\parallel_draws_off` in the game folder turns it off while the game runs, to compare;
deleting it turns it back on. `wsmod\parallel_buildings_off` does so for the buildings alone, and
`wsmod\parallel_see_through_off` for what is see-through.

`debug_log_cost = yes` logs every 10 seconds how long recording and playing back took, how each thread's share went,
and what the locks cost; `debug_log_passes = yes` logs the game's render passes, how long each takes, and what it
draws.

### `pose_cull`

Experimental. The game works out the poses of many characters that nothing on screen will show, and this leaves them
out. Some it works out only to tell how far away a character is, which is how it picks the detail of its textures: one
that nothing drew is measured to its middle instead, as the game does for others (68.7 to 84.4 FPS facing a city
crowd, 99.7 to 143.8 with the crowd behind the camera; an empty file `wsmod\skip_distance_poses_off` in the game
folder turns that off while the game runs, to compare).

It also leaves out the poses and the shadows of characters when neither they nor their shadows can show: 77.9 to 84.4
FPS facing the crowd, 122.5 to 143.7 with it behind the camera; an empty file `wsmod\skip_unseen_off` turns that off
while the game runs.

Props whose shadows cannot show are left out of the sun's shadow map too: about 0.1 ms a frame in three city views, 2
FPS at 136; an empty file `wsmod\skip_unseen_shadows_off` turns that off.

And it works the faces (their shape, eyes, and blinks) of characters more than 40 m from the camera out about twice a
second instead of every frame, 80.1 to 84.4 FPS facing the crowd; an empty file `wsmod\skip_far_faces_off` turns that
off while the game runs.

And it does not look for the ground under a character again while it hardly moves: the game looks for it in every
frame for a bone of most characters, about 265 times a frame facing a city crowd, and this keeps each answer for about
a second (81.8 to 84.4 FPS there); an empty file `wsmod\reuse_ground_off` turns that off while the game runs.

How it works is in [pose-cull.md](performance/pose-cull.md).

`debug_log_cost = yes` logs every 10 seconds how many were left out.

(Up to 0.2.0 this was `parallel_poses`, which worked those first poses out ahead on other threads; a settings file's
`[parallel_poses]` section does nothing now, so if you had turned that off, turn `pose_cull` off instead)

### `occlusion_cull`

Experimental. The game draws every prop, building, and piece of ground (terrain tile) inside the camera's view, even
one hidden behind another building. This shrinks each frame's depth buffer on the GPU, reads it back a few frames
later without waiting, moves it to the current camera, and has the game skip each prop, building, terrain tile, and
piece of far land it would draw that is entirely behind what that depth holds, just as it skips what is outside the
view. What it hides behind something still casts its shadow.

All of it together gave 79.4 to 83.4 FPS facing a city crowd, 118.6 to 138.0 with the crowd behind the camera, and
83.9 to 167.5 facing a wall with the crowd behind it. Of that, leaving out hidden buildings gave 165.2 to 169.0 FPS
facing a wall with much of a city behind it, and nothing measurable in a crowded street or indoors, where the game
draws only what it sees through doorways; an empty file `wsmod\hide_rooms_off` turns that off while the game runs.

`hide_characters` (`yes` by default) does the same for characters, with what they wear and their effects: facing a
wall with a city crowd behind it (264 of 266 characters hidden), 110.5 to 167.5 FPS; about 1 where the crowd is in
plain sight. An empty file `wsmod\hide_characters_off` turns that off while the game runs.

Anything in doubt is drawn; something that comes out from behind a moving thing can appear a frame or two late. In
game (3440x1440) it found about half the props in view hidden in a busy city street, 91% behind a wall and about 30%
in an open battle zone.

Creating an empty file `wsmod\occlusion_cull_off` in the game folder turns it off while the game runs, to compare;
deleting it turns it back on.

How it works is in [occlusion-cull.md](performance/occlusion-cull.md).

In diagnostics.ini, `debug_log_counts = yes` logs every 10 seconds how many were in view and hidden, how old the depth
was, and what it cost; `debug_count_only = yes` counts without skipping anything.

### `job_signals`

Experimental. The game makes a system event for every job of its job system, signals it when the job is done, under
the one lock all of its threads share, and closes it, though most jobs nobody waits for. Under Wine making, first
signaling, and closing one each take 11 to 13 microseconds, and in a city the game makes about 3,650 jobs a second,
nearly all on the main thread. This keeps whether a job is done in memory beside it and asks the system only when a
thread really sleeps; the job is still marked done and signaled together, under the lock.

Standing in a busy city spot, an on/off comparison gave 85 against 76 FPS (+12%, Wine). On Windows the saving is
likely much smaller; it was not measured.

While the file `wsmod\job_signals_off` is in the game folder, new jobs get their system events back. It has no
settings.

How it works, with the measurements: [job-signals.md](performance/job-signals.md)

### `texture_jobs`

Experimental. Every texture the game loads is a chain of five small jobs on its job system (reading the file's header,
checking it, reading the rest, decoding it, making the texture), and each job takes the job system's one lock, which
all of the game's threads share; running into a new place starts up to about 1,400 loads a second and crowds that
lock.

This hands the texture loader jobs of WSMod's own that answer the same calls and are kept without that lock: the
header and decode work runs on threads of WSMod's, one less than `threads` and at least one (`threads` counts the main
thread as the other features do, though it runs none of this work: `auto`, the default, as many as the game's job
system has workers, or a number from 1, capped at the logical CPUs and 32), the file reads and the texture's making
still run where the game runs them. The loading is the game's own code.

On an 8-core CPU under Wine, a ride and a run through Thayd averaged 127 FPS with it (and with the loads' starts off
the main thread too, which has been taken out since) and 124 without, close to what chance can do; starting a texture
takes the main thread about 25 µs instead of 61.

While the file `wsmod\texture_jobs_off` is in the game folder, new loads run on the game's own jobs again.

In `diagnostics.ini`, `debug_log_counts = yes` logs every 10 seconds how many texture jobs ran this way, and
`debug_check = yes` logs any texture job older than 10 seconds (a call the game makes that these jobs do not expect is
always logged, once for each kind).

How it works, with the measurements: [texture-jobs.md](performance/texture-jobs.md)

### `script_checks`

Experimental. The interface and the addons are scripts, and the game stops one that hangs (after 15 seconds; some
after 2.5). By a mistake in the game it looks for that at every single line of every script, about 1,450 times a frame
in a city, and runs all scripts as if they were being debugged. This has it look after every 10,000 instructions, as
was probably meant: a script that hangs is still stopped, and the scripts take less time (about 0.1 ms a frame in a
city, too little to see in the frame rate). It has no settings.

### `bone_matrices`

Experimental. For every bone of every character that moves the game works out a matrix, and does so in a way that
makes the processor wait for its own memory four times a bone: about 2.1 ms a frame over all threads facing a city
crowd. This works out the same numbers, to the last bit, without the wait, in about a fifth of the time. That spares
all threads some work, but is too little to see in the frame rate (82.5 FPS with and without it facing a city crowd).
It has no settings; an empty file `wsmod\bone_matrices_off` in the game folder turns it off while the game runs, to
compare.

### `sky_reflections`

Experimental. Water and metal reflect the sky from a picture that the game draws anew in every frame, though it hardly
changes, and not at all when you turn the camera. This has it drawn ten times a second. It helps where the graphics
card is the limit, out in the open (130 to 141 FPS in one place), and hardly in cities.

It has no settings; an empty file `wsmod\sky_reflections_off` in the game folder turns it off while the game runs, to
compare.

## Fixes for the game's own mistakes

### `asset_names`

A fix for a mistake of the game itself. It asks for 116 of its files by a wrong name (a folder misspelled `Missles`, a
letter lost, a path pasted twice), does not find them, and goes without: weapons without their own textures, spell
effects, and props that do not show. For the picture shown once the server has been silent for 7 seconds it even writes
an error report into its `Errors` folder each time.

This gives it the file that was meant, only when there is none by the name it asked for.

Five more files, what the skies of Auroria, Malgrave, and a few other places have shiny things mirror, are not in the
game at all: it wrote up to four error reports, with a dump of its memory each, as such a sky was loaded. It gets
those of other skies of the same places. Names whose right file is not certain are left as they are. `wsmod.log` says
which files it gave, once each.

In `diagnostics.ini`, `debug_log_missing = yes` also logs each file the game asks for that is nowhere.

### `sky_seams`

A fix for a mistake of the game itself. The skies of Everstar Grove, of its burned area, and of the Cryo-Plex (which
houses can have too) are painted on a box around you, and lines showed where two of its sides meet; clouds were cut and
shifted along them.

The game left out the outermost strip of each picture, and in Everstar Grove the pictures' last pixels are a little
off in color. This has the sides meet as they were painted. A few streaks of cloud were not painted to fit across an
edge, and still show it. It has no settings.

### `flat_water`

A fix for a mistake of the game itself. Where water has no waves, far out at sea for one, the game divides by zero and
draws it black; its white haze mostly hides that, but not with `distance_render`. This has it drawn as flat water.

### `steady_wind`

A fix for a mistake of the game itself. The game bends grass and small plants in the wind less the higher the frame
rate: at 165 FPS about a sixth as far as at 30. This has them bend as they do at 30 FPS at any frame rate.

It has no settings; an empty file `wsmod\steady_wind_off` in the game folder turns it off while the game runs, to
compare.

### `addon_sizes`

A fix for a mistake of the game itself. An addon can ask how much memory an addon takes (`Apollo.GetAddonInfo`, which
addon managers may use), and the game crashed if that one uses a table as the key of another, as in
`{[window] = true}`; or it counted too little. This has it count such tables like all others. `Apollo.GetObjectSize`
crashed the same way when given more than one value, and no longer does. It has no settings.

### `item_icons`

A fix for a mistake of the game itself. Much ordinary gear has the icon of something else: a gas mask that of a helmet
with a visor, some boots that of pants. This gives a piece the one of the game's own icons that shows it, where there is
one that clearly does, in all of its colors: 37 models of helmets, 20 of shoulders, 16 of chests, 9 of pants, 16 of
boots, 12 of gloves, and 13 of weapons. Another 37 models of helmets, 27 of shoulders, 30 of
chests, 22 of pants, 38 of boots, 21 of gloves, and 23 of weapons that no icon shows get one of the same kind if theirs
shows something else, like goggles for a hood, a shirt for a breastplate, or a psyblade with fewer blades. All else
keeps the icon it has. What is worn looks as before. It has no settings.

### `wide_map`

A fix for a mistake of the game itself. Zoomed all the way in, the zone map was cut off at 2048 pixels, with black bars
beside it on a wider screen, and above and below on one that is also higher. This has it fill the screen. One step
further out the whole map is 2048 pixels wide, so a wider screen still has bars there. It has no settings.
