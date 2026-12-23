// Blurs a picture of the surroundings by roughness, on the GPU
// (docs/notes/materials.md, "Light from the surroundings"). A rough surface
// shows a blurred reflection, and the blurring is done ahead of time: each
// level of a cube map holds the picture as a surface of one roughness
// reflects it. gfx::LightCube draws this once for each face of each level.
//
// It is gfx::blurred_by_roughness, which does the same sum on the CPU, moved
// here so that it can be done again every frame. The two are held together by
// a test.

static const float PI = 3.14159265358979;

// The picture being blurred, read by direction.
[[vk::binding(0, 0)]] SamplerCube source;

// As gfx::BlurConstants.
struct BlurConstants {
    // Which face of the cube is being drawn, as Vulkan numbers them: +x, -x,
    // +y, -y, +z, -z.
    uint face;
    // How many pixels a side that face has, at the level being drawn.
    float size;
    // The roughness the level is for. At 0 the picture is copied.
    float roughness;
    // How many directions each pixel gathers light from.
    uint samples;
};
[[vk::push_constant]] BlurConstants blur;

struct VertexOutput {
    float4 position : SV_Position;
};

// One triangle that covers the face, as shaders/display.slang makes it.
[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// The direction from the middle of the cube through a point of one face,
// `across` and `down` it from 0 to 1: gfx::cube_direction, which is the rule
// a GPU reads a cube map by, backwards.
float3 cube_direction(uint face, float2 place) {
    const float a = 2.0 * place.x - 1.0;
    const float b = 2.0 * place.y - 1.0;
    switch (face) {
    case 0:
        return normalize(float3(1.0, -b, -a));
    case 1:
        return normalize(float3(-1.0, -b, a));
    case 2:
        return normalize(float3(a, 1.0, b));
    case 3:
        return normalize(float3(a, -1.0, -b));
    case 4:
        return normalize(float3(a, -b, 1.0));
    default:
        return normalize(float3(-a, -b, -1.0));
    }
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // SV_Position is the pixel's middle, in pixels: 0.5 for the first.
    const float3 mirror = cube_direction(blur.face, input.position.xy / blur.size);
    const float3 straight = source.SampleLevel(mirror, 0.0).rgb;
    if (blur.roughness <= 0.0 || blur.samples == 0u) {
        return float4(straight, 1.0);
    }

    // The light from the directions a rough surface's tiny facets would send
    // along `mirror`, the likelier a direction the more it counts. The facets
    // are spread as mesh.slang's are (GGX), and the eye is taken to look
    // straight along the reflection, which is the usual simplification.
    const float alpha = blur.roughness * blur.roughness;
    // Two directions at right angles to the mirror direction and to each
    // other.
    const float3 other = abs(mirror.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 across = normalize(cross(other, mirror));
    const float3 along = cross(mirror, across);

    float3 total = float3(0.0);
    float weight = 0.0;
    for (uint i = 0u; i < blur.samples; ++i) {
        // Points spread evenly over a square, in an order that never bunches
        // (the Hammersley set): the second number is the first's binary
        // digits mirrored about the point, which is what reversebits does.
        const float2 point =
            float2(float(i) / float(blur.samples), float(reversebits(i)) * 2.3283064365386963e-10);
        // A facet's direction, picked so that likely facets come up often.
        const float turn = 2.0 * PI * point.x;
        const float cosine = sqrt((1.0 - point.y) / (1.0 + (alpha * alpha - 1.0) * point.y));
        const float sine = sqrt(max(0.0, 1.0 - cosine * cosine));
        const float3 facet = sine * cos(turn) * across + sine * sin(turn) * along + cosine * mirror;
        // Where light must come from for that facet to send it along `mirror`.
        const float3 from = 2.0 * dot(mirror, facet) * facet - mirror;
        const float facing = dot(mirror, from);
        if (facing > 0.0) {
            total += source.SampleLevel(from, 0.0).rgb * facing;
            weight += facing;
        }
    }
    return float4(weight > 0.0 ? total / weight : straight, 1.0);
}
