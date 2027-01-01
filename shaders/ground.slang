// Draws ground: a mesh made from a grid of heights (demo::ground_mesh), lit
// as mesh.slang lights anything else. What differs is where the surface's
// colour and facing come from. A mesh has both at its corners only, and the
// corners of ground are metres apart, so between them everything would be a
// smooth blend: a smear. Here both are worked out again at every pixel, from
// how high the ground is there and how steep, with small bumps from noise
// laid over the mesh's own slope. The picture is then as sharp as the screen
// is, however coarse the grid.
//
// The colours and numbers below are for telling the parts of an island apart.
// They are not a decided look for the game.

#include "mesh-inputs.slang"
#include "noise.slang"

struct VertexOutput {
    float4 position : SV_Position;
    // Multiplied with the colour worked out below: the corner's own colour
    // times the draw's. White leaves the ground as it is.
    float4 tint;
    float2 uv;
    // Where on the surface this is, in the world.
    float3 world;
    // Where on the ground's own mesh this is, before it is placed in the
    // world: metres east, metres above the sea it was made for, and metres
    // south. The bumps are laid out by this and not by the place in the
    // world, so they stay on an island wherever it is put.
    float3 on_ground;
    // The way the mesh faces here, also before it is placed.
    float3 faces;
};

// A picture laid over the whole ground, multiplied with its colour like the
// tint: one white pixel for ground without one. Binding 0 of the material's
// set, as in mesh.slang.
[[vk::binding(0, 1)]] Sampler2D base_colour;

[shader("vertex")]
VertexOutput vertex_main(VertexInput input) {
    VertexOutput output;
    const float4 in_world = mul(draw.model, float4(input.position, 1.0));
    output.position = mul(frame.view_projection, in_world);
    output.world = in_world.xyz;
    output.tint = float4(input.colour, 1.0) * draw.colour;
    output.uv = input.uv;
    output.on_ground = input.position;
    output.faces = input.normal;
    return output;
}

// Sand, up to so many metres above the sea, going over to grass in the next
// so many. Wet sand, by the water, is darker and smoother.
static const float3 SAND = float3(0.55, 0.47, 0.30);
static const float3 WET_SAND = float3(0.30, 0.25, 0.17);
static const float SAND_UP_TO = 2.5;
static const float SAND_FADES = 2.0;
static const float WET_UP_TO = 0.9;
// Grass is two greens in patches.
static const float3 GRASS = float3(0.13, 0.21, 0.07);
static const float3 DRY_GRASS = float3(0.22, 0.24, 0.09);
// Rock, where the ground is too steep for anything to grow: how steep it is
// where rock begins to show and where it is all rock, in metres climbed for
// each metre along. 1 is a slope of 45 degrees.
static const float3 ROCK = float3(0.19, 0.17, 0.15);
static const float3 PALE_ROCK = float3(0.33, 0.31, 0.28);
static const float ROCK_FROM = 0.55;
static const float ROCK_BY = 0.95;
// How steep each kind's bumps are: the root of the mean of their slope
// squared. Sand is nearly smooth and rock is craggy.
static const float SAND_BUMPS = 0.05;
static const float GRASS_BUMPS = 0.16;
static const float ROCK_BUMPS = 0.55;

// The bumps are several noises laid over each other, each half the length of
// the one before: the longest is this many metres, and the shortest of the
// eight is under a quarter of a metre.
static const int BUMP_SIZES = 8;
static const float LONGEST_BUMP = 28.0;
// The first few sizes also push the lines between sand, grass and rock
// about, so that no line follows a level or a slope exactly.
static const int SHAPING_SIZES = 3;

// The bumps at a place on the ground, all sizes as steep as each other, for
// bumps whose slope is 1 all told. In x is their height in units of the
// longest bump's length, about nothing on average, and in y and z their
// slope to the east and south. `shaping` is given the same for the first
// few sizes alone.
//
// A bump shorter than a pixel cannot be drawn: tried, it comes out as
// sparkle that changes as the camera moves. `pixel` is how many metres of
// ground a pixel covers, and a size is faded out as it nears that, as the
// sea's ripples are (sea.slang).
float3 bumps_at(float2 place, float pixel, out float3 shaping) {
    float3 bumps = float3(0.0, 0.0, 0.0);
    shaping = float3(0.0, 0.0, 0.0);
    const float each = sqrt(1.0 / (float(BUMP_SIZES) * NOISE_SLOPE_SQUARED));
    float length_of = LONGEST_BUMP;
    for (int size = 0; size < BUMP_SIZES; ++size) {
        const float shown = 1.0 - smoothstep(0.125, 0.5, pixel / length_of);
        if (shown > 0.0) {
            // Turned a little under a radian more for each size, so that no
            // two sizes' grids line up.
            const float turn = 0.9 * float(size);
            const float2 along = float2(cos(turn), sin(turn));
            const float2 across = float2(-along.y, along.x);
            const float2 turned = float2(dot(place, along), dot(place, across));
            const float3 found = noise_with_slope(turned / length_of + 31.0 * float(size));
            bumps += shown * each *
                     float3((found.x - 0.5) * length_of / LONGEST_BUMP,
                            found.y * along + found.z * across);
        }
        if (size + 1 == SHAPING_SIZES) {
            shaping = bumps;
        }
        length_of *= 0.5;
    }
    return bumps;
}

