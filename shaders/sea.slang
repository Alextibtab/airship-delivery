// Draws the sea: one surface at one height that reaches the horizon
// whichever way the camera looks, lit like everything else
// (docs/notes/sea.md).
//
// It is drawn in the scene's pass, after the scene, with the same frame
// values, and tested against the scene's depths like any mesh: an island
// hides the sea behind it and the sea hides what is under it.
//
// Two things tilt the way it faces from place to place and from moment to
// moment: the sea's waves, which are the trains the game itself keeps
// (wave_slope, below), and ripples on top of them, which break the sun's
// highlight into glitter (ripple_slope). The waves can move the surface as
// well as tilt it (wave_move, and the fan of triangles in vertex_main); the
// ripples never do.

// The frame's values, and the values sent with a draw (DrawConstants), which
// the sea is sent as a mesh is: its colour, how rough it is, and in the
// matrix how high it lies. It has no mesh, so the corners that file
// describes are not read. Two of a mesh's numbers mean something else for
// the sea (gfx::SeaSurface::constants_for): the third and fourth of
// `material` are how steep its ripples are and how many metres long the
// largest is, the first two of `emissive` are how fast the largest drifts
// east and south, in metres a second, the third is 1 for a sea whose waves
// move its surface, and the fourth is how many rows of pixels the picture
// has.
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
    // How far east and south the waves have carried this bit of water from
    // where it rests on a calm sea. Taken from the pixel's place, it gives
    // the place the bit rests at, which is what the waves' sums are asked
    // about. Nothing, on a sea that is not moved.
    float2 slid;
};

// The most trains of waves a frame can hold (gfx::most_sea_waves), and a
// whole turn in radians.
static const int MOST_SEA_WAVES = 16;
static const float TURN = 6.28318530718;

// How the moved sea's fan is cut (gfx::SeaSurface has the same two numbers):
// how many spokes go round, and how many rings go out.
static const uint SPOKES = 192u;
static const uint RINGS = 320u;

// How far the patch of sea a pixel stands for spreads to either side of the
// pixel's middle, in pixels (wave_slope).
static const float PATCH_SPREAD = 1.0;

// How far the waves have carried the bit of water that rests at a place:
// east, up and south, in metres. The same sum as the game's own
// (sim::carried): each train takes the bit round a circle as it passes, back
// and down in a trough, forward and up on a crest.
//
// Not every train moves the surface everywhere. Two things decide how much
// of one is left in, and what is left out by either is not lost: the way the
// surface faces is still worked out for every train at every pixel
// (wave_slope), so a train left out here is seen as light and shade, or as
// roughness, on a surface it does not move.
//
// The first is the fan's own corners, `spacing` apart at this place. They
// can only show a wave that is several of them long: a shorter one, moved
// all the same, would come out as a different wrong shape every time the
// camera moved and the corners with it. So a train is moved in full where
// it is more than ten corners long and not at all where it is under three.
//
// The second is the pixels. Far off and looked along, one pixel covers a
// long sliver of sea, and a wave moved inside that sliver could only be seen
// as flicker. This is the fragment shader's own question (how far through
// its cycle does the train go across the patch one pixel shows?) with its
// own answer (wave_slope), so that a train stops moving the surface just
// where it stops being drawn on it. A vertex shader has no neighbouring
// pixels to measure the patch by, so it is worked out: `towards` is the way
// from under the camera to the place, along the sea, `height` how high the
// camera is over the sea, and `pixel` the angle one pixel sees, in radians.
// A pixel that far off shows that angle times the distance from side to
// side, and from near to far as much again times the distance over the
// height, which is what looking along a surface does. `share` is how much of
// every train is wanted here, from 0 to 1: it makes each train's circles
// smaller, as the fades here do, and is not a number to multiply the answer
// by (see the lift, below).
float3 wave_move(float2 rest, float spacing, float2 towards, float height, float pixel,
                 float share) {
    float3 moved = float3(0.0, 0.0, 0.0);
    const float2 from = rest - frame.sea_waves_around.xy;
    const float along_sea = length(towards);
    const float2 outward = along_sea > 1e-4 ? towards / along_sea : float2(1.0, 0.0);
    const float2 sideways = float2(-outward.y, outward.x);
    const int trains = min(int(frame.sea_waves_around.z), MOST_SEA_WAVES);
    // A camera lower than the crests does not look along a flat sea: what
    // it sees ahead is the faces of the waves, as if from their own height.
    // Without this a camera at the water's level would be told every pixel
    // shows the sea all the way to the horizon, and nothing would move.
    float tallest = 0.0;
    for (int train = 0; train < trains; ++train) {
        tallest += abs(frame.sea_waves[2 * train].w);
    }
    const float over = max(max(height, tallest), 1e-3);
    const float away = sqrt(along_sea * along_sea + over * over);
    const float wide = pixel * away;
    const float deep = wide * away / over;
    for (int train = 0; train < trains; ++train) {
        const float4 shape = frame.sea_waves[2 * train];
        const float2 along = shape.xy;
        const float tightness = shape.z;
        const float across = tightness * dot(along, sideways) * wide;
        const float down = tightness * dot(along, outward) * deep;
        const float shown = share * (1.0 - smoothstep(0.6, 2.0, tightness * spacing)) *
                            exp(-0.5 * PATCH_SPREAD * PATCH_SPREAD * (across * across + down * down));
        if (shown > 1e-3) {
            const float rise = shown * shape.w;
            const float angle = frame.sea_waves[2 * train + 1].x + tightness * dot(along, from);
            moved.xz -= along * rise * sin(angle);
            // The last term lifts the circle's middle, so that the surface
            // averages the sea's own level (docs/notes/waves.md). The lift
            // goes by the square of the circle's size, so a train shown by
            // half is lifted a quarter as much, and not half.
            moved.y += rise * cos(angle) + 0.5 * tightness * rise * rise;
        }
    }
    return moved;
}

