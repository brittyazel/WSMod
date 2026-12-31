// rain.hlsl - the drops of the rain: a thin streak each, worked out from its number alone
//
// Drawn with six corners a drop and no vertex buffer. Even drops are in the nearer box around the camera, odd ones in
// the farther (rain_sizes.h). Each has a place in its box by chance, always the same, moved by what the rain has fallen
// and by where the camera is, so that it stays in the world as the camera moves.
//
// Where drops land near the player there are splashes. Each has a spot on the map of roofs by chance, another one each
// time, and is on the highest solid thing there: the ground, a rock, a roof. What the camera sees within a hand of that
// height is where it is drawn, as things are drawn a little otherwise than they are solid.
//
// Compiled ahead of time into rain_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "rain_sizes.h"

// laid out as WSModRainRows (rain_fall.h)
cbuffer Rain : register(b11) {
    float4 to_clip[4]; // from a place relative to the camera to clip space: a row for each of its numbers
    float3 fallen; // how far the rain has fallen, in meters
    float length_m; // how long a streak is
    float3 eye; // where the camera is, in meters
    float half_width_m; // half of how wide a streak is
    float3 speed; // which way the rain falls, and how fast, in meters a second
    float pixel; // half of how wide a pixel is one meter away, in meters
    float3 color; // the light in the drops
    float opacity; // how much of what is behind one is hidden
    float near_m; // nearer to the camera than this there are none
    float2 to_meters; // from the depth to how far along the view something is: y / (depth - x)
    float turns; // how many splashes there were in each place so far
    float3 player; // where the player stands, from the camera, in meters
    float splash_m; // half of how wide a splash is
    float splash_opacity;
    float3 unused;
    float3 roof_middle; // the middle of the map of roofs, from the camera, in meters
    float has_roofs; // 0: there is no map
    float2 roof_slant; // how far rain moves along x and z while it falls a meter
    float2 unused_too;
};

Texture2D<float> world_depth : register(t10); // of the solid world, as the graphics card has it
Texture2D<float> roofs : register(t11); // how high the highest solid thing on each spot is (roof_map.h)

static const float NEAR_BOX_FADES = 0.7; // from this share of a box to its side the drops in it fade out
static const float FAR_STARTS = 0.45; // the farther box's come in from this share of the nearer one on
static const float FAR_OPACITY = 0.6; // they are wider, and stand for less than they cover

struct Corner {
    float4 position : SV_Position;
    float2 place : TEXCOORD0; // on the streak: from side to side and from end to end, -1 to 1
    nointerpolation float opacity : TEXCOORD1;
};

// Three numbers by chance, always the same for the same three (pcg3d, Jarzynski and Olano, 2020).
//
// @param number  Any three.
// @return Three from 0 to 1.
float3 chance(uint3 number) {
    number = number * 1664525u + 1013904223u;
    number.x += number.y * number.z;
    number.y += number.z * number.x;
    number.z += number.x * number.y;
    number ^= number >> 16u;
    number.x += number.y * number.z;
    number.y += number.z * number.x;
    number.z += number.x * number.y;
    return float3(number >> 8u) / 16777216.0;
}

// Whether something is in the rain's way to a place, as wsmod_roof_map_height looks it up.
//
// @param place  The place, from the camera.
// @return True if so; false off the map.
bool is_dry(float3 place) {
    const float3 at = place - roof_middle;
    const float2 spot = ((at.xz + roof_slant * at.y) / WSMOD_ROOF_ACROSS_M + 0.5) * WSMOD_ROOF_TEXELS;
    if (has_roofs == 0 || any(spot < 0) || any(spot >= WSMOD_ROOF_TEXELS)) {
        return false;
    }
    return at.y < roofs.Load(int3(spot, 0));
}

// By how many whole steps a drop differs.
//
// @param by    By chance, 0 to 1.
// @param most  The most steps to either side.
// @return From -most to most.
float steps(float by, float most) {
    return min(floor(by * (2 * most + 1)), 2 * most) - most;
}

