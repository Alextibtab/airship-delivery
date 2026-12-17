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

// The lighting below is the "metallic-roughness" model that glTF files are
// written for, from appendix B of the glTF 2.0 specification, so that a
// material looks here much as it does in the program that made it.
// docs/notes/materials.md goes through it in words; the short version:
//
// Light leaves a surface in two ways. Some goes a little way in, is coloured
// by the stuff and comes back out in every direction ("diffuse"). The rest
// bounces off the top like a ball off a wall ("specular"), which is what a
// highlight is. Metals only do the second, and colour it; everything else
// does mostly the first, with a faint uncoloured second.

static const float pi = 3.14159265;
// The share of a tangent's squared length that must lie in the surface for
// it to say which way a picture runs: a thousandth of its length, which is
// an angle of about a twentieth of a degree from the normal.
static const float least_tangent_left = 1e-6;

// A surface that looks smooth is, close up, a landscape of tiny flat facets,
// each a perfect mirror. One of them sends the sun's light to the eye only if
// it faces exactly halfway between the two. This says how large a share of
// the facets do, given how far that halfway direction is from the direction
// the surface as a whole faces (`facing_halfway` is the cosine of the angle).
// A smooth surface has nearly all its facets facing one way, so the answer is
// huge for a small angle and next to nothing otherwise: a small, sharp
// highlight. A rough one spreads them out: a broad, dim one. The formula is
// known as GGX, or Trowbridge-Reitz.
float facets_facing(float facing_halfway, float alpha) {
    const float a2 = alpha * alpha;
    const float d = facing_halfway * facing_halfway * (a2 - 1.0) + 1.0;
    return a2 / (pi * d * d);
}

// On a rough surface some facets are hidden from the light, or from the eye,
// by their neighbours. This is the share that are not, already divided by the
// "4 (N.L) (N.V)" that the full formula ends with, which is how the
// specification writes it (the Smith "height-correlated" visibility).
float facets_visible(float facing_sun, float facing_eye, float alpha) {
    const float a2 = alpha * alpha;
    const float from_eye = facing_sun * sqrt(a2 + (1.0 - a2) * facing_eye * facing_eye);
    const float from_sun = facing_eye * sqrt(a2 + (1.0 - a2) * facing_sun * facing_sun);
    return 0.5 / (from_eye + from_sun);
}

// How much of a uniform glow from all around a surface bounces off its top:
// `x` is the share of its head-on reflection, `y` is added to it. The real
// answer has no formula and is usually looked up in a table worked out in
// advance; this is a curve fitted to that table, from "Physically Based
// Shading on Mobile" (Karis, Unreal Engine, 2014), as three.js r150 has it.
float2 glow_reflected(float roughness, float facing_eye) {
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    const float4 r = roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28 * facing_eye)) * r.x + r.y;
    return float2(-1.04, 1.04) * a004 + r.zw;
}

// The light a white matt surface gathers from the surroundings when it faces
// along `n`, one unit long: nine colours worked out in advance (spherical
// harmonics, gfx::matt_light), each multiplied by a simple shape in x, y and z
// and added up. The numbers are those shapes' constants, the same as in
// src/gfx/environment.cpp.
float3 matt_light_on(float3 n) {
    const float3 light = frame.matt_light[0].rgb * 0.282095 +
                         frame.matt_light[1].rgb * (0.488603 * n.y) +
                         frame.matt_light[2].rgb * (0.488603 * n.z) +
                         frame.matt_light[3].rgb * (0.488603 * n.x) +
                         frame.matt_light[4].rgb * (1.092548 * n.x * n.y) +
                         frame.matt_light[5].rgb * (1.092548 * n.y * n.z) +
                         frame.matt_light[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0)) +
                         frame.matt_light[7].rgb * (1.092548 * n.x * n.z) +
                         frame.matt_light[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
    // Nine numbers are an approximation, which can dip below nothing where
    // the surroundings are very dark on one side.
    return max(light, float3(0.0));
}

