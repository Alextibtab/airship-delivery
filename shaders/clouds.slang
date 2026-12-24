// Draws a cloud over the scene's picture (docs/notes/clouds.md).
//
// A cloud is not a surface. For each pixel this walks along the line of sight
// through the box the cloud sits in, a step at a time ("ray marching"), and at
// each step asks two things: how thick is the cloud here, and how much light
// reaches this place? From those it adds up the light the cloud sends towards
// the eye and how much of what is behind still gets through.
//
// It is a full-screen pass (shaders/display.slang) that is laid over the
// picture like a veil (gfx::ScreenBlend::Veil): its colour is the cloud's
// light, and its alpha the share of the picture behind that gets through.

#include "frame-inputs.slang"

// How far away the scene's surfaces are, as the scene's pass left them: the
// walk stops at whatever was drawn in front.
[[vk::binding(0, 1)]] Sampler2D depths;
// The block of noise the cloud's edges are eaten away with
// (shaders/cloud-noise.slang), repeating.
[[vk::binding(1, 1)]] Sampler3D noise;

// gfx::CloudConstants: same fields, same order.
struct CloudConstants {
    // The middle of the cloud's box, in metres; w: the share of light lost
    // in each metre of the thickest cloud.
    float4 centre;
    // Half the box's size each way; w: how much the edges are eaten away, 0
    // to 1.
    float4 half_size;
    // x: which cloud, a whole number; y: how many steps the walk takes at
    // most; z: what the light scattered many times is multiplied by.
    float4 shape;
};
[[vk::push_constant]] CloudConstants cloud;

static const float PI = 3.14159265;

// The blobs a cloud is heaped from.
static const int BLOBS = 8;
// How far in from a blob's surface, as a share of its radius, the noise can
// eat: the depth of the hollows between billows.
static const float EATEN_TO = 0.5;
// How quickly the cloud reaches its full thickness inside its eaten edge. A
// cumulus has a crisp edge: more makes it crisper.
static const float CRISP = 5.0;
// The size of one repeat of the noise, in metres, where it shapes the
// billows, and where it frays their edges.
static const float BILLOW_REPEAT = 1300.0;
static const float FRAY_REPEAT = 340.0;
// The smooth joining of two blobs adds at most this much to "how far inside"
// (inside_heap).
static const float JOINED = 0.0625;

