// Works out what a matt surface needs to know of its surroundings, on the GPU
// (docs/notes/materials.md, "Light from the surroundings"): nine numbers for
// each of red, green and blue, from which the light on a surface facing any
// way comes out of one short sum. Drawn by gfx::GatheredLight.
//
// It is gfx::matt_light, which does the same sum on the CPU, moved here so
// that it can be done again every frame. The two are held together by a test.
//
// The sum is over directions all round, 16 by 16 to each face of a cube. A
// pixel's shader runs its steps one after another, and the GPU is quick only
// because it runs a great many pixels at once, so the sum is cut into 24
// parts, four to a face, each 64 directions, and this pass draws the parts:
// a picture nine pixels wide, a number to a column, and 24 high, a part to a
// row. shaders/sum-light.slang adds each column up.

#include "cube.slang"

// The picture of the surroundings, read by direction.
[[vk::binding(0, 0)]] SamplerCube source;

// How many directions a side each face is gathered from, and how many of them
// a side one part takes: as gfx::GatheredLight has them. A matt surface
// cannot tell finer detail in its surroundings than this.
static const uint SIDE = 16u;
static const uint PART = 8u;

struct VertexOutput {
    float4 position : SV_Position;
};

// One triangle that covers the nine pixels, as shaders/display.slang makes it.
[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// One of the nine shapes the light is measured against, each a simple
// expression in the direction's x, y and z: gfx's `harmonics`, and the shapes
// matt_light_on in shaders/mesh.slang multiplies the numbers by again.
float shape(uint which, float3 d) {
    switch (which) {
    case 0:
        return 0.282095;
    case 1:
        return 0.488603 * d.y;
    case 2:
        return 0.488603 * d.z;
    case 3:
        return 0.488603 * d.x;
    case 4:
        return 1.092548 * d.x * d.y;
    case 5:
        return 1.092548 * d.y * d.z;
    case 6:
        return 0.315392 * (3.0 * d.z * d.z - 1.0);
    case 7:
        return 1.092548 * d.x * d.z;
    default:
        return 0.546274 * (d.x * d.x - d.y * d.y);
    }
}

// How much of the whole sphere of directions is seen through the part of a
// cube's face from its corner at (-1, -1) out to (a, b). The share of any
// rectangle on the face comes from four of these, as an area does from four
// corners.
float share_out_to(float a, float b) {
    return atan2(a * b, sqrt(a * a + b * b + 1.0));
}

// How much of the sphere one pixel of a face takes up. Pixels in a face's
// corners look outwards at a slant and take up less than those in its middle.
float solid_angle(uint x, uint y, uint size) {
    const float side = 2.0 / float(size);
    const float left = float(x) * side - 1.0;
    const float top = float(y) * side - 1.0;
    return share_out_to(left, top) - share_out_to(left + side, top) -
           share_out_to(left, top + side) + share_out_to(left + side, top + side);
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // Which of the nine numbers this pixel is part of, and which part:
    // SV_Position is the pixel's middle, 0.5 for the first.
    const uint which = min(uint(input.position.x), 8u);
    const uint part = min(uint(input.position.y), 23u);
    const uint face = part / 4u;
    // The corner of the face the part is in: two parts across, two down.
    const uint2 corner = uint2((part % 4u) % 2u, (part % 4u) / 2u) * PART;

    // Each direction of the part, weighed by the shape and by how much of the
    // sphere it stands for.
    float3 total = float3(0.0);
    for (uint down = 0u; down < PART; ++down) {
        for (uint across = 0u; across < PART; ++across) {
            const uint2 cell = corner + uint2(across, down);
            const float3 direction = cube_direction(face, (float2(cell) + 0.5) / float(SIDE));
            total += source.SampleLevel(direction, 0.0).rgb *
                     (shape(which, direction) * solid_angle(cell.x, cell.y, SIDE));
        }
    }
    // A matt surface answers to each of the three orders of shape by a fixed
    // amount (pi, two thirds of pi, a quarter of pi), and gives back one part
    // in pi of the light that falls on it. Both are folded in here, as
    // gfx::matt_light folds them in, so that the shader that lights a surface
    // has only to add up.
    const float answer = which == 0u ? 1.0 : (which < 4u ? 2.0 / 3.0 : 0.25);
    return float4(total * answer, 0.0);
}
