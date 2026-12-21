// Fills the sky-view table: the light reaching the camera from every
// direction round it, for the camera's height and the sun's (docs/notes/sky.md,
// "The sky from where the camera is"). Hillaire's method (2020, section 5.3).
// It is remade every frame, since the camera and the sun move, and it is
// small, 192 by 108, because the sky changes slowly from one direction to
// the next. The pass that draws the sky reads it.
//
// The light is for a sun whose light is 1 above the air, in every colour: the
// pass that reads it multiplies it by the sun's.

#include "atmosphere.slang"

// The transmittance and multiple-scattering tables, read with blending
// (gfx::SkyTables): bindings 0 and 1 of set 0.
[[vk::binding(0, 0)]] Sampler2D transmittance_table;
[[vk::binding(1, 0)]] Sampler2D multiple_scattering_table;

// As gfx::SkyViewConstants.
struct SkyViewConstants {
    AtmosphereConstants air;
    // The camera's distance from the planet's centre, in km.
    float radius;
    // The cosine of the sun's angle from straight up at the camera.
    float cos_sun;
};
[[vk::push_constant]] SkyViewConstants view;

// The table's size: gfx::sky_view_table_extent.
static const float2 SIZE = float2(192.0, 108.0);
// The multiple-scattering table's: gfx::multiple_scattering_table_extent.
static const float2 MULTIPLE_SIZE = float2(32.0, 32.0);
// The steps along each direction, as Hillaire's sample.
static const int STEPS = 30;

struct VertexOutput {
    float4 position : SV_Position;
};

[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// The light scattered more than once that reaches a place, per unit of
// scattering there.
float3 scattered_again(AtmosphereConstants air, float height, float cos_sun) {
    const float2 spot = float2(cos_sun * 0.5 + 0.5, height / (air.top_radius - air.ground_radius));
    return multiple_scattering_table.SampleLevel(texture_from_spot(saturate(spot), MULTIPLE_SIZE), 0.0)
        .rgb;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    const AtmosphereConstants air = view.air;
    // Held inside the air: the sky is drawn from within it.
    const float radius = clamp(view.radius, air.ground_radius + 0.001, air.top_radius - 0.001);
    const float2 direction_cosines = sky_view_direction(air, radius, spot_from_pixel(input.position.xy, SIZE));
    const float cos_zenith = direction_cosines.x;
    const float cos_round = direction_cosines.y;

    // In a frame with the planet's centre at the origin, the camera straight
    // above it, and the sun in the plane of x and up.
    const float3 place = float3(0.0, 0.0, radius);
    const float sin_zenith = sqrt(saturate(1.0 - cos_zenith * cos_zenith));
    const float sin_round = sqrt(saturate(1.0 - cos_round * cos_round));
    const float3 direction = float3(sin_zenith * cos_round, sin_zenith * sin_round, cos_zenith);
    const float3 sun = float3(sqrt(saturate(1.0 - view.cos_sun * view.cos_sun)), 0.0, view.cos_sun);
    // Both phase functions depend only on the angle between the view and the
    // sun, which is the same all along the ray.
    const float cos_angle = dot(direction, sun);
    const float rayleigh = rayleigh_phase(cos_angle);
    const float mie = mie_phase(cos_angle, air.mie_asymmetry);

    // Out to the ground, or to the top of the air.
    const float to_ground = to_sphere(place, direction, air.ground_radius);
    const float out = to_ground >= 0.0 ? to_ground : to_top(place, direction, air.top_radius);
    const float step = max(out, 0.0) / float(STEPS);

    float3 light = float3(0.0);
    float3 left = float3(1.0);
    for (int index = 0; index < STEPS; ++index) {
        const float3 here = place + direction * ((float(index) + 0.5) * step);
        const float here_radius = length(here);
        const float height = here_radius - air.ground_radius;
        const float3 rayleigh_here = rayleigh_scattering(air, height);
        const float mie_here = mie_scattering(air, height);
        const float3 taken = extinction(air, height);
        // Sunlight scattered here once, towards the camera, and the light
        // scattered more than once (the multiple-scattering table), which
        // arrives alike from everywhere.
        const float3 once =
            sunlight_at(air, transmittance_table, here, sun) * (rayleigh_here * rayleigh + mie_here * mie);
        const float3 again = scattered_again(air, height, dot(here / here_radius, sun)) * (rayleigh_here + mie_here);
        // What reaches the camera from this step, in Hillaire's
        // energy-conserving form: the light scattered over the step times
        // the integral of e^(-taken x) across it.
        const float3 through = exp(-taken * step);
        const float3 over_step = select(taken > 0.0, (1.0 - through) / max(taken, 1e-12), float3(step));
        light += left * (once + again) * over_step;
        left *= through;
    }
    // A direction that ends on the ground sees it, lit by the sun through the
    // air, and sending back its albedo over pi of that, as a matt surface: as
    // the multiple-scattering pass has it. Without it, the planet's ground
    // beyond the scene's would be black.
    if (to_ground >= 0.0) {
        const float3 ground = place + direction * out;
        const float lit = saturate(dot(normalize(ground), sun));
        light += left * sunlight_at(air, transmittance_table, ground, sun) * lit * air.ground_albedo / PI;
    }
    return float4(light, 1.0);
}
