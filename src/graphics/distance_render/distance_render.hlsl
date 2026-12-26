// distance_render.hlsl - the land behind the view distance, of the ground it is made of (see far_land.h)
//
// land_vs and land_ps draw it into a picture of its own, from where the detailed world starts to fade. nearer_ps
// prepares that picture's depth, so that what the detailed world hides is not worked out. blend_ps, once the detailed
// world is lit, puts the picture where nothing else is, and over that world where it fades. shape_ps is drawn in
// place of LandLowPS (build 16042), which fills the land's shape with the sky's own colours: that pixel's place in a
// blurred picture of the sky, tinted a little with the distance. It does so only where no ground is known.
//
// Build: tools/build_shaders.py
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_sizes.h"
#include "../../platform/game/shading.h"

cbuffer Game : register(b0) {
    float4 edges; // x * distance + y: below 0 nearer than the view distance, where the near land is; z * distance + w:
    // below 0 where the land ends
    float4 to_picture; // from a pixel to the sky's picture
    float4 to_tint; // x * distance + y: how much of the tint
    float4 tint;
};

cbuffer Land : register(b11) { // laid out as FarLandConstants (far_land.c)
    float4 sky[9]; // the sky's light in nine numbers
    float4 sun;
    float4 to_sun; // in the light's space
    float4 light_axes[3]; // the axes of that space, in the world
    float4 middle; // what distances are measured from, in the world
    float4 haze; // x: thickness per square metre, y: full
    float4 to_clip[4]; // from a place relative to the middle to the screen
    float4 eye; // relative to the middle
    float4 axes[3]; // of the view, in the world: to the right, up and forward
    float4 view; // xy: 1 / how much it is stretched; zw: from the depth to metres along it
    float4 screen; // xy: 1 / its size; zw: where the detailed world starts to fade, and where it is gone
};

cbuffer Patches : register(b10) {
    float4 inner; // the square drawn finer: its corners, relative to the middle
    float4 patches[WSMOD_MOST_PATCHES]; // xy: a patch's corner, relative to the middle; z: its side in metres; w: 1 in that square
};

Texture2D<float4> sky_picture : register(t0);
SamplerState sky_sampler : register(s0);
Texture2D<float> heights : register(t20); // land_ground's, in its order
Texture2D<uint4> cells : register(t21);
Texture2D<float4> cell_shares : register(t22);
Texture2D<float4> ground_tint : register(t23);
Texture2DArray<float4> layers : register(t24);
Texture2D<float> world_depth : register(t25); // the detailed world's
Texture2D<float4> land_seen : register(t26); // what land_ps drew
Texture2D<float> land_depth : register(t27); // and its depth
SamplerState wrapped : register(s14); // anisotropic
SamplerState wrapped_smooth : register(s15);

static const float SQUARES = WSMOD_SQUARES_ACROSS;
static const float SQUARE_M = WSMOD_SQUARE_M;
static const float SQUARE_CELLS = WSMOD_LAND_CELLS;
static const float CELL_PIXELS = WSMOD_LAND_PIXELS / WSMOD_LAND_CELLS;
static const float HEIGHT_M = WSMOD_SQUARE_M / WSMOD_LAND_HEIGHTS; // how far one height is from the next
static const float HEIGHTS_M = 65535.0 / WSMOD_HEIGHTS_A_METRE; // from a height's number to metres
static const float LEAST_SHARE = 0.02; // of less nothing is seen
static const uint PATCH_STEPS = WSMOD_PATCH_STEPS;
static const float2 CORNERS[6] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(1, 0), float2(1, 1), float2(0, 1)};
static const float LEAST_OPACITY = 0.002;
static const float2 ON_GROUND_M = float2(1, 3); // up to the first a thing is ground, from the second on it is not
static const float2 INSIDE_M = float2(1, 3); // so far behind the land's surface it starts to be inside, and is
static const float END_FADE_M = 1800; // from here on the land fades into the sky, ...
static const float END_M = WSMOD_LAND_END_M; // ... to be gone where the game's ends

// The height of the land, in metres above some level. The number for a place is in the middle of its pixel.
float height(float2 at, float level) {
    const float2 place = (at / SQUARE_M + WSMOD_MIDDLE_SQUARE) / SQUARES;
    return heights.SampleLevel(wrapped_smooth, place + 0.5 * HEIGHT_M / (SQUARES * SQUARE_M), level) * HEIGHTS_M;
}

