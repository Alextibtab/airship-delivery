// The shape of a cloud, or of a layer of them (docs/notes/clouds.md): how
// thick the cloud is at any place. Read in by the pass that draws clouds
// (shaders/clouds.slang) and by the one that draws their shadow
// (shaders/cloud-shade.slang), so that a cloud and its shadow are one shape.

#include "frame-inputs.slang"

// The block of noise the cloud's edges are eaten away with
// (shaders/cloud-noise.slang), repeating.
[[vk::binding(0, 1)]] Sampler3D noise;
// Where the clouds of a layer are, seen from above (gfx::CloudCover): each
// place's rank among all the places of the map, from 0 for the clearest to 1,
// repeating.
[[vk::binding(1, 1)]] Sampler2D cover;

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
    // that there is no edge to see. For the clouds' shade alone
    // (cloud-shade.slang): z: how many metres of ground the picture being
    // drawn is across; w: how many metres a pixel of it is.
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
