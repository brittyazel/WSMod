// other_fixture.hlsl - the source of OTHER_FIXTURE in land_fixture.h (see there)
// not the terrain: the same reads, but its inputs start differently and it has one output
Texture2D c0 : register(t0); SamplerState s0 : register(s0);
/// Reads the colour at `uv`.
///
/// @param pos  The pixel's position (unused).
/// @param uv   The texture coordinate.
/// @return The colour.
float4 ps(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return c0.Sample(s0, uv); }
