# What the game's lighting takes in, and what ours does with it

WSMod missed for a long time that the game marks what glows by itself. So this goes the other way around: everything
the game's lighting reads, one by one, and whether WSMod's features keep it, change it, or leave it out. Done on
2026-12-31 for `WildStar64.exe` build 16042, from all versions of its light, haze, sky, model, building, land, and plant
shaders and the code that feeds them. What was fixed
since, and what was only read, says so.

## What a surface says of itself

| Where | What | Ours |
|---|---|---|
| G-buffer 1, color | its color | `terrain_detail` adds grain to the land's |
| G-buffer 1, alpha | how much of that is its own glow | `lighting`: brighter in HDR, halos; `ssao` leaves it alone. Far off only on what is solid (1) |
| G-buffer 2, x, y, z | two rows of the material table, and the mix of them | kept; far things are all lit as the middle one of the 69 |
| G-buffer 2, alpha | how strong its highlights and reflections are | kept; **far things have none** (4) |
| G-buffer 3, x, y | the way it faces | read |
| G-buffer 3, z | the sun's shadow where no shadow map reaches | `shadows` puts its own in its place, in a copy |
| G-buffer 3, alpha | how open it is to the sky | `ssao` puts its own there, in a copy |

The material table has a second kind of material, which lets light through: it is lit from behind, without shadows, and
bends what it reflects. WSMod does not touch it.

## What light there is

| What | Ours |
|---|---|
| The sky's light, nine numbers a color | `lighting` shares it out anew, for see-through things too since 2027-01-01 (3) |
| The sun's color and way | the same; `skybox` moves it |
| The color of its highlights | kept |
| How far its shadows are lifted | read: above a half it is indoors |
| **The clouds' shadow** (2) | kept in the detailed world, and the same in the far one since 2027-01-01 |
| The sky's picture, for reflections | kept; drawn every 100 ms |
| The fade from one area's light to the next's | kept |
| Lamps: all around, facing, highlights, two pictures, two distances | strength and reach changed, the rest kept |
| Haze: by distance, by the sky's picture, by area, and the fade at the view distance | kept; its own in the far land |

## Left out

1. **Far things do not glow.** A model's material says how much of each layer is glow. `lod` read the texture and not
   that, so lit windows and lamps on far buildings were as dark as their walls at night. Fixed on 2026-12-31 for what
   is solid ([lod.md](../graphics/lod.md)). Left: the pictures of trees and plants, and the far land.
2. **Far things have no cloud shadows.** The sun's light is multiplied by 1 - 0.6 * the cloud over a place. The 0.6 is
   one number for the whole game (`0xc56280`), and a switch of the scene's, which is on (read in the running game). The
   cloud is the alpha of the sky's cube picture, looked up 500 m up along one fixed way, 45 degrees up, in every zone.
   Fixed on 2027-01-01: the far land and what stands on it have the same, by the same arithmetic (`under_clouds` in
   `far_view.hlsl`). `godrays` are as much weaker under clouds since the same day. Left: the fixed way is not where
   `skybox` has the sun, near or far.
3. **See-through things keep the game's light.** Glass, particles, and ribbons read the same block of numbers as the
   rest, and `lighting` changed only what one function (`FUN_14025e8c0`) made of it for solid things. By day that was
   hardly a difference. At night they were lit by a brighter and bluer sky than what is around them: in a quarter of
   the zones with a night by 1.5 times or more. Fixed on 2027-01-01: the block itself is changed, where the game turns
   it into the camera's space (`FUN_140262c40`).
4. **Far things do not shine**: no highlights and no reflections. Hardly seen at that distance; not measured.

## Where it moves away from the game's look

Worked out from the sky files for level ground, in the 98 skies that have a day and a night, at noon and at midnight.

| What | How far | On purpose |
|---|---|---|
| Sunlit ground at noon | the same in every zone | yes |
| Shade at noon | 9% darker in the middle zone, 18% at most in nine of ten | yes |
| Open ground at night | 8% darker in the middle zone, 32% in one of ten | yes |
| **Shade at night** | 14% darker in the middle zone, 47% in one of ten (Deradune: 0.61 to 0.37) | yes, looked at again in Wilderrun and kept |
| The color of the night | the same since 2027-01-01; before that moonlight kept a tenth of its blue | yes |
| **The suns in the sky** | four times as bright | yes |
| A bright sky | 15% darker | yes |
| Rooms brighter than the shade outdoors | half way down to it | yes |
| Lamps outdoors | 25% to 125% of their strength, by the ground | yes |
| Shadows | to farther than the game's 45 m, and a little on the sky's light | yes |
| The sky | goes around; the night is from 18:00 to 6:00 in place of 22:00 to 2:00 | yes |
| Dim places that always look the same | they were taken for night; fixed, see below | no |

**Dim places.** A sky with no day of its own was judged by how bright it is, and a dark one was treated as a night. Of
658 such skies, dungeons', ships', and housing plots' among them, half had their shade at 76% of the game's or less.
That counts rooms and places marked as indoors too, which this never touched. Fixed on 2026-12-31: a night is told by
the hour alone (`wsmod_world_skies_night`). Open ground in them is as bright as the game has it now, and the shade at
99% in the middle one.
