// godrays.hlsl - the godrays feature's shaders (see beam_passes.h)
//
// march_ps walks along each pixel's line of sight and adds up how much of the air on it the sun shines on, by the
// game's shadow map. It does so for every other pixel each way, in few steps, which start a little further for each of
// 16 pixels in a 4x4 pattern: together those look at 16 times as many places. blur_ps averages each 4x4 again, which
// takes the pattern out, and along_ps what is left of it, by averaging along the beams, which keeps their edges sharp
// (the game has nothing that would smooth grain over time). shrink_ps, across_ps, and down_ps make a small and very
// soft copy: how sunlit the air is all around.
//
// What shows is the difference between the two. Sunlit air as such would lay a wash over everything in the open, and
// taking less of it the more of the air is sunlit took the tops off the beams, which are up where most of it is. So
// color_ps gives light where the air is sunnier than around it, and a little where what is around it is in the shade.
// It does so at full size, along the edges of things, in the sun's color and by the angle to the sun. add_ps adds it
// to the picture, much later in the frame.
//
// Compiled ahead of time into godrays_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "beam_sizes.h"
#include "../../platform/game/shading.h"

cbuffer LightingCamera : register(b0) { // the lighting's cb0, as the game bound it
    float4 pixel_to_uv;
    float4 uv_to_view;
    float4 depth_to_distance;
    float4 materials[7]; // (not used here)
    float4 to_world[3]; // the way from view space to the sky's cube picture
    float4 clouds_plane; // how far along the clouds' way a place is from them, in view space
    float4 to_clouds; // that way: one for all zones
};

cbuffer Light : register(b1) { // the lighting's cb1, as the game bound it
    // [7].xyz: toward the light on things, in view space; [8].rgb: its color, .w: how much its shadows are lifted;
    // [10].xyz: where the clouds' shadows are measured from, in view space, .w: how dark they are at most;
    // [11] to [13]: from view space to the shadow map's uv and depth
    float4 light[15];
};

cbuffer Beams : register(b2) { // laid out as beam_passes.c's Constants
    float strength; // how bright beams are, in the light there is
    float reach_m; // how far from the camera the air is looked at
    float haze; // how bright the air is between the beams, where there is shade around
    float none_below_m; // up to this height above the player's feet there are no beams
    float full_above_m; // and from this one on they are there in full
    float feet_m; // how high those are from the camera, in meters
    float light_kept; // how much of the game's light the sun or moon has kept: less if it was put higher up
    float noise; // how much noise add_ps adds: a step of 8 bits, or none for a picture in more
};

Texture2D<float> scene_depth : register(t3); // the game's hardware depth
TextureCube<float4> sky_around : register(t7); // the game's: its last channel is how much cloud there is
SamplerState sky_sampler : register(s7);
Texture2D<float> shadow_map : register(t9);
SamplerComparisonState in_the_sun : register(s9); // the game's: passes for what the sun reaches
Texture2D<float4> before : register(t10); // what the pass before this one made
Texture2D<float2> around : register(t11); // color_ps: down_ps's result
SamplerState smooth : register(s10); // bilinear, clamped

