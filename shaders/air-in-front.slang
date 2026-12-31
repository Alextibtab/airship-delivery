// The air in front of the scene ("aerial perspective"): for each direction
// the camera sees, and each of a row of distances along it, how bright the
// air between there and the camera is, and how much of what lies behind
// still gets through. A hill ten kilometres off is seen through ten
// kilometres of lit air, and takes on its colour. docs/notes/sky.md, "The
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
    // to a place measured from the camera (gfx::from_screen_about).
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
// be near the camera, in km. Most of the haze is in the lowest kilometre or
// two, and a longer step starting there would take its middle above it and
// miss it. A slice thicker than two such steps is cut into parts of two steps
// each; far from the camera the parts may be longer (compute_main).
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
    // Which way this row looks, from the middle of its square of the screen:
    // what the way back from the screen gives for a depth of 0, as
    // shaders/sky.slang does for a pixel.
    const float2 screen = (float2(thread.xy) + 0.5) / float(SIDE) * 2.0 - 1.0;
    const float3 direction = normalize(mul(values.from_screen, float4(screen, 0.0, 1.0)).xyz);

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
    // What the air has taken so far, colour by colour, counted the way the
    // steps count it: `left` is e to the minus this. Kept beside `left`
    // because one less `left` has no digits to spare where next to nothing
    // has been taken yet.
    float3 taken_so_far = float3(0.0);
    float before = 0.0;
    for (uint slice = 0; slice < SLICES; ++slice) {
        // Slices are thin near the camera and thick far off: the far end of
        // each is the square of its share of the way, times the reach. Up
        // close is where a small step in distance changes the most.
        const float share = float(slice + 1) / float(SLICES);
        const float end = min(reach * share * share, max(out, 0.0));
        while (before < end) {
            // Far from the camera a part may be longer, a tenth of how far
            // off it starts: a line that has gone a hundred kilometres is
            // either high above the haze or still level in it, and either
            // way the air changes slowly along it.
            const float part_end = min(end, before + max(longest_part, 0.1 * before));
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
                taken_so_far += taken * step;
            }
            before = part_end;
        }
        // The moon's part with as much of the air's colouring as asked, as
        // the sky has it (shaders/sky.slang).
        const float3 light = from_sun * values.sun_light.rgb +
                             lerp(float3(dot(from_moon, LUMA)), from_moon, values.towards_moon.w) * values.moon_light.rgb;
        // What is kept is not that light as it stands but how bright the air
        // is: its light for each part of what is behind it that it hides,
        // colour by colour (the light, over one less what gets through).
        // The light itself follows how much air there is, which along the
        // sea doubles from one square of the screen to the next. How bright
        // the air is hardly changes from square to square or with distance,
        // so it can be blended between the table's places; a shader that
        // reads it works out how much the air hides at its own pixel, and
        // multiplies (through_air in shaders/frame-inputs.slang).
        //
        // Where the air has hidden next to nothing, one less `left` is
        // worked out from what was taken, by the first two terms of what
        // 1 - exp(-x) comes to for a small x. Where it has hidden nothing at
        // all, there is no light either, and nothing is kept.
        const float3 hidden =
            select(taken_so_far < 1e-3, taken_so_far * (1.0 - 0.5 * taken_so_far), 1.0 - left);
        // No more than a half float can hold, however bright the sun: the
        // table has 16 bits a colour, and "too large" in it would be read
        // back as a pixel that is no number at all.
        const float3 brightness = min(select(hidden > 0.0, light / max(hidden, 1e-20), float3(0.0)), 65000.0);
        // In the fourth place, how much of what is behind gets through: the
        // three colours' average. The scene's shaders work that out for
        // themselves; the tests hold this march to it.
        table[uint3(thread.xy, slice)] = float4(brightness, dot(left, float3(1.0 / 3.0)));
    }
}
