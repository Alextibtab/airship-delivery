// A single triangle with a colour at each corner. Nothing draws it yet; it is
// here to prove the shader build.
//
// A shader is a small program that runs on the GPU. Two kinds are needed to draw
// anything. The vertex shader runs once per corner of a triangle and says where
// on screen that corner is. The fragment shader then runs once per pixel the
// triangle covers and says what colour that pixel is. Values the vertex shader
// returns, such as the colour here, are blended smoothly across the triangle
// before the fragment shader sees them.

struct VertexOutput {
    // SV_Position marks the value the GPU uses as the corner's position. x and y
    // run from -1 to 1 across the window, with y pointing down.
    float4 position : SV_Position;
    float3 colour;
};

// The triangle has no vertex data: the three corners are picked by index.
static const float2 positions[3] = { float2(0.0, -0.5), float2(0.5, 0.5), float2(-0.5, 0.5) };
static const float3 colours[3] = { float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0) };

[shader("vertex")]
VertexOutput vertex_main(uint index : SV_VertexID) {
    VertexOutput output;
    output.position = float4(positions[index], 0.0, 1.0);
    output.colour = colours[index];
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    return float4(input.colour, 1.0);
}
