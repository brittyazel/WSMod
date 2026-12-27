// shadow_filter.hlsl - the shadow filter's shaders (see shadow_filter.h)
//
// Every shadowed LightSunSkyPS variant takes its shadow as lerp(its 3x3 lookup, G-buffer t2.z, fade), fade = (|view
// position|^2 * cb1[14].w)^2, and skips the lookup altogether once fade reaches 1; t2.z (a shadow baked into the
// G-buffer, for beyond the reach) is read for nothing else. So filter_ps works out the shadow its own way, with the
// game's fade toward t2.z, into a texture of ours (`shadow`); compose_ps writes it into the blue channel (t2.z) of a
// copy of the G-buffer texture (d3d11/lighting_gbuffer); and the lighting draw reads that copy as t2, with the cb1
// whose fade never lets it look itself. The game's G-buffer is not touched.
//
// Three maps are read: the game's, the characters' (t11) and the scenery's (t12), each through a Place: the shadow-map
// uv and depth of a pixel's view-space position, as the game finds them (cb1 rows 11-13), and the plane of the surface
// there, so a wide disk does not shade a surface with itself: the plane of the geometry, from the depth of the pixels
// beside it (the G-buffer normal has the textures' bumps in it, whose tilts shaded flat ground in grainy patches).
//
// blocks_ps: for each 4x4 pixels, whether a map leaves them all lit, or shades them all, or neither: about nine blocks
// in ten are settled so, and filter_ps reads no map for them. settle_ps carries what is neither a little further.
//
// filter_ps, for the rest: what casts the shadow is looked for first, and the disk grows with the distance from it:
// sharp where an object meets the ground, softer further out, as the sun's own shadows are. Only what could reach the
// point counts, so something low far to the side does not. Up to 1.9 texels the 6x6 texels round the point are read at
// once and weighted by the disk, which has no grain; wider, 16 taps look and 16 bilinear comparisons filter, on a disk
// (a Vogel spiral turned by one of 16 angles in a 4x4 pattern), and compose_ps averages the pattern out. Its second
// channel is the share of the sky light left: a shadow takes `ambient` of it, with ambient_height_m only one cast from
// near the surface; and so does a character's, so it still shows under a canopy, where there is no sun; and the
// scenery's.
//
// Compiled ahead of time into shadow_filter_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_sizes.h"

cbuffer LightingCamera : register(b0) { // the lighting's cb0, as the game bound it
    float4 pixel_to_uv;
    float4 uv_to_view;
    float4 depth_to_distance;
};

cbuffer Light : register(b1) { // the lighting's cb1, as the game bound it
    float4 light[WSMOD_LIGHT_ROWS];
};

cbuffer Filter : register(b2) {
    float radius_m; // every edge's softness: the disk's radius on the ground
    float penumbra_per_m; // how much the radius grows for each metre between the shadow and what casts it; 0: not
    float max_radius_m; // the radius at most, and how far around the taps look for what casts the shadow
    float blocked_sign; // +1: the game's comparison passes for a depth at most the map's (LESS, LESS_EQUAL), else -1
    float ambient; // how much of the sky light a full shadow takes away too (0-1)
    float ambient_height_m; // only shadows cast from at most this far off the surface take sky light
    float characters; // 1: t11 is the character map: the characters around the player are in it, not in the map
    float character_radius_m; // radius_m and penumbra_per_m for the characters' shadows
    float4 character_window; // the character map's uv from the map's: uv * .x + .yz (a window around the player); and
                             // how much of it fades in over each unit of that uv from its sides
    float2 character_depth; // the character map's depth from the map's: depth * .x + .y
    float character_penumbra_per_m;
    float scenery; // 1: t12 is the scenery map
    float4 scenery_window; // as the characters'
    float2 scenery_depth;
    float reach; // light[14].w for how far shadows show; never less far than the game's
    float ambient_in_shade; // as `ambient`, for a character's shadow where it stands in another
    float sunlight; // how much of its light the sun or moon gives (0-1)
    float sunk_m; // how far something has sunk since the map was drawn: as much nearer the light nothing shades
    float scenery_sunk_m; // the same for the scenery map
    float unused;
};

#define AMBIENT_FADE_M 2.0 // beyond ambient_height_m, a shadow's share of the sky light fades out over this far
// (the same for the scenery map's shadows: WSMOD_SCENERY_HEIGHT_M and WSMOD_SCENERY_FADE_M)
// The shadow of what is less than this far below that map's top fades out, wherever it falls: a trunk that reaches
// through the top shades its own bark, and that shadow ended in a hard line. (The fade above stays: without it the
// trees' shadows would change more as the player walks up and down a slope.)
#define SCENERY_TOP_FADE_M 10.0

Texture2D<float4> gbuffer : register(t2); // the game's: normal in .xy, its shadow for beyond the reach in .z
Texture2D<float> scene_depth : register(t3); // the game's hardware depth
Texture2D<float> shadow_map : register(t9);
SamplerComparisonState compare_linear : register(s10); // the game's comparison, with bilinear filtering
SamplerState plain : register(s11); // a plain one, for the overviews' gathers
Texture2D<float4> shadow : register(t10); // compose_ps: filter_ps's result
Texture2D<float> character_map : register(t11); // filter_ps: the characters around the player, close up
// filter_ps: the scenery around the player and the characters farther off, without what is some 25 m above the player
Texture2D<float> scenery_map : register(t12);
// the overviews of those two (nearest_ps, spread_ps): the depth nearest the light around each place in them
Texture2D<float> character_overview : register(t13);
Texture2D<float> scenery_overview : register(t14);
Texture2D<float> overview_source : register(t15); // nearest_ps: a map; spread_ps: nearest_ps's result
Texture2D<float4> blocks : register(t15); // settle_ps: blocks_ps's result; filter_ps: settle_ps's