#define STEPS 48 // half as many left a woven texture in the beams
#define PATTERN 4 // march_ps's pattern repeats after this many pixels, and blur_ps averages as many
#define NEAR_M 3.0 // the air nearer than this counts less and less: a beam around the camera would flash
#define LOW_AIR 0.005 // what the air counts below none_below_m
#define FADE_FROM 0.7 // the share of reach_m from which the air counts less and less
#define SUN_FULL 0.5 // a sun this bright gives beams their full brightness
// a weaker light's are weaker than it by this power: Celestion's moon, at 0.18, gives them 29% and not 37%, which looked
// a bit too strong to be real
#define WEAKER 1.22
#define WHITENESS 0.25 // how much of the sun's color beams lose
#define EDGE 0.1 // things further apart than this share of their distance do not share their beams
// Beams show only toward the sun: in full where the angle to it has a cosine of SEEN_FULL (32 degrees), and not at all
// from SEEN_NONE on (84). Seen from the side, with nothing to tell where they come from, they were random bright
// streaks.
#define SEEN_FULL 0.85
#define SEEN_NONE 0.1
#define UNSEEN_MARGIN 0.2
#define SCALE 2.4 // what a strength of 1 stands for
#define ALONG_TAPS 10 // to either side, in along_ps
#define ALONG_APART 2.5 // and how far apart, in march_ps's pixels
#define SHRINK_TAPS 4 // of a side of WSMOD_BEAM_SHRINK pixels, in shrink_ps
#define SOFT_TAPS 12 // to either side, in across_ps and down_ps
#define SOFT_WIDTH 5.5 // the deviation of their bell curve, in their pixels: 88 of the picture's

/// Where the scene is at a pixel, as the game's lighting finds it.
///
/// @param pixel  The pixel.
/// @return Its view-space position, in meters (-z ahead).
float3 view_position(const int2 pixel) {
    const float depth = scene_depth.Load(int3(pixel, 0));
    const float along = depth_to_distance.x / (depth * depth_to_distance.y + depth_to_distance.z);
    const float2 uv = float2(pixel) * pixel_to_uv.xy + pixel_to_uv.zw;
    return float3((uv * uv_to_view.xy + uv_to_view.zw) * along, -along);
}

/// Straight up: the way in which the shadow map's depth, which goes by the height alone, gets less.
///
/// @return The direction, in view space.
float3 straight_up() {
    return -normalize(light[13].xyz);
}

/// The way to the sun, as its shadows have it. The game casts all of them one way, whatever the zone's sun, so beams
/// come from there and not from where the light on things does (light[7]): that can be 45 degrees to the side, and in
/// some zones it is behind.
///
/// @return The direction, in view space: the one in which the place in the shadow map stays the same, upward.
float3 to_the_sun() {
    const float3 along = normalize(cross(light[11].xyz, light[12].xyz));
    return dot(along, straight_up()) < 0 ? -along : along;
}

/// How much of the sun's light the clouds let through to a place, as LightSunSkyPS works it out for what it lights.
///
/// @param place  The place, in view space.
/// @return 0 to 1.
float under_clouds(const float3 place) {
    const float3 from = place - light[10].xyz;
    const float3 there = from + to_clouds.xyz * dot(clouds_plane, float4(from, 1));
    const float3 way = float3(dot(there, to_world[0].xyz), dot(there, to_world[1].xyz), dot(there, to_world[2].xyz));
    return 1 - sky_around.SampleLevel(sky_sampler, way, 0).a * light[10].w;
}

/// How much of the beams shows in a direction.
///
/// @param direction  The direction, in view space, of length 1.
/// @return 0 to 1.
float seen_in(const float3 direction) {
    return smoothstep(SEEN_NONE, SEEN_FULL, dot(direction, to_the_sun()));
}

/// Whether a direction is well outside of where beams show.
///
/// @param direction  The direction, in view space, of length 1.
/// @return True if it is.
bool unseen(const float3 direction) {
    return dot(direction, to_the_sun()) < SEEN_NONE - UNSEEN_MARGIN;
}

/// How much the air counts by how far from the camera it is.
///
/// @param distance_m  How far.
/// @return 0 to 1.
float counts(const float distance_m) {
    return saturate(distance_m / NEAR_M) * (1 - smoothstep(FADE_FROM, 1, distance_m / reach_m));
}

/// How much the air counts by how high it is: beams belong in the sky, and among people and things they were in the
/// way, with an end to be seen just overhead. It always counts a little, so that how much of it is sunlit is known
/// everywhere.
///
/// @param height_m  How high above the player's feet.
/// @return LOW_AIR to 1.
float counts_up(const float height_m) {
    return lerp(LOW_AIR, 1, smoothstep(none_below_m, full_above_m, height_m));
}