// A corner of a drop's streak.
//
// @param id  The corner's number: six for each drop.
// @return It; outside the picture for a drop that does not show.
Corner rain_vs(uint id : SV_VertexID) {
    static const float2 CORNERS[6] = {{-1, -1}, {1, -1}, {-1, 1}, {-1, 1}, {1, -1}, {1, 1}};
    const uint number = id / 6;
    const float2 corner = CORNERS[id % 6];
    const bool is_far = (number & 1) != 0;
    const float scale = is_far ? WSMOD_RAIN_FAR : 1;
    const float3 box = float3(WSMOD_RAIN_ACROSS_M, WSMOD_RAIN_UP_M, WSMOD_RAIN_ACROSS_M) * scale;

    const float3 place = chance(uint3(number, 11, 5));
    const float3 differs = chance(uint3(number, 3, 17));
    const float faster = 1 + steps(differs.x, WSMOD_RAIN_SPEED_STEPS) / WSMOD_RAIN_STEPS;
    const float3 aslant = float3(steps(differs.y, WSMOD_RAIN_SLANT_STEPS), 0,
                                 steps(differs.z, WSMOD_RAIN_SLANT_STEPS)) / WSMOD_RAIN_STEPS;
    const float3 moved = fallen * faster + abs(fallen.y) * aslant;
    const float3 middle = (frac(place + (moved - eye) / box) - 0.5) * box;
    const float3 way = normalize(speed * faster + abs(speed.y) * aslant);

    const float distance = length(middle);
    const float out_there = max(length(middle.xz) / box.x, abs(middle.y) / box.y) * 2; // 1 at the side of the box
    float shows = 1 - smoothstep(NEAR_BOX_FADES, 1, out_there);
    if (is_far) {
        const float near_side = WSMOD_RAIN_ACROSS_M * 0.5;
        shows *= smoothstep(near_side * FAR_STARTS, near_side, distance) * FAR_OPACITY;
    }
    else {
        shows *= smoothstep(near_m, near_m * 3, distance);
    }

    // narrower than a pixel it would come and go: it is drawn as wide as one, and the fainter
    const float along = max(dot(to_clip[3], float4(middle, 1)), 0.01);
    const float width = half_width_m * scale;
    const float drawn = max(width, pixel * along);
    shows *= sqrt(width / drawn);

    const float3 side = normalize(cross(way, middle) + float3(1e-5, 0, 0));
    const float3 at = middle + side * corner.x * drawn + way * corner.y * length_m * scale * 0.5;
    Corner result;
    const float4 from_eye = float4(at, 1);
    result.position = float4(dot(to_clip[0], from_eye), dot(to_clip[1], from_eye), dot(to_clip[2], from_eye),
                             dot(to_clip[3], from_eye));
    if (shows <= 0.004 || is_dry(middle)) {
        result.position = float4(2, 2, 0, 1); // all six alike: nothing is drawn
    }
    result.place = corner;
    result.opacity = shows * opacity;
    return result;
}

// What a drop has at a pixel.
//
// @param corner  Between the corners.
// @return Its light, and how much it hides.
float4 rain_ps(Corner corner) : SV_Target {
    // (hidden in the shader: the game's depth is not its target any more)
    if (corner.position.z >= world_depth.Load(int3(corner.position.xy, 0))) {
        discard;
    }
    const float2 soft = 1 - corner.place * corner.place;
    return float4(color, corner.opacity * soft.x * sqrt(saturate(soft.y)));
}

// How far a place is behind what the camera sees there.
//
// @param place  The place, from the camera.
// @param behind Receives it, in meters along the view; below 0 for a place in front.
// @return False if it is out of the picture.
bool look_behind(float3 place, out float behind) {
    behind = 0;
    const float4 from_eye = float4(place, 1);
    const float along = dot(to_clip[3], from_eye);
    if (along < 0.1) {
        return false;
    }
    const float2 seen = float2(dot(to_clip[0], from_eye), dot(to_clip[1], from_eye)) / along;
    if (any(abs(seen) >= 1)) {
        return false;
    }
    float2 size;
    world_depth.GetDimensions(size.x, size.y);
    const float depth = world_depth.Load(int3((seen * float2(0.5, -0.5) + 0.5) * size, 0));
    behind = along - to_meters.y / (depth - to_meters.x);
    return true;
}

static const float LOOK_FROM_M = 0.4; // from this far above where something solid is to as far below
static const uint LOOKS = 8;
static const float NOTHING_M = -1e5; // below this there is nothing on a spot (WSMOD_NO_ROOF)
static const float SPLASH_LOW = -0.5; // a splash's picture goes from here, in half widths, ...
static const float SPLASH_HIGH = 1.3; // ... to here: its foot is at 0
static const float SPLASH_NEARER_M = 0.06; // it is taken for this much nearer, or the ground would hide its foot

struct SplashCorner {
    float4 position : SV_Position;
    float2 place : TEXCOORD0; // on its picture, in half widths from its foot
    nointerpolation float4 how : TEXCOORD1; // its age, 0 to 1; how flat it is seen; its opacity; a number by chance
};