cbuffer Overview : register(b3) { // nearest_ps and spread_ps
    float4 used; // nothing is in the map but from uv .xy to .zw
    int spread; // how many tiles the filter's search can reach from one, rounded up
    int3 not_used;
};

#define TAPS 16
#define GOLDEN_ANGLE 2.39996323
#define DEPTH_STEP (1.0 / 65535.0) // of the 16-bit map
#define SLOPE_BIAS_TEXELS 1.5 // how far along the surface's slope a comparison allows for
#define STEEPEST 4.0 // the steepest slope the game's and the scenery's map take as it is, in metres up a metre across
// A face that runs along the sunlight closer than this (metres up a metre across: 76 and 83 degrees off it) fades out
// of the scenery's map: metres of it lie in a texel, whose rows showed as stripes on the flat side of a big rock. The
// game's map, coarser and with ten times the depth bias, has the same scenery and shows none.
#define EDGE_ON_FROM 4.0
#define EDGE_ON_TO 8.0
#define STEEP_LIFT_TEXELS 1.5 // how far off a steeper surface its point is taken
#define STEEP_CLEAR_M 0.35 // and how much higher than it must be what casts a shadow on it, in metres
// the disk is never narrower: below 1.2 the map's texel steps show through, and at that the edges of what sways in the
// wind, or of all with a sun that moves, sparkled as they went from texel to texel. Up to NARROW_TEXELS it costs the same
#define LEAST_RADIUS_TEXELS 1.8
#define LEAST_CHARACTER_TEXELS 1.0
#define CHARACTER_LIFT_TEXELS 1.0 // how far off a character's surface its point is taken
#define CHARACTER_STEEPEST 12 // the steepest slope in the characters' map taken as it is, in metres up a metre across
#define CHARACTER_BIAS (3 * DEPTH_STEP) // of these maps' own depth: 7 mm in the characters', 5 mm in the scenery's

// The game's map fades in over a tenth of it from its sides. How far it goes from the camera follows from its size in
// texels, the shape of the screen and how low the light is: 96 m whichever way the camera looks at 4096 on a 21:9
// screen, but 50 m at the game's usual 2048 on a 16:9 one, less than shadows are to show. Over 2% of it the end of the
// shadows was a line on the ground that went with the camera.
#define GAME_FADE_IN 10.0

#define BLOCK_REACH_TEXELS 1.5 // how far past a block's own ground blocks_ps looks for an edge
#define RING_TAPS 8 // and how many texels it reads further out, for the edges of wide penumbras
#define SETTLE_REACH 2 // blocks: how far settle_ps carries a wide penumbra
#define WIDE 0.15 // of max_radius_m: a penumbra settle_ps carries that far
#define NARROW_TEXELS 1.9 // a disk this wide fits in the 6x6 texels round the point, which near_shadow reads
// (8x8 for wider ones was tried: it needs so many registers that each pixel cost more, settled ones too)

/// How shadows fade out with the distance: they are gone where its square times this is 1.
///
/// @return It.
float faded_by() {
    return min(reach, light[14].w);
}

/// The depth nearer the light of two.
///
/// @param a  One.
/// @param b  The other.
/// @return It, by the game's comparison.
float nearer_light(const float a, const float b) {
    return blocked_sign > 0 ? min(a, b) : max(a, b);
}

/// The depth nearest the light in one tile of a map: the first step of its overview. A pixel whose surroundings hold
/// nothing nearer the light than itself is lit, and most of these maps are empty: one read in place of 24.
///
/// @param position  The tile (+0.5).
/// @return The depth, or the far end where the map is known to be empty.
float nearest_ps(const float4 position : SV_Position) : SV_Target {
    float2 size;
    overview_source.GetDimensions(size.x, size.y);
    const float2 corner = floor(position.xy) * WSMOD_OVERVIEW_TILE;
    float nearest = blocked_sign > 0 ? 1 : 0;
    if (any(corner / size > used.zw) || any((corner + WSMOD_OVERVIEW_TILE) / size < used.xy)) {
        return nearest;
    }
    [loop]
    for (uint y = 0; y < WSMOD_OVERVIEW_TILE; y += 2) {
        [loop]
        for (uint x = 0; x < WSMOD_OVERVIEW_TILE; x += 2) {
            const float4 four = overview_source.Gather(plain, (corner + float2(x, y) + 1) / size);
            // (nearer_light three times over the four compiled, with fxc 8.0, into code that left x and y out)
            const float lowest = min(min(four.x, four.y), min(four.z, four.w));
            const float highest = max(max(four.x, four.y), max(four.z, four.w));
            nearest = nearer_light(nearest, blocked_sign > 0 ? lowest : highest);
        }
    }
    return nearest;
}

/// The nearest of the tiles around one too, as far as the filter's search reaches: the overview.
///
/// @param position  The tile (+0.5).
/// @return The depth nearest the light within reach of any place in the tile.
float spread_ps(const float4 position : SV_Position) : SV_Target {
    int2 size;
    overview_source.GetDimensions(size.x, size.y);
    const int2 tile = int2(position.xy);
    float nearest = blocked_sign > 0 ? 1 : 0;
    [loop]
    for (int y = -spread; y <= spread; y++) {
        [loop]
        for (int x = -spread; x <= spread; x++) {
            const int2 at = clamp(tile + int2(x, y), 0, size - 1);
            nearest = nearer_light(nearest, overview_source.Load(int3(at, 0)));
        }
    }
    return nearest;
}

/// Tap i of TAPS on a disk of radius 1 (a Vogel spiral), turned by (cos, sin) `turn`.
///
/// @param i     The tap, 0 to TAPS - 1.
/// @param turn  The cosine and sine of the angle to turn the disk by.
/// @return The tap's offset from the disk's centre.
float2 disk(const uint i, const float2 turn) {
    const float r = sqrt((i + 0.5) / TAPS);
    const float a = i * GOLDEN_ANGLE;
    const float2 d = float2(cos(a), sin(a)) * r;
    return float2(d.x * turn.x - d.y * turn.y, d.x * turn.y + d.y * turn.x);
}