// The way a bumped surface faces for what it mirrors. `normal` is the way it
// faces once a picture of bumps has tilted it, `smooth` the way it faced
// before, and `towards_eye` the way to the camera, all one unit long.
// `again` comes back as how much of what it mirrors has bounced a second
// time, from 0 to 1 (below).
//
// A picture of bumps only changes which way a surface is taken to face. The
// surface itself stays where it was, so a dent has no wall. Tilt it far
// enough and the direction a mirror in it would show runs back through the
// object: a steep dent in a copper ball would show the ground under the
// ball, as though the ball were not in the way.
//
// In a real dent that light is not lost. It meets the far wall and comes out
// again, a bounce later. Renderers that follow rays see exactly that;
// several that do not (Cycles, Iray, Blender's EEVEE until 3.6) do the
// nearest cheap thing, which is done here: turn the normal back towards the
// smooth surface, just far enough that the mirrored direction clears it.
// The other common answer, fading such a reflection to black (Filament,
// Godot), was tried here first and turns a dented metal into black pits,
// which no real one is.
//
// The sums are Cycles' rule (ensure_valid_specular_reflection), worked out
// again. Everything happens in the plane that holds `smooth` and `normal`;
// `sideways` is the direction in that plane along the surface. A normal
// tilted by an angle t from `smooth` mirrors the eye to a direction whose
// height above the surface is
//     eye_along * sin(2t) + eye_up * cos(2t),
// since mirroring turns a direction through twice the tilt. That is
// sqrt(a) * cos(2t - p), with `a` the squared length of the eye's part in
// the plane and p the eye's own angle from `smooth`. Setting it equal to
// the least height wanted and taking the largest tilt that gives it,
//     cos(2t) = (eye_up * clear - eye_along * sqrt(a - clear^2)) / a,
// and the cosine of the tilt itself follows from cos(2t) = 2 cos(t)^2 - 1.
//
// `clear` is a hundredth, so the mirrored direction just misses the surface.
// A camera that looks along the surface cannot ask for more than it gets
// itself: there the least height is nine tenths of the eye's own. At the rim
// of a curved mesh, where blended normals lean past the eye, the eye is
// taken to be level with the surface and not behind it.
float3 turned_back(float3 normal, float3 smooth, float3 towards_eye, out float again) {
    again = 0.0;
    const float3 mirrored = reflect(-towards_eye, normal);
    const float height = dot(mirrored, smooth);
    const float eye_up = max(dot(towards_eye, smooth), 0.0);
    const float clear = min(0.9 * eye_up, 0.01);
    if (height >= clear) {
        return normal;
    }
    const float3 across = normal - dot(normal, smooth) * smooth;
    const float left = dot(across, across);
    if (left < 1e-12) {
        return normal;
    }
    // The light took a second bounce off the dent's far wall to get out, and
    // a second share was taken by the material: almost all of it by paint,
    // and by a metal its own colour again, which is why the inside of a
    // copper pot is a deeper orange than its outside. How much of the light
    // went that way is not known here. It is taken to be none where the
    // mirrored direction just touches the surface and all of it by the time
    // the direction is 30 degrees under, whose sine is a half: a guess, made
    // to look right beside a picture of the same dents traced as real
    // shapes (docs/notes/materials.md).
    again = saturate(-2.0 * height);
    const float3 sideways = across * rsqrt(left);
    const float eye_along = dot(towards_eye, sideways);
    const float a = max(eye_along * eye_along + eye_up * eye_up, 1e-8);
    const float twice =
        (eye_up * clear - eye_along * sqrt(max(a - clear * clear, 0.0))) / a;
    const float up = sqrt(saturate(0.5 + 0.5 * twice));
    return sqrt(1.0 - up * up) * sideways + up * smooth;
}

