// Lays clouds that were drawn apart, in a picture of their own at half the
// scene's size, over the scene's picture (docs/notes/clouds.md, "At half
// size").
//
// The walk through the clouds is the dear part of drawing them, and a cloud
// is soft: drawn with a quarter of the pixels it looks nearly the same. What
// does not survive being drawn small is the edge where a cloud meets
// something solid. A small pixel covers four of the picture's, and its walk
// stopped at the depth of one of them. If that one was sky and this pixel is
// a hillside in front of the cloud, the small pixel holds far too much
// cloud for it, and a hill would wear a blocky halo.
//
// So this does not simply stretch the small picture. For each pixel of the
// scene it looks at the four small pixels round it and weighs each by how
// near it is, as stretching would, and by how close the depth it was walked
// to is to this pixel's own (a "bilateral" or "depth-aware" upsample). A
// small pixel that was walked to somewhere quite different counts for next
// to nothing, so each side of an edge takes its clouds from its own side.
//
// It is a full-screen pass laid over the picture like a veil
// (gfx::ScreenBlend::Veil), as the clouds' own pass is when it draws at full
// size.

#include "cloud-depths.slang"

// The clouds drawn apart: their light, and in alpha the share of the picture
// behind that gets through.
[[vk::binding(0, 0)]] Sampler2D clouds;
// The scene's depths, at the scene's size.
[[vk::binding(1, 0)]] Sampler2D depths;

struct VertexOutput {
    float4 position : SV_Position;
};

// One triangle that covers the picture (shaders/display.slang).
[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// How fast a small pixel stops counting as its depth parts from this
// pixel's: at a tenth apart it counts for a fiftieth.
static const float SHARPNESS = 400.0;
// What every small pixel counts for at the least, so that where none of the
// four matches the result is still their plain blend and not nothing.
static const float AT_LEAST = 0.0001;

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    uint small_wide, small_high, wide, high;
    clouds.GetDimensions(small_wide, small_high);
    depths.GetDimensions(wide, high);
    const int2 small = int2(int(small_wide), int(small_high));
    const int2 full = int2(int(wide), int(high));

    const float here = depths.Load(int3(int2(input.position.xy), 0)).r;
    // Where this pixel's middle falls among the small picture's pixels,
    // counted from the middle of the first: the whole part is the small
    // pixel up and to the left, and the rest how far towards the next.
    const float2 at = input.position.xy / float2(full) * float2(small) - 0.5;
    const int2 first = int2(floor(at));
    const float2 along = at - floor(at);

    float4 sum = float4(0.0);
    float weights = 0.0;
    for (int down = 0; down < 2; ++down) {
        for (int across = 0; across < 2; ++across) {
            const int2 which = clamp(first + int2(across, down), int2(0, 0), small - int2(1, 1));
            const float near = (across == 0 ? 1.0 - along.x : along.x) *
                               (down == 0 ? 1.0 - along.y : along.y);
            // The depth that small pixel's walk stopped at: the same sum
            // the clouds' pass did.
            const float2 middle = (float2(which) + 0.5) / float2(small);
            const float there = depths.Load(int3(depth_pixel(middle, full), 0)).r;
            // Depths count down from 1 at the camera to 0 far away, so the
            // difference as a share of the larger is the same share of the
            // distance. Sky against sky is no difference; sky against
            // anything solid is all of it.
            const float apart = abs(there - here) / max(max(there, here), 1e-9);
            const float weight = near * (exp(-SHARPNESS * apart * apart) + AT_LEAST);
            sum += clouds.Load(int3(which, 0)) * weight;
            weights += weight;
        }
    }
    return sum / weights;
}
