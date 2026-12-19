// shadows.hlsl - the shaders of the shadows feature: the refit's correction of the shadow-map lookup, the camera probe,
// and the shadow filter
//
// The shadow map is rendered through a viewport `scale` times its size, placed so that what is near the camera fills
// it: texel t becomes scale * (t - centre) + 2048. The lighting finds a point's place in the map as
// uv = dot(cb1[11 or 12], view-space position), so the same change to the map is the same change to those two rows:
// each times `scale`, plus `offset` (0.5 - scale * the centre's uv) on its constant. refit_cs copies the game's cb1
// (rows 0-14, bound as b0) with those two rows changed, and, with `fade` above 0, cb1[14].w (how far the shadow
// reaches) replaced, into `result`; and the same again into `unshadowed` with cb1[14].w so large that the game's
// shader leaves its own lookup out (see the filter below). Each is then copied into a constant buffer a lighting draw
// is given instead of the game's.
//
// probe_cs measures how far the camera is from what it looks at: the distance to the scene at points of a small
// window around the middle of the screen (where a third-person camera has the character), from the lighting's depth
// (t0) and its camera constants (b0, cb0[0..2]: pixel to uv, uv to view ray, depth to distance; see ssao.hlsl).
// Each point's distance goes into `distances`, or -1 where there is only sky.
//
// The filter. Every shadowed LightSunSkyPS variant takes its shadow as lerp(its 3x3 lookup, G-buffer t2.z, fade),
// fade = (|view position|^2 * cb1[14].w)^2, and skips the lookup altogether once fade reaches 1; t2.z (a shadow
// baked into the G-buffer, for beyond the reach) is read for nothing else. So filter_ps works out the shadow its
// own way, with the game's fade toward t2.z, into a texture of ours (`shadow`); compose_ps writes it into the blue
// channel (t2.z) of a copy of the G-buffer texture; and the lighting draw reads that copy as t2, with the cb1 whose
// fade never lets it look itself. The game's G-buffer is not touched.
//
// filter_ps: the shadow-map uv and depth of the pixel's view-space position, as the game finds them (cb1 rows
// 11-13); 16 taps on a disk (a Vogel spiral turned by one of 16 angles in a 4x4 pattern), each a bilinear depth
// comparison, so edges come out smooth instead of in steps; the disk is never narrower than 1.5 texels of the map,
// whose texels grow when the camera zooms out and the reach with it. Each tap's depth follows the plane of the surface,
// so a wide disk does not shade a surface with itself: the plane of the geometry, from the depth of the pixels beside
// it (the G-buffer normal has the textures' bumps in it, whose tilts shaded flat ground in grainy patches). With
// `penumbra_per_m` (or ambient_height_m) above 0, 16 taps first look for what casts the shadow, and the disk grows with
// the distance from it: sharp where an object meets the ground, softer further out, as the sun's own shadows are. Its
// second channel is the share of the sky light left (compose_ps): a
// shadow takes `ambient` of it, with ambient_height_m only one cast from near the surface; and so does a character's
// (the character map, t11), so it still shows under a canopy, where there is no sun.
//
// Compiled ahead of time into shadows_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

cbuffer Game : register(b0) {
    float4 rows[15];
};

cbuffer Zoom : register(b1) {
    float scale;
    float offset_u;
    float offset_v;
    float fade; // cb1[14].w to use, or 0 to keep the game's
};

RWByteAddressBuffer result : register(u0);
RWByteAddressBuffer unshadowed : register(u1);

// cb1[14].w for the draws whose shadow filter_ps has worked out: the fade reaches 1 a millimetre from the camera
#define NO_LOOKUP 1.0e6

[numthreads(15, 1, 1)]
/// One row of the game's cb1 (b0) into `result` and `unshadowed`: rows 11 and 12 times `scale` plus their offset,
/// row 14's .w set to `fade` when it is above 0 (and to NO_LOOKUP in `unshadowed`); the others as they are.
///
/// @param i  The row, 0-14.
void refit_cs(uint i : SV_GroupThreadID) {
    float4 row = rows[i];
    if (i == 11) {
        row *= scale;
        row.w += offset_u;
    }
    else if (i == 12) {
        row *= scale;
        row.w += offset_v;
    }
    else if (i == 14 && fade > 0) {
        row.w = fade;
    }
    result.Store4(i * 16, asuint(row));
    if (i == 14) {
        row.w = NO_LOOKUP;
    }
    unshadowed.Store4(i * 16, asuint(row));
}

cbuffer Camera : register(b0) {
    float4 screen_to_uv;
    float4 uv_to_ray;
    float4 linearize;
};

Texture2D<float> depth_texture : register(t0);
RWByteAddressBuffer distances : register(u0);

