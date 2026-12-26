// distance_render.hlsl - the land behind the view distance, of the ground it is made of (see far_land.h)
//
// Drawn twice, once the detailed world is lit (land_drawing). First only its depth, by land_vs alone, so that then
// land_ps works out each pixel once, for the nearest land there: over the light where nothing solid is, and over the
// detailed world where that fades. After it the trees that stand on it, as pictures (tree_view, tree_pictures).
//
// Build: tools/build_shaders.py
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_sizes.h"
#include "tree_sizes.h"
#include "../../platform/game/shading.h"

cbuffer Land : register(b11) { // laid out as WSModLandConstants (land_drawing.h)
    float4 sky[9]; // the sky's light in nine numbers
    float4 sun;
    float4 to_sun; // in the light's space
    float4 light_axes[3]; // the axes of that space, in the world
    float4 middle; // what distances are measured from, in the world
    float4 haze; // x: thickness per square metre, y: full
    float4 to_picture; // from a pixel to the sky's picture
    float4 to_clip[4]; // from a place relative to the middle to the screen
    float4 eye; // relative to the middle
    float4 axes[3]; // of the view, in the world: to the right, up and forward
    float4 view; // xy: 1 / how much it is stretched; zw: from the depth to metres along it
    float4 screen; // xy: 1 / its size; zw: where the detailed world starts to fade, and where it is gone
};

cbuffer Patches : register(b10) {
    float4 inner; // the square drawn finer: its corners, relative to the middle
    // xy: a patch's corner, relative to the middle; z: its side in metres; w: 1 in that square
    float4 patches[WSMOD_MOST_PATCHES];
};

Texture2D<float> heights : register(t20); // land_ground's, in its order
Texture2D<uint4> cells : register(t21);
Texture2D<float4> cell_shares : register(t22);
Texture2D<float4> ground_tint : register(t23);
Texture2DArray<float4> layers : register(t24);
Texture2D<float> world_depth : register(t25); // the detailed world's
Texture2D<float4> sky_picture : register(t26); // blurred: the haze takes its colour from it
Buffer<float4> trees : register(t27); // laid out as WSModTreeDrawn (tree_view.h)
Texture2DArray<float4> tree_pictures : register(t28); // their colours times how much of a pixel they cover, and that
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
// across, down  How far apart in the world two pixels are, side by side and one below the other.
//
// Returns no opacity where there is no ground.
float4 ground(float2 at, float up, float3 n, float wide, float3 across, float3 down) {
    const float2 place = (at / SQUARE_M + WSMOD_MIDDLE_SQUARE) / SQUARES;
    const float4 tint = ground_tint.SampleGrad(wrapped, place, across.xz / (SQUARES * SQUARE_M),
                                               down.xz / (SQUARES * SQUARE_M));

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
                seen += layer(slots[i], at, across.xz, down.xz) * side.y;
                all_sides += side.y;
            }
            [branch] if (side.x > LEAST_SHARE) {
                seen += layer(slots[i], float2(at.y, up), across.zy, down.zy) *
                    side.x;
                all_sides += side.x;
            }
            [branch] if (side.z > LEAST_SHARE) {
                seen += layer(slots[i], float2(at.x, up), across.xy, down.xy) *
                    side.z;
                all_sides += side.z;
            }
            color += seen / all_sides * share[i];
            all += share[i];
        }
    }
    return float4(color / max(all, LEAST_SHARE) * tint.rgb * 2, 1);
}

// How much of the land there is so far away: it goes over into the sky that is drawn behind it, whatever that looks
// like. From high up the land ends well below the horizon, where any one colour would end in a line. Only the last of
// it, which the haze has all but hidden: what is in the sky shows through land that fades, and a peak half gone is a
// ghost.
float land_left(float distance) {
    return 1 - smoothstep(END_FADE_M, END_M, distance);
}