// The way the land faces, over `wide` metres.
float3 facing(float2 at, float wide) {
    const float level = log2(wide / HEIGHT_M);
    const float2 east = float2(wide, 0);
    const float2 south = float2(0, wide);
    return normalize(float3(height(at - east, level) - height(at + east, level), 2 * wide,
                            height(at - south, level) - height(at + south, level)));
}

// The sky's light on a surface, as the game's shaders add the nine numbers up.
float3 sky_light(float3 n) {
    const float3 even = WSMOD_SKY_EVEN * sky[0].rgb;
    const float3 across = WSMOD_SKY_ACROSS * (sky[2].rgb * n.z - sky[1].rgb * n.y - sky[3].rgb * n.x);
    const float3 pairs = WSMOD_SKY_PAIR * (sky[4].rgb * n.x * n.y - sky[5].rgb * n.y * n.z - sky[7].rgb * n.z * n.x);
    const float3 squares = WSMOD_SKY_DEPTH_SQUARED * sky[6].rgb * (n.z * n.z - 1.0 / 3.0) +
        WSMOD_SKY_DIFFERENCE * sky[8].rgb * (n.x * n.x - n.y * n.y);
    return max(even + across + pairs + squares, 0);
}

// A ground texture's colour at a place on it, in metres.
float3 layer(uint slot, float2 at, float2 across, float2 down) {
    const float metres = max(layers.Load(int4(0, 0, slot, 0)).a * 255, 1);
    return layers.SampleGrad(wrapped, float3(at / metres, slot), across / metres, down / metres).rgb;
}

// The ground's colour, mixed as the game mixes it close by. On steep land its textures are seen from the side: from
// above they would be drawn out down the slope.
//
// Returns no opacity where there is no ground.
float4 ground(float2 at, float up, float3 n, float wide) {
    const float2 place = (at / SQUARE_M + WSMOD_MIDDLE_SQUARE) / SQUARES;
    const float2 across = ddx(at);
    const float2 down = ddy(at);
    const float up_across = ddx(up);
    const float up_down = ddy(up);
    const float4 tint = ground_tint.Sample(wrapped, place);

    const float2 cell = frac(place) * SQUARES * SQUARE_CELLS;
    const uint4 slots = cells.Load(int3(int2(cell), 0));
    if (!any(slots)) {
        return 0;
    }
    // within the cell: in the next one the shares are of other textures
    const float level = clamp(log2(wide), 0, 3);
    const float rim = 0.5 * exp2(ceil(level));
    const float2 inside = clamp(frac(cell) * CELL_PIXELS, rim, CELL_PIXELS - rim);
    const float2 shares_at = (floor(cell) * CELL_PIXELS + inside) / (SQUARES * SQUARE_CELLS * CELL_PIXELS);
    const float3 shares = cell_shares.SampleLevel(wrapped_smooth, shares_at, level).rgb;
    // some cells give a share to a texture they do not have: the others take it
    float4 share = float4(shares, saturate(1 - dot(shares, 1))) * (slots != 0);
    if (dot(share, 1) <= 4 * LEAST_SHARE) {
        share = float4(0, 0, 0, 1);
        share = slots.z != 0 ? float4(0, 0, 1, 0) : share;
        share = slots.y != 0 ? float4(0, 1, 0, 0) : share;
        share = slots.x != 0 ? float4(1, 0, 0, 0) : share;
    }

    float3 side = pow(abs(n), 6);
    side /= side.x + side.y + side.z;
    float3 color = 0;
    float all = 0;
    [unroll] for (int i = 0; i < 4; i++) {
        [branch] if (share[i] > LEAST_SHARE) {
            float3 seen = 0;
            float all_sides = 0;
            [branch] if (side.y > LEAST_SHARE) {
                seen += layer(slots[i], at, across, down) * side.y;
                all_sides += side.y;
            }
            [branch] if (side.x > LEAST_SHARE) {
                seen += layer(slots[i], float2(at.y, up), float2(across.y, up_across), float2(down.y, up_down)) *
                    side.x;
                all_sides += side.x;
            }
            [branch] if (side.z > LEAST_SHARE) {
                seen += layer(slots[i], float2(at.x, up), float2(across.x, up_across), float2(down.x, up_down)) *
                    side.z;
                all_sides += side.z;
            }
            color += seen / all_sides * share[i];
            all += share[i];
        }
    }
    return float4(color / max(all, LEAST_SHARE) * tint.rgb * 2, 1);
}

