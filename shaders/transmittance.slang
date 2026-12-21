// Fills the transmittance table: for each pixel, how much light gets from a
// place in the air to the top of it along a direction (docs/notes/sky.md,
// "The transmittance table"). Drawn by gfx::SkyTables, once and again
// whenever the air changes. Every other pass of the sky reads it instead of
// adding up the air itself.

#include "atmosphere.slang"

[[vk::push_constant]] AtmosphereConstants air;

// How many steps the air along each ray is added up in: Hillaire's number.
// The CPU's reference takes 2000; the table is within a few thousandths of
// it, which the tests check.
static const int STEPS = 40;

struct VertexOutput {
    float4 position : SV_Position;
};

// One triangle that covers the table, as shaders/display.slang makes it.
[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // SV_Position is the pixel's middle, in pixels: 0.5 for the first.
    const float2 size = float2(256.0, 64.0);
    const float2 place = transmittance_place(air, spot_from_pixel(input.position.xy, size));
    const float radius = place.x;
    const float cos_zenith = place.y;

    // The air along the ray, a step at a time, each step's density taken at
    // its middle.
    const float length = distance_to_top(air, radius, cos_zenith);
    const float step = length / float(STEPS);
    float3 depth = float3(0.0);
    for (int index = 0; index < STEPS; ++index) {
        const float along = (float(index) + 0.5) * step;
        const float here =
            sqrt(radius * radius + 2.0 * radius * cos_zenith * along + along * along);
        depth += extinction(air, here - air.ground_radius) * step;
    }
    return float4(exp(-depth), 1.0);
}