// PROBE_SIDE x PROBE_SIDE points, PROBE_STEP of the screen's height apart, around its middle
#define PROBE_SIDE 7
#define PROBE_STEP 0.012

[numthreads(PROBE_SIDE * PROBE_SIDE, 1, 1)]
/// One point of the probe's grid: the distance from the camera to the scene there, in metres, into `distances`, or -1
/// where the depth is the sky's.
///
/// @param i  The point, row after row of PROBE_SIDE.
void probe_cs(uint i : SV_GroupThreadID) {
    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    const int2 grid = int2(i % PROBE_SIDE, i / PROBE_SIDE) - PROBE_SIDE / 2;
    const float2 pixel = floor(float2(size) * 0.5 + float2(grid) * (float)size.y * PROBE_STEP) + 0.5;
    const float depth = depth_texture.Load(int3(int2(pixel), 0));
    float distance = -1;
    if (depth < 1) {
        const float along = linearize.x / (depth * linearize.y + linearize.z);
        const float2 uv = (pixel - 0.5) * screen_to_uv.xy + screen_to_uv.zw;
        distance = length(float3((uv * uv_to_ray.xy + uv_to_ray.zw) * along, along));
    }
    distances.Store(i * 4, asuint(distance));
}

// ---------------------------------------------------------------------------------------------------------------
// the filter