/// The sunlit air along the lines of sight, at half size.
///
/// @param position  The pixel (+0.5).
/// @return .x: how much of the air is sunlit, 0 to 1; .y: how far along it was looked, in meters; .z: how much air that
///         is, as a share of reach_m, by what it counts.
float4 march_ps(const float4 position : SV_Position) : SV_Target {
    float2 size;
    scene_depth.GetDimensions(size.x, size.y);
    const uint2 here = uint2(position.xy);
    const float3 view = view_position(min(int2(here) * WSMOD_BEAM_PIXELS, int2(size) - 1));
    const float distance_m = length(view);
    const float3 direction = view / distance_m;
    const float end_m = min(distance_m, reach_m);
    // well outside of where beams show the air is not looked at (not right at the edge: the soft copy reaches over it)
    [branch]
    if (unseen(direction)) {
        return float4(0, end_m, 0, 0);
    }
    // the line of sight in the shadow map: where it starts, and how it goes on with each meter
    const float3 start = float3(light[11].w, light[12].w, light[13].w);
    const float3 per_m = float3(dot(direction, light[11].xyz), dot(direction, light[12].xyz),
                                dot(direction, light[13].xyz));
    const float up_per_m = dot(direction, straight_up());
    // the 16 places a step can start at, spread so that neighbors are far apart (an ordered pattern)
    static const float ORDER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    const uint2 cell = here % PATTERN;
    const float offset = (ORDER[cell.y * PATTERN + cell.x] + 0.5) / 16;
    const float step_m = end_m / STEPS;
    float lit_m = 0;
    float all_m = 0;
    [loop]
    for (uint i = 0; i < STEPS; i++) {
        const float at_m = (i + offset) * step_m;
        const float3 at = start + per_m * at_m;
        const float share = counts(at_m) * counts_up(at_m * up_per_m - feet_m) * step_m;
        const bool inside = all(at.xy == saturate(at.xy)); // what is outside the map counts as sunlit
        lit_m += inside ? shadow_map.SampleCmpLevelZero(in_the_sun, at.xy, at.z) * share : share;
        all_m += share;
    }
    return float4(lit_m / max(all_m, 1e-6), end_m, all_m / reach_m, 0);
}

/// How alike the ends of two lines of sight are.
///
/// @param a_m  How far one was looked along, in meters.
/// @param b_m  The other.
/// @return 1 for the same, close to 0 for things apart.
float alike(const float a_m, const float b_m) {
    return max(1 - abs(a_m - b_m) / (EDGE * a_m + 0.1), 0.001);
}

/// The average of the 4x4 pixels around, which hold each place of march_ps's pattern once: less of those whose line of
/// sight ends elsewhere.
///
/// @param position  The pixel (+0.5).
/// @return As march_ps, for the place half a pixel right of and below this one's middle.
float4 blur_ps(const float4 position : SV_Position) : SV_Target {
    int2 size;
    before.GetDimensions(size.x, size.y);
    const int2 here = int2(position.xy);
    const float4 middle = before.Load(int3(here, 0));
    float sum = 0;
    float weights = 0;
    [unroll]
    for (int y = -1; y <= 2; y++) {
        [unroll]
        for (int x = -1; x <= 2; x++) {
            const float2 there = before.Load(int3(clamp(here + int2(x, y), 0, size - 1), 0)).xy;
            const float weight = alike(middle.y, there.y);
            sum += there.x * weight;
            weights += weight;
        }
    }
    return float4(sum / weights, middle.yzw);
}

