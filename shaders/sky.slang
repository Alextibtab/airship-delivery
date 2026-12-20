// Draws the sky behind the scene (docs/notes/sky.md, "Drawing the sky"):
// every pixel of the scene's picture, before the scene is drawn over it. Each
// pixel's direction is looked up in the sky-view table, and the sun's disc is
// added where the pixel looks at it.

#include "atmosphere.slang"

// The sky-view table and the transmittance table, read with blending, and the
// pass's values (gfx::Sky): bindings 0, 1 and 2 of set 0.
[[vk::binding(0, 0)]] Sampler2D sky_view_table;
[[vk::binding(1, 0)]] Sampler2D transmittance_table;

// As gfx::SkyValues.
struct SkyValues {
    // Takes a place on the screen, across and down from -1 to 1, and a depth,
    // back to the world: the inverse of the camera's view and projection.
    float4x4 from_screen;
    // The camera, in the world (metres), and in w its distance from the
    // planet's centre in km.
    float4 eye;
    // Towards the sun, a length of 1, and in w the cosine of its disc's
    // radius as drawn.
    float4 towards_sun;
    // What the sky-view table is multiplied by: the sun's light above the air
    // with the style's brightness and tint. In w the ground's radius.
    float4 sky_light;
    // How bright the sun's disc is above the air, per steradian. In w the top
    // of the air's radius.
    float4 disc_light;
};
[[vk::binding(2, 0)]] ConstantBuffer<SkyValues> sky;

// The sky-view table's size: gfx::sky_view_table_extent.
static const float2 SKY_VIEW_SIZE = float2(192.0, 108.0);

struct VertexOutput {
    float4 position : SV_Position;
    // Where on the screen this is, across and down, each from -1 to 1.
    float2 screen;
};

[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.screen = uv * 2.0 - 1.0;
    output.position = float4(output.screen, 0.0, 1.0);
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // The functions shared with the tables want the air; the sky needs only
    // its two radii.
    AtmosphereConstants air = {};
    air.ground_radius = sky.sky_light.w;
    air.top_radius = sky.disc_light.w;

    // Which way this pixel looks: from the camera to the place on the near
    // plane (depth 1, as the renderer keeps depths) that the pixel shows.
    const float4 near = mul(sky.from_screen, float4(input.screen, 1.0, 1.0));
    const float3 direction = normalize(near.xyz / near.w - sky.eye.xyz);
    const float3 sun = sky.towards_sun.xyz;
    const float radius = clamp(sky.eye.w, air.ground_radius + 0.001, air.top_radius - 0.001);

    // Up is the world's +y: the world is small beside the planet, so the
    // ground's curve under it does not show. The sky-view table is laid out
    // round from the sun, so the view and the sun are both laid flat.
    const float cos_zenith = direction.y;
    const float2 flat_view = direction.xz;
    const float2 flat_sun = sun.xz;
    const float cos_round = dot(flat_view, flat_view) > 1e-10 && dot(flat_sun, flat_sun) > 1e-10
                                ? dot(normalize(flat_view), normalize(flat_sun))
                                : 1.0;
    const float2 spot = sky_view_spot(air, radius, cos_zenith, cos_round);
    float3 light = sky_view_table.SampleLevel(texture_from_spot(spot, SKY_VIEW_SIZE), 0.0).rgb * sky.sky_light.rgb;

    // The sun's disc: its light spread over the small patch of sky the real
    // sun covers (worked out on the CPU, gfx::Sky::draw), after the air
    // between it and the camera, and none if the ground is in the way. Its edge is blurred
    // over a fifth of its radius, so that it is not a ragged ring of pixels.
    const float cos_radius = sky.towards_sun.w;
    const float cos_to_sun = dot(direction, sun);
    const float edge = (1.0 - cos_radius) * 0.2;
    const float in_disc = smoothstep(cos_radius - edge, cos_radius + edge, cos_to_sun);
    const float3 place = float3(0.0, radius, 0.0);
    const bool sun_above_ground = to_sphere(place, sun, air.ground_radius) < 0.0;
    if (in_disc > 0.0 && sun_above_ground) {
        const float3 through = transmittance_table
                                   .SampleLevel(texture_from_spot(transmittance_spot(air, radius, sun.y),
                                                                  TRANSMITTANCE_SIZE),
                                                0.0)
                                   .rgb;
        light += in_disc * sky.disc_light.rgb * through;
    }
    return float4(light, 1.0);
}