/// How far along the view the scene is at a pixel, in metres (the sky: very far).
///
/// @param pixel  The pixel.
/// @return The distance along the view, from the hardware depth (t3).
float view_distance(const int2 pixel) {
    const float depth = scene_depth.Load(int3(pixel, 0));
    return depth_to_distance.x / (depth * depth_to_distance.y + depth_to_distance.z);
}

/// The view-space position of the scene at a pixel, as LightSunSkyPS finds it.
///
/// @param pixel  The pixel.
/// @return Its view-space position, in metres (-z ahead).
float3 view_position(const int2 pixel) {
    const float along = view_distance(pixel);
    const float2 uv = (float2(pixel) + 0.5 - 0.5) * pixel_to_uv.xy + pixel_to_uv.zw;
    return float3((uv * uv_to_view.xy + uv_to_view.zw) * along, -along);
}

/// The geometry's normal at a pixel, in view space, from the positions beside it: on each axis the side nearer in
/// depth, so a pixel at an object's edge takes its own surface's slope.
///
/// @param pixel  The pixel.
/// @param here   Its view-space position (view_position).
/// @return The unit normal, facing the camera.
float3 geometry_normal(const int2 pixel, const float3 here) {
    const float3 left = here - view_position(pixel - int2(1, 0));
    const float3 right = view_position(pixel + int2(1, 0)) - here;
    const float3 up = here - view_position(pixel - int2(0, 1));
    const float3 down = view_position(pixel + int2(0, 1)) - here;
    const float3 across = abs(left.z) < abs(right.z) ? left : right;
    const float3 along = abs(up.z) < abs(down.z) ? up : down;
    float3 n = normalize(cross(across, along));
    return dot(n, here) > 0 ? -n : n; // toward the camera
}

/// A point of the scene in one of the maps, and how that map is read there. Depths are counted so that a greater one is
/// always further from the light, whichever way the map's go (blocked_sign).
struct Place {
    float3 at; // uv, and the depth less the bias
    float2 slope; // how the surface's depth changes with a texel
    float texels; // the map's size
    float depth_per_m;
    float texels_per_m; // on the ground
    float radius; // the disk's radius with what casts the shadow at the surface, in texels
    float grow; // and how much it grows for each unit of depth between them
    float least; // the narrowest it may be
    float most; // and the widest
    float shown; // how much of this map's shadow shows here (1 but at the map's sides, 0 outside)
    float2 sky; // a shadow takes sky light from what casts it up to .x metres above, and none from .y further
    float cut; // 1: the map's top is cut off, so the shadow of what is near it fades out (SCENERY_TOP_FADE_M); 0: not
};

/// What a pixel or a block of them needs of all three maps.
struct Places {
    Place game;
    Place character;
    Place around; // the scenery's
};

/// A pixel's plane in the game's map, and that map's scale.
struct Ground {
    float3 at; // uv and depth
    float2 slope; // how the depth changes with uv
    float uv_per_m;
    float depth_per_m;
    float3 normal;
};

/// The scene at a pixel in the game's map: its point there, and the plane of its surface.
///
/// @param pixel  The pixel.
/// @param view   Its view-space position (view_position).
/// @return The plane, and the map's scale.
Ground ground_at(const int2 pixel, const float3 view) {
    Ground ground;
    const float4 point_at = float4(view, 1);
    ground.at = float3(dot(point_at, light[11]), dot(point_at, light[12]), dot(point_at, light[13]));
    // the map's scale: uv a metre on the ground (the map rows less their part along the depth row, which points up),
    // and depth a metre
    const float3 a = light[11].xyz;
    const float3 b = light[12].xyz;
    const float3 c = light[13].xyz;
    const float3 up = normalize(c);
    ground.uv_per_m = 0.5 * (length(a - dot(a, up) * up) + length(b - dot(b, up) * up));
    ground.depth_per_m = length(c);
    // how the plane's depth changes with uv: the normal through the inverse transpose of the rows, whose determinant
    // cancels out
    ground.normal = geometry_normal(pixel, view);
    const float nx = dot(ground.normal, cross(b, c));
    const float ny = dot(ground.normal, cross(c, a));
    const float nz = dot(ground.normal, cross(a, b));
    ground.slope = abs(nz) > 1e-20 ? -float2(nx, ny) / nz : 0;
    return ground;
}

/// The point in one of the maps.
///
/// @param ground    The point and its plane in the game's map.
/// @param window    The map's window (character_window); for the game's map its own uv, and GAME_FADE_IN.
/// @param depth     The map's depth from the game's map's (character_depth).
/// @param size      The map's size, in texels.
/// @param bias      Its bias, in its own depth.
/// @param steepest  The steepest slope taken as it is, in metres up a metre across.
/// @param softness  The disk's radius on the ground, and how much it grows a metre from what casts the shadow.
/// @param least     The narrowest the disk may be, in texels.
/// @param sky       Up to how many metres above what casts a shadow has it take sky light, and over how many more that
///                  fades out.
/// @return The place.
Place place_in(const Ground ground, const float4 window, const float2 depth, const float size, const float bias,
               const float steepest, const float2 softness, const float least, const float2 sky) {
    Place place;
    place.texels = size;
    place.at.xy = ground.at.xy * window.x + window.yz;
    place.depth_per_m = ground.depth_per_m * depth.x;
    place.texels_per_m = ground.uv_per_m * window.x * size;
    const float steep = steepest * ground.depth_per_m / ground.uv_per_m;
    place.slope = clamp(ground.slope, -steep, steep) * depth.x / (window.x * size) * blocked_sign;
    // a comparison reads texels up to a texel away on the surface's slope: on a steep face (a step's riser) they differ
    // by more than the map's depth bias, and the face shades itself in stripes. So each allows a texel and a half of it
    const float allowed = (abs(place.slope.x) + abs(place.slope.y)) * SLOPE_BIAS_TEXELS + bias;
    place.at.z = (ground.at.z * depth.x + depth.y) * blocked_sign - allowed;
    place.radius = softness.x * place.texels_per_m;
    place.grow = softness.y / place.depth_per_m * place.texels_per_m;
    place.least = least;
    place.most = max_radius_m * place.texels_per_m;
    const float2 from_side = min(place.at.xy, 1 - place.at.xy);
    place.shown = saturate(min(from_side.x, from_side.y) * window.w);
    place.sky = sky;
    place.cut = 0;
    return place;
}