// The sea has no mesh: no list of places is kept for its corners. Each is
// worked out here from its number alone (SV_VertexID: 0, 1, 2 and so on, as
// display.slang's are).
//
// A sea that is not moved is four triangles that meet at the place on the
// sea under the camera, each reaching out between two of the four ways along
// the ground, and each of those two corners endlessly far away. Together
// they cover the whole surface, so the sea ends exactly at the horizon and
// needs no size.
//
// A sea that is moved needs corners to move, and it needs them where the
// camera is. So it is a fan round the same place: spokes going out all
// round, crossed by rings, each ring a little further out than the last by
// the same share, so that the triangles between them are small under the
// camera and grow with distance as what they show shrinks on the screen. The
// last ring is endlessly far away, like the four triangles' corners, so this
// sea ends at the horizon too. Each corner is put where the waves have
// carried the bit of water that rests there (wave_move).
//
// The fan goes where the camera goes, and so its corners slide over the
// water. That is why wave_move leaves out what the corners are too far apart
// to show: what is left looks the same whichever corners happen to show it.
//
// Both are wound so that the side seen from above is a triangle's front,
// which is how the fragment shader knows the top of the water from the
// underside.
[shader("vertex")]
Corner vertex_main(uint corner : SV_VertexID) {
    // On a sea at height 0: the model matrix then lifts it to where it lies,
    // as it places a mesh. Lifting moves a place and leaves a direction as it
    // was, which is what the 1 and the 0 do.
    float4 on_sea = float4(frame.eye.x, 0.0, frame.eye.z, 1.0);
    float2 slid = float2(0.0, 0.0);
    if (draw.emissive.z > 0.5) {
        const float height = abs(frame.eye.y - mul(draw.model, float4(0.0, 0.0, 0.0, 1.0)).y);
        // The first ring is a fiftieth of the camera's height out, and never
        // under a quarter of a metre: from high up, corners a hand apart
        // under the camera would be thousands to a pixel.
        const float first = max(0.25, 0.02 * height);
        // The angle one pixel sees. The second row of the camera's matrix
        // is what turns a place into how far up the picture it is, from -1
        // to 1: its length is how many of those a thing one metre tall and
        // one metre off covers, and the picture's rows share them out
        // (gfx::SeaSurface::draw sends how many rows there are).
        const float pixel = 2.0 / (length(frame.view_projection[1].xyz) * max(draw.emissive.w, 1.0));
        // The fan's corners are numbered ring by ring from the middle, and
        // round each ring spoke by spoke. Which three make each triangle is
        // a list the program made once (gfx::SeaSurface::fan), so that a
        // corner six triangles share is worked out here once and not six
        // times.
        const uint ring = corner / SPOKES;
        const uint spoke = corner % SPOKES;
        const float turned = TURN * float(spoke) / float(SPOKES);
        const float2 way = float2(cos(turned), sin(turned));
        if (ring == RINGS) {
            on_sea = float4(way.x, 0.0, way.y, 0.0);
        } else if (ring > 0u) {
            // Each ring after the first is further out by the share that
            // makes the triangles as long as they are wide. From a deck 3 m
            // up that puts the last of them 7 km off.
            const float wider = TURN / float(SPOKES);
            const float out_by = first * pow(1.0 + wider, float(ring) - 1.0);
            const float2 rest = frame.eye.xz + way * out_by;
            // The first ring's triangles reach all the way in to the middle.
            const float spacing = ring == 1u ? first : out_by * wider;
            // The last rings before the endless one are moved less and less,
            // so that the surface is back at its own level where it meets
            // the flat sea beyond.
            const float flatter =
                1.0 - smoothstep(float(RINGS) - 33.0, float(RINGS) - 1.0, float(ring));
            const float3 moved = wave_move(rest, spacing, way * out_by, height, pixel, flatter);
            on_sea = float4(rest.x + moved.x, moved.y, rest.y + moved.z, 1.0);
            slid = moved.xz;
        } else {
            const float3 moved =
                wave_move(frame.eye.xz, first, float2(0.0, 0.0), height, pixel, 1.0);
            on_sea = float4(frame.eye.x + moved.x, moved.y, frame.eye.z + moved.z, 1.0);
            slid = moved.xz;
        }
    } else {
        // The four ways are not the compass's but the camera's own: half
        // way between ahead and right, between right and behind, and so on.
        // A way straight across the view is one the camera can neither see
        // nor call behind it, and a corner endlessly far that way is one
        // GPUs get wrong: with the compass's four ways, a camera facing due
        // north and looking a little down had the west half of its sea
        // drawn flat and in the wrong place. Set like this, no way is ever
        // across the view, whichever way the camera turns. (The last row of
        // the camera's matrix is the way it faces: it is what gives a place
        // its distance ahead.)
        const float2 facing = frame.view_projection[3].xz;
        const float2 ahead = dot(facing, facing) > 1e-8 ? normalize(facing) : float2(0.0, -1.0);
        const float2 right = float2(-ahead.y, ahead.x);
        const float2 ways[4] = { ahead + right, right - ahead, -ahead - right, ahead - right };
        const uint triangle = corner / 3u;
        const uint which = corner % 3u;
        if (which != 0u) {
            // The second corner is the way after the third's, going round.
            const float2 way = ways[(triangle + 2u - which) % 4u];
            on_sea = float4(way.x, 0.0, way.y, 0.0);
        }
    }
    Corner output;
    output.world = mul(draw.model, on_sea);
    output.position = mul(frame.view_projection, output.world);
    output.slid = slid;
    return output;
}