// What the haze makes of a colour, as FogPS (build 16042) lays it: by the way from the camera, which from high up is
// longer than that along the ground.
//
// place  Where it is, relative to the middle.
float3 hazy(float3 color, float4 position, float3 place) {
    const float2 in_sky = (position.xy - 0.5) * to_picture.xy + to_picture.zw;
    const float4 behind = sky_picture.SampleLevel(wrapped_smooth, in_sky, 0);
    const float through = length(place - eye.xyz);
    const float thin = saturate((1 - exp2(-(through * through + through) * haze.x * behind.a)) * haze.y);
    return lerp(color, behind.rgb, thin);
}

// A direction in the light's space.
float3 in_light(float3 way) {
    return float3(dot(light_axes[0].xyz, way), dot(light_axes[1].xyz, way), dot(light_axes[2].xyz, way));
}

// The land at a pixel.
//
// place         Where it is, relative to the middle.
// across, down  As for ground.
//
// Returns its colour; no opacity where there is no ground, or none to be drawn.
float4 land(float4 position, float3 place, float3 across, float3 down) {
    const float2 way = place.xz;
    const float2 at = middle.xz + way;
    const float wide = max(max(length(across.xz), length(down.xz)), HEIGHT_M);
    const float3 normal = facing(at, wide);
    const float4 earth = ground(at, place.y + middle.y, normal, wide, across, down);
    const float3 seen = in_light(normal);
    const float3 light = sky_light(seen) * WSMOD_MATERIAL_SKY +
        sun.rgb * saturate(dot(seen, to_sun.xyz)) * WSMOD_MATERIAL_SUN;
    return float4(hazy(earth.rgb * light, position, place), earth.a * land_left(length(way)));
}

// The height at a place relative to the middle that is a whole number of heights in the world, relative to it too.
float corner_height(float2 way) {
    const float across = SQUARES * SQUARE_M / HEIGHT_M;
    const float2 pixel = round((middle.xz + way) / HEIGHT_M) + WSMOD_MIDDLE_SQUARE * SQUARE_M / HEIGHT_M;
    const float up = heights.Load(int3(int2(pixel - floor(pixel / across) * across), 0)) * HEIGHTS_M;
    return up - WSMOD_LAND_LOWEST_M - middle.y;
}

struct LandPixel {
    float4 position : SV_Position;
    float3 place : TEXCOORD0; // relative to the middle
    float2 inside : SV_ClipDistance0; // how far it is from where the land starts and from where it ends
};

