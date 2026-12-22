// Gathers one of the sun's maps, drawn with several depths a pixel, into what
// the shader that lights surfaces can read: for each pixel two depths and a
// share (gfx::SunMap::splits; docs/notes/shadows.md, "Edges finer than a
// pixel"). A full-screen pass: each pixel drawn reads the depths of the same
// pixel of the map.

// The map as it was drawn. An image with several values a pixel is not read
// by a place between 0 and 1, and nothing is blended: a shader asks for one
// value of one pixel by number (`Load`). The sampler it comes with is not
// used.
[[vk::binding(0, 0)]] Sampler2DMS<float> fine;

// How many depths a pixel the map has. Not a value read as the shader runs:
// the pass is built with it (gfx::ScreenPassOptions::built_in_numbers), and
// the 4 here is only what it is if the pass gives none. The GPU's compiler
// then knows how many times the loops below go round and lays them out flat,
// which on a GPU done in software halves what this pass costs.
[vk::constant_id(0)]
const int samples = 4;

// One triangle that covers the picture, made from the corners' numbers
// (shaders/display.slang explains how).
[shader("vertex")]
float4 vertex_main(uint corner : SV_VertexID) : SV_Position {
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// Depth runs from 1, nearest the sun, down to 0, as in the plain maps.
//
// Most pixels see one surface, and their depths are all but the same. A pixel
// that a caster's outline crosses sees two: the caster at some of its places
// and whatever is behind at the rest. So the depths are parted half way
// between the nearest and the furthest, and what is kept is each part's
// average depth and how much of the pixel the nearer part covers. That share
// is what one depth a pixel cannot say: how far across the pixel the outline
// is.
//
// A pixel that sees three surfaces or more is kept as two all the same, the
// middle one joining whichever it is nearer. A pixel whose one surface is
// steeply tilted is parted too, into its nearer and further halves, which
// does no harm: both are the same surface.
[shader("fragment")]
float4 fragment_main(float4 position : SV_Position) : SV_Target {
    const int2 at = int2(position.xy);
    float nearest = 0.0;
    float furthest = 1.0;
    for (int each = 0; each < samples; each++) {
        const float depth = fine.Load(at, each).r;
        nearest = max(nearest, depth);
        furthest = min(furthest, depth);
    }
    const float middle = 0.5 * (nearest + furthest);
    float near_sum = 0.0;
    float near_count = 0.0;
    float far_sum = 0.0;
    for (int each = 0; each < samples; each++) {
        const float depth = fine.Load(at, each).r;
        // 1 for a depth in the nearer part and 0 for one in the further,
        // with no branch. The nearest depth is never below the middle, so
        // the nearer part has at least one depth in it, and all of them
        // where they are equal.
        const float is_near = step(middle, depth);
        near_sum += is_near * depth;
        near_count += is_near;
        far_sum += (1.0 - is_near) * depth;
    }
    const float far_count = float(samples) - near_count;
    const float near_depth = near_sum / near_count;
    const float far_depth = far_count > 0.0 ? far_sum / far_count : near_depth;
    return float4(near_depth, far_depth, near_count / float(samples), 1.0);
}
