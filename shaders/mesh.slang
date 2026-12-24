// Draws a mesh whose corners each carry a position, a colour, a place on a
// texture and the direction the surface faces, lit by one sun.
//
// A shader is a small program that runs on the GPU. Two kinds are needed to draw
// anything. The vertex shader runs once per corner of a triangle and says where
// on screen that corner is. The fragment shader then runs once per pixel the
// triangle covers and says what colour that pixel is. Values the vertex shader
// returns, such as the colour here, are blended smoothly across the triangle
// before the fragment shader sees them.

// What both of this file's shaders are given: the corners, the values sent
// with each draw and the values for the whole frame.
#include "mesh-inputs.slang"

struct VertexOutput {
    // SV_Position marks the value the GPU uses as the corner's position, in
    // clip space (docs/notes/maths.md).
    float4 position : SV_Position;
    float4 colour;
    float2 uv;
    // The direction the surface faces, in the world.
    float3 normal;
    // Where on the surface this is, in the world. The fragment shader needs
    // it to know which way the camera is from here.
    float3 world;
    // The corner's tangent, turned to the world like the normal, with its
    // fourth number as it came.
    float4 tangent;
};

// The pictures of the material being drawn, each together with its sampler
// (the rules for reading it): bindings 0 to 2 of set 1, the material's set.
// These match gfx::create_material_layout and gfx::MaterialPictures.
//
// The surface's colour.
[[vk::binding(0, 1)]] Sampler2D base_colour;
// What the surface is made of at each place on it, packed as glTF packs it:
// green is how rough and blue is how metallic. Red and alpha are not read (a
// file is free to keep something else there). Unlike the colour, these
// numbers are used as stored: the GPU does not treat them as sRGB.
[[vk::binding(1, 1)]] Sampler2D metal_rough;
// Which way the surface faces at each place on it, relative to the mesh's own
// normal: a "normal map". Each colour from 0 to 1 stands for a number from -1
// to 1. Red is how far the surface leans along the tangent, green along the
// third direction, and blue is how much it still faces straight out.
[[vk::binding(2, 1)]] Sampler2D normal_map;

[shader("vertex")]
VertexOutput vertex_main(VertexInput input) {
    VertexOutput output;
    // mul(matrix, vector) is the shader's way of writing matrix * vector. The
    // 1.0 marks this as a position, which a matrix may move, as opposed to a
    // direction, which it may only turn.
    const float4 in_world = mul(draw.model, float4(input.position, 1.0));
    output.position = mul(frame.view_projection, in_world);
    output.world = in_world.xyz;
    // Done here, once a corner, and not once a pixel. Blending the product
    // across the triangle gives the same answer as multiplying the blend.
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
    // The tangent lies in the surface, and is turned with it. It is turned
    // round with the normal too, so that the fragment shader's rule for a
    // surface seen from the "back" (turn all three directions round) gives
    // back the right ones for a mirrored mesh.
    output.tangent = float4(side * mul(turn, input.tangent.xyz), input.tangent.w);
    return output;
}

// How the surface is lit is shared with the other shaders that light one.
#include "lighting.slang"

// The share of a tangent's squared length that must lie in the surface for
// it to say which way a picture runs: a thousandth of its length, which is
// an angle of about a twentieth of a degree from the normal.
static const float least_tangent_left = 1e-6;

