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
    // Where on the texture this corner is: (0, 0) is the picture's top left
    // and (1, 1) its bottom right.
    [[vk::location(2)]] float2 uv;
};

// Values that can change with every draw. They are sent along with the draw
// command ("push constants") and must match gfx::DrawConstants in
// src/gfx/pipeline.cppm.
struct DrawConstants {
    // Takes a position on the mesh all the way to clip space.
    float4x4 transform;
    // Multiplied with every corner's own colour: the colour of the whole
    // thing being drawn.
    float4 colour;
};
[[vk::push_constant]] DrawConstants draw;

struct VertexOutput {
    // SV_Position marks the value the GPU uses as the corner's position, in
    // clip space (docs/notes/maths.md).
    float4 position : SV_Position;
    float4 colour;
    float2 uv;
};

// The texture of the material being drawn, together with its sampler (the
// rules for reading it). The two numbers are the binding and the set, and
// match gfx::create_material_layout and gfx::Material::bind.
[[vk::binding(0, 0)]] Sampler2D base_colour;

[shader("vertex")]
VertexOutput vertex_main(VertexInput input) {
    VertexOutput output;
    // mul(matrix, vector) is the shader's way of writing matrix * vector. The
    // 1.0 marks this as a position, which a matrix may move, as opposed to a
    // direction, which it may only turn.
    output.position = mul(draw.transform, float4(input.position, 1.0));
    // Done here and not in the fragment shader so that only the vertex shader
    // needs the push constants. Blending the product across the triangle
    // gives the same answer as multiplying the blend.
    output.colour = float4(input.colour, 1.0) * draw.colour;
    output.uv = input.uv;
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // Sample reads the texture at this pixel's place on it. The GPU has
    // already turned the stored sRGB numbers into real brightness, so this
    // multiplication is of light by light.
    return input.colour * base_colour.Sample(input.uv);
}
