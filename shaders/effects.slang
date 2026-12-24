// Shaders that are there to be looked at: the moving colours of the first two
// test scenes. They draw the same meshes as mesh.slang, with the same values
// handed to them, and ignore the light. Each fragment shader below is a
// pipeline of its own (gfx::Look says which a mesh is drawn with), and the one
// vertex shader serves them both.

#include "mesh-inputs.slang"

struct VertexOutput {
    float4 position : SV_Position;
    float4 colour;
    // Where on the mesh this is, in the mesh's own space, before it is placed
    // in the world: a pattern drawn by this stays on the shape as it moves.
    float2 on_mesh;
    float2 uv;
    // The way the surface faces and where on it this is, both in the world.
    float3 normal;
    float3 world;
};

// The mesh's picture, as in mesh.slang: one white pixel for a mesh without.
[[vk::binding(0, 1)]] Sampler2D base_colour;

[shader("vertex")]
VertexOutput vertex_main(VertexInput input) {
    VertexOutput output;
    const float4 in_world = mul(draw.model, float4(input.position, 1.0));
    output.position = mul(frame.view_projection, in_world);
    output.colour = float4(input.colour, 1.0) * draw.colour;
    output.on_mesh = input.position.xy;
    output.uv = input.uv;
    output.normal = mul(float3x3(draw.model), input.normal);
    output.world = in_world.xyz;
    return output;
}

// What every effect ends with. The shape's own picture shows through, if it
// has one. And though nothing here is lit, a surface seen nearly edge-on is
// drawn a little darker than one seen squarely, so that flying round the
// shape still shows it to be a flat thing turning and not a picture changing
// width.
float4 finished(float3 colour, VertexOutput input) {
    const float4 picture = base_colour.Sample(input.uv);
    const float3 towards_eye = normalize(frame.eye.xyz - input.world);
    const float squarely = abs(dot(normalize(input.normal), towards_eye));
    const float3 shown = colour * picture.rgb * lerp(0.6, 1.0, squarely);
    // Seen through the air in front of it, like everything else in the scene.
    return float4(through_air(shown, input.world), input.colour.a * picture.a);
}

// A colour for every number, going round the rainbow once for each whole
// number and so ending where it began. Each of red, green and blue is a cosine
// wave, the three a third of a turn out of step. Squared at the end, because
// the waves are even steps to the eye and the renderer wants real brightness.
float3 rainbow(float along) {
    const float3 wave = 0.5 + 0.5 * cos(6.2831853 * (along + float3(0.0, 1.0 / 3.0, 2.0 / 3.0)));
    return wave * wave;
}

// The first triangle, alive. Its corners are pure red, green and blue, so the
// colour blended across it holds three numbers that say how near each corner
// a pixel is, and the smallest of them says how far in from the nearest edge:
// 0 on an edge, a third in the very middle. That is enough to draw on it
// without knowing its shape.
[shader("fragment")]
float4 rings_main(VertexOutput input) : SV_Target {
    const float seconds = frame.time.x;
    const float3 corners = input.colour.rgb;
    const float inward = min(corners.r, min(corners.g, corners.b));
    // The corners' colours go round: each corner's red, green and blue are
    // turned about grey, a third of a turn every four seconds.
    const float turn = 6.2831853 * seconds / 12.0;
    const float3 grey = float3(1.0 / 3.0);
    const float3 from_grey = corners - dot(corners, grey);
    const float3 across = cross(normalize(float3(1.0)), from_grey);
    const float3 turned = saturate(dot(corners, grey) + from_grey * cos(turn) + across * sin(turn));
    // Bands that travel from the edges to the middle, like ripples run
    // backwards.
    const float band = 0.5 + 0.5 * sin(80.0 * inward - 3.0 * seconds);
    return finished(turned * lerp(0.45, 1.0, band), input);
}

// The first square, alive: "plasma", an old trick. A few waves that cross one
// another at different angles and speeds are added up, and the sum picks a
// colour from the rainbow. No one wave can be seen in the result.
[shader("fragment")]
float4 plasma_main(VertexOutput input) : SV_Target {
    const float seconds = frame.time.x;
    const float2 at = 7.0 * input.on_mesh;
    // A point that wanders about the middle, for waves that spread in rings.
    const float2 wanderer = 2.0 * float2(sin(0.5 * seconds), cos(0.4 * seconds));
    const float waves = sin(at.x + seconds) + sin(1.3 * at.y - 0.7 * seconds) +
                        sin(0.7 * (at.x + at.y) + 1.3 * seconds) +
                        sin(1.5 * length(at - wanderer) - seconds);
    // The corners' own colours still show through a little, so the square can
    // be told from the next stage's.
    const float3 tint = lerp(float3(1.0), input.colour.rgb, 0.35);
    return finished(rainbow(0.15 * waves + 0.05 * seconds) * tint, input);
}
