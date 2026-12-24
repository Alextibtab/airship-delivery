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
#include "cloud-depths.slang"

// How far away the scene's surfaces are, as the scene's pass left them: the
// walk stops at whatever was drawn in front.
[[vk::binding(0, 1)]] Sampler2D depths;
// The block of noise the cloud's edges are eaten away with
// (shaders/cloud-noise.slang), repeating.
[[vk::binding(1, 1)]] Sampler3D noise;
// Where the clouds of a layer are, seen from above (gfx::CloudCover): each
// place's rank among all the places of the map, from 0 for the clearest to 1,
// repeating.
[[vk::binding(2, 1)]] Sampler2D cover;

// gfx::CloudConstants: same fields, same order.
struct CloudConstants {
    // The middle of the cloud's box, in metres; w: the share of light lost
    // in each metre of the thickest cloud.
    float4 centre;
    // Half the box's size each way; w: how much the edges are eaten away, 0
    // to 1.
    float4 half_size;
    // x: which cloud, a whole number; y: how many steps the walk takes at
    // most; z: what the light scattered many times is multiplied by; w: 0
    // for one cloud in its box, 1 for a layer of clouds over the whole sky.
    float4 shape;
    // For a layer. x: the share of the sky that is cloud, 0 to 1; y: how far
    // across a small cloud is, in metres; z, w: how fast the clouds drift
    // east and south, in metres a second. The layer lies between the bottom
    // and the top of the box, and the box's place and size across are not
    // used.
    float4 layer;
    // For a layer's walk. x: the least a step is, as a share of how far it
    // has come; y: how far from the eye the layer is drawn, over the ground,
    // in metres. Its clouds shrink away over the last quarter of that, so
    // that there is no edge to see.
    float4 walk;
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

// A layer of clouds. The soft noise moves a layer's surface in or out by up
// to this much "how far inside", so the walk has to look this far outside
// the smooth shape before it can call the air clear.
static const float LAYER_SPARE = 0.15;
// How many small clouds' widths the map of clouds spans before it repeats:
// gfx::cloud_cover_cells.
static const float COVER_CELLS = 64.0;

// Whether this is a layer and not one cloud.
bool layered() {
    return cloud.shape.w > 0.5;
}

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

// The share of the map's ranks between a cloud's edge and the strongest
// cloud there is: all the ranks that are cloud.
float layer_soft() {
    return max(cloud.layer.x, 0.02);
}

// How far inside a layer's clouds a place is: 0 at a cloud's surface, more
// further in, below 0 in clear air.
//
// The map says how given to cloud the sky over each place is, as a rank. A
// sky that is `cover` cloud has cloud where the rank is over 1 - cover, and
// how far over is how strong the cloud is there: 0 at a cloud's edge, 1 at
// the one place in the sky most given to cloud. A cloud is as tall as it is
// strong: its top is where the height, squared, has used the strength up,
// which rounds the top off, so a large cloud is a dome and a small one a low
// hump, and only the strongest reach the top of the layer. The clouds drift with the wind by reading the map from where the
// air over the place was when the scene began.
float inside_layer(float3 place) {
    const float2 was = place.xz - cloud.layer.zw * frame.time.x;
    const float2 on_map = was / (cloud.layer.y * COVER_CELLS) + cloud.shape.x * float2(0.137, 0.059);
    const float rank = cover.SampleLevel(on_map, 0.0).r;
    // Nothing past the reach, and less and less over the last quarter of it.
    const float far = saturate((distance(place.xz, frame.eye.xz) / cloud.walk.y - 0.75) / 0.25);
    const float strength = (rank - (1.0 - cloud.layer.x)) / layer_soft() - 4.0 * far;
    const float base = cloud.centre.y - cloud.half_size.y;
    // Above the layer's top there is no cloud, however strong the place: the
    // walk from the eye never goes there, but the walks towards the light
    // do, and would find the strongest clouds going on up for ever and
    // shading themselves.
    if (place.y > cloud.centre.y + cloud.half_size.y) {
        return -1.0;
    }
    const float up = saturate((place.y - base) / (2.0 * cloud.half_size.y));
    return strength - up * up;
}

// How far outside the smooth shape there can still be cloud.
float spare() {
    return layered() ? LAYER_SPARE : 0.0;
}

// How far inside the cloud, or the layer's clouds, a place is.
float inside_at(float3 place, Blob blobs[BLOBS]) {
    if (layered()) {
        return inside_layer(place);
    }
    return inside_heap(place, blobs);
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
    // Each cloud takes its noise from another part of the block, and a
    // layer's noise drifts with its clouds.
    float3 shifted = place + cloud.shape.x * float3(137.0, 59.0, 211.0);
    if (layered()) {
        shifted.xz -= cloud.layer.zw * frame.time.x;
    }
    const float4 held = noise.SampleLevel(shifted / BILLOW_REPEAT, 0.0);
    // The soft noise makes the outline irregular. On one cloud it only takes
    // away; on a layer it gives as much as it takes, so that the share of
    // sky covered stays what was asked for.
    inside -= 0.3 * (held.r - (layered() ? 0.5 : 0.0));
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
        const float inside = inside_at(there, blobs);
        if (inside > -spare()) {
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

// How long the step of the walk is that begins `gone` metres along the line
// of sight, when `left` steps are still allowed and the way ends at `leaves`.
// `plain` is the length a step has where nothing calls for a longer one.
//
// Only so many steps are allowed, and they could all be spent before the walk
// comes to the far clouds, which would then be missing from the picture. So a
// step is never shorter than it must be for the steps that are left to cover
// what is left of the way: the last one always arrives.
float step_at(float gone, float leaves, int left, float plain) {
    if (!layered()) {
        // One cloud is all about as far away, so its steps are all one
        // length, and what is left of the way is shared out evenly.
        return max(plain, (leaves - gone) / float(left));
    }
    // A layer runs from overhead to tens of kilometres off, and its steps
    // lengthen as they go: each is the same share of how far off it is, as a
    // pixel covers more of a cloud the further off the cloud is. Near the eye
    // that share would be nothing, so the steps there are as far off as
    // `begins`, where the share comes to a plain step.
    const float begins = plain / cloud.walk.x;
    const float at = max(gone, begins);
    // Steps that each go on by the same share multiply how far off the walk
    // is by the same number each time, so to be `leaves` off after `left` of
    // them that number is the `left`th root of how many times further that
    // is. Shared out evenly instead, sixty kilometres would make the steps
    // through the nearest clouds hundreds of metres long.
    const float needed = pow(max(leaves / at, 1.0), 1.0 / float(left)) - 1.0;
    return at * max(cloud.walk.x, needed);
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // Which way this pixel looks. The frame's way back from the screen gives
    // places measured from the camera, and a depth of 0 is infinitely far
    // off, so what it gives for one is the direction itself: its w is 0 and
    // is not divided by. The direction was once found by bringing back a
    // place 20 cm ahead in the world and taking the eye from it, and high up
    // those two numbers were too alike for 32 bits to tell apart: the clouds
    // shook (gfx::from_screen_about, issue #381).
    const float3 along = normalize(mul(frame.from_screen, float4(input.screen, 0.0, 1.0)).xyz);
    const float3 eye = frame.eye.xyz;

    // Where the line of sight enters and leaves the cloud's box (the "slab
    // method": for each of the three pairs of faces, where it crosses the
    // nearer and the further, and the box is the stretch inside all three).
    //
    // A layer's box is the layer's height and, across, as far as it is drawn
    // each way from the eye.
    float3 middle_of_box = cloud.centre.xyz;
    float3 half_box = cloud.half_size.xyz;
    if (layered()) {
        middle_of_box.xz = eye.xz;
        half_box.xz = float2(cloud.walk.y);
    }
    const float3 each = 1.0 / along;
    const float3 to_one = (middle_of_box - half_box - eye) * each;
    const float3 to_other = (middle_of_box + half_box - eye) * each;
    const float3 nearer = min(to_one, to_other);
    const float3 further = max(to_one, to_other);
    const float enters = max(max(nearer.x, nearer.y), max(nearer.z, 0.0));
    float leaves = min(min(further.x, further.y), further.z);
    if (layered()) {
        // No further than the layer is drawn, measured over the ground.
        leaves = min(leaves, cloud.walk.y / max(length(along.xz), 0.0001));
    }

    // The walk stops at what the scene drew. The depths count down from 1 at
    // the camera to 0 at the far distance (docs/notes/vulkan.md), so 0 is a
    // pixel where nothing was drawn.
    //
    // The pass may be drawing to a picture smaller than the scene's (drawn
    // apart at half size), so the depth is looked up by where the pixel is
    // across the picture and not by the pixel's own number.
    uint depths_wide, depths_high;
    depths.GetDimensions(depths_wide, depths_high);
    const int2 depths_size = int2(int(depths_wide), int(depths_high));
    const float depth = depths.Load(int3(depth_pixel(input.screen * 0.5 + 0.5, depths_size), 0)).r;
    if (depth > 0.0) {
        // Where the scene's surface is, from the camera: its length is how
        // far off it is.
        const float4 surface = mul(frame.from_screen, float4(input.screen, depth, 1.0));
        leaves = min(leaves, length(surface.xyz / surface.w));
    }
    // No cloud on this line of sight: a veil that adds nothing and lets
    // everything through leaves the pixel as it was. A layer asked for no
    // cover is a clear sky, and is not walked through at all: the noise that
    // roughens the clouds' outlines could otherwise lift a thin cloud out of
    // the one place in the sky most given to it.
    if (leaves <= enters || (layered() && cloud.layer.x <= 0.0)) {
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
    // a pixel covers more of the cloud than that (step_at).
    // The first step is the length the steps have where the walk begins:
    // it is what the walk's start is moved by from pixel to pixel, and a
    // start moved by less than a whole step leaves the steps showing as
    // ripples on the cloud.
    const int steps = int(cloud.shape.y);
    const float shortest = cloud.half_size.y / 25.0;
    const float plain = layered() ? shortest : max(shortest, 0.003 * enters);
    float step = step_at(enters, leaves, steps, plain);
    // How many metres of clear air one "how far inside" below nothing is
    // worth at least. Outside the heap, the smallest blob's radius. In a
    // layer, the map's ranks rise by at most 3.5 in the width of a small
    // cloud (measured), and the height's share by at most 2 in the height
    // of the layer.
    const float smallest = layered()
        ? min(layer_soft() * cloud.layer.y / 4.0, cloud.half_size.y)
        : 0.55 * cloud.half_size.y;
    // And how far below nothing the air is clear from.
    const float clear_below = layered() ? LAYER_SPARE : JOINED;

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
    for (int i = 0; i < steps && gone < leaves && through > 0.01; ++i) {
        // While plain steps would cover what is left of the way, this is a
        // plain step. When they would not, the walk is coarser, which is
        // better than a cloud that is missing.
        step = step_at(gone, leaves, steps - i, plain);
        const float from = max(gone, enters);
        // Not less than nothing: the first stretch begins up to a step before
        // the box, and a step worked out from there can be a little shorter
        // than the one the start was moved by, and end before the box does
        // begin. A length below nothing would add light where it should take
        // it away.
        const float length = max(min(gone + step, leaves) - from, 0.0);
        const float middle = from + 0.5 * length;
        const float3 place = eye + along * middle;
        const float inside = inside_at(place, blobs);
        if (inside <= -spare()) {
            // Outside every blob, where there is no cloud: stride as far
            // as the nearest blob's surface can be, and a step at least.
            // A stride is a whole number of steps, so that the steps stay
            // where the pixel's own start put them. A stride of any length
            // would land every pixel the same way short of the cloud, and
            // the steps would show on it as evenly spaced ripples.
            const float stride = (-inside - clear_below) * smallest - 0.5 * step;
            gone += step * max(1.0, floor(stride / step));
            continue;
        }
        const float thickness = thickness_at(place, inside, true);
        if (thickness <= 0.0) {
            gone += step;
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
        gone += step;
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