/// blur_ps's result averaged along the beams. The light hardly changes that way, so the last of the pattern goes and
/// the beams' edges stay sharp; averaged every way, they went soft.
///
/// @param position  The pixel (+0.5).
/// @return As blur_ps.
float4 along_ps(const float4 position : SV_Position) : SV_Target {
    float2 size;
    before.GetDimensions(size.x, size.y);
    const float4 middle = before.Load(int3(position.xy, 0));
    // on the screen beams run through the point the sun is at, or away from it
    const float2 ray = (position.xy * WSMOD_BEAM_PIXELS * pixel_to_uv.xy + pixel_to_uv.zw) * uv_to_view.xy + uv_to_view.zw;
    [branch]
    if (unseen(normalize(float3(ray, -1)))) {
        return middle;
    }
    const float3 sun = to_the_sun();
    const float2 way = (sun.xy + ray * sun.z) / (uv_to_view.xy * pixel_to_uv.xy * WSMOD_BEAM_PIXELS);
    // (close to that point they run every way: less far there)
    const float length_px = length(way);
    const float from_sun_px = length_px / max(abs(sun.z), 0.001);
    const float2 apart = way / max(length_px, 1e-6) * min(ALONG_APART, from_sun_px * 0.5 / ALONG_TAPS);
    float sum = middle.x;
    float weights = 1;
    [unroll]
    for (int i = 1; i <= ALONG_TAPS; i++) {
        const float share = 1 - float(i) / (ALONG_TAPS + 1);
        [unroll]
        for (int side_of = -1; side_of <= 1; side_of += 2) {
            const float2 there = before.SampleLevel(smooth, (position.xy + apart * i * side_of) / size, 0).xy;
            const float weight = share * alike(middle.y, there.y);
            sum += there.x * weight;
            weights += weight;
        }
    }
    return float4(sum / weights, middle.yzw);
}

/// march_ps's result made small.
///
/// @param position  The pixel (+0.5).
/// @return On average, .x: how much sunlit air there is; .y: how much air.
float2 shrink_ps(const float4 position : SV_Position) : SV_Target {
    int2 size;
    before.GetDimensions(size.x, size.y);
    const int2 corner = int2(position.xy) * WSMOD_BEAM_SHRINK;
    float2 sum = 0;
    [unroll]
    for (int y = 0; y < SHRINK_TAPS; y++) {
        [unroll]
        for (int x = 0; x < SHRINK_TAPS; x++) {
            // (one step across and one down the pattern each time, so all 16 of its places are read)
            const int2 at = corner + int2(x, y) * (WSMOD_BEAM_SHRINK / SHRINK_TAPS) + int2(y & 1, x & 1);
            const float3 there = before.Load(int3(min(at, size - 1), 0)).xyz;
            sum += float2(there.x * there.z, there.z);
        }
    }
    return sum / (SHRINK_TAPS * SHRINK_TAPS);
}

/// The small picture softened along one axis.
///
/// @param pixel  The pixel.
/// @param step   (1, 0) or (0, 1).
/// @return The average, weighted by a bell curve.
float2 soften(const int2 pixel, const int2 step) {
    int2 size;
    before.GetDimensions(size.x, size.y);
    float2 sum = 0;
    float weights = 0;
    [unroll]
    for (int i = -SOFT_TAPS; i <= SOFT_TAPS; i++) {
        const float weight = exp(-0.5 * i * i / (SOFT_WIDTH * SOFT_WIDTH));
        sum += before.Load(int3(clamp(pixel + step * i, 0, size - 1), 0)).xy * weight;
        weights += weight;
    }
    return sum / weights;
}

/// The small picture softened from side to side.
///
/// @param position  The pixel (+0.5).
/// @return As shrink_ps.
float2 across_ps(const float4 position : SV_Position) : SV_Target {
    return soften(int2(position.xy), int2(1, 0));
}

/// And from top to bottom.
///
/// @param position  The pixel (+0.5).
/// @return As shrink_ps.
float2 down_ps(const float4 position : SV_Position) : SV_Target {
    return soften(int2(position.xy), int2(0, 1));
}