#include "lighting.slang"

[shader("fragment")]
float4 fragment_main(VertexOutput input, bool is_front : SV_IsFrontFace) : SV_Target {
    const float3 faces = normalize(input.faces);
    // How steeply the mesh itself climbs here, to the east and to the south.
    // A face that is upright, or hangs over, is counted as very steep.
    const float2 mesh_slope = -faces.xz / max(faces.y, 0.05);
    // How much ground this pixel covers: the further of the two ways the
    // place changes from this pixel to the next one across and the next one
    // down. ddx and ddy are those changes, which the GPU knows because it
    // shades pixels four at a time.
    const float pixel = max(length(ddx(input.on_ground)), length(ddy(input.on_ground)));
    float3 shaping;
    const float3 bumps = bumps_at(input.on_ground.xz, pixel, shaping);

    // What the ground is here. The height and the slope that decide are the
    // mesh's own with the largest bumps added.
    const float height = input.on_ground.y + 0.12 * LONGEST_BUMP * shaping.x;
    const float steep = length(mesh_slope + GRASS_BUMPS * shaping.yz);
    const float rocky = smoothstep(ROCK_FROM, ROCK_BY, steep);
    // A steep shore stays rock down to the water.
    const float sandy = (1.0 - smoothstep(SAND_UP_TO, SAND_UP_TO + SAND_FADES, height)) *
                        (1.0 - rocky);
    const float wet = sandy * (1.0 - smoothstep(0.2, WET_UP_TO, input.on_ground.y));

    // Its colour. Grass is drier in patches some tens of metres across, and
    // rock is paler on the tops of its bumps than in the cracks between.
    const float patches = noise_with_slope(input.on_ground.xz / 47.0 + 5.0).x;
    const float3 grass = lerp(GRASS, DRY_GRASS, smoothstep(0.35, 0.75, patches));
    const float3 rock = lerp(ROCK, PALE_ROCK, saturate(0.5 + 6.0 * bumps.x));
    const float3 sand = lerp(SAND, WET_SAND, wet);
    float3 colour = lerp(lerp(grass, rock, rocky), sand, sandy);
    // Hollows are a little darker than humps everywhere, which is most of
    // what the eye reads small bumps by when the sun is high.
    colour *= saturate(1.0 + 6.0 * (bumps.x - shaping.x));
    colour *= input.tint.rgb * base_colour.Sample(input.uv).rgb;

    // The way it faces: the mesh's slope with the bumps', as steep as its
    // kind's are, and turned to the world as the mesh was. This is right as
    // long as the placement does not stretch the ground more one way than
    // another.
    const float bumpy = lerp(lerp(GRASS_BUMPS, ROCK_BUMPS, rocky), SAND_BUMPS, sandy);
    const float2 slope = mesh_slope + bumpy * bumps.yz;
    const float facing = is_front ? 1.0 : -1.0;
    const float3x3 turn = float3x3(draw.model);
    const float3 normal = facing * normalize(mul(turn, float3(-slope.x, 1.0, -slope.y)));
    const float3 flat_normal = facing * normalize(mul(turn, faces));

    const float3 towards_eye = normalize(frame.eye.xyz - input.world);
    const float roughness = lerp(1.0, 0.45, wet);
    float3 stretch;
    const float sunlit = sun_reaching(input.world, flat_normal, input.position.xy, stretch);
    float3 lit = light_from(input.world, colour, 0.0, roughness, ordinary_head_on, normal, normal,
                            towards_eye, 1.0, sunlit);
    // Coloured by which of the sun's maps the place was read from, when the
    // debug panel asks (frame.time.w).
    if (frame.time.w > 0.5) {
        lit *= stretch;
    }
    return float4(through_air(lit, input.world), 1.0);
}
