// Draws a mesh whose corners each carry a position, a colour, a place on a
// texture and the direction the surface faces, lit by one sun.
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
    // The direction the surface faces at this corner, one unit long.
    [[vk::location(3)]] float3 normal;
};

// Values that can change with every draw. They are sent along with the draw
// command ("push constants") and must match gfx::DrawConstants in
// src/gfx/pipeline.cppm.
struct DrawConstants {
    // Takes a position on the mesh to its place in the world.
    float4x4 model;
    // Multiplied with every corner's own colour: the colour of the whole
    // thing being drawn.
    float4 colour;
    // What the surface is made of: how metallic (x) and how rough (y), each
    // from 0 to 1. Not used yet.
    float4 material;
    // Light the surface gives off by itself. Not used yet.
    float4 emissive;
};
[[vk::push_constant]] DrawConstants draw;

struct VertexOutput {
    // SV_Position marks the value the GPU uses as the corner's position, in
    // clip space (docs/notes/maths.md).
    float4 position : SV_Position;
    float4 colour;
    float2 uv;
    // The direction the surface faces, in the world.
    float3 normal;
};

// Values that are the same for every draw in a frame. They live in a small
// buffer that is written once per frame (a "uniform buffer"), and must match
// gfx::FrameConstants in src/gfx/frame.cppm. ConstantBuffer is the shader's
// name for a uniform buffer. The two numbers are the binding and the set:
// binding 0 of set 0, the frame's set.
struct FrameConstants {
    // Takes a position in the world to clip space.
    float4x4 view_projection;
    // The light (gfx::Sun). Each is three numbers; the fourth is padding.
    // One unit long, pointing from the scene towards the sun.
    float4 towards_sun;
    // The sun's light on a surface that faces it squarely.
    float4 sun_colour;
    // The light that reaches every surface whichever way it faces.
    float4 ambient;
    // Where the camera is, in the world. Not used yet.
    float4 eye;
};
[[vk::binding(0, 0)]] ConstantBuffer<FrameConstants> frame;

// The texture of the material being drawn, together with its sampler (the
// rules for reading it): binding 0 of set 1, the material's set. This matches
// gfx::create_material_layout and gfx::Material::bind.
[[vk::binding(0, 1)]] Sampler2D base_colour;

[shader("vertex")]
VertexOutput vertex_main(VertexInput input) {
    VertexOutput output;
    // mul(matrix, vector) is the shader's way of writing matrix * vector. The
    // 1.0 marks this as a position, which a matrix may move, as opposed to a
    // direction, which it may only turn.
    const float4 in_world = mul(draw.model, float4(input.position, 1.0));
    output.position = mul(frame.view_projection, in_world);
    // Done here and not in the fragment shader so that only the vertex shader
    // needs the push constants. Blending the product across the triangle
    // gives the same answer as multiplying the blend.
    output.colour = float4(input.colour, 1.0) * draw.colour;
    output.uv = input.uv;
    // A direction is turned by the matrix but not moved, so only its top left
    // three by three part applies. This is right as long as the matrix does
    // not stretch the mesh more one way than another; none of ours does.
    const float3x3 turn = float3x3(draw.model);
    // A matrix that mirrors the mesh (a negative scale, which a glTF node may
    // have) also reverses the order of each triangle's corners on screen, so
    // the GPU takes the outside of the mesh for the back, and the fragment
    // shader would turn the normal inwards. The determinant is negative for
    // exactly those matrices. Turning the normal round here, once, lets the
    // fragment shader's rule stand: seen from the "back", turn it round.
    const float side = determinant(turn) < 0.0 ? -1.0 : 1.0;
    output.normal = side * mul(turn, input.normal);
    return output;
}

// The light falling on a surface that faces along `normal`, as a colour to
// multiply the surface's own colour by.
//
// A surface catches most light when it faces the sun squarely and none when
// it is edge-on or turned away. The dot product of two unit vectors is the
// cosine of the angle between them, which is exactly that falling-off: 1 when
// they agree, 0 at a right angle, negative when opposed (and so cut off at 0).
// This is called diffuse, or Lambert, shading.
float3 light_on(float3 normal) {
    const float facing = max(dot(normal, frame.towards_sun.xyz), 0.0);
    return frame.ambient.rgb + frame.sun_colour.rgb * facing;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input, bool is_front : SV_IsFrontFace) : SV_Target {
    // Blending across the triangle leaves the normal slightly short, so it is
    // made one unit long again. Triangles are drawn from both sides; seen
    // from behind, the surface faces the other way.
    float3 normal = normalize(input.normal);
    if (!is_front) {
        normal = -normal;
    }
    // Sample reads the texture at this pixel's place on it. The GPU has
    // already turned the stored sRGB numbers into real brightness, so this
    // multiplication is of light by light.
    const float4 surface = input.colour * base_colour.Sample(input.uv);
    return float4(surface.rgb * light_on(normal), surface.a);
}