// A corner of a splash.
//
// @param id  The corner's number: six for each splash.
// @return It; outside the picture for one that is nowhere.
SplashCorner splash_vs(uint id : SV_VertexID) {
    static const float2 CORNERS[6] = {{-1, 0}, {1, 0}, {-1, 1}, {-1, 1}, {1, 0}, {1, 1}};
    const uint number = id / 6;
    const float2 corner = CORNERS[id % 6];
    SplashCorner result;
    result.position = float4(2, 2, 0, 1);
    result.place = 0;
    result.how = 0;

    // each begins at another time
    const float turn = turns + chance(uint3(number, 23, 1)).x;
    const float age = frac(turn);
    const float3 by_chance = chance(uint3(number, uint(turn) % WSMOD_SPLASH_TURNS, 29));
    const float2 on_map = eye.xz + player.xz;
    const float2 around = (frac(by_chance.xy - on_map / WSMOD_SPLASH_ACROSS_M) - 0.5) * WSMOD_SPLASH_ACROSS_M;
    const float shows = 1 - smoothstep(0.55, 1, length(around) * 2 / WSMOD_SPLASH_ACROSS_M);
    const float2 on_roofs = player.xz + around - roof_middle.xz;
    const float2 spot = (on_roofs / WSMOD_ROOF_ACROSS_M + 0.5) * WSMOD_ROOF_TEXELS;
    if (shows <= 0.02 || has_roofs == 0 || any(spot < 0) || any(spot >= WSMOD_ROOF_TEXELS)) {
        return result;
    }
    const float solid = roofs.Load(int3(spot, 0));
    if (solid < NOTHING_M) {
        return result;
    }

    // down a plumb line past there, to where it goes into what the camera sees: not just behind something nearer
    const float step_m = LOOK_FROM_M * 2 / LOOKS;
    float3 place = roof_middle + float3(on_roofs.x - roof_slant.x * solid, solid + LOOK_FROM_M,
                                        on_roofs.y - roof_slant.y * solid);
    float before = 0;
    bool in_front = false;
    bool landed = false;
    [loop] for (uint i = 0; i <= LOOKS && !landed; i++) {
        float behind;
        const bool seen = look_behind(place, behind);
        if (seen && in_front && behind >= 0 && behind < step_m * 2) {
            place.y += step_m * behind / max(behind - before, 1e-4);
            landed = true;
        }
        else {
            in_front = seen && behind < 0;
            before = behind;
            place.y -= step_m;
        }
    }
    if (!landed) {
        return result;
    }

    const float3 to_eye = normalize(-place);
    const float3 side = normalize(cross(float3(0, 1, 0), to_eye) + float3(1e-5, 0, 0));
    const float half_width = splash_m * (0.7 + 0.6 * by_chance.z);
    const float height = lerp(SPLASH_LOW, SPLASH_HIGH, corner.y);
    const float3 at = place + (side * corner.x + cross(to_eye, side) * height) * half_width + to_eye * SPLASH_NEARER_M;
    const float4 from_eye = float4(at, 1);
    result.position = float4(dot(to_clip[0], from_eye), dot(to_clip[1], from_eye), dot(to_clip[2], from_eye),
                             dot(to_clip[3], from_eye));
    result.place = float2(corner.x, height);
    result.how = float4(age, max(abs(to_eye.y), 0.15), shows * splash_opacity, by_chance.z);
    return result;
}

// What a splash has at a pixel: a ring that widens on the ground, and a few droplets that jump up and fall.
//
// @param corner  Between the corners.
// @return Its light, and how much it hides.
float4 splash_ps(SplashCorner corner) : SV_Target {
    if (corner.position.z >= world_depth.Load(int3(corner.position.xy, 0))) {
        discard;
    }
    const float age = corner.how.x;
    const float left = 1 - age;
    const float out_there = length(float2(corner.place.x, corner.place.y / corner.how.y));
    const float ring = saturate(1 - abs(out_there - age * 0.85) / 0.12) * left * 0.6;
    float drops = 0;
    for (uint i = 0; i < 4; i++) {
        const float2 by = frac(sin(corner.how.w * float2(127.1, 311.7) + i * float2(269.5, 183.3)) * 43758.5);
        const float2 at = float2((by.x * 2 - 1) * age * 0.9, (2.2 + by.y * 2) * age * (1 - age * 1.05));
        drops = max(drops, saturate(1 - length(corner.place - at) / 0.13));
    }
    return float4(color * 1.25, saturate(max(ring, drops * sqrt(left))) * corner.how.z);
}