// How much of the land there is so far away: it goes over into the sky that is drawn behind it, whatever that looks like.
// From high up the land ends well below the horizon, where any one colour would end in a line. Only the last of it, which
// the haze has all but hidden: what is in the sky shows through land that fades, and a peak half gone is a ghost.
float land_left(float distance) {
    return 1 - smoothstep(END_FADE_M, END_M, distance);
}

// The land at a pixel.
//
// place  Where it is, relative to the middle.
//
// Returns its colour; no opacity where there is no ground, or none to be drawn.
float4 land(float4 position, float3 place) {
    const float2 way = place.xz;
    const float4 behind = sky_picture.Sample(sky_sampler, (position.xy - 0.5) * to_picture.xy + to_picture.zw);
    const float2 at = middle.xz + way;
    const float wide = max(max(length(ddx(way)), length(ddy(way))), HEIGHT_M);
    const float3 normal = facing(at, wide);
    const float4 earth = ground(at, height(at, 0), normal, wide);
    const float3 seen = float3(dot(light_axes[0].xyz, normal), dot(light_axes[1].xyz, normal),
                               dot(light_axes[2].xyz, normal));
    const float3 light = sky_light(seen) * WSMOD_MATERIAL_SKY + sun.rgb * saturate(dot(seen, to_sun.xyz)) * WSMOD_MATERIAL_SUN;

    // the haze as FogPS lays it: by the way from the camera, which from high up is longer than that along the ground
    const float through = length(place - eye.xyz);
    const float thin = saturate((1 - exp2(-(through * through + through) * haze.x * behind.a)) * haze.y);
    return float4(lerp(earth.rgb * light, behind.rgb, thin), earth.a * land_left(length(way)));
}

// The height at a place relative to the middle that is a whole number of heights in the world, relative to it too.
float corner_height(float2 way) {
    const float across = SQUARES * SQUARE_M / HEIGHT_M;
    const float2 pixel = round((middle.xz + way) / HEIGHT_M) + WSMOD_MIDDLE_SQUARE * SQUARE_M / HEIGHT_M;
    return heights.Load(int3(int2(pixel - floor(pixel / across) * across), 0)) * HEIGHTS_M - WSMOD_LAND_LOWEST_M - middle.y;
}

struct LandPixel {
    float4 position : SV_Position;
    float3 place : TEXCOORD0; // relative to the middle
};

// Six corners for each step of a patch, from their number alone.
LandPixel land_vs(uint id : SV_VertexID) {
    const uint in_patch = PATCH_STEPS * PATCH_STEPS * 6;
    const float4 patch_at = patches[id / in_patch];
    const uint step_number = id % in_patch / 6;
    const float2 corner = float2(step_number % PATCH_STEPS, step_number / PATCH_STEPS) + CORNERS[id % 6];
    const float step = patch_at.z / PATCH_STEPS;
    const float2 way = patch_at.xy + corner * step;
    float up = corner_height(way);
    // on the finer square's rim every other corner has to lie on an edge of the coarser land, or there is a gap
    const bool4 near_rim = abs(way.xyxy - inner) < 0.5; // the two are not rounded alike
    const bool on_rim = any(near_rim);
    const float2 odd = fmod(corner, 2);
    if (patch_at.w > 0 && on_rim && any(odd > 0)) {
        const bool along_south = near_rim.x || near_rim.z;
        const float2 along = along_south ? float2(0, step) : float2(step, 0);
        if ((along_south ? odd.y : odd.x) > 0) {
            up = (corner_height(way - along) + corner_height(way + along)) / 2;
        }
    }
    const float4 place = float4(way.x, up, way.y, 1);
    LandPixel result;
    // the depth from the metres along the view, as the detailed world's: to_clip's own row for it is rounded too much
    const float along = dot(to_clip[3], place);
    result.position = float4(dot(to_clip[0], place), dot(to_clip[1], place), along * view.z + view.w, along);
    result.place = place.xyz;
    return result;
}

