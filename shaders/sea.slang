// Draws the sea: one flat surface at one height that reaches the horizon
// whichever way the camera looks, lit like everything else
// (docs/notes/sea.md).
//
// It is drawn in the scene's pass, after the scene, with the same frame
// values, and tested against the scene's depths like any mesh: an island
// hides the sea behind it and the sea hides what is under it.
//
// The surface does not move, but it is not smooth. Two things tilt the way
// it faces from place to place and from moment to moment: the sea's waves,
// which are the trains the game itself keeps (wave_slope, below), and
// ripples on top of them, which break the sun's highlight into glitter
// (ripple_slope).

// The frame's values, and the values sent with a draw (DrawConstants), which
// the sea is sent as a mesh is: its colour, how rough it is, and in the
// matrix how high it lies. It has no mesh, so the corners that file
// describes are not read. Two of a mesh's numbers mean something else for
// the sea (gfx::SeaSurface::constants_for): the third and fourth of
// `material` are how steep its ripples are and how many metres long the
// largest is, and the first two of `emissive` are how fast the largest
// drifts east and south, in metres a second.
#include "mesh-inputs.slang"
#include "lighting.slang"

struct Corner {
    float4 position : SV_Position;
    // Where the place is in the world, as four numbers still to be divided by
    // their last, like a position on the screen. A place a real distance away
    // has 1 there. A place endlessly far away along some direction has that
    // direction and 0: it cannot be written as three numbers, but written
    // this way the GPU's sums treat it like any other corner. Blended across
    // a triangle and then divided, the four give each pixel's own place.
    float4 world;
};

// The sea has no mesh. Its corners are worked out here from their numbers
// alone (SV_VertexID: 0, 1, 2 and so on, as display.slang's are): four
// triangles that meet at the place on the sea under the camera, each
// reaching out between two of the four ways along the ground, and each of
// those two corners endlessly far away. Together they cover the whole
// surface, so the sea ends exactly at the horizon and needs no size.
//
// The four ways are not the compass's but the camera's own: half way between
// ahead and right, between right and behind, and so on. A way straight
// across the view is one the camera can neither see nor call behind it, and
// a corner endlessly far that way is one GPUs get wrong: with the compass's
// four ways, a camera facing due north and looking a little down had the
// west half of its sea drawn flat and in the wrong place. Set like this, no
// way is ever across the view, whichever way the camera turns.
[shader("vertex")]
Corner vertex_main(uint corner : SV_VertexID) {
    // The last row of the camera's matrix is the way the camera faces: it is
    // what gives a place its distance ahead. Looking straight down or up it
    // has no way along the sea, and any will do.
    const float2 facing = frame.view_projection[3].xz;
    const float2 ahead = dot(facing, facing) > 1e-8 ? normalize(facing) : float2(0.0, -1.0);
    const float2 right = float2(-ahead.y, ahead.x);
    const float2 ways[4] = { ahead + right, right - ahead, -ahead - right, ahead - right };
    const uint triangle = corner / 3u;
    const uint which = corner % 3u;
    // On a sea at height 0: the model matrix then lifts it to where it lies,
    // as it places a mesh. Lifting moves a place and leaves a direction as it
    // was, which is what the 1 and the 0 do.
    float4 on_sea = float4(frame.eye.x, 0.0, frame.eye.z, 1.0);
    if (which != 0u) {
        const float2 way = ways[(triangle + which - 1u) % 4u];
        on_sea = float4(way.x, 0.0, way.y, 0.0);
    }
    Corner output;
    output.world = mul(draw.model, on_sea);
    output.position = mul(frame.view_projection, output.world);
    return output;
}

// A number from 0 to 1 for a point with whole numbers, the same every time
// and nothing alike for neighbours: the randomness the ripples are made of.
// The steps are those of airship.terrain's `scrambled`, for the same reason.
float scrambled(int2 at) {
    uint h = uint(at.x) * 0x9E3779B1u ^ uint(at.y) * 0x85EBCA77u;
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return float(h >> 8) * (1.0 / 16777216.0);
}