/// The beams at full size, in the sun's color.
///
/// @param position  The pixel (+0.5).
/// @return The light to add.
float4 color_ps(const float4 position : SV_Position) : SV_Target {
    int2 size;
    before.GetDimensions(size.x, size.y);
    const int2 pixel = int2(position.xy);
    const float3 view = view_position(pixel);
    const float distance_m = length(view);
    const float seen = seen_in(view / distance_m);
    [branch]
    if (seen == 0) {
        return 0;
    }
    const float end_m = min(distance_m, reach_m);
    const float2 at = float2(pixel) / WSMOD_BEAM_PIXELS - 0.5; // (blur_ps's half pixel)
    const int2 corner = int2(floor(at));
    const float2 between = at - corner;
    float3 sum = 0; // how much of the air is sunlit, how much sunlit air that is, and how much air
    float weights = 0;
    [unroll]
    for (int y = 0; y <= 1; y++) {
        [unroll]
        for (int x = 0; x <= 1; x++) {
            const float3 there = before.Load(int3(clamp(corner + int2(x, y), 0, size - 1), 0)).xyz;
            const float2 near = lerp(1 - between, between, float2(x, y));
            const float weight = near.x * near.y * alike(end_m, there.y);
            sum += float3(there.x, there.x * there.z, there.z) * weight;
            weights += weight;
        }
    }
    sum /= max(weights, 1e-6);
    float2 full;
    scene_depth.GetDimensions(full.x, full.y);
    // how much sunlit air there is around here, and how much of the air around is sunlit. That goes by all the air
    // there, not by the average of each pixel's share: a post close by has next to no air in front of it, but it
    // counted for as much as the sky, and in the shade it made the air on both sides of it blaze
    const float2 there_is = around.SampleLevel(smooth, position.xy / full, 0);
    const float usual_air = there_is.x;
    const float usual_share = there_is.x / max(there_is.y, 1e-6);
    // (by those pixels' own air: at the edge of a thing close by, what is behind it may find only that thing's, whose
    // short bit of air is all sunlit, and with the air up to what is behind dots of light stood along its outline)
    const float sunlit = sum.y;
    // sunnier than around it both by the share of the air and by how much air that is: by the share alone a plant close
    // by turned pale, with only the sunny air this side of it, and by the amount alone there would be a glow around it
    const float sunnier = max(sunlit - max(usual_share * sum.z, usual_air), 0);
    const float amount = sunnier + haze * sunlit * (1 - usual_share);
    const float3 sun = max(light[8].rgb, 0);
    const float brightest = max(max(sun.r, sun.g), max(sun.b, 0.001));
    // (how bright to the eye: by its strongest color a night's deep blue moon would count for as much as the sun)
    // (and as the game has it: what is taken off a light that was put higher up is for the ground, which it shines on
    // more squarely then. Air has no such slope: a high moon's beams were only half as bright)
    const float luminance = dot(sun, float3(WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE)) / max(light_kept, 0.01);
    const float3 color = lerp(sun / brightest, 1, WHITENESS) * pow(saturate(luminance / SUN_FULL), WEAKER);
    // (clouds are far larger than the way the air is looked along: the middle of that stands for all of it)
    const float sunny = under_clouds(view / distance_m * end_m * 0.5);
    // (where shadows are lifted, as indoors, the light is not the sun's)
    return float4(color * amount * seen * sunny * strength * SCALE * (1 - saturate(light[8].w)), 1);
}

/// The beams, for the picture they are added to.
///
/// @param position  The pixel (+0.5).
/// @return The light, with noise if the picture is in 8 bits, which hides that it is added in such steps.
float4 add_ps(const float4 position : SV_Position) : SV_Target {
    const float3 beams = before.Load(int3(position.xy, 0)).rgb;
    const float grain = frac(52.9829189 * frac(dot(floor(position.xy), float2(0.06711056, 0.00583715))));
    return float4(max(beams + (grain - 0.5) * noise, 0), 1);
}