// The ripples are made of smooth noise (noise.slang).
#include "noise.slang"

// How many sizes of ripple are laid over each other, each half the length
// of the one before.
static const int RIPPLE_SIZES = 5;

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

// ---- The shore ----------------------------------------------------------
//
// The sea is told how high the ground is under and beside it
// (gfx::SeaBed): patches of heights in one picture, and for each patch the
// sums that take a place in the world to its place in the picture
// (FrameConstants::sea_bed_patches). From the depth come the sand seen
// through shallow water, and foam.

// What the picture holds where there is no ground (gfx::no_sea_bed).
static const float NO_GROUND = -1000.0;

// How high the ground under a place is, in metres, or NO_GROUND where no
// patch has any.
float ground_under(float2 place) {
    float height = NO_GROUND;
    const uint patches = uint(frame.sea_bed.x);
    for (uint patch = 0u; patch < patches; ++patch) {
        const float4 across = frame.sea_bed_patches[3u * patch];
        const float4 down = frame.sea_bed_patches[3u * patch + 1u];
        const float2 on_patch =
            float2(dot(across.xy, place) + across.z, dot(down.xy, place) + down.z);
        if (all(on_patch >= 0.0) && all(on_patch <= 1.0)) {
            const float4 in_picture = frame.sea_bed_patches[3u * patch + 2u];
            // SampleLevel, and not Sample: the picture has one size, and
            // inside a branch the GPU cannot work out which size to read.
            height = max(height,
                         ground_heights.SampleLevel(in_picture.xy + on_patch * in_picture.zw, 0.0).r);
        }
    }
    return height;
}