// Which way, and how steeply, smooth noise climbs at a place: the noise has
// a random height at every whole-numbered point and is blended between them
// with a curve that starts and ends flat, and this is that blend's slope,
// worked out by the rules of calculus and not by reading the noise twice.
float2 noise_slope(float2 at) {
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
    return steepness * float2((east - here) + twist * blend.y, (south - here) + twist * blend.x);
}

// How many sizes of ripple are laid over each other, each half the length
// of the one before.
static const int RIPPLE_SIZES = 5;
// The mean of the square of noise_slope's length, found by trying four
// hundred thousand places: what a size's slope is divided by, so that
// `steep` is how steep the ripples are and not how steep the noise is.
static const float NOISE_SLOPE_SQUARED = 0.374;

// The slope of the rippled surface at a place on the sea: how much it
// climbs to the east and to the south for each metre. `steep` is how steep
// the ripples are all told (the root of the mean of the slope squared),
// `longest` how many metres long the largest is, and `drift` how fast that
// one moves, in metres a second east and south.
//
// Each size is its own noise, turned so that no two line up, moving its own
// way: a little to one side of the drift or the other, and slower the
// smaller it is, as short waves on real water are. All sizes are equally
// steep, which makes the long ones the tall ones.
//
// A ripple shorter than a pixel cannot be drawn: tried, it comes out as
// sparkle that changes with every frame. `pixel` is how many metres of sea
// a pixel covers the long way, and a size is faded out as it nears that. What is faded
// is not lost: `unseen` is given the square of the slope that was left out,
// and the surface is drawn that much rougher instead, which is what ripples
// too small to see do to water.
float2 ripple_slope(float2 place, float steep, float longest, float2 drift, float pixel,
                    out float unseen) {
    unseen = 0.0;
    float2 slope = float2(0.0, 0.0);
    const float each = steep * steep / float(RIPPLE_SIZES);
    float length_of = longest;
    for (int size = 0; size < RIPPLE_SIZES; ++size) {
        // All there while a ripple is eight pixels long or more, and gone
        // by the time it is two: the fewest that can show one at all.
        const float shown = 1.0 - smoothstep(0.125, 0.5, pixel / length_of);
        unseen += each * (1.0 - shown * shown);
        if (shown > 0.0) {
            // Turned by a little under a radian more for each size, and its
            // drift to one side and then the other by a third of that.
            const float turn = 0.9 * float(size);
            const float2 along = float2(cos(turn), sin(turn));
            const float aside = (size % 2 == 0 ? 0.3 : -0.3) * float(size + 1) / float(RIPPLE_SIZES);
            const float2 moving = float2(cos(aside) * drift.x - sin(aside) * drift.y,
                                         sin(aside) * drift.x + cos(aside) * drift.y) *
                                  sqrt(length_of / longest);
            const float2 from = place - moving * frame.time.x;
            const float2 turned = float2(dot(from, along), dot(from, float2(-along.y, along.x)));
            const float2 found = noise_slope(turned / length_of + 17.0 * float(size));
            // Turned back the way it came, and brought to the steepness
            // asked for.
            slope += shown * sqrt(each / NOISE_SLOPE_SQUARED) *
                     (found.x * along + found.y * float2(-along.y, along.x));
        }
        length_of *= 0.5;
    }
    return slope;
}

// As many trains of waves as the frame's values have places for
// (gfx::most_sea_waves).
static const int MOST_SEA_WAVES = 16;
// How far the patch of sea a pixel stands for spreads to either side of the
// pixel's middle, in pixels (wave_slope).
static const float PATCH_SPREAD = 1.0;