/// A triangle that covers the screen, from three vertices without a vertex buffer.
///
/// @param id  The vertex, 0-2.
/// @return Its clip-space position.
float4 fullscreen_vs(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

cbuffer LightingCamera : register(b0) { // the lighting's cb0, as the game bound it
    float4 pixel_to_uv;
    float4 uv_to_view;
    float4 depth_to_distance;
};

cbuffer Light : register(b1) { // the lighting's cb1, as refit_cs made it into `result` (a fade, not NO_LOOKUP)
    float4 light[15];
};

cbuffer Filter : register(b2) {
    float radius_m; // every edge's softness: the disk's radius on the ground
    float penumbra_per_m; // how much the radius grows for each metre between the shadow and what casts it; 0: not
    float max_radius_m; // the radius at most, and how far around the taps look for what casts the shadow
    float blocked_sign; // +1: the game's comparison passes for a depth at most the map's (LESS, LESS_EQUAL), else -1
    float ambient; // how much of the sky light a full shadow takes away too (0-1)
    float ambient_height_m; // only shadows cast from at most this far off the surface take sky light; 0: every one
    float characters; // 1: t11 is the character map, whose shadows take sky light whatever their height
    float unused;
    float4 character_window; // the character map's uv from the map's: uv * .x + .yz (a window around the player)
};

#define AMBIENT_FADE_M 2.0 // beyond ambient_height_m, a shadow's share of the sky light fades out over this far

Texture2D<float4> gbuffer : register(t2); // the game's: normal in .xy, its shadow for beyond the reach in .z
Texture2D<float> scene_depth : register(t3); // the game's hardware depth
Texture2D<float> shadow_map : register(t9);
SamplerComparisonState compare_linear : register(s10); // the game's comparison, with bilinear filtering
Texture2D<float2> shadow : register(t10); // compose_ps: filter_ps's result
Texture2D<float> character_map : register(t11); // filter_ps: only the characters, drawn through the map's own view

#define TAPS 16
#define GOLDEN_ANGLE 2.39996323
#define DEPTH_STEP (1.0 / 65535.0) // of the 16-bit map
#define MIN_RADIUS_TEXELS 1.5 // the disk is never narrower: below this the map's texel steps show through
#define SLOPE_BIAS_TEXELS 1.5 // how far along the surface's slope a comparison allows for
#define CHARACTER_TAPS 8 // every other tap of the disk
#define CHARACTER_BIAS (3 * DEPTH_STEP) // its texels are coarser than the map's: a character does not shade itself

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

/// How lit the point is by the characters alone: the character map, read as the map is. Its disk is its own, from how
/// far the character that casts the shadow is (as filter_ps does with the map): under a canopy the map's own search
/// finds the canopy, metres higher, and its disk blurred a character's shadow to a smudge. Never narrower than 1.5 of
/// the character map's texels.
///
/// @param map_point     The point in the map: uv and depth.
/// @param map_slope     How the surface's depth changes with the map's uv.
/// @param turn          The pixel's turn of the disk (cos, sin).
/// @param map_uv_per_m  The map's uv a metre on the ground.
/// @param depth_per_m   The map's depth a metre.
/// @return How lit it is, 0-1 (1 outside the character map's window, or with no character near casting a shadow).
float character_lit(const float3 map_point, const float2 map_slope, const float2 turn, const float map_uv_per_m,
                    const float depth_per_m) {
    float2 size;
    character_map.GetDimensions(size.x, size.y);
    // in the character map's uv: its window on the map
    const float k = character_window.x;
    const float3 map = float3(map_point.xy * k + character_window.yz, map_point.z);
    if (any(map.xy < 0) || any(map.xy > 1)) {
        return 1; // outside the window: no character there is drawn
    }
    const float2 slope = map_slope / k;
    const float uv_per_m = map_uv_per_m * k;
    const float search_uv = max_radius_m * uv_per_m;
    float sum = 0;
    float count = 0;
    [unroll]
    for (uint s = 0; s < CHARACTER_TAPS; s++) {
        const float2 offset = disk(s * (TAPS / CHARACTER_TAPS), turn.yx * float2(-1, 1)) * search_uv;
        const float2 texel = clamp((map.xy + offset) * size, 0, size - 1);
        const float stored = character_map.Load(int3(texel, 0));
        const float reference = map.z + dot(slope, offset) - CHARACTER_BIAS * blocked_sign;
        if ((reference - stored) * blocked_sign > 2 * DEPTH_STEP) {
            sum += stored;
            count += 1;
        }
    }
    if (count == 0) {
        return 1; // no character near casts a shadow on it
    }
    const float gap_m = max((map.z - sum / count) * blocked_sign, 0) / depth_per_m;
    const float radius = max(min(radius_m + gap_m * penumbra_per_m, max_radius_m) * uv_per_m,
                             MIN_RADIUS_TEXELS / size.x);
    float lit = 0;
    [unroll]
    for (uint i = 0; i < CHARACTER_TAPS; i++) {
        const float2 offset = disk(i * (TAPS / CHARACTER_TAPS), turn) * radius;
        const float reference = map.z + dot(slope, offset) - CHARACTER_BIAS * blocked_sign;
        lit += character_map.SampleCmpLevelZero(compare_linear, map.xy + offset, reference);
    }
    return lit / CHARACTER_TAPS;
}

static const uint PATTERN[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; // 4x4 Bayer

/// The pixel's shadow (.x), and the share of the sky light left (.y): `ambient` of it taken by the same shadow, but
/// only for what casts it from at most ambient_height_m off the surface (characters, not tree canopies), and none of
/// the game's baked shadow; or by a character's (the character map, with `characters`), whichever leaves less.
///
/// @param position  The pixel's position.
/// @return The shadow (1: lit), and the share of the sky light left.
float2 filter_ps(const float4 position : SV_Position) : SV_Target {
    const int3 pixel = int3(position.xy, 0);
    const float4 g = gbuffer.Load(pixel);
    const float baked = g.z;
    const float depth = scene_depth.Load(pixel);
    if (depth >= 1) {
        return float2(baked, 1); // sky
    }
    const float along = depth_to_distance.x / (depth * depth_to_distance.y + depth_to_distance.z);
    const float2 uv = (position.xy - 0.5) * pixel_to_uv.xy + pixel_to_uv.zw;
    const float4 view = float4((uv * uv_to_view.xy + uv_to_view.zw) * along, -along, 1);
    // (the same as view_position(pixel.xy), worked out once here)
    float fade = dot(view.xyz, view.xyz) * light[14].w;
    fade *= fade;
    const bool by_height = ambient_height_m > 0;
    if (fade >= 1) {
        return float2(baked, by_height ? 1 : lerp(1, baked, ambient));
    }
    const float3 map = float3(dot(view, light[11]), dot(view, light[12]), dot(view, light[13]));

    // the map's scale: uv a metre on the ground (the map rows less their part along the depth row, which points up),
    // and depth a metre
    const float3 a = light[11].xyz;
    const float3 b = light[12].xyz;
    const float3 c = light[13].xyz;
    const float3 up = normalize(c);
    const float uv_per_m = 0.5 * (length(a - dot(a, up) * up) + length(b - dot(b, up) * up));
    const float depth_per_m = length(c);

    // the surface's plane in the map: how its depth changes with uv (the normal through the inverse transpose of
    // the rows, whose determinant cancels out), kept below a slope of 4 m up for each metre across
    const float3 n = geometry_normal(pixel.xy, view.xyz);
    const float nx = dot(n, cross(b, c));
    const float ny = dot(n, cross(c, a));
    const float nz = dot(n, cross(a, b));
    const float steepest = 4 * depth_per_m / uv_per_m;
    float2 slope = abs(nz) > 1e-20 ? -float2(nx, ny) / nz : 0;
    slope = clamp(slope, -steepest, steepest);

    const uint2 cell = uint2(pixel.xy) & 3;
    const float angle = 6.28318531 * (PATTERN[cell.y * 4 + cell.x] + 0.5) / 16;
    const float2 turn = float2(cos(angle), sin(angle));
    float2 size;
    shadow_map.GetDimensions(size.x, size.y);
    // a bilinear comparison sets one reference against the four texels around it, each up to a texel away on the
    // surface's slope: on a steep face (a step's riser) they differ by more than the map's depth bias, and the face
    // shades itself in stripes. So each comparison allows a texel and a half of the slope, and a steep face a step of
    // the map's depth more for its rounding (on flat ground: next to nothing either way)
    const float steepness = 1 - abs(dot(n, up));
    const float slope_bias = ((abs(slope.x) + abs(slope.y)) * SLOPE_BIAS_TEXELS / size.x + DEPTH_STEP * steepness) *
        blocked_sign;

    float radius_uv = radius_m * uv_per_m;
    float takes_sky = 1; // how much of the shadow takes sky light too
    if (penumbra_per_m > 0 || by_height) {
        // what casts the shadow: the taps that would shade the point, and their mean depth
        const float search_uv = max_radius_m * uv_per_m;
        float sum = 0;
        float count = 0;
        [unroll]
        for (uint i = 0; i < TAPS; i++) {
            const float2 offset = disk(i, turn.yx * float2(-1, 1)) * search_uv; // a quarter-turn from the filter's
            const float2 texel = clamp((map.xy + offset) * size, 0, size - 1);
            const float stored = shadow_map.Load(int3(texel, 0));
            const float reference = map.z + dot(slope, offset) - slope_bias;
            if ((reference - stored) * blocked_sign > 2 * DEPTH_STEP) {
                sum += stored;
                count += 1;
            }
        }
        if (count == 0) {
            const float far = lerp(1, baked, fade); // nothing near casts a shadow on it
            return float2(far, by_height ? 1 : lerp(1, far, ambient));
        }
        const float gap_m = max((map.z - sum / count) * blocked_sign, 0) / depth_per_m;
        if (penumbra_per_m > 0) {
            radius_uv = min(radius_m + gap_m * penumbra_per_m, max_radius_m) * uv_per_m;
        }
        if (by_height) {
            // how far off the surface what casts the shadow is: the gap along the sun's ray, across the surface's
            // plane (a character's head is further along a low sun's ray than it is tall)
            const float height_m = gap_m * abs(dot(n, up));
            takes_sky = 1 - saturate((height_m - ambient_height_m) / AMBIENT_FADE_M);
        }
    }
    // never narrower than 1.5 of the map's texels: a camera zoomed far out spreads the map wider, its texels grow
    radius_uv = max(radius_uv, MIN_RADIUS_TEXELS / size.x);
    float lit = 0;
    [unroll]
    for (uint i = 0; i < TAPS; i++) {
        const float2 offset = disk(i, turn) * radius_uv;
        const float reference = map.z + dot(slope, offset) - slope_bias;
        lit += shadow_map.SampleCmpLevelZero(compare_linear, map.xy + offset, reference);
    }
    lit /= TAPS;
    float sky = lerp(1, lerp(1, lit, takes_sky), ambient); // the share of the sky light left
    if (by_height && characters > 0) {
        // a character under something taller (a canopy) is not in the map: its shadow comes from the character map,
        // with its own strength (under a canopy there is only sky light for it to take)
        sky = min(sky, lerp(1, character_lit(map, slope, turn, uv_per_m, depth_per_m), ambient));
    }
    const float shadow = lerp(lit, baked, fade);
    return float2(shadow, by_height ? lerp(sky, 1, fade) : lerp(1, shadow, ambient));
}

/// filter_ps's result averaged over 4x4 pixels (every angle of the pattern once, so its grain cancels out), leaving
/// out pixels at another distance (another surface), drawn into the copy of the G-buffer texture through a blend
/// state that writes blue (t2.z) and alpha only. The alpha is the game's ambient-occlusion slot, which LightSunSkyPS's
/// odd variants multiply the sky light by: a shadow darkens that light too, so it shows where the sun is weak
/// (filter_ps's second channel is the share of it left).
///
/// @param position  The pixel's position.
/// @return Blue: the shadow; alpha: the G-buffer's alpha times the share of the sky light left (red and green are not
///         written).
float4 compose_ps(const float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    const float here = view_distance(pixel);
    float2 sum = 0;
    float weight = 0;
    [unroll]
    for (int y = -1; y <= 2; y++) {
        [unroll]
        for (int x = -1; x <= 2; x++) {
            const int2 at = pixel + int2(x, y);
            const float w = abs(view_distance(at) - here) <= 0.02 * here + 0.02 ? 1 : 0;
            sum += w * shadow.Load(int3(at, 0));
            weight += w;
        }
    }
    const float2 lit = weight > 0 ? sum / weight : shadow.Load(int3(pixel, 0));
    return float4(0, 0, lit.x, gbuffer.Load(int3(pixel, 0)).w * lit.y);
}