struct VertexOutput {
    float4 position : SV_Position;
    // Across and down the screen, each from -1 to 1.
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

// A whole number scrambled into a number from 0 to 1 (as in
// shaders/cloud-noise.slang).
float random(uint n, uint salt) {
    uint h = (n * 0x9E3779B1u) ^ (salt * 0x85EBCA77u);
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return float(h >> 8) * (1.0 / 16777216.0);
}

// One blob: where its middle is, and its radius.
struct Blob {
    float3 middle;
    float radius;
};

// The cloud's blobs, worked out from its number: a heap on a flat base, the
// big ones in the middle and smaller ones round them. Done once for a pixel,
// not at every step.
void heap(out Blob blobs[BLOBS]) {
    const uint seed = uint(cloud.shape.x);
    const float3 half_size = cloud.half_size.xyz;
    const float base = cloud.centre.y - half_size.y;
    for (int i = 0; i < BLOBS; ++i) {
        // How far out from the middle of the heap, 0 to 1: the first blob in
        // the middle, the others spread.
        const float out_by = i == 0 ? 0.0 : sqrt(random(seed, uint(i) * 4u + 1u));
        const float bearing = 2.0 * PI * random(seed, uint(i) * 4u + 2u);
        // A blob stands on the base with a third of its radius below its
        // middle, so the tallest, 1.5 times half the box's height in radius,
        // just reaches the top. Those further out are smaller.
        const float radius =
            half_size.y * lerp(1.5, 0.65, out_by) * lerp(0.85, 1.0, random(seed, uint(i) * 4u + 3u));
        const float2 room = max(half_size.xz - radius, 0.0);
        blobs[i].middle = float3(cloud.centre.x + cos(bearing) * out_by * room.x,
                                 base + radius * 0.33,
                                 cloud.centre.z + sin(bearing) * out_by * room.y);
        blobs[i].radius = radius;
    }
}

// How far inside the heap a place is: 1 at the middle of a blob, 0 at its
// surface, below 0 outside, in blob radii. Where blobs meet they run into
// each other smoothly.
float inside_heap(float3 place, Blob blobs[BLOBS]) {
    float inside = -1.0;
    for (int i = 0; i < BLOBS; ++i) {
        const float here = 1.0 - distance(place, blobs[i].middle) / blobs[i].radius;
        // A smooth "the larger of the two": where they are within `soft` of
        // each other, a little more than either.
        const float soft = 4.0 * JOINED;
        const float near = max(soft - abs(here - inside), 0.0) / soft;
        inside = max(here, inside) + near * near * JOINED;
    }
    return inside;
}

// The three sizes of billow in the noise, added up: 1 in the middle of a
// billow, less between them.
float billows(float4 held) {
    return held.g * 0.625 + held.b * 0.25 + held.a * 0.125;
}

// How thick the cloud is, from 0 (none) to 1, at a place that is `inside` the
// heap (inside_heap) by more than nothing. `fine` adds the fraying of its
// edges, which costs another look at the noise: the walk towards the eye asks
// for it, the walks towards the light do not.
//
// The noise only ever takes cloud away: outside the blobs there is none,
// whatever the noise says, which is what lets the walk stride over the empty
// air round them.
float thickness_at(float3 place, float inside, bool fine) {
    const float wisps = cloud.half_size.w;
    // Each cloud takes its noise from another part of the block.
    const float3 shifted = place + cloud.shape.x * float3(137.0, 59.0, 211.0);
    const float4 held = noise.SampleLevel(shifted / BILLOW_REPEAT, 0.0);
    // The soft noise makes the outline irregular.
    inside -= 0.3 * held.r;
    // A flat base: nothing below it, and the full heap a little above.
    const float base = cloud.centre.y - cloud.half_size.y;
    inside = min(inside, EATEN_TO * (place.y - base) / (0.2 * cloud.half_size.y));
    // From the blob's surface inwards the cloud is eaten away wherever the
    // noise is low, less and less the further in, and not at all beyond
    // EATEN_TO. What is left has the round bumps of the noise's billows on
    // it (the "remap" of Guerrilla's clouds).
    const float body = saturate(inside / EATEN_TO);
    const float eaten = wisps * (1.0 - billows(held));
    float thickness = saturate((body - eaten) / max(1.0 - eaten, 0.001));
    // Only the edge is frayed: where the cloud is at its full thickness, or
    // there is none, the small noise changes nothing.
    if (fine && thickness > 0.0 && thickness < 2.0 / CRISP) {
        const float4 small = noise.SampleLevel(shifted / FRAY_REPEAT, 0.0);
        const float frayed = wisps * 0.25 * (1.0 - billows(small));
        thickness = saturate((thickness - frayed) / (1.0 - frayed));
    }
    return saturate(thickness * CRISP);
}

// How a cloud's droplets pass light on, by the angle it is turned through
// (the "Henyey-Greenstein phase function"): `forward` near 1 sends most of it
// nearly straight on, 0 sends it evenly every way. `turn` is the cosine of
// the angle. Over every direction it adds up to 1.
float passed_on(float turn, float forward) {
    const float g2 = forward * forward;
    return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * forward * turn, 1.5));
}