// The slope of the sea's waves at a place: how much the surface climbs to
// the east and to the south for each metre.
//
// The waves are a handful of plain trains added up, the very ones the game
// asks about when something falls into the sea (airship.sim's waves;
// docs/notes/waves.md), and the sums here are that file's, so that what is
// seen and what floats agree. Each bit of water goes round a circle as a
// train passes: `rest` is where the bit is on a calm sea. Five sums say how
// where it ends up changes as `rest` moves a little east or south, and the
// surface faces at right angles to both of those moves.
//
// Where a train is in its cycle at `rest` is its angle at a place near the
// camera, worked out by the program in 64-bit numbers, plus the little it
// changes from there to here: the whole sum, a place far out times a few
// radians a metre, less a late hour times a few radians a second, would
// leave a 32-bit number no digits for the part that matters.
//
// A train too short for the pixels to show is faded out and handed to
// `unseen`, as a ripple is (ripple_slope), but by a rule of its own. A pixel
// stands for a patch of sea, and what it ought to show is the patch's
// average. For a ripple that can only be guessed at. For a train it can be
// worked out, since a train is one sine: averaged over a patch, a sine is
// the same sine made smaller, by an amount that depends only on how far
// through its cycle the train goes from one side of the patch to the other.
// `right` and `below` are how far the place on the sea moves from this pixel
// to the next one across and the next one down; along the train's way, times
// its radians a metre, those are that many radians. The patch is taken as
// soft-edged and about two pixels wide (a bell curve one pixel in spread),
// which leaves a train eight pixels long at three quarters of its size, one
// four pixels long at a third, and nothing of one two pixels long, the
// shortest the pixels could show at all.
//
// So what matters is not how long the patch is but how long it is along the
// train's way. Far off a patch is a sliver many times longer than it is
// wide, pointing away from the camera, and a train whose crests lie along
// the sliver is still drawn where one whose crests cross it has long gone.
//
// A train's slope is its steepness times a sine, and the mean of a sine
// squared is a half: that is what a train faded out adds to the roughness.
float2 wave_slope(float2 rest, float2 right, float2 below, out float unseen) {
    unseen = 0.0;
    float east_east = 0.0;
    float east_south = 0.0;
    float south_south = 0.0;
    float up_east = 0.0;
    float up_south = 0.0;
    const float2 from = rest - frame.sea_waves_around.xy;
    const int trains = min(int(frame.sea_waves_around.z), MOST_SEA_WAVES);
    for (int train = 0; train < trains; ++train) {
        const float4 shape = frame.sea_waves[2 * train];
        const float2 along = shape.xy;
        const float tightness = shape.z;
        const float steep = tightness * shape.w;
        const float across = tightness * dot(along, right);
        const float down = tightness * dot(along, below);
        const float shown = exp(-0.5 * PATCH_SPREAD * PATCH_SPREAD * (across * across + down * down));
        unseen += 0.5 * steep * steep * (1.0 - shown * shown);
        if (shown > 1e-3) {
            const float angle = frame.sea_waves[2 * train + 1].x + tightness * dot(along, from);
            const float squeeze = shown * steep * cos(angle);
            const float tilt = shown * steep * sin(angle);
            east_east -= along.x * along.x * squeeze;
            east_south -= along.x * along.y * squeeze;
            south_south -= along.y * along.y * squeeze;
            up_east -= along.x * tilt;
            up_south -= along.y * tilt;
        }
    }
    // Where the water goes as its resting place moves east, and south, and
    // the way that is at right angles to both: the way the surface faces.
    const float3 eastward = float3(1.0 + east_east, up_east, east_south);
    const float3 southward = float3(east_south, up_south, 1.0 + south_south);
    const float3 faces = cross(southward, eastward);
    // A surface that faces a little west climbs to the east. Its upward part
    // is next to nothing only where a sea is steep enough to fold over
    // itself, which the program does not make.
    return -faces.xz / max(faces.y, 1e-3);
}

// No further away than this is the sea lit as being, in metres: a pixel on
// the horizon is endlessly far away, and sums with endless numbers in them
// give answers that are not numbers. Ten thousand kilometres is beyond
// anything the air or the shadows tell apart.
static const float FARTHEST = 1e7;