[shader("fragment")]
float4 fragment_main(VertexOutput input, bool is_front : SV_IsFrontFace) : SV_Target {
    // Blending across the triangle leaves the normal slightly short, so it is
    // made one unit long again. Triangles are drawn from both sides; seen
    // from behind, the surface faces the other way.
    const float3 flat_normal = normalize(input.normal);
    const float facing = is_front ? 1.0 : -1.0;
    float3 normal = facing * flat_normal;
    const float3 towards_eye = normalize(frame.eye.xyz - input.world);
    // The way the surface faces for what it mirrors: as it faces, unless a
    // picture of bumps tilts the surface below (turned_back, above). `lies`
    // is the surface as it lay before that, to tell above it from below.
    float3 shiny = normal;
    float3 lies = normal;
    bool tilted = false;
    // A picture of bumps tilts the normal. Its three numbers are measured
    // along three directions fixed to the surface: the tangent, a third at
    // right angles to it in the surface, and the normal itself. Blending
    // across the triangle leaves the tangent not quite at right angles to the
    // normal, so the part of it along the normal is taken off first. A
    // material with no such picture sends 0 for the strength, and its mesh
    // need not have tangents at all, so none of this is done for it.
    //
    // What is left of the tangent may be nothing: a corner with no tangent,
    // one whose tangent runs along the normal, or two good ones that cancel
    // when blended across a triangle. Nothing has no direction, and making
    // it one unit long would divide by zero and light the pixel with numbers
    // that are not numbers, which later passes would spread. Such a place is
    // left flat. The test is against the tangent's own length, since a
    // tangent may be of any length, and is written so that a tangent that is
    // not a number fails it too.
    //
    // The frame's own strength multiplies every material's: the debug
    // panel's slider, which at 0 draws everything flat.
    const float strength = draw.material.z * frame.bump_strength.x;
    if (strength != 0.0) {
        // The picture is read here, before the tangent is tested, and not
        // inside that test. To choose which of a picture's smaller copies to
        // read, the GPU compares this pixel's place on the picture with its
        // neighbours': pixels are shaded four at a time, two by two, for that
        // purpose. The comparison means nothing unless all four make the
        // read. They all agree about the strength, which is one number for
        // the whole draw; they need not agree about the tangent, which
        // differs from pixel to pixel.
        const float3 read = normal_map.Sample(input.uv).xyz;
        const float3 in_surface =
            input.tangent.xyz - flat_normal * dot(flat_normal, input.tangent.xyz);
        const float left = dot(in_surface, in_surface);
        if (left > least_tangent_left * dot(input.tangent.xyz, input.tangent.xyz)) {
            const float3 along = in_surface * rsqrt(left);
            const float3 across = cross(flat_normal, along) * input.tangent.w;
            // The strength exaggerates or softens the lean, not the part
            // that faces straight out (glTF's rule).
            const float3 lean = (read * 2.0 - 1.0) * float3(strength, strength, 1.0);
            // Seen from behind, a bump is a dent: the whole answer turns
            // round, as the plain normal does. Then it is made one unit long
            // again.
            normal =
                facing * normalize(lean.x * along + lean.y * across + lean.z * flat_normal);
            lies = level_with(facing * flat_normal, towards_eye);
            shiny = turned_back(normal, lies, towards_eye);
            tilted = true;
        }
    }
    // Sample reads the texture at this pixel's place on it. The GPU has
    // already turned the stored sRGB numbers into real brightness, so this
    // multiplication is of light by light.
    const float4 surface = input.colour * base_colour.Sample(input.uv);
    // The draw's two numbers times the picture's, as the colour is the
    // draw's colour times its picture's. A material with no such picture has
    // a white pixel there, and keeps its numbers.
    const float4 made_of = metal_rough.Sample(input.uv);
    const float metallic = draw.material.x * made_of.b;
    const float roughness = draw.material.y * made_of.g;
    // Only a tilted surface is asked how much of its reflection it keeps:
    // one that is not keeps all of it, to the last bit.
    float kept = 1.0;
    if (tilted) {
        kept = reflection_kept(shiny, lies, towards_eye, roughness);
    }
    float3 stretch;
    const float sunlit = sun_reaching(input.world, facing * flat_normal, input.position.xy, stretch);
    float3 lit = light_from(input.world, surface.rgb, metallic, roughness, ordinary_head_on, normal,
                            shiny, towards_eye, kept, sunlit);
    // Coloured by which of the sun's maps the place was read from, when the
    // debug panel asks (frame.time.w).
    if (frame.time.w > 0.5) {
        lit *= stretch;
    }
    // What the surface gives off by itself is added on top, whatever the
    // light.
    return float4(through_air(lit + draw.emissive.rgb, input.world), surface.a);
}
