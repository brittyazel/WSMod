// land_fixture.hlsl - the source of LAND_FIXTURE in land_fixture.h (see there)
// a stand-in with LandPS's signature and reads: two layers (color t0/t1, normal t4/t5) and a blend map (t8)
Texture2D c0 : register(t0); Texture2D c1 : register(t1);
Texture2D n0 : register(t4); Texture2D n1 : register(t5);
Texture2D blend : register(t8);
SamplerState s0 : register(s0); SamplerState s1 : register(s1);
SamplerState s4 : register(s4); SamplerState s5 : register(s5); SamplerState s8 : register(s8);
cbuffer layers : register(b1) { float4 layer[2]; };
struct Out {
    float4 first : SV_Target0;
    float4 second : SV_Target1;
    float4 third : SV_Target2;
    float4 fourth : SV_Target3;
};
/// Blends the two layers' color reads and their normal reads by the blend map, and passes the normal, fog, and world
/// position through.
///
/// @param pos     The pixel's position (unused).
/// @param normal  The surface normal: the third output's xyz.
/// @param fog     Its x is the third output's w.
/// @param world   The world position: xy and wz give the layers' texture coordinates, xy the blend map's; the fourth
///                output.
/// @return The four outputs.
Out ps(float4 pos : SV_Position, float3 normal : TEXCOORD0, float2 fog : TEXCOORD1, float4 world : TEXCOORD2) {
    float2 uv0 = world.xy * layer[0].z + layer[0].xy;
    float2 uv1 = world.wz * layer[1].z + layer[1].xy;
    float2 w = blend.Sample(s8, world.xy).xy;
    Out result;
    result.first = c0.Sample(s0, uv0) * w.x + c1.Sample(s1, uv1) * w.y;
    result.second = n0.Sample(s4, uv0) * w.x + n1.Sample(s5, uv1) * w.y;
    result.third = float4(normal, fog.x);
    result.fourth = world;
    return result;
}