float4 land_ps(LandPixel pixel) : SV_Target {
    const float distance = length(pixel.place.xz);
    clip(float2(distance - screen.z, END_M - distance));
    const float4 color = land(pixel.position, pixel.place);
    clip(color.a - LEAST_OPACITY);
    return color;
}

// How far along the view something is, in metres.
//
// depth  Its depth, less than 1.
float metres_along(float depth) {
    return view.w / (depth - view.z);
}

// Where the detailed world is at a pixel, relative to the middle.
//
// depth  Its depth there, less than 1.
float3 place_of(float2 position, float depth) {
    const float2 clip_place = position * screen.xy * float2(2, -2) + float2(-1, 1);
    const float along = metres_along(depth);
    return eye.xyz + along * (axes[0].xyz * clip_place.x * view.x + axes[1].xyz * clip_place.y * view.y +
        axes[2].xyz);
}

// The depth to draw the land against: the detailed world's where it does not fade.
float nearer_ps(float4 position : SV_Position) : SV_Depth {
    const float depth = world_depth.Load(int3(position.xy, 0));
    return depth < 1 && length(place_of(position.xy, depth).xz) < screen.z ? depth : 1;
}

// Drawn with its opacity, over the sky and over the lit world, once both are finished. In two steps, the land over the
// sky first, the sky's own lights fell on it (an aurora's, drawn wherever nothing solid is), and each tile of the near
// ground that came into reach put them out.
//
// Of the world only the ground, and what is inside it, goes over into the far land: a tree half gone is a ghost, and the game fades
// what stands on the ground out by itself, over the last few metres.
float4 blend_ps(float4 position : SV_Position) : SV_Target {
    const float depth = world_depth.Load(int3(position.xy, 0));
    const float3 way = place_of(position.xy, depth);
    const float fading = depth < 1 ? smoothstep(screen.z, screen.w, length(way.xz)) : 1;
    [branch] if (fading < LEAST_OPACITY) { // most of the screen: the rest is not worked out there
        discard;
        return 0;
    }
    const float4 color = land_seen.Load(int3(position.xy, 0));
    [branch] if (depth >= 1) {
        clip(color.a - LEAST_OPACITY);
        return color;
    }
    const float2 at = middle.xz + way.xz;
    const float above = way.y + middle.y - (height(at, 0) - WSMOD_LAND_LOWEST_M);
    const float off_ground = abs(above) * facing(at, HEIGHT_M).y; // on a slope the nearest of it is not straight below
    const float on_ground = 1 - smoothstep(ON_GROUND_M.x, ON_GROUND_M.y, off_ground);
    // a large thing is drawn when its nearest edge is in reach, the ground around the rest of it is not: a fortress in a
    // mountain showed through it
    const float behind = metres_along(depth) - metres_along(land_depth.Load(int3(position.xy, 0)));
    const float inside = smoothstep(INSIDE_M.x, INSIDE_M.y, behind);
    const float share = fading * color.a * max(on_ground, inside);
    clip(share - LEAST_OPACITY);
    return float4(color.rgb, share);
}

struct Targets {
    float4 light : SV_Target0;
    float4 second : SV_Target1; // some of the game's variants write it
};

Targets shape_ps(float4 position : SV_Position, float2 way : TEXCOORD0) {
    const float distance = length(way);
    // the game draws it whole, so it goes over into the sky in dots
    const float dots = frac(52.9829189 * frac(dot(position.xy, float2(0.06711056, 0.00583715))));
    clip(float2(distance * edges.x + edges.y, land_left(distance) - max(dots, LEAST_OPACITY)));
    const float2 cell = frac(((middle.xz + way) / SQUARE_M + WSMOD_MIDDLE_SQUARE) / SQUARES) * SQUARES * SQUARE_CELLS;
    if (any(cells.Load(int3(int2(cell), 0)))) {
        discard;
    }
    const float4 behind = sky_picture.Sample(sky_sampler, (position.xy - 0.5) * to_picture.xy + to_picture.zw);
    Targets result;
    result.light = float4(lerp(behind.rgb, behind.rgb * tint.rgb, saturate(distance * to_tint.x + to_tint.y)),
                          behind.a);
    result.second = 1;
    return result;
}
