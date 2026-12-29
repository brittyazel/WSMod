// height_fixture.hlsl - the source of HEIGHT_FIXTURE in land_fixture.h (see there)
// a stand-in for the LandPS variants that move the ground's coordinates by its height: each layer's normal map (t4/t5)
// is read once for its height alone (x), then again, with its color (t0/t1), at the moved coordinates
Texture2D c0 : register(t0); Texture2D c1 : register(t1);
Texture2D n0 : register(t4); Texture2D n1 : register(t5);
SamplerState s0 : register(s0); SamplerState s1 : register(s1);
SamplerState s4 : register(s4); SamplerState s5 : register(s5);
cbuffer layers : register(b1) { float4 layer[2]; };
struct Out {
    float4 first : SV_Target0;
    float4 second : SV_Target1;
    float4 third : SV_Target2;
    float4 fourth : SV_Target3;
};
/// Moves both layers' coordinates by the sum of their heights, then blends their color reads and their normal reads.
///
/// @param pos     The pixel's position (unused).
/// @param normal  The surface normal: the third output's xyz.
/// @param fog     Its x is the third output's w, and how much the coordinates move.
/// @param world   The world position: xy and wz give the layers' texture coordinates; the fourth output.
/// @return The four outputs.
Out ps(float4 pos : SV_Position, float3 normal : TEXCOORD0, float2 fog : TEXCOORD1, float4 world : TEXCOORD2) {
    float2 uv0 = world.xy * layer[0].z + layer[0].xy;
    float2 uv1 = world.wz * layer[1].z + layer[1].xy;
    float height = (n0.Sample(s4, uv0).x + n1.Sample(s5, uv1).x) * fog.x;
    uv0 += height * layer[0].zw;
    uv1 += height * layer[1].zw;
    Out result;
    result.first = c0.Sample(s0, uv0) * 0.5 + c1.Sample(s1, uv1) * 0.5;
    result.second = n0.Sample(s4, uv0) * 0.5 + n1.Sample(s5, uv1) * 0.5;
    result.third = float4(normal, fog.x);
    result.fourth = world;
    return result;
}
