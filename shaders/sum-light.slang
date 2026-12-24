// Adds up the parts shaders/gather-light.slang drew: for each of the nine
// numbers of matt light, the 384 parts of its sum, one above another in a
// picture nine pixels wide. Drawn by gfx::GatheredLight to a picture nine
// pixels wide and one high, which then holds the nine numbers.

// The parts. Read pixel by pixel, never blended.
[[vk::binding(0, 0)]] Sampler2D parts;

static const int PARTS = 384;

struct VertexOutput {
    float4 position : SV_Position;
};

// One triangle that covers the nine pixels, as shaders/display.slang makes it.
[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    const int which = min(int(input.position.x), 8);
    float3 total = float3(0.0);
    for (int part = 0; part < PARTS; ++part) {
        // Load reads one pixel as it is, by its number.
        total += parts.Load(int3(which, part, 0)).rgb;
    }
    return float4(total, 0.0);
}