/// How far a surface runs along the sunlight, one way or the other.
///
/// @param ground  A point and its plane in the game's map.
/// @return 0 up to half of STEEPEST, 1 from there on.
float steep_share(const Ground ground) {
    const float slope = max(abs(ground.slope.x), abs(ground.slope.y)) * ground.uv_per_m / ground.depth_per_m;
    return smoothstep(0.5, 1, slope / STEEPEST);
}

/// The point of a surface that runs almost along the sunlight, taken off it, and lifted by STEEP_CLEAR_M. All of such a
/// face (the front edge of a plank) lies in a texel or two of the map, which hold what is at its top as often as the
/// face; and where it leans a little away from the light its own top shades it. Both came out as even teeth, darkest
/// at its foot, on a face the game lights from another direction.
///
/// @param ground  The point and its plane in the game's map.
/// @param texels  How many texels of the map the point is for there are to the game's map's uv.
/// @return The point, moved by steep_share of that.
Ground off_steep(const Ground ground, const float texels) {
    const float share = steep_share(ground);
    const float3 lift = ground.normal * share * STEEP_LIFT_TEXELS / (ground.uv_per_m * texels);
    Ground lifted = ground;
    lifted.at += float3(dot(lift, light[11].xyz), dot(lift, light[12].xyz), dot(lift, light[13].xyz));
    lifted.at.z -= share * STEEP_CLEAR_M * ground.depth_per_m * blocked_sign;
    return lifted;
}

/// The pixel's place in each of the maps.
///
/// @param pixel  The pixel.
/// @param view   Its view-space position (view_position).
/// @return The places; a map that is not there has `shown` 0.
Places places_at(const int2 pixel, const float3 view) {
    const Ground ground = ground_at(pixel, view);
    const float steepness = 1 - abs(dot(ground.normal, normalize(light[13].xyz)));
    float2 size;
    const float2 whatever_height = float2(1e6, 1);
    Places places;
    shadow_map.GetDimensions(size.x, size.y);
    // (a steep face allows a step of the map's depth more, for its rounding)
    places.game = place_in(off_steep(ground, size.x), float4(1, 0, 0, GAME_FADE_IN), float2(1, 0), size.x,
                           DEPTH_STEP * (2 + steepness) + sunk_m * ground.depth_per_m, STEEPEST,
                           float2(radius_m, penumbra_per_m), LEAST_RADIUS_TEXELS,
                           float2(ambient_height_m, AMBIENT_FADE_M));
    scenery_map.GetDimensions(size.x, size.y);
    places.around = place_in(off_steep(ground, scenery_window.x * max(size.x, 1)), scenery_window, scenery_depth,
                             max(size.x, 1),
                             CHARACTER_BIAS + 2 * DEPTH_STEP + scenery_sunk_m * ground.depth_per_m * scenery_depth.x,
                             STEEPEST,
                             float2(radius_m, penumbra_per_m), LEAST_RADIUS_TEXELS,
                             float2(WSMOD_SCENERY_HEIGHT_M, WSMOD_SCENERY_FADE_M));
    const float slope = length(ground.slope) * ground.uv_per_m / ground.depth_per_m;
    places.around.shown *= scenery * (1 - smoothstep(EDGE_ON_FROM, EDGE_ON_TO, slope));
    places.around.cut = 1;
    // a character's point is taken a texel off its surface, and steeper slopes as they are: its triangles are small and
    // steep, and shade themselves in stripes otherwise
    character_map.GetDimensions(size.x, size.y);
    const float3 lift = ground.normal * CHARACTER_LIFT_TEXELS / (ground.uv_per_m * character_window.x * max(size.x, 1));
    Ground lifted = ground;
    lifted.at += float3(dot(lift, light[11].xyz), dot(lift, light[12].xyz), dot(lift, light[13].xyz));
    places.character = place_in(lifted, character_window, character_depth, max(size.x, 1),
                                CHARACTER_BIAS + 2 * DEPTH_STEP, CHARACTER_STEEPEST,
                                float2(character_radius_m, character_penumbra_per_m), LEAST_CHARACTER_TEXELS,
                                whatever_height);
    places.character.shown *= characters;
    return places;
}

/// How much of a shadow takes sky light, by how far up what casts it is, and how near the top of a map that is cut off.
///
/// @param place  The place it falls on.
/// @param gap    How far above the surface it is, in the map's depth (which runs straight up).
/// @return The share, 0-1.
float takes_sky(const Place place, const float gap) {
    const float by_height = 1 - saturate((gap / place.depth_per_m - place.sky.x) / place.sky.y);
    // (such a map's depth is 0 at its top)
    const float below_top_m = (place.at.z - gap) * blocked_sign / place.depth_per_m;
    return by_height * lerp(1, smoothstep(0, SCENERY_TOP_FADE_M, below_top_m), place.cut);
}