[shader("fragment")]
float4 fragment_main(Corner input) : SV_Target {
    // The way from the place to the eye, times the place's fourth number:
    // which leaves the direction as it is, and is still a direction where
    // the fourth number is 0 and the place itself cannot be written.
    const float3 to_eye = frame.eye.xyz * input.world.w - input.world.xyz;
    const float3 towards_eye = normalize(to_eye);
    const float away = min(length(to_eye) / max(input.world.w, 1e-30), FARTHEST);
    const float3 place = frame.eye.xyz - towards_eye * away;

    // It lies flat, so it faces straight up; seen from underneath, straight
    // down. Shadows are read for the surface as it lies.
    const float3 lies = float3(0.0, towards_eye.y < 0.0 ? -1.0 : 1.0, 0.0);
    float3 stretch;
    const float sunlit = sun_reaching(place, lies, input.position.xy, stretch);

    // Waves and ripples tilt the way it faces. How much sea a pixel covers is found
    // from how far `place` moves between this pixel and its neighbours to
    // the right and below (ddx and ddy, which the GPU works out for any
    // number in a fragment shader): the two moves span a patch of sea.
    // Looked along, that patch is long and thin: from 60 m up and 1 km out
    // it is under a metre from side to side and 12 m from near to far. The
    // size used is its length the long way. A ripple shorter than that is
    // crossed in under a pixel from one row to the next, and drawn all the
    // same it comes out as thin streaks that jump about as the camera moves
    // up or down, or tilts (the side of a square of the patch's area, which
    // this used first, is far smaller than the long side and let those
    // through).
    //
    // The long way is found as for any patch made by two moves: with a, b
    // and c the first move squared, the second squared and the two
    // multiplied together, the square of the longest reach is
    // (a + b) / 2 + sqrt((a - b)^2 / 4 + c^2). (It is the larger of the two
    // "singular values" of the pair of moves, if the name is wanted.)
    float3 normal = lies;
    float3 shiny = lies;
    float kept = 1.0;
    float roughness = draw.material.y;
    const bool waves = frame.sea_waves_around.z > 0.5;
    const bool ripples = draw.material.z > 0.0;
    if (waves || ripples) {
        const float2 right = ddx(place.xz);
        const float2 below = ddy(place.xz);
        const float across = dot(right, right);
        const float down = dot(below, below);
        const float both = dot(right, below);
        const float pixel =
            sqrt(0.5 * (across + down) + sqrt(0.25 * (across - down) * (across - down) + both * both));
        // The slopes of the two add up, and so does what of each is too
        // small to draw.
        float2 slope = float2(0.0, 0.0);
        float unseen = 0.0;
        if (waves) {
            float left_out;
            slope += wave_slope(place.xz, right, below, left_out);
            unseen += left_out;
        }
        if (ripples) {
            float left_out;
            slope += ripple_slope(place.xz, draw.material.z, max(draw.material.w, 1e-3),
                                  draw.emissive.xy, pixel, left_out);
            unseen += left_out;
        }
        // A surface that climbs to the east leans its face to the west.
        normal = lies.y * normalize(float3(-slope.x, 1.0, -slope.y));
        // Waves and ripples too small to draw make it rougher. A surface's roughness,
        // squared, is the spread of the ways its tiny facets face
        // (lighting.slang), and that spread squared is the mean of the
        // square of the facets' slope: so that is where the two add up.
        const float spread = roughness * roughness;
        roughness = sqrt(sqrt(saturate(spread * spread + unseen)));
        // A tilted face seen from low down can mirror the eye to a place
        // under the sea, where there is nothing: the rules a mesh's bumps
        // follow see to that (lighting.slang, turned_back).
        const float3 level = level_with(lies, towards_eye);
        shiny = turned_back(normal, level, towards_eye);
        kept = reflection_kept(shiny, level, towards_eye, roughness);
    }
    // The colour is that of the water itself: what comes back out of it of
    // the light that goes in. The rest is what any surface that is not metal
    // does, with water's smaller share bounced off the top head-on: the sky
    // mirrored, more the flatter the sea is looked along, and the sun's
    // highlight, as broad as the roughness makes it.
    float3 lit = light_from(place, draw.colour.rgb, 0.0, roughness, water_head_on, normal, shiny,
                            towards_eye, kept, sunlit);
    // As mesh.slang, for the debug panel's colouring by the sun's maps.
    if (frame.time.w > 0.5) {
        lit *= stretch;
    }
    return float4(through_air(lit, place), 1.0);
}
