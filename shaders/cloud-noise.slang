// Fills the block of noise that cloud shapes are carved from
// (docs/notes/clouds.md): a 3D picture 96 pixels each way that repeats in
// every direction, so that it can be laid end to end through the whole sky.
// Run once by gfx::CloudNoise, when the renderer starts.
//
// Its four numbers are four kinds of lumpiness, from big and soft to small
// and sharp:
//
// - red: "value noise", a random number at each corner of a grid of cells
//   with smooth blends between, four grids of it laid over each other, 4, 8,
//   16 and 32 cells across the block;
// - green, blue and alpha: "Worley noise", one random point in each cell of a
//   grid and each place given its closeness to the nearest point, which
//   makes round billows; with 5, 11 and 23 cells across the block.
//
// gfx::cloud_noise_at does the same sums on the CPU, and a test holds the
// two together. So every step here is one that both do alike: whole numbers
// scrambled by multiplying and shifting, which come out the same anywhere.
//
// This is a compute shader (docs/notes/vulkan.md, "Compute passes"): each
// run works out one place in the block and writes it.

// The block, written to by a place's number. Each number is kept as one byte,
// 0 to 255 standing for 0 to 1.
[[vk::binding(0, 0)]]
[[vk::image_format("rgba8")]]
RWTexture3D<float4> noise;

// How many pixels the block is each way: gfx::CloudNoise::size.
static const uint SIZE = 96u;

// Three whole numbers and a fourth to tell one use from another, scrambled
// into one that looks random. Whole-number multiplication simply drops what
// does not fit in 32 bits, on the GPU and the CPU alike.
uint scrambled(uint3 cell, uint salt) {
    uint h = (cell.x * 0x9E3779B1u) ^ (cell.y * 0x85EBCA77u) ^ (cell.z * 0xC2B2AE3Du) ^
             (salt * 0x27D4EB2Fu);
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

// The same as a number from 0 up to, but not reaching, 1. Only the top 24
// bits are kept, which a float holds exactly.
float random(uint3 cell, uint salt) {
    return float(scrambled(cell, salt) >> 8) * (1.0 / 16777216.0);
}

// Value noise with `cells` cells across the block, at `place`, which runs
// from 0 to `cells`. The grid's last cell blends into its first, which is
// what makes the block repeat.
float value_noise(float3 place, uint cells, uint salt) {
    const float3 corner = floor(place);
    const float3 within = place - corner;
    // An S-shaped curve from 0 to 1, flat at both ends, so that the blend
    // has no crease where one cell meets the next.
    const float3 blend = within * within * (3.0 - 2.0 * within);
    const uint3 low = uint3(corner) % cells;
    const uint3 high = (low + 1u) % cells;
    const float x00 = lerp(random(uint3(low.x, low.y, low.z), salt),
                           random(uint3(high.x, low.y, low.z), salt), blend.x);
    const float x10 = lerp(random(uint3(low.x, high.y, low.z), salt),
                           random(uint3(high.x, high.y, low.z), salt), blend.x);
    const float x01 = lerp(random(uint3(low.x, low.y, high.z), salt),
                           random(uint3(high.x, low.y, high.z), salt), blend.x);
    const float x11 = lerp(random(uint3(low.x, high.y, high.z), salt),
                           random(uint3(high.x, high.y, high.z), salt), blend.x);
    return lerp(lerp(x00, x10, blend.y), lerp(x01, x11, blend.y), blend.z);
}

// Worley noise with `cells` cells across the block, at `place`, which runs
// from 0 to `cells`: 1 at the random point of a cell, falling to 0 a cell's
// width from the nearest one. The nearest point may be in any of the 27
// cells round the place, and the cells past the block's edge are the ones at
// its other side.
float worley_noise(float3 place, uint cells, uint salt) {
    const int3 home = int3(floor(place));
    float nearest = 1.0;
    for (int z = -1; z <= 1; ++z) {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                const int3 cell = home + int3(x, y, z);
                const uint3 wrapped = uint3(cell + int(cells)) % cells;
                const float3 point = float3(cell) + float3(random(wrapped, salt),
                                                           random(wrapped, salt + 1u),
                                                           random(wrapped, salt + 2u));
                const float3 apart = point - place;
                nearest = min(nearest, dot(apart, apart));
            }
        }
    }
    return 1.0 - sqrt(nearest);
}

// A group is 4 by 4 by 4 runs: 64 in all, and every GPU allows a group at
// least twice that. SV_DispatchThreadID is which run this is, counted across
// all the groups: here, the place in the block.
[shader("compute")]
[numthreads(4, 4, 4)]
void compute_main(uint3 thread : SV_DispatchThreadID) {
    // The middle of the place, from 0 to 1 through the block.
    const float3 at = (float3(thread) + 0.5) / float(SIZE);
    // The four grids of value noise, each finer one counting half as much.
    const float soft = (8.0 * value_noise(at * 4.0, 4u, 1u) + 4.0 * value_noise(at * 8.0, 8u, 2u) +
                        2.0 * value_noise(at * 16.0, 16u, 3u) + value_noise(at * 32.0, 32u, 4u)) /
                       15.0;
    noise[thread] = float4(soft, worley_noise(at * 5.0, 5u, 10u), worley_noise(at * 11.0, 11u, 20u),
                           worley_noise(at * 23.0, 23u, 30u));
}