/// How far above the surface's plane what a texel holds is.
///
/// @param place   The place.
/// @param offset  The texels' middles from the place, x in .xyzw's order.
/// @param down    The same, y.
/// @param stored  What they hold.
/// @return For each, how much nearer the light than the plane, in the map's depth: above 0, it casts a shadow on it.
float4 gaps(const Place place, const float4 offset, const float4 down, const float4 stored) {
    const float4 gap = place.at.z + place.slope.x * offset + place.slope.y * down - stored * blocked_sign;
    const float4 empty = blocked_sign > 0 ? (stored > 0.9999 ? 1 : 0) : (stored < 0.0001 ? 1 : 0);
    return empty > 0 ? -1 : gap;
}

// ---- blocks_ps and settle_ps: where filter_ps has nothing to do

// What a block says of a map, in one channel: 0, lit; 1 to 127, wholly shaded, and by how much of it that takes sky
// light; 128 to 255, neither or not known, and the widest penumbra near, of max_radius_m.
#define LIT_BELOW (0.5 / 255)
#define MIXED_FROM 128
#define MIXED_STEPS 127
#define MIXED_ABOVE ((MIXED_FROM - 0.5) / 255)
float say_shaded(const float share) { return (1 + round(share * 126)) / 255; }
float say_mixed(const float radius) { return (MIXED_FROM + round(saturate(radius) * MIXED_STEPS)) / 255; }
bool is_mixed(const float said) { return said > MIXED_ABOVE; }
bool is_lit(const float said) { return said < LIT_BELOW; }
float said_share(const float said) { return (said * 255 - 1) / 126; }
float said_radius(const float said) { return (said * 255 - MIXED_FROM) / MIXED_STEPS; }

/// Whether a block of pixels is wholly lit or wholly shaded by a map.
///
/// @param map       The map.
/// @param place     The place of a pixel in the block's middle.
/// @param low       The block's own ground in the map: its least uv,
/// @param high      and its greatest.
/// @param off_m     How far the block's corners are off the middle's plane, in metres; 0: it is flat.
/// @param ring      The turn of the ring of texels read further out (cos, sin).
/// @return What to say of it.
float block_in(const Texture2D<float> map, const Place place, const float2 low, const float2 high, const float off_m,
               const float2 ring) {
    const float2 from = (low - place.at.xy) * place.texels - BLOCK_REACH_TEXELS;
    const float2 to = (high - place.at.xy) * place.texels + BLOCK_REACH_TEXELS;
    const float2 stride = max((to - from) / 3, 2);
    const bool sparse = max(stride.x, stride.y) > 8; // not all of the texels are read
    // (fxc 8.0 warns that a variable may not be set at this return, X4000: none is missed. With the return written as a
    // branch round the whole of it, in a function of its own, it fails with an internal error.)
    [branch] if (sparse && off_m > 0) {
        return say_mixed(0); // two surfaces far apart: settle_ps has the blocks beside it say how wide a penumbra is
    }
    // (sparse and flat, a surface seen edge on, only gets told how wide a penumbra is)
    const float2 centre = place.at.xy * place.texels;
    const float2 own_ground = max(-from, to) - BLOCK_REACH_TEXELS;
    const float loose = off_m * place.depth_per_m;
    float highest = 0; // the gap of what is furthest above, of what may shade the block
    float lowest = 1e9; // and nearest
    float casting = 0;
    float hole = 1e9; // how near the nearest texel is that shades nothing
    [unroll]
    for (uint i = 0; i < 9 + RING_TAPS / 4; i++) {
        float4 stored;
        float4 x;
        float4 y;
        [flatten] if (i < 9) { // 3x3 gathers over the block's ground
            const float2 corner = floor(centre + (from + to) * 0.5 + (float2(i % 3, i / 3) - 1) * stride + 0.5);
            stored = map.Gather(plain, corner / place.texels);
            x = corner.x - centre.x + float4(-0.5, 0.5, 0.5, -0.5);
            y = corner.y - centre.y + float4(0.5, 0.5, -0.5, -0.5);
        } else { // the ring
            [unroll]
            for (uint k = 0; k < 4; k++) {
                const float2 offset = disk(((i - 9) * 4 + k) * (TAPS / RING_TAPS) + 1, ring) * place.most;
                const float2 texel = floor(clamp(centre + offset, 0, place.texels - 1));
                stored[k] = map.Load(int3(texel, 0));
                x[k] = texel.x + 0.5 - centre.x;
                y[k] = texel.y + 0.5 - centre.y;
            }
        }
        const float4 gap = gaps(place, x, y, stored);
        const float4 out_x = max(abs(x) - own_ground.x, 0);
        const float4 out_y = max(abs(y) - own_ground.y, 0);
        const float4 away = max(sqrt(out_x * out_x + out_y * out_y) - 0.5, 0);
        const float4 reach = place.radius + max(gap, 0) * place.grow * 1.2 + BLOCK_REACH_TEXELS;
        const float4 casts = gap > -loose && gap > -0.5 && away <= reach ? 1 : 0;
        casting += dot(casts, 1);
        const float4 above = casts * gap;
        highest = max(highest, max(max(above.x, above.y), max(above.z, above.w)));
        const float4 below = casts > 0 ? gap : 1e9;
        lowest = min(lowest, min(min(below.x, below.y), min(below.z, below.w)));
        const float4 lets_by = gap <= loose ? away : 1e9;
        hole = min(hole, min(min(lets_by.x, lets_by.y), min(lets_by.z, lets_by.w)));
    }
    if (casting == 0 && !sparse) {
        return 0;
    }
    const float radius = min(place.radius + highest * place.grow, place.most);
    if (hole > radius + BLOCK_REACH_TEXELS && place.shown >= 1 && !sparse) {
        const float nearest_share = takes_sky(place, lowest);
        const float furthest_share = takes_sky(place, highest);
        if (abs(nearest_share - furthest_share) < 0.02) {
            return say_shaded(nearest_share);
        }
    }
    return say_mixed(radius / place.most);
}