// The light from one lamp in the sky (the sun or the moon) that is sent
// towards the eye from a place in the cloud, for each unit of cloud there.
// `arriving` is the lamp's light where nothing is in the way.
float3 from_lamp(float3 place, float3 towards_lamp, float3 arriving, float3 towards_eye,
                 Blob blobs[BLOBS], float start) {
    // How much cloud lies between the place and the lamp: six steps towards
    // it, each longer than the last, 40 m to begin with and about a
    // kilometre in all. Each is looked at a different part of the way
    // along for each pixel (`start`, as the walk towards the eye), or the
    // few steps would show as ridges on the cloud.
    float cloud_between = 0.0;
    float step = 40.0;
    float gone = 0.0;
    for (int i = 0; i < 6; ++i) {
        const float3 there = place + towards_lamp * (gone + start * step);
        const float inside = inside_heap(there, blobs);
        if (inside > 0.0) {
            cloud_between += thickness_at(there, inside, false) * step;
        }
        gone += step;
        step *= 1.6;
    }
    // "Beer's law": each metre of cloud takes the same share of what is
    // left, so what gets through falls away as e to the minus (share times
    // metres).
    const float depth = cloud_between * cloud.centre.w;
    // Light that came straight from the lamp and is turned once towards the
    // eye: mostly straight on, which is the bright rim of a cloud in front
    // of the sun, and a little straight back.
    const float turn = dot(towards_lamp, -towards_eye);
    const float once = exp(-depth) * lerp(passed_on(turn, -0.25), passed_on(turn, 0.8), 0.6);
    // Most of a cloud's brightness is light that has been turned many times
    // on its way through: a thick cloud swallows almost none, so nearly all
    // the light that falls on it comes out again somewhere. Following that
    // properly is far too slow. It is stood in for by light that fades far
    // more slowly with depth than the light turned once, and leaves evenly
    // every way: three fades, of which the slowest still reaches a
    // kilometre in (the softened terms of cloud-lab's `scatter`). Their
    // shares are set so that the sunlit face of a thick cloud is about as
    // bright as white paper in the same sun.
    const float many =
        cloud.shape.z * (1.6 * exp(-0.3 * depth) + 0.8 * exp(-0.09 * depth) + 0.3 * exp(-0.03 * depth)) /
        (4.0 * PI);
    return arriving * (once + many);
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // Where this pixel looks: a point on the line of sight, brought back from
    // the screen to the world, and the direction to it from the eye.
    const float4 ahead = mul(frame.from_screen, float4(input.screen, 0.5, 1.0));
    const float3 eye = frame.eye.xyz;
    const float3 along = normalize(ahead.xyz / ahead.w - eye);

    // Where the line of sight enters and leaves the cloud's box (the "slab
    // method": for each of the three pairs of faces, where it crosses the
    // nearer and the further, and the box is the stretch inside all three).
    const float3 each = 1.0 / along;
    const float3 to_one = (cloud.centre.xyz - cloud.half_size.xyz - eye) * each;
    const float3 to_other = (cloud.centre.xyz + cloud.half_size.xyz - eye) * each;
    const float3 nearer = min(to_one, to_other);
    const float3 further = max(to_one, to_other);
    const float enters = max(max(nearer.x, nearer.y), max(nearer.z, 0.0));
    float leaves = min(min(further.x, further.y), further.z);

    // The walk stops at what the scene drew. The depths count down from 1 at
    // the camera to 0 at the far distance (docs/notes/vulkan.md), so 0 is a
    // pixel where nothing was drawn.
    const float depth = depths.Load(int3(int2(input.position.xy), 0)).r;
    if (depth > 0.0) {
        const float4 surface = mul(frame.from_screen, float4(input.screen, depth, 1.0));
        leaves = min(leaves, distance(surface.xyz / surface.w, eye));
    }
    // No cloud on this line of sight: a veil that adds nothing and lets
    // everything through leaves the pixel as it was.
    if (leaves <= enters) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    Blob blobs[BLOBS];
    heap(blobs);

    // Evenly spaced steps would show as bands, so each pixel starts a
    // different part of a step in, by a pattern that looks random
    // ("interleaved gradient noise"), and a different part each frame when
    // frames are being mixed (frame.time.y counts them, and z says they
    // are), which then averages it away.
    const float2 pixel = input.position.xy + 5.588238 * frame.time.y * frame.time.z;
    const float start = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    // A step is a fiftieth of the cloud's height, and longer far away, where
    // a pixel covers more of the cloud than that.
    const float step = max(cloud.half_size.y / 25.0, 0.003 * enters);
    // The smallest blob's radius (heap): outside the heap, the walk is at
    // least this many "how far inside" from any cloud.
    const float smallest = 0.55 * cloud.half_size.y;

    // The light from above and from below, for the light of the sky: what a
    // white matt surface facing up, and one facing down, gathers.
    const float3 from_above = matt_light_on(float3(0.0, 1.0, 0.0)) * frame.surroundings_tint.rgb;
    const float3 from_below = matt_light_on(float3(0.0, -1.0, 0.0)) * frame.surroundings_tint.rgb;
    // The lamps' light where nothing is in the way. The frame's colours are
    // what a white surface facing the lamp sends back, which is the light
    // arriving divided by pi.
    const float3 sun = frame.sun_colour.rgb * PI;
    const float3 second = frame.second_colour.rgb * PI;

    float3 light = float3(0.0);
    // The share of what is behind that still gets through.
    float through = 1.0;
    // For where, on average, the cloud this pixel sees is.
    float distance_sum = 0.0;
    float weight_sum = 0.0;
    // The way through the box is cut into stretches a step long, the first
    // beginning up to a step before the box so that where they fall differs
    // from pixel to pixel. Each is looked at in its middle, and the first
    // and the last count only for the part of them that is inside: cut
    // short like that, a cloud meets a hillside without a ragged edge.
    float gone = enters - (1.0 - start) * step;
    const int steps = int(cloud.shape.y);
    for (int i = 0; i < steps && gone < leaves && through > 0.01; ++i) {
        // Only so many steps are allowed, and in a wide, shallow box they
        // could all be spent on clear air before the walk comes to the cloud.
        // So a step is never shorter than what is left of the way shared out
        // among the steps that are left: the last one always arrives at the
        // far side. While there are steps enough this changes nothing. When
        // there are not, the walk is coarser, which is better than a cloud
        // that is missing.
        const float reach = max(step, (leaves - gone) / float(steps - i));
        const float from = max(gone, enters);
        const float length = min(gone + reach, leaves) - from;
        const float middle = from + 0.5 * length;
        const float3 place = eye + along * middle;
        const float inside = inside_heap(place, blobs);
        if (inside <= 0.0) {
            // Outside every blob, where there is no cloud: stride as far
            // as the nearest blob's surface can be, and a step at least.
            gone += max(reach, (-inside - JOINED) * smallest - 0.5 * reach);
            continue;
        }
        const float thickness = thickness_at(place, inside, true);
        if (thickness <= 0.0) {
            gone += reach;
            continue;
        }
        // The share of light lost in a metre here.
        const float lost = thickness * cloud.centre.w;
        float3 arriving = float3(0.0);
        if (any(sun > 0.0)) {
            arriving += from_lamp(place, frame.towards_sun.xyz, sun, -along, blobs, start);
        }
        if (any(second > 0.0)) {
            arriving += from_lamp(place, frame.towards_second.xyz, second, -along, blobs, start);
        }
        // The sky's light comes from every side, so it is passed on evenly:
        // mostly the sky above near the top, and less of it, with some of
        // what is below, near the base.
        const float height = saturate((place.y - (cloud.centre.y - cloud.half_size.y)) /
                                      (2.0 * cloud.half_size.y));
        arriving += from_above * lerp(0.35, 1.0, height) + from_below * 0.35 * (1.0 - height);

        // What this step adds, and what it takes away. Over a step the
        // cloud both sends light and dims what it sent a moment before, and
        // adding the two up exactly (Hillaire's "energy-conserving
        // integration") gives the same answer for long steps as for short
        // ones, which the plain sum does not.
        const float kept = exp(-lost * length);
        light += through * arriving * (1.0 - kept);
        distance_sum += through * (1.0 - kept) * middle;
        weight_sum += through * (1.0 - kept);
        through *= kept;
        gone += reach;
    }
    if (weight_sum <= 0.0) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    // The walk stops when a hundredth gets through; counted as none, so a
    // thick cloud hides what is behind it completely.
    through = saturate((through - 0.01) / 0.99);

    // The cloud is itself seen through the air in front of it. The air is
    // looked up once, at the cloud's average distance: its light is dimmed
    // as a surface's there would be, and it hides as much of the air's own
    // light behind it as it hides of the picture.
    const float3 seen_at = eye + along * (distance_sum / weight_sum);
    const float3 air = through_air(float3(0.0), seen_at);
    return float4(through_air(light, seen_at) - air * through, through);
}
