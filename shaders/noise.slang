// Smooth noise over a flat place, for shaders that roughen a surface: the
// sea's ripples (sea.slang) and the ground's small bumps (ground.slang). Read
// in with #include.

// A number from 0 to 1 for a point with whole numbers, the same every time
// and nothing alike for neighbours: the randomness the noise is made of. The
// steps are those of airship.terrain's `scrambled`, for the same reason.
float scrambled(int2 at) {
    uint h = uint(at.x) * 0x9E3779B1u ^ uint(at.y) * 0x85EBCA77u;
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return float(h >> 8) * (1.0 / 16777216.0);
}

// Smooth noise at a place, and which way and how steeply it climbs there: in
// x its height, from 0 to 1, and in y and z its slope to the east and to the
// south. The noise has a random height at every whole-numbered point and is
// blended between them with a curve that starts and ends flat; the slope is
// that blend's own, worked out by the rules of calculus and not by reading
// the noise twice.
float3 noise_with_slope(float2 at) {
    const float2 corner = floor(at);
    const float2 within = at - corner;
    const int2 whole = int2(corner);
    const float here = scrambled(whole);
    const float east = scrambled(whole + int2(1, 0));
    const float south = scrambled(whole + int2(0, 1));
    const float both = scrambled(whole + int2(1, 1));
    // The blend, 6t^5 - 15t^4 + 10t^3, and its own slope, 30t^2 (t - 1)^2.
    const float2 blend = within * within * within * (within * (within * 6.0 - 15.0) + 10.0);
    const float2 steepness = 30.0 * within * within * (within * (within - 2.0) + 1.0);
    const float twist = here - east - south + both;
    const float height =
        here + (east - here) * blend.x + (south - here) * blend.y + twist * blend.x * blend.y;
    return float3(height, steepness * float2((east - here) + twist * blend.y,
                                             (south - here) + twist * blend.x));
}

// The slope alone.
float2 noise_slope(float2 at) {
    return noise_with_slope(at).yz;
}

// The mean of the square of noise_slope's length, found by trying four
// hundred thousand places: what a slope is divided by the root of, so that a
// shader can say how steep its bumps are and not how steep the noise is.
static const float NOISE_SLOPE_SQUARED = 0.374;