/// block_in, for a map of what is around the player: with nothing by its overview, or outside its window, the block is
/// lit without looking further.
///
/// @param map       The map.
/// @param overview  Its overview.
/// @param window    Its window.
/// @param place     The place of a pixel in the block's middle.
/// @param low       The block's own ground in the game's map: its least uv,
/// @param high      and its greatest.
/// @param off_m     How far the block's corners are off the middle's plane.
/// @param ring      The turn of the ring.
/// @return What to say of it.
float block_around(const Texture2D<float> map, const Texture2D<float> overview, const float4 window, const Place place,
                   const float2 low, const float2 high, const float off_m, const float2 ring) {
    const float2 own_low = low * window.x + window.yz;
    const float2 own_high = high * window.x + window.yz;
    float said = 0;
    [branch] if (all(own_high > 0) && all(own_low < 1)) {
        // the furthest from the light the surface is, anywhere the search looks from the block
        const float2 reach = place.most + max(own_high - place.at.xy, place.at.xy - own_low) * place.texels;
        const float furthest = place.at.z + dot(abs(place.slope), reach) + off_m * place.depth_per_m;
        const float2 tiles = place.texels / WSMOD_OVERVIEW_TILE;
        const int2 first = clamp(own_low * tiles, 0, tiles - 1);
        const int2 last = clamp(own_high * tiles, 0, tiles - 1);
        const float4 four = float4(overview.Load(int3(first, 0)), overview.Load(int3(last, 0)),
                                   overview.Load(int3(first.x, last.y, 0)), overview.Load(int3(last.x, first.y, 0)));
        const float4 nearest = four * blocked_sign;
        [branch] if (min(min(nearest.x, nearest.y), min(nearest.z, nearest.w)) < furthest) {
            said = block_in(map, place, own_low, own_high, off_m, ring);
        }
    }
    return said;
}

/// For each block of WSMOD_SHADOW_BLOCK x WSMOD_SHADOW_BLOCK pixels and each of the maps, whether the block is wholly lit, wholly shaded or
/// neither: most are one of the first two, and cost filter_ps nothing.
///
/// @param position  The block (+0.5).
/// @return What it says of the game's map, the characters' and the scenery's.
float4 blocks_ps(const float4 position : SV_Position) : SV_Target {
    int2 screen;
    scene_depth.GetDimensions(screen.x, screen.y);
    const int2 corner = int2(position.xy) * WSMOD_SHADOW_BLOCK;
    const int2 middle = min(corner + WSMOD_SHADOW_BLOCK / 2, screen - 2);
    const float3 view = view_position(middle);
    const Places places = places_at(middle, view);
    const float3 normal = geometry_normal(middle, view);
    float2 low = places.game.at.xy;
    float2 high = low;
    float off_m = 0;
    float nearest = -view.z;
    [unroll]
    for (int i = 0; i < 4; i++) {
        const float3 at = view_position(min(corner + int2(i & 1, i >> 1) * (WSMOD_SHADOW_BLOCK - 1), screen - 1));
        const float2 uv = float2(dot(float4(at, 1), light[11]), dot(float4(at, 1), light[12]));
        low = min(low, uv);
        high = max(high, uv);
        off_m = max(off_m, abs(dot(normal, at - view)));
        nearest = min(nearest, length(at));
    }
    float fade = nearest * nearest * faded_by();
    if (fade >= 1) {
        return 0; // all of it beyond the shadows' reach
    }
    off_m = off_m < 0.01 + 0.001 * nearest ? 0 : off_m * 3;
    // each of 2x2 blocks turns its ring another way, and settle_ps takes what those around it found: 32 places in which
    // to find an edge far off
    static const float2 TURNS[4] = {
        float2(1, 0), float2(0.9239, 0.3827), float2(0.7071, 0.7071), float2(0.3827, 0.9239)
    };
    const float2 ring = TURNS[(uint(position.x) & 1) + (uint(position.y) & 1) * 2];
    float4 said = 0;
    [branch] if (scenery > 0) {
        said.z = block_around(scenery_map, scenery_overview, scenery_window, places.around, low, high, off_m, ring);
    }
    [branch] if (!is_lit(said.z) && !is_mixed(said.z) && said_share(said.z) > 0.99) {
        said.x = say_shaded(1); // a full shadow from the scenery takes all that the game's map could: no need to look
    } else {
        said.x = block_in(shadow_map, places.game, low, high, off_m, ring);
    }
    [branch] if (characters > 0) { // (in the shade too, where a character's takes more)
        said.y = block_around(character_map, character_overview, character_window, places.character, low, high, off_m,
                              ring);
    }
    return said;
}

/// blocks_ps's result with each edge carried a little further, so no shadow ends at a block's side: a block that is
/// lit, or shaded, beside one that is not is neither; and a wide penumbra, whose last sliver a block may miss, reaches
/// SETTLE_REACH blocks.
///
/// @param position  The block (+0.5).
/// @return The same as blocks_ps.
float4 settle_ps(const float4 position : SV_Position) : SV_Target {
    int2 size;
    blocks.GetDimensions(size.x, size.y);
    const int2 at = int2(position.xy);
    const float4 own = blocks.Load(int3(at, 0));
    float3 widest = -1; // the widest penumbra near (-1: none is neither lit nor shaded)
    float3 lit = 0;
    float3 shaded = 0;
    [unroll]
    for (int y = -SETTLE_REACH; y <= SETTLE_REACH; y++) {
        [unroll]
        for (int x = -SETTLE_REACH; x <= SETTLE_REACH; x++) {
            const float3 said = blocks.Load(int3(clamp(at + int2(x, y), 0, size - 1), 0)).xyz;
            const bool beside = abs(x) + abs(y) <= 1;
            const float3 mixed = said > MIXED_ABOVE ? 1 : 0;
            const float3 radius = mixed > 0 ? (said * 255 - MIXED_FROM) / MIXED_STEPS : -1;
            widest = max(widest, beside ? radius : (radius >= WIDE ? radius : -1));
            if (beside) {
                lit = max(lit, said < LIT_BELOW ? 1 : 0);
                shaded = max(shaded, (1 - mixed) * (said < LIT_BELOW ? 0 : 1));
            }
        }
    }
    const float3 unknown = own.xyz > MIXED_ABOVE ? 1 : 0;
    const float3 edge = widest >= 0 || lit * shaded > 0 ? 1 : 0;
    const float3 mixed = (MIXED_FROM + round(saturate(widest) * MIXED_STEPS)) / 255;
    return float4(max(unknown, edge) > 0 ? mixed : own.xyz, 0);
}