// Wet sand, and how much of each colour a metre of water takes from light
// that goes down to the sand and back: red first, which is why shallows are
// green and then blue. Not measured; chosen to look like a clear sea.
static const float3 SAND_UNDER = float3(0.30, 0.25, 0.17);
static const float3 WATER_TAKES = float3(0.90, 0.20, 0.14);

// The light sand under this much water adds to the water's own colour.
float3 sand_through(float depth) {
    return SAND_UNDER * exp(-max(depth, 0.0) * WATER_TAKES);
}

static const float3 FOAM = float3(0.85, 0.87, 0.88);
// Foam lies at the water's edge out to this depth, in metres.
static const float EDGE_FOAM_TO = 0.4;
// Lines of foam come in over the shallows from this depth, one for every
// SURF_APART metres of depth, and SURF_RATE of them reach the edge a second.
static const float SURF_FROM = 1.8;
static const float SURF_APART = 0.6;
static const float SURF_RATE = 0.2;
// A line is not drawn where the bed is so nearly level that the next line
// would be more than this many metres away: on a flat the lines would be
// rings round every shoal, like the heights on a map.
static const float SURF_WIDEST = 14.0;
// How far the lines are pushed out of step with the depth, in lines, by
// noise SURF_WANDERS metres across: a line then follows the shore loosely
// and not one depth exactly.
static const float SURF_WANDER = 0.7;
static const float SURF_WANDERS = 40.0;
// The lines and the edge are broken into patches about this many metres
// across.
static const float FOAM_PATCH = 6.0;
// The share of a line's spacing that is foam, taken over the whole spacing:
// what a line is drawn as where lines are too close on screen to tell
// apart.
static const float SURF_COVERS = 0.27;

// How much of the water at a place is covered by foam, from 0 to 1, over
// ground `depth` metres down.
float foam_over(float2 place, float depth) {
    // Noise breaks it up, so that neither the edge nor a line is one even
    // band. It drifts slowly, or the gaps would stand still while the lines
    // pass. Where a pixel covers more than a patch, the noise is its mean.
    const float pixel = max(length(ddx(place)), length(ddy(place)));
    const float seen = 1.0 - smoothstep(0.25, 1.0, pixel / FOAM_PATCH);
    const float2 drift = float2(0.021, 0.013) * frame.time.x;
    const float patchy =
        lerp(0.5, 0.65 * noise_with_slope(place / FOAM_PATCH + drift).x +
                      0.35 * noise_with_slope(place * (2.7 / FOAM_PATCH) - drift).x,
             seen);

    // The edge: all foam where the water is a few centimetres deep, none by
    // EDGE_FOAM_TO, give or take the noise. Ground that stands out of the
    // water has none: the ground's own mesh hides the sea there, except far
    // off where a coarser mesh is drawn, and that must not turn white.
    const float edge = smoothstep(-0.3, 0.0, depth) *
                       (1.0 - smoothstep(0.0, EDGE_FOAM_TO * (0.4 + 1.2 * patchy), depth));

    // The lines: a count that goes up with depth and with time, so a place
    // of one count moves to shallower water as time passes. Each whole
    // number is a line's front, sharp on the shore's side, with foam
    // trailing off behind it.
    const float wander = SURF_WANDER * noise_with_slope(place / SURF_WANDERS).x;
    const float count = depth / SURF_APART + frame.time.x * SURF_RATE + wander;
    // How much of a line's spacing one pixel covers (fwidth: how much a
    // value changes from this pixel to its neighbours).
    const float covered = fwidth(depth) / SURF_APART;
    // How far apart the lines are along the sea here, from how many of
    // them a pixel covers and how long the pixel is.
    const float apart = pixel / max(covered, 1e-6);
    const float sloping = 1.0 - smoothstep(0.5 * SURF_WIDEST, SURF_WIDEST, apart);
    const float along = frac(count);
    const float line =
        smoothstep(0.0, max(covered, 0.04), along) * (1.0 - smoothstep(0.1, 0.5, along));
    const float lines = lerp(line, SURF_COVERS, smoothstep(0.35, 1.0, covered));
    const float gaps = smoothstep(0.42, 0.66, patchy);
    const float shallow = smoothstep(-0.3, 0.0, depth) *
                          (1.0 - smoothstep(0.25 * SURF_FROM, SURF_FROM, depth));

    return saturate(max(edge, lines * gaps * shallow * sloping));
}