// A patch's corners, from the north-west, row by row.
LandPixel land_vs(uint id : SV_VertexID, uint patch_number : SV_InstanceID) {
    const float4 patch_at = patches[patch_number];
    const float2 corner = float2(id % (PATCH_STEPS + 1), id / (PATCH_STEPS + 1));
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
    const float distance = length(way);
    result.inside = float2(distance - screen.z, END_M - distance);
    return result;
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

// How much of the land there is over what the detailed world has at a pixel. Only the ground, and what is inside it,
// goes over into the far land: a tree half gone is a ghost, and the game fades what stands on the ground out by itself,
// over the last few metres.
//
// depth  The detailed world's there, less than 1.
// along  How far along the view the land is, in metres.
float over_world(float2 position, float depth, float along) {
    const float3 way = place_of(position, depth);
    const float fading = smoothstep(screen.z, screen.w, length(way.xz));
    [branch] if (fading < LEAST_OPACITY) { // most of what is hidden: the rest is not worked out there
        return 0;
    }
    const float2 at = middle.xz + way.xz;
    const float above = way.y + middle.y - (height(at, 0) - WSMOD_LAND_LOWEST_M);
    const float off_ground = abs(above) * facing(at, HEIGHT_M).y; // on a slope the nearest of it is not straight below
    const float on_ground = 1 - smoothstep(ON_GROUND_M.x, ON_GROUND_M.y, off_ground);
    // a large thing is drawn when its nearest edge is in reach, the ground around the rest of it is not: a fortress in
    // a mountain showed through it
    const float inside = smoothstep(INSIDE_M.x, INSIDE_M.y, metres_along(depth) - along);
    return fading * max(on_ground, inside);
}

// Drawn with its opacity, over the sky and over the lit world.
float4 land_ps(LandPixel pixel) : SV_Target {
    const float3 across = ddx(pixel.place);
    const float3 down = ddy(pixel.place);
    const float depth = world_depth.Load(int3(pixel.position.xy, 0));
    const float share = depth < 1 ? over_world(pixel.position.xy, depth, metres_along(pixel.position.z)) : 1;
    [branch] if (share < LEAST_OPACITY) {
        discard;
        return 0;
    }
    const float4 color = land(pixel.position, pixel.place, across, down);
    clip(color.a * share - LEAST_OPACITY);
    return float4(color.rgb, color.a * share);
}

static const float TREE_UP = 0.4; // how much a tree's needles face up, against how much they face out
static const float SUN_AROUND = 0.3; // the sun lights them a little past the edge of its side
static const float LEAST_COVER = 0.25; // a pixel less of which is tree than this has none
static const float COVER = 1.3; // the smaller sizes of a picture are thinner than the tree is

struct TreePixel {
    float4 position : SV_Position;
    float3 place : TEXCOORD0; // relative to the middle
    float3 picture : TEXCOORD1; // the place on it, and which
    nointerpolation float3 tint : TEXCOORD2;
    nointerpolation float opacity : TEXCOORD3;
    nointerpolation float2 toward : TEXCOORD4; // from the tree to the camera, along the ground
};

// The corners of a tree's picture, which stands upright and faces the camera.
TreePixel tree_vs(uint id : SV_VertexID, uint number : SV_InstanceID) {
    const float4 foot = trees.Load(number * WSMOD_TREE_DRAWN_ROWS);
    const float4 kind = trees.Load(number * WSMOD_TREE_DRAWN_ROWS + 1);
    const float2 corner = float2(id % 2, id / 2);
    TreePixel result;
    result.toward = normalize(eye.xz - foot.xz);
    const float across = (corner.x * 2 - 1) * kind.x;
    result.place = foot.xyz + float3(result.toward.y * across, corner.y * foot.w, -result.toward.x * across);
    const float4 place = float4(result.place, 1);
    const float along = dot(to_clip[3], place);
    result.position = float4(dot(to_clip[0], place), dot(to_clip[1], place), along * view.z + view.w, along);
    result.picture = float3(corner.x, 1 - corner.y, kind.y);
    result.tint = trees.Load(number * WSMOD_TREE_DRAWN_ROWS + 2).rgb;
    result.opacity = kind.z;
    return result;
}

// A tree, lit as something round.
float4 tree_ps(TreePixel pixel) : SV_Target {
    const float2 rim = 0.5 / float2(WSMOD_TREE_WIDTH, WSMOD_TREE_HEIGHT); // the sampler wraps round
    const float3 at = float3(clamp(pixel.picture.xy, rim, 1 - rim), pixel.picture.z);
    const float4 seen = tree_pictures.Sample(wrapped_smooth, at);
    clip(seen.a - LEAST_COVER);
    const float depth = world_depth.Load(int3(pixel.position.xy, 0));
    clip(depth < 1 ? metres_along(depth) - metres_along(pixel.position.z) : 1);

    const float side = pixel.picture.x * 2 - 1;
    const float front = sqrt(saturate(1 - side * side));
    const float3 normal = in_light(normalize(float3(pixel.toward.y * side + pixel.toward.x * front, TREE_UP,
                                                    -pixel.toward.x * side + pixel.toward.y * front)));
    const float lit = saturate((dot(normal, to_sun.xyz) + SUN_AROUND) / (1 + SUN_AROUND));
    const float3 light = sky_light(normal) * WSMOD_MATERIAL_SKY + sun.rgb * lit * WSMOD_MATERIAL_SUN;
    const float3 color = seen.rgb / seen.a * pixel.tint * 2 * light;
    const float left = land_left(length(pixel.place.xz));
    return float4(hazy(color, pixel.position, pixel.place), saturate(seen.a * COVER) * pixel.opacity * left);
}