// The light that leaves a surface of colour `base` towards the eye. `normal`
// is the way the surface faces and `towards_eye` the way to the camera, both
// one unit long. `shiny` is the way it faces for what it mirrors, and `again`
// how much of that has bounced twice (turned_back, above): `normal` itself
// and none, for a surface with no bumps.
float3 light_from(float3 base, float metallic, float roughness, float3 normal, float3 shiny,
                  float3 towards_eye, float again) {
    // Which of the surroundings' blurred copies a surface this rough
    // reflects: the first for a mirror, the last for the roughest.
    const float blurred_copy = saturate(roughness) * frame.roughest_level.x;
    // A roughness of zero is a perfect mirror, in which the sun, a single
    // direction here, would be a highlight of no size and endless brightness.
    // 0.089 is the lower limit Filament uses, small enough to look polished.
    // The surroundings have no such trouble, and are read above as asked.
    roughness = clamp(roughness, 0.089, 1.0);
    // Squared, because that makes equal steps of roughness look like equal
    // steps (the specification's rule).
    const float alpha = roughness * roughness;

    const float3 towards_sun = frame.towards_sun.xyz;
    // The cosine of the angle between two unit vectors is their dot product:
    // 1 when they agree, 0 at a right angle, negative when opposed. A surface
    // turned away from the sun gets none of its light. The eye can end up
    // just behind a surface where normals are blended across a curved mesh;
    // the small lower limit keeps the sums below away from zero there.
    // The matt light goes by the way the bumped surface faces, and what is
    // mirrored by `shiny`.
    const float matt_facing_sun = saturate(dot(normal, towards_sun));
    const float facing_sun = saturate(dot(shiny, towards_sun));
    const float facing_eye = max(abs(dot(shiny, towards_eye)), 1e-4);
    // Halfway between the sun and the eye: the way a facet has to face to
    // bounce the one to the other. If the two are exactly opposite there is
    // no halfway, and no light arrives from in front anyway.
    const float3 between = towards_sun + towards_eye;
    const float3 halfway = dot(between, between) > 1e-8 ? normalize(between) : shiny;

    // Every surface reflects more at a glancing angle, up to everything when
    // seen edge-on, which is why a lake is a mirror far away and clear at
    // your feet. `glancing` is how far along that this is: 0 head-on, 1
    // edge-on (Schlick's approximation of Fresnel's equations).
    const float glancing = pow(1.0 - saturate(dot(towards_eye, halfway)), 5.0);
    // Head-on, things that are not metal reflect about 4% of the light
    // whatever colour they are; a metal reflects most of it, in its own
    // colour.
    const float plain_top = lerp(0.04, 1.0, glancing);
    const float3 metal_top = lerp(base, float3(1.0), glancing);
    // What a second bounce leaves of the light that took one: the same
    // shares again, head-on.
    const float plain_again = lerp(1.0, 0.04, again);
    const float3 metal_again = lerp(float3(1.0), base, again);

    // The sun. Sun::colour is the light on a white surface facing it, so the
    // light arriving is pi times that, and the diffuse part's division by pi
    // has already been done: both sides here are multiplied through by pi.
    float highlight = 0.0;
    if (facing_sun > 0.0) {
        highlight = pi * facets_facing(saturate(dot(shiny, halfway)), alpha) *
                    facets_visible(facing_sun, facing_eye, alpha) * facing_sun;
    }
    const float3 sun =
        frame.sun_colour.rgb * lerp(lerp(base * matt_facing_sun,
                                         float3(highlight * plain_again), plain_top),
                                    metal_top * highlight * metal_again, metallic);

    // The sky and everything else round the scene. The same split as for the
    // sun. The matt part is the light gathered from the whole half of the
    // world the surface faces. The shiny part is the surroundings as seen in
    // the surface: read along the direction a mirror would show, from the
    // copy blurred for this roughness, times how much of a glow bounces off
    // the top at this angle. (Adding up light times material over every
    // direction is too slow, so each is added up alone, ahead of time, and
    // the two answers multiplied: the "split sum".)
    const float3 matt = matt_light_on(normal);
    const float3 mirrored = reflect(-towards_eye, shiny);
    const float3 seen_in_it = surroundings.SampleLevel(mirrored, blurred_copy).rgb;
    const float2 glow = glow_reflected(roughness, facing_eye);
    const float plain_glow = 0.04 * glow.x + glow.y;
    const float3 not_metal =
        base * (1.0 - plain_glow) * matt + plain_glow * plain_again * seen_in_it;
    const float3 metal = (base * glow.x + glow.y) * metal_again * seen_in_it;
    const float3 from_surroundings = lerp(not_metal, metal, metallic);

    return sun + from_surroundings;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input, bool is_front : SV_IsFrontFace) : SV_Target {
    // Blending across the triangle leaves the normal slightly short, so it is
    // made one unit long again. Triangles are drawn from both sides; seen
    // from behind, the surface faces the other way.
    const float3 flat_normal = normalize(input.normal);
    const float facing = is_front ? 1.0 : -1.0;
    float3 normal = facing * flat_normal;
    const float3 towards_eye = normalize(frame.eye.xyz - input.world);
    // The way the surface faces for what it mirrors, and how much of that
    // has bounced twice: as it faces and none, unless a picture of bumps
    // tilts the surface below (turned_back, above).
    float3 shiny = normal;
    float again = 0.0;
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
            shiny = turned_back(normal, facing * flat_normal, towards_eye, again);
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
    const float3 lit = light_from(surface.rgb, metallic, roughness, normal, shiny, towards_eye, again);
    // What the surface gives off by itself is added on top, whatever the
    // light.
    return float4(lit + draw.emissive.rgb, surface.a);
}