// ---- Splashes -----------------------------------------------------------
//
// Where something has just fallen in (gfx::SeaSplash): froth where it went
// in, a ring of foam going outwards from there, and ripples following the
// ring. All of it is worked out from how old the splash is, so nothing is
// kept from one frame to the next.

static const int MOST_SEA_SPLASHES = 8;
// How long one is drawn for, in seconds: as gfx::sea_splash_lasts.
static const float SPLASH_LASTS = 6.0;
// How fast the ring goes outwards, in metres a second.
static const float RING_SPEED = 2.4;

// What the splashes do at a place: in x and y the slope their ripples give
// the surface, to the east and to the south, and in z how much of the place
// is foam. `pixel` is how many metres of sea a pixel covers there.
float3 splashes_at(float2 place, float pixel) {
    float3 sum = float3(0.0, 0.0, 0.0);
    const int count = min(int(frame.sea_waves_around.w + 0.5), MOST_SEA_SPLASHES);
    for (int which = 0; which < count; ++which) {
        const float4 splash = frame.sea_splashes[which];
        const float age = splash.z;
        const float size = max(splash.w, 0.05);
        const float2 from = place - splash.xy;
        const float away = length(from);
        // How far out the ring has got.
        const float out_to = 0.6 * size + RING_SPEED * age;
        if (away > out_to + 2.0 * size + 2.0 * pixel) {
            continue;
        }
        const float left = saturate(1.0 - age / SPLASH_LASTS);
        const float fade = left * left;
        // Noise breaks the foam up, in patches a third of the splash's size,
        // and its mean stands in where a pixel covers more than a patch.
        const float patch = 0.35 * size;
        const float patchy = lerp(0.5, noise_with_slope(place / patch + splash.xy).x,
                                  1.0 - smoothstep(0.25, 1.0, pixel / patch));
        // And noise that changes with the way from the middle and not with
        // the distance: it makes the froth reach further out one way than
        // another, and the ring not quite a circle.
        const float lobed = noise_with_slope(3.0 * from / max(away, 1e-4) + splash.yx).x - 0.5;

        // The ripples: a few crests behind the ring, each lower than the
        // one in front of it. `behind` is how many crests back a place is.
        // The height is rise * cos(TURN * behind), and `behind` falls by one
        // in `apart` metres going outwards, which gives the slope outwards.
        const float apart = 0.8 * size;
        const float front = out_to * (1.0 + 0.12 * lobed);
        const float behind = (front - away) / apart;
        const float train = saturate(4.0 * behind) * exp(-0.8 * max(behind, 0.0));
        const float seen = 1.0 - smoothstep(0.25, 0.6, pixel / apart);
        const float rise = 0.06 * size * fade * train * seen;
        const float steep = rise * (TURN / apart) * sin(TURN * behind);
        sum.xy += steep * from / max(away, 1e-4);

        // The froth: a disc that spreads in the first moments, then breaks
        // into patches and is gone.
        const float froth_to = size * (0.5 + 1.2 * saturate(age / 0.7)) * (1.0 + 0.7 * lobed);
        // Whole in the middle for the first half second, and ragged at
        // its edge from the start.
        const float breaking =
            saturate((age - 0.6) / 1.8 + 0.6 * smoothstep(0.3 * froth_to, froth_to, away));
        const float holes =
            lerp(1.0, smoothstep(0.25 + 0.3 * breaking, 0.45 + 0.35 * breaking, patchy), breaking);
        const float froth = (1.0 - smoothstep(0.45 * froth_to, froth_to, away)) *
                            (1.0 - smoothstep(0.8, 3.5, age)) * holes;

        // The ring: a thin band of foam at the front. Where it is thinner
        // than a pixel it is drawn a pixel wide and that much fainter.
        const float wide = 0.12 * size + 0.04 * age;
        const float drawn = max(wide, pixel);
        const float off = (away - front) / drawn;
        const float ring = exp(-off * off) * (wide / drawn) * 0.85 *
                           (1.0 - smoothstep(0.5, 4.0, age)) * smoothstep(0.2, 0.6, patchy);

        sum.z = max(sum.z, max(froth, ring));
    }
    sum.z = saturate(sum.z);
    return sum;
}

