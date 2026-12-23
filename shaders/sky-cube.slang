// Draws the sky all round the camera, a face of a cube map at a time
// (docs/notes/sky.md, "The sky lights the scene"): the picture of the
// surroundings that surfaces are lit by and that shiny ones reflect. Drawn by
// gfx::SkyPicture, once for each face, every frame.
//
// It is the sky shaders/sky.slang draws behind the scene, without what is not
// the air's light: the sun's and the moon's discs, which light the scene as
// lights of their own, and the stars. And without the sky's style, which is
// for how the sky looks and not for the light it gives.

#include "atmosphere.slang"
#include "cube.slang"

// The sun's sky-view table and the moon's, read with blending, and the pass's
// values (gfx::SkyPicture): bindings 0, 1 and 2 of set 0.
[[vk::binding(0, 0)]] Sampler2D sky_view_table;
[[vk::binding(1, 0)]] Sampler2D moon_view_table;

// As gfx::SkyPictureValues.
struct SkyPictureValues {
    // Towards the sun, a length of 1, and in w the camera's distance from the
    // planet's centre in km.
    float4 towards_sun;
    // What the sun's table is multiplied by: the sun's light above the air.
    // In w the ground's radius.
    float4 sun_light;
    // Towards the moon, and in w the top of the air's radius.
    float4 towards_moon;
    // What the moon's table is multiplied by, nothing if there is no moon. In
    // w, how much of the air's colouring shows in it (gfx::Moon::air_colour).
    float4 moon_light;
};
[[vk::binding(2, 0)]] ConstantBuffer<SkyPictureValues> sky;

// As gfx::SkyFaceConstants.
struct SkyFaceConstants {
    // Which face of the cube is being drawn, as Vulkan numbers them.
    uint face;
    // How many pixels a side it has.
    float size;
};
[[vk::push_constant]] SkyFaceConstants drawn;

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

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // The functions shared with the tables want the air; this needs only its
    // two radii.
    AtmosphereConstants air = {};
    air.ground_radius = sky.sun_light.w;
    air.top_radius = sky.towards_moon.w;
    const float radius = clamp(sky.towards_sun.w, air.ground_radius + 0.001, air.top_radius - 0.001);

    // SV_Position is the pixel's middle, in pixels: 0.5 for the first.
    const float3 direction = cube_direction(drawn.face, input.position.xy / drawn.size);

    // The air's light from that way, by the sun. A direction that ends on the
    // planet's ground shows it, lit by the sun: the table holds that too.
    float3 light =
        sky_view_table.SampleLevel(seen_from(air, radius, direction, sky.towards_sun.xyz), 0.0).rgb *
        sky.sun_light.rgb;
    // And by the moon, as sky.slang shows it.
    if (any(sky.moon_light.rgb > 0.0)) {
        const float3 from_moon =
            moon_view_table.SampleLevel(seen_from(air, radius, direction, sky.towards_moon.xyz), 0.0).rgb;
        light += lerp(float3(dot(from_moon, LUMA)), from_moon, sky.moon_light.w) * sky.moon_light.rgb;
    }
    // No more than the largest number a half-float holds, which is what the
    // picture is kept in (gfx::largest_half_float). A GPU may store light past
    // that as infinity, and one infinite pixel spoils everything that is
    // blurred or added up from the picture.
    return float4(min(light, 65504.0), 1.0);
}