// ---- filter_ps and compose_ps

static const uint PATTERN[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; // 4x4 Bayer

/// The shadow from the texels right round the point, all read at once: what casts it and the shadow itself both come
/// from them, each weighted by how much of it the disk covers, so it has no grain.
///
/// @param map    The map.
/// @param place  The place.
/// @return How lit it is, and how far above the surface what casts the shadow is (in the map's depth).
float2 near_shadow(const Texture2D<float> map, const Place place) {
    const float2 centre = place.at.xy * place.texels;
    const float2 start = floor(centre + 0.5) - 3;
    const float base = max(place.radius, place.least);
    float4 casts[9];
    float4 away[9];
    float sum = 0;
    float count = 0;
    uint i;
    [unroll]
    for (i = 0; i < 9; i++) {
        const float2 corner = start + float2(i % 3, i / 3) * 2 + 1;
        const float4 stored = map.Gather(plain, corner / place.texels);
        const float4 x = corner.x - centre.x + float4(-0.5, 0.5, 0.5, -0.5);
        const float4 y = corner.y - centre.y + float4(0.5, 0.5, -0.5, -0.5);
        const float4 gap = gaps(place, x, y, stored);
        away[i] = sqrt(x * x + y * y);
        casts[i] = gap > 0 ? 1 : 0;
        const float4 counts = casts[i] * saturate(base + gap * place.grow + 1 - away[i]); // what could reach the point
        sum += dot(counts, gap);
        count += dot(counts, 1);
    }
    if (count <= 0) {
        return float2(1, 0);
    }
    const float gap = sum / count;
    const float reach = max(min(place.radius + gap * place.grow, NARROW_TEXELS), place.least) + 0.5;
    float shade = 0;
    float total = 0;
    [unroll]
    for (i = 0; i < 9; i++) {
        const float4 weight = saturate(reach - away[i]);
        shade += dot(weight, casts[i]);
        total += dot(weight, 1);
    }
    return float2(1 - shade / total, gap);
}

/// The shadow where the disk is too wide to read every texel in it: 16 taps look for what casts it, and 16 bilinear
/// comparisons filter it. compose_ps averages out the grain.
///
/// @param map     The map.
/// @param place   The place.
/// @param radius  How far to look, in texels.
/// @param turn    The pixel's turn of the disk (cos, sin).
/// @return As near_shadow.
float2 wide_shadow(const Texture2D<float> map, const Place place, const float radius, const float2 turn) {
    const float2 centre = place.at.xy * place.texels;
    float sum = 0;
    float count = 0;
    uint i;
    [unroll]
    for (i = 0; i < TAPS; i++) {
        const float2 offset = disk(i, turn.yx * float2(-1, 1)) * radius; // a quarter-turn from the filter's
        const float stored = map.Load(int3(clamp(centre + offset, 0, place.texels - 1), 0));
        const float gap = place.at.z + dot(place.slope, offset) - stored * blocked_sign;
        // only what could reach the point: something low and far to the side does not shade it
        if (gap > 0 && length(offset) <= place.radius + gap * place.grow + 1) {
            sum += gap;
            count += 1;
        }
    }
    if (count <= 0) {
        return float2(1, 0);
    }
    const float gap = sum / count;
    const float narrowed = max(min(place.radius + gap * place.grow, radius), place.least);
    float lit = 0;
    [unroll]
    for (i = 0; i < TAPS; i++) {
        const float2 offset = disk(i, turn) * narrowed;
        const float reference = (place.at.z + dot(place.slope, offset)) * blocked_sign;
        lit += map.SampleCmpLevelZero(compare_linear, place.at.xy + offset / place.texels, reference);
    }
    return float2(lit / TAPS, gap);
}

/// The shadow from one of the maps where its block does not settle it.
///
/// @param map     The map.
/// @param place   The place.
/// @param said    What the block says: the widest penumbra near.
/// @param turn    The pixel's turn of the disk.
/// @param grainy  Set to 1 if compose_ps must average the pixel.
/// @return How lit it is, and how much of the shadow takes sky light by the caster's height.
float2 shadow_from(const Texture2D<float> map, const Place place, const float said, const float2 turn,
                   inout float grainy) {
    const float radius = said_radius(said) * place.most;
    float2 found = float2(1, 0);
    [branch] if (place.shown > 0) {
        [branch] if (radius <= NARROW_TEXELS) {
            found = near_shadow(map, place);
        } else {
            found = wide_shadow(map, place, radius, turn);
            grainy = 1;
        }
    }
    return float2(lerp(1, found.x, place.shown), takes_sky(place, found.y));
}

/// How lit a pixel is by each map, and how much of the shadow takes sky light by the caster's height.
struct Shares {
    float2 game;
    // a character's takes it whatever its height, as no canopy is in its map (by height, a tree to harvest, which is a
    // character to the game, lost its crown's shadow once it was wholly inside the map)
    float character;
    float2 around; // the scenery's
};

/// What the pixel's block says of it, for the maps it settles.
///
/// @param said  settle_ps's result for the block.
/// @return The shares; those of a map it does not settle are to be replaced.
Shares settled(const float3 said) {
    Shares shares;
    shares.game = float2(is_lit(said.x) ? 1 : 0, saturate(said_share(said.x)));
    shares.character = is_lit(said.y) ? 1 : 0;
    shares.around = float2(is_lit(said.z) ? 1 : 0, saturate(said_share(said.z)));
    return shares;
}

/// The pixel's shadow, and the share of the sky light left: `ambient` of it taken by the same shadow, but only for what
/// casts it from at most ambient_height_m off the surface (characters, not tree canopies), and none of the game's baked
/// shadow; or by a character's (the character map) or what stands around the player (the scenery map), whichever leaves
/// least. In the shade a character's takes more, `ambient_in_shade`: there is no sun there for it to take, and by
/// `ambient` alone it hardly showed.
///
/// @param shares  How lit it is by each map.
/// @param baked   The game's shadow for beyond the reach.
/// @param view    The pixel's view-space position.
/// @return The shadow (1: lit), and the share of the sky light left.
float2 result_of(const Shares shares, const float baked, const float3 view) {
    float fade = dot(view, view) * faded_by();
    fade = min(fade * fade, 1);
    // what is high up fades out of the scenery's shadow in the sunlight too: it is in the game's map there
    const float around = 1 - (1 - shares.around.x) * shares.around.y;
    const float lit = min(shares.game.x, min(shares.character, around));
    const float taken = ambient * max((1 - shares.game.x) * shares.game.y, 1 - around);
    const float in_shade = 1 - min(shares.game.x, around);
    const float character_takes = lerp(ambient, ambient_in_shade, in_shade) * (1 - shares.character);
    const float shadow_here = lerp(lit, baked, fade);
    return float2(shadow_here, lerp(1 - max(taken, character_takes), 1, fade));
}

/// The pixel's shadow, and the share of the sky light left (result_of), looked up in the maps only where the pixel's
/// block does not settle them.
///
/// @param position  The pixel's position.
/// @return The shadow (1: lit), the share of the sky light left, and 1 if compose_ps must average the pixel.
float4 filter_ps(const float4 position : SV_Position) : SV_Target {
    const int3 pixel = int3(position.xy, 0);
    const float baked = gbuffer.Load(pixel).z;
    if (scene_depth.Load(pixel) >= 1) {
        return float4(baked, 1, 0, 0); // sky
    }
    const float3 view = view_position(pixel.xy);
    const float3 said = blocks.Load(int3(uint2(pixel.xy) / WSMOD_SHADOW_BLOCK, 0)).xyz;
    Shares shares = settled(said);
    float grainy = 0;
    [branch] if (is_mixed(max(said.x, max(said.y, said.z)))) {
        const Places places = places_at(pixel.xy, view);
        const uint2 cell = uint2(pixel.xy) & 3;
        const float angle = 6.28318531 * (PATTERN[cell.y * 4 + cell.x] + 0.5) / 16;
        const float2 turn = float2(cos(angle), sin(angle));
        [branch] if (is_mixed(said.z)) {
            shares.around = shadow_from(scenery_map, places.around, said.z, turn, grainy);
        }
        const bool more = (1 - shares.around.x) * shares.around.y < 1;
        // (a full shadow from the scenery takes all that the game's map could: only a character's takes more in it)
        [branch] if (is_mixed(said.x)) {
            shares.game = float2(0, 0);
            [branch] if (more) {
                shares.game = shadow_from(shadow_map, places.game, said.x, turn, grainy);
            }
        }
        [branch] if (is_mixed(said.y)) {
            shares.character = shadow_from(character_map, places.character, said.y, turn, grainy).x;
        }
        // on a steep face what is partly lit is averaged too: it grazes the light, and shades itself here and there;
        // and all of a character's, whose triangles are small: at an edge between two the slope is a guess
        const float rise = dot(abs(places.game.slope), 1) * places.game.texels_per_m;
        const float darkest = min(shares.game.x, shares.around.x);
        const bool partly = darkest > 0.02 && darkest < 0.98;
        if (rise > places.game.depth_per_m && (partly || shares.character < 1)) {
            grainy = 1;
        }
    }
    return float4(result_of(shares, baked, view), grainy, 0);
}

/// filter_ps's result, averaged over 4x4 pixels where it asks for that (every angle of the pattern once, so its grain
/// cancels out), leaving out pixels at another distance (another surface), drawn into the copy of the G-buffer texture
/// through a blend state that replaces its blue (t2.z) and multiplies its alpha. The alpha is the game's
/// ambient-occlusion slot, which LightSunSkyPS's odd variants multiply the sky light by: a shadow darkens that light
/// too, so it shows where the sun is weak (filter_ps's second channel is the share of it left).
///
/// @param position  The pixel's position.
/// @return Blue: the shadow; alpha: the share of the sky light left (red and green are not written).
float4 compose_ps(const float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    const float4 own = shadow.Load(int3(pixel, 0));
    float2 lit = own.xy;
    [branch] if (own.z > 0) {
        const float here = view_distance(pixel);
        float2 sum = 0;
        float weight = 0;
        [unroll]
        for (int y = -1; y <= 2; y++) {
            [unroll]
            for (int x = -1; x <= 2; x++) {
                const int2 at = pixel + int2(x, y);
                const float w = abs(view_distance(at) - here) <= 0.02 * here + 0.02 ? 1 : 0;
                sum += w * shadow.Load(int3(at, 0)).xy;
                weight += w;
            }
        }
        lit = weight > 0 ? sum / weight : lit;
    }
    // a light that goes out leaves all as if in its shade, and takes what its shadows did to the sky's light with it
    return float4(0, 0, lit.x * sunlight, lerp(1, lit.y, sunlight));
}
