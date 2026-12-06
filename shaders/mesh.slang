// Draws a mesh whose corners each carry a position and a colour.
//
// A shader is a small program that runs on the GPU. Two kinds are needed to draw
// anything. The vertex shader runs once per corner of a triangle and says where
// on screen that corner is. The fragment shader then runs once per pixel the
// triangle covers and says what colour that pixel is. Values the vertex shader
// returns, such as the colour here, are blended smoothly across the triangle
// before the fragment shader sees them.

// One corner as it arrives from the vertex buffer. The numbered locations are
// how the pipeline matches these to the fields of gfx::Vertex (see
// vertex_attributes in src/gfx/mesh.cpp); the two must be changed together.
struct VertexInput {
    [[vk::location(0)]] float3 position;
    [[vk::location(1)]] float3 colour;
};

struct VertexOutput {
    // SV_Position marks the value the GPU uses as the corner's position. x and y
    // run from -1 to 1 across the window, with y pointing down.
    float4 position : SV_Position;
    float3 colour;
};

[shader("vertex")]
VertexOutput vertex_main(VertexInput input) {
    VertexOutput output;
    // There is no camera yet, so positions are used as they are.
    output.position = float4(input.position, 1.0);
    output.colour = input.colour;
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    return float4(input.colour, 1.0);
}
