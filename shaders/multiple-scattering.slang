// Fills the multiple-scattering table: for each height and each height of the
// sun, the light that reaches a place after being scattered two or more
// times (docs/notes/sky.md, "Light scattered more than once"). Hillaire's
// method (2020, section 5.5), as his sample code has it.
//
// Light scattered once comes straight from the sun, and the sky's passes add
// it up themselves. Light scattered again and again would need a ray for
// every bounce. Hillaire's insight is that after the first bounce the light
// has been mixed so thoroughly that it arrives from every direction about
// equally. Then each further bounce takes the same share, f, of what the bounce
// before it had, and all of them together are a geometric series:
//
//   second order * (1 + f + f^2 + ...) = second order / (1 - f)
//
// So for each place this adds up two things over the whole sphere of
// directions round it: the light scattered once towards it (the second
// order, from here), and f, the share of light from everywhere that the air
// round it sends back. The table holds their ratio.

#include "atmosphere.slang"

// The transmittance table, read with blending between pixels and clamped at
// its edges (gfx::SkyTables): binding 0 of set 0.
[[vk::binding(0, 0)]] Sampler2D transmittance_table;

[[vk::push_constant]] AtmosphereConstants air;

static const float PI = 3.14159265358979;
// Light scattered alike in every direction: the same share for each of the
// sphere's 4 pi steradians.
static const float ISOTROPIC = 1.0 / (4.0 * PI);
// The directions round each place: an 8 by 8 grid over the sphere, 64 in all,
// as Hillaire's sample.
static const int SIDE = 8;
// The steps along each direction, as Hillaire's sample.
static const int STEPS = 20;
// The table's size: gfx::multiple_scattering_table_extent.
static const float2 SIZE = float2(32.0, 32.0);
// The transmittance table's: gfx::transmittance_table_extent.
static const float2 TRANSMITTANCE_SIZE = float2(256.0, 64.0);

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

// How far along a ray from `start` in `direction` it meets a sphere round the
// planet's centre, or -1 if it does not ahead of it.
float to_sphere(float3 start, float3 direction, float radius) {
    const float b = dot(start, direction);
    const float c = dot(start, start) - radius * radius;
    const float inside = b * b - c;
    if (inside < 0.0) {
        return -1.0;
    }
    const float root = sqrt(inside);
    const float near = -b - root;
    const float far = -b + root;
    return near >= 0.0 ? near : (far >= 0.0 ? far : -1.0);
}

// How far a ray from a place inside the air, or on its top, goes before it
// leaves it: the far one of the two places it meets the top's sphere. The
// near one is behind the place, or the place itself when it is on the top,
// which is not where the ray leaves.
float to_top(float3 start, float3 direction, float top) {
    const float b = dot(start, direction);
    const float c = dot(start, start) - top * top;
    return -b + sqrt(max(b * b - c, 0.0));
}

// How much of the sun's light reaches a place, from the transmittance table.
// None where the ground is between them. The ground is taken as a metre
// lower for that test, as Hillaire's code does, or a place on the ground
// would be in its own shadow.
float3 sunlight_at(float3 place, float3 sun) {
    const float radius = length(place);
    const float3 up = place / radius;
    const float cos_zenith = dot(up, sun);
    const float3 through =
        transmittance_table.SampleLevel(
            texture_from_spot(transmittance_spot(air, radius, cos_zenith), TRANSMITTANCE_SIZE), 0.0).rgb;
    const float shadow = to_sphere(place, sun, air.ground_radius - 0.001) >= 0.0 ? 0.0 : 1.0;
    return through * shadow;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // Across, the cosine of the sun from straight up, -1 to 1; down, the
    // height, from the ground to the top. Hillaire's layout.
    const float2 spot = spot_from_pixel(input.position.xy, SIZE);
    const float cos_sun = spot.x * 2.0 - 1.0;
    // A metre above the ground at the least, so that the ground is below.
    const float radius = air.ground_radius + max(spot.y * (air.top_radius - air.ground_radius), 0.001);
    const float3 place = float3(0.0, 0.0, radius);
    const float3 sun = float3(sqrt(saturate(1.0 - cos_sun * cos_sun)), 0.0, cos_sun);

    float3 second_order = float3(0.0);
    float3 share = float3(0.0);
    for (int row = 0; row < SIDE; ++row) {
        for (int column = 0; column < SIDE; ++column) {
            // Evenly over the sphere: even steps round, and even steps of
            // the cosine from top to bottom, which gives each the same area.
            const float around = 2.0 * PI * (float(column) + 0.5) / float(SIDE);
            const float cos_down = 1.0 - 2.0 * (float(row) + 0.5) / float(SIDE);
            const float sin_down = sqrt(saturate(1.0 - cos_down * cos_down));
            const float3 direction = float3(cos(around) * sin_down, sin(around) * sin_down, cos_down);

            // Out to the ground, or to the top of the air.
            const float to_ground = to_sphere(place, direction, air.ground_radius);
            const bool meets_ground = to_ground >= 0.0;
            const float out = meets_ground ? to_ground : to_top(place, direction, air.top_radius);
            const float step = max(out, 0.0) / float(STEPS);

            float3 light = float3(0.0);
            float3 sent_back = float3(0.0);
            float3 left = float3(1.0);
            for (int index = 0; index < STEPS; ++index) {
                const float3 here = place + direction * ((float(index) + 0.5) * step);
                const float height = length(here) - air.ground_radius;
                const float3 scattering = air.rayleigh_scattering * exp(-height / air.rayleigh_height) +
                                          air.mie_scattering * exp(-height / air.mie_height);
                const float3 taken = extinction(air, height);
                // What is left after this step, and what the step adds:
                // light that is scattered here and comes through the rest
                // of the step, which is the integral of e^(-taken x) over
                // it. Hillaire's energy-conserving form; where nothing is
                // taken out it is the step's length.
                const float3 through = exp(-taken * step);
                const float3 over_step = select(taken > 0.0, (1.0 - through) / max(taken, 1e-12), float3(step));
                light += left * scattering * ISOTROPIC * sunlight_at(here, sun) * over_step;
                sent_back += left * scattering * over_step;
                left *= through;
            }
            // Light the ground sends back, as a matt surface: its albedo over
            // pi, times the sun on it.
            if (meets_ground) {
                const float3 ground = place + direction * out;
                const float lit = saturate(dot(normalize(ground), sun));
                light += left * sunlight_at(ground, sun) * lit * air.ground_albedo / PI;
            }
            second_order += light;
            share += sent_back;
        }
    }
    // Each direction stands for a 64th of the sphere's 4 pi, and the light
    // arriving along it is scattered towards the place alike in every
    // direction: 4 pi / 64 times 1 / (4 pi), a 64th.
    const float count = float(SIDE * SIDE);
    second_order /= count;
    share /= count;
    // In air like the Earth's the share sent back is a few hundredths. In
    // air far thicker it nears 1, and the series grows without end; it is
    // held to at most a hundred times the second order, rather than become
    // infinite. The tables are for air like the Earth's (docs/notes/sky.md).
    return float4(second_order / max(1.0 - share, 0.01), 1.0);
}
