// The air in front of the scene ("aerial perspective"): for each direction
// the camera sees, and each of a row of distances along it, the light the air
// between there and the camera sends towards the camera, and how much of what
// lies behind still gets through. A hill ten kilometres off is seen through
// ten kilometres of lit air, and takes on its colour. docs/notes/sky.md, "The
// air in front of the scene", explains it.
//
// It fills a small 3D picture: across and down are the screen, in is the
// distance. gfx::AirInFront runs it once a frame.
//
// This is a compute shader, the project's first. It draws nothing. It is run
// once for every place across and down, told which one it is, and writes
// where it chooses: here a whole row of the 3D picture, front to back, adding
// up the air as it goes, which a pass that draws one flat picture cannot do.

#include "atmosphere.slang"

// The transmittance and multiple-scattering tables, read with blending
// (gfx::SkyTables): bindings 0 and 1 of set 0.
[[vk::binding(0, 0)]] Sampler2D transmittance_table;
[[vk::binding(1, 0)]] Sampler2D multiple_scattering_table;

// As gfx::AirInFrontValues.
struct AirInFrontValues {
    // Takes a place on the screen, across and down from -1 to 1, and a depth,
    // back to the world: the inverse of the camera's view and projection.
    float4x4 from_screen;
    AtmosphereConstants air;
    // The camera, in the world (metres), and in w its distance from the
    // planet's centre in km.
    float4 eye;
    // Towards the sun, a length of 1, and in w how far the table reaches, km.
    float4 towards_sun;
    // The sun's light arriving above the air, as the sky is drawn with it.
    float4 sun_light;
    // Towards the moon, and in w how much of the air's colouring shows in
    // its light (gfx::Moon::air_colour).
    float4 towards_moon;
    // The moon's light, nothing if there is no moon.
    float4 moon_light;
};
[[vk::binding(2, 0)]] ConstantBuffer<AirInFrontValues> values;

// The table. A picture a compute shader writes to is declared with its
// format, and written by a pixel's number, not through a sampler.
[[vk::binding(3, 0)]] [[vk::image_format("rgba16f")]] RWTexture3D<float4> table;

// The table's size: gfx::AirInFront::side and ::slices.
static const uint SIDE = 32;
static const uint SLICES = 32;
// The steps the air of each slice is added up in, and the longest a step may
// be, in km. Most of the haze is in the lowest kilometre or two, and a longer
// step starting there would take its middle above it and miss it. Every slice
// of a table that reaches 60 km is thin enough for its two steps: the last is
// the thickest, at 3.7 km. The thicker slices of a table that reaches further
// are cut into parts of two steps each.
static const int STEPS = 2;
static const float LONGEST_STEP = 2.0;

// The light the air at `here` sends along a view that makes `cos_angle` with
// the light's direction, for one unit of light arriving above the air: once
// scattered, and scattered more than once. Per kilometre of the view.
float3 scattered_at(AtmosphereConstants air, float3 here, float3 towards_light, float cos_angle) {
    const float here_radius = length(here);
    const float height = here_radius - air.ground_radius;
    const float3 rayleigh_here = rayleigh_scattering(air, height);
    const float mie_here = mie_scattering(air, height);
    const float3 once = sunlight_at(air, transmittance_table, here, towards_light) *
                        (rayleigh_here * rayleigh_phase(cos_angle) + mie_here * mie_phase(cos_angle, air.mie_asymmetry));
    const float3 again =
        scattered_again(air, multiple_scattering_table, height, dot(here / here_radius, towards_light)) *
        (rayleigh_here + mie_here);
    return once + again;
}

// `numthreads` is the size of a group: the GPU runs the shader in blocks of
// 8 by 8, and gfx::AirInFront asks for 4 by 4 of them. SV_DispatchThreadID is
// which run this is, counted across and down the whole lot.
[shader("compute")]
[numthreads(8, 8, 1)]
void compute_main(uint3 thread : SV_DispatchThreadID) {
    const AtmosphereConstants air = values.air;
    // Which way this row looks: from the camera to the place on the near
    // plane (depth 1, as the renderer keeps depths) in the middle of its
    // square of the screen, as shaders/sky.slang does for a pixel.
    const float2 screen = (float2(thread.xy) + 0.5) / float(SIDE) * 2.0 - 1.0;
    const float4 near = mul(values.from_screen, float4(screen, 1.0, 1.0));
    const float3 direction = normalize(near.xyz / near.w - values.eye.xyz);

    // With the planet's centre at the origin and the camera straight above
    // it: the world's +y is up, and its lengths from here on are km.
    const float radius = clamp(values.eye.w, air.ground_radius + 0.001, air.top_radius - 0.001);
    const float3 place = float3(0.0, radius, 0.0);
    const float3 sun = values.towards_sun.xyz;
    const float3 moon = values.towards_moon.xyz;
    const bool moonlit = any(values.moon_light.rgb > 0.0);
    const float cos_sun = dot(direction, sun);
    const float cos_moon = dot(direction, moon);

    // The air ends at the planet's ground or at its own top: past there,
    // nothing more is added.
    const float to_ground = to_sphere(place, direction, air.ground_radius);
    const float out = to_ground >= 0.0 ? to_ground : to_top(place, direction, air.top_radius);
    const float reach = values.towards_sun.w;
    // The longest part of a slice added up at once. The second number only
    // matters for a planet far larger than the Earth: it keeps the parts to a
    // few thousand, where they would otherwise take the GPU too long.
    const float longest_part = max(float(STEPS) * LONGEST_STEP, out / 2048.0);

    float3 from_sun = float3(0.0);
    float3 from_moon = float3(0.0);
    float3 left = float3(1.0);
    float before = 0.0;
    for (uint slice = 0; slice < SLICES; ++slice) {
        // Slices are thin near the camera and thick far off: the far end of
        // each is the square of its share of the way, times the reach. Up
        // close is where a small step in distance changes the most.
        const float share = float(slice + 1) / float(SLICES);
        const float end = min(reach * share * share, max(out, 0.0));
        while (before < end) {
            const float part_end = min(end, before + longest_part);
            const float step = (part_end - before) / float(STEPS);
            for (int index = 0; index < STEPS; ++index) {
                const float3 here = place + direction * (before + (float(index) + 0.5) * step);
                const float3 taken = extinction(air, length(here) - air.ground_radius);
                // What reaches the camera from this step, in Hillaire's
                // energy-conserving form, as shaders/sky-view.slang has it.
                const float3 through = exp(-taken * step);
                const float3 over_step = select(taken > 0.0, (1.0 - through) / max(taken, 1e-12), float3(step));
                from_sun += left * scattered_at(air, here, sun, cos_sun) * over_step;
                if (moonlit) {
                    from_moon += left * scattered_at(air, here, moon, cos_moon) * over_step;
                }
                left *= through;
            }
            before = part_end;
        }
        // The moon's part with as much of the air's colouring as asked, as
        // the sky has it (shaders/sky.slang).
        const float3 light = from_sun * values.sun_light.rgb +
                             lerp(float3(dot(from_moon, LUMA)), from_moon, values.towards_moon.w) * values.moon_light.rgb;
        // Three colours of light, and in the fourth place how much of what
        // is behind gets through: one number, the three colours' average,
        // which is all there is room for and close enough over these
        // distances.
        table[uint3(thread.xy, slice)] = float4(light, dot(left, float3(1.0 / 3.0)));
    }
}