// No further away than this is the sea lit as being, in metres: a pixel on
// the horizon is endlessly far away, and sums with endless numbers in them
// give answers that are not numbers. Ten thousand kilometres is beyond
// anything the air or the shadows tell apart.
static const float FARTHEST = 1e7;

[shader("fragment")]
float4 fragment_main(Corner input, bool from_above : SV_IsFrontFace) : SV_Target {
    // The way from the place to the eye, times the place's fourth number:
    // which leaves the direction as it is, and is still a direction where
    // the fourth number is 0 and the place itself cannot be written.
    const float3 to_eye = frame.eye.xyz * input.world.w - input.world.xyz;
    const float3 towards_eye = normalize(to_eye);
    const float away = min(length(to_eye) / max(input.world.w, 1e-30), FARTHEST);
    const float3 place = frame.eye.xyz - towards_eye * away;

    // It lies level, give or take its waves, so it faces straight up; seen
    // from underneath, straight down. Which of the two this is the GPU says
    // (SV_IsFrontFace: whether the triangle's corners go round the way that
    // was called its front, which the vertex shader made the top). Asking
    // whether the eye is higher than the place would do for a flat sea and
    // not for this one: a crest ahead of a camera low in a trough is above
    // the eye, and is still seen from on top. Shadows are read for the
    // surface as it lies.
    const float3 lies = float3(0.0, from_above ? 1.0 : -1.0, 0.0);
    // Where this bit of water rests on a calm sea: what the waves and the
    // ripples are asked about, so that both ride with the water they are on.
    const float2 rest = place.xz - input.slid;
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
    const bool splashing = frame.sea_waves_around.w > 0.5;
    // How much of the place is a splash's foam.
    float splashed = 0.0;
    if (waves || ripples || splashing) {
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
            slope += wave_slope(rest, right, below, left_out);
            unseen += left_out;
        }
        if (ripples) {
            float left_out;
            slope += ripple_slope(rest, draw.material.z, max(draw.material.w, 1e-3),
                                  draw.emissive.xy, pixel, left_out);
            unseen += left_out;
        }
        if (splashing) {
            const float3 splash = splashes_at(place.xz, pixel);
            slope += splash.xy;
            splashed = splash.z;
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
    // The shore: over ground the sea has been told of, the sand shows
    // through shallow water and foam lies where it is shallowest. Not from
    // underneath, where the surface is seen against the sky.
    float3 water = draw.colour.rgb;
    if (frame.sea_bed.x > 0.5 && from_above) {
        const float depth = place.y - ground_under(place.xz);
        water += sand_through(depth);
        const float foam = draw.colour.a * foam_over(place.xz, depth);
        water = lerp(water, FOAM, foam);
        // Foam is matt: no glint of the sun in it and no sky.
        roughness = lerp(roughness, 1.0, foam);
        kept *= 1.0 - foam;
    }
    // A splash's foam, the same way.
    if (splashed > 0.0 && from_above) {
        water = lerp(water, FOAM, splashed);
        roughness = lerp(roughness, 1.0, splashed);
        kept *= 1.0 - splashed;
    }
    float3 lit = light_from(place, water, 0.0, roughness, water_head_on, normal, shiny,
                            towards_eye, kept, sunlit);
    // As mesh.slang, for the debug panel's colouring by the sun's maps.
    if (frame.time.w > 0.5) {
        lit *= stretch;
    }
    return float4(through_air(lit, place), 1.0);
}
