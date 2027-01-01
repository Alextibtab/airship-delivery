// What every shader that draws meshes is given for the whole frame. It is
// read in by mesh-inputs.slang, for the shaders that colour meshes in or
// draw their depths, and by moved.slang, which is sent other values with
// each draw.

// Values that are the same for every draw in a frame. They live in a small
// buffer that is written once per frame (a "uniform buffer"), and must match
// gfx::FrameConstants in src/gfx/frame.cppm. ConstantBuffer is the shader's
// name for a uniform buffer. The two numbers are the binding and the set:
// binding 0 of set 0, the frame's set.
struct FrameConstants {
    // Takes a position in the world to clip space.
    float4x4 view_projection;
    // The light (gfx::Sun). Each is three numbers; the fourth is padding.
    // One unit long, pointing from the scene towards the sun.
    float4 towards_sun;
    // The sun's light on a surface that faces it squarely.
    float4 sun_colour;
    // Where the camera is, in the world.
    float4 eye;
    // In x, the seconds since what is being shown began, for shaders that
    // move. In y, how many frames have been drawn, and in z, 1 if frames are
    // mixed into the ones before them and 0 if not: for the shadow filter
    // that changes from frame to frame. In w, 1 if what is lit is to be
    // coloured by which of the sun's maps it was read from, for the debug
    // panel (gfx::View::colour_stretches).
    float4 time;
    // The light from the surroundings on a matt surface: nine colours
    // (spherical harmonics), each with one number of padding.
    float4 matt_light[9];
    // In x, which of the surroundings' blurred copies is the roughest.
    float4 roughest_level;
    // In x, what every material's bumps are applied by, on top of the
    // material's own strength: 1 unless the debug panel says otherwise.
    float4 bump_strength;
    // The sun's maps: for each, what takes a place in the world to its place
    // on that map. Only as many as the frame has are filled in.
    float4x4 world_to_map[4];
    // About the maps together. In x, how many there are, or 0 in a frame
    // without shadows; in y, how many pixels each has along a side; in z and
    // w, the distances ahead of the eye between which shadows fade away.
    float4 shadow;
    // How far ahead of the eye a place is: this, times the place with a 1
    // after it, added up. In xyz it is the way the camera looks.
    float4 ahead;
    // For each map in turn: how wide one of its pixels is in the world, and
    // the stretch of the view it covers, from this far ahead of the eye to
    // this far.
    float4 map_pixel;
    float4 map_from;
    float4 map_to;
    // Takes a position in the world to where it was on screen in the last
    // frame drawn: the camera's matrix as it was then, without the part of a
    // pixel a frame is moved by for smooth edges. Read by moved.slang.
    float4x4 view_before;
    // The point lights (gfx::PointLight): how many in x, and for each its
    // place and reach, and its colour and size. As many slots as
    // gfx::most_point_lights.
    float4 light_count;
    // A second light from far away, without shadows: the moon, or the sun
    // while the moon has the shadows (gfx::FrameConstants).
    float4 towards_second;
    float4 second_colour;
    float4 light_places[16];
    float4 light_colours[16];
    // In x, how far the table of the air in front of the scene reaches, in
    // metres. In y, what each thing's distance is multiplied by before the
    // table is read (gfx::SkyStyle::air_distance).
    float4 air_in_front;
    // The way back from the screen: takes a place on the screen, across and
    // down from -1 to 1 with a depth, to a place measured from the camera
    // (gfx::from_screen_about). A depth of 0 is infinitely far off, and what
    // comes back for it is the way the pixel looks.
    float4x4 from_screen;
    // The clouds' shade (`cloud_shade`, below). In x and y, the place on the
    // ground, east and south in metres, that the middle of the picture is
    // over; in z, one over how many metres the picture is across; in w, the
    // share of the sun that is taken to get through beyond its edges.
    float4 cloud_shade;
    // In x and y, how high the lowest of the clouds' bases and the highest
    // of their tops are, in metres. In z, how many metres of ground a pixel
    // of the wide picture of the clouds' shade is across, which is not read:
    // cloud-shade.slang is told the pixel of the picture it is drawing.
    float4 cloud_heights;
    // How the air dims what is seen through it (through_air, below;
    // gfx::air_lets_through). The air's molecules: in rgb, the share of red,
    // green and blue they take out of a ray in a kilometre at the ground; in
    // w, the height in km over which that falls to 1/e of itself.
    float4 air_takes;
    // The haze: in x what it takes in a kilometre at the ground, alike for
    // every colour, and in y its height, as the molecules'. In z, how many km
    // the ozone layer reaches above and below its middle. In w, how far the
    // ground is from the planet's centre, km.
    float4 haze_takes;
    // The ozone: in rgb what it takes in a kilometre at the middle of its
    // layer, and in w how high that middle is, km.
    float4 ozone_takes;
    // The sea's waves (gfx::View::sea_waves; docs/notes/waves.md). In x and
    // y, the place on the sea, east and south in metres, that the trains'
    // angles are worked out for; in z, how many trains there are; and in w,
    // how many splashes (sea_splashes).
    float4 sea_waves_around;
    // Two groups of four for each train, and as many places as
    // gfx::most_sea_waves. The first: the way it travels, one unit long,
    // east and south; how many radians of its cycle it goes through in a
    // metre; and how far its crests rise, in metres. The second: in x, where
    // in its cycle it is at that place now, in radians.
    float4 sea_waves[32];
    // In x, 1 if the sun's shadows are found in this frame by following a
    // ray from each place towards the sun, and 0 if they are read from the
    // sun's maps or there are none (gfx::Shadows::by_rays). Three of padding.
    float4 shadow_rays;
    // In x and y, how far the wind has carried the layer of clouds since
    // the scene began, east and south in metres, less whole widths of the
    // shade's picture (gfx::shade_place). In z, one over how many metres of
    // ground the fine picture of the shade is across, or 0 if there is no
    // fine picture.
    float4 cloud_drift;
    // The ground under the sea: in x, how many patches of it there are.
    float4 sea_bed;
    // Three groups of four for each patch (gfx::SeaBedPatch): how far across
    // it a place is, how far down it, and where in the picture it is kept.
    float4 sea_bed_patches[48];
    // Where something has just fallen into the sea (gfx::SeaSplash), and as
    // many places as gfx::most_sea_splashes: in x and y the place, east and
    // south in metres; in z how long ago it was, in seconds; in w its size.
    float4 sea_splashes[8];
};
[[vk::binding(0, 0)]] ConstantBuffer<FrameConstants> frame;
// The picture of the surroundings, read by direction (a cube map). Its mip
// levels are copies blurred for rougher and rougher surfaces.
[[vk::binding(1, 0)]] SamplerCube surroundings;
// What the sun sees (docs/notes/shadows.md): for each pixel, how far from the
// sun the nearest thing is, from 1 nearest it down to 0. Its sampler
// compares: handed a place on the map and a depth, it answers how much of
// what it read round there is no nearer the sun than that, from 0 to 1.
// There may be several, each covering more ground than the last with the
// same pixels: they are one stack of pictures, read by a place and a number.
[[vk::binding(2, 0)]] Sampler2DArrayShadow sun_map;
// The air in front of the scene (gfx::AirInFront, docs/notes/sky.md): a 3D
// picture read by a place on the screen and a distance. In red, green and
// blue, the light the air between the camera and there sends to the camera;
// in alpha, how much of what is behind it gets through. Where there is no
// air it is a table of no light and everything through (gfx::PlainAir).
[[vk::binding(3, 0)]] Sampler3D air_in_front;

// The clouds' shade (gfx::CloudShade, docs/notes/clouds.md, "Their
// shadows"): how much of the sun's light gets through the clouds, from 0 to
// 1, as a picture seen from straight above. It is read by where a place's
// line to the sun meets the ground (shade_ground, below), so one picture
// serves a low sun as well as a high one. Where there are no clouds it is
// 1 everywhere (gfx::PlainShade is such a picture).
//
// There are two, and `[2]` makes the one binding a list of them. The first
// is the wide one, 40 km of ground across. The second is the fine one, the
// same number of pixels over a quarter of that around the camera, so each
// of its pixels is a quarter as wide (gfx::cloud_shade_fine_across).
[[vk::binding(4, 0)]] Sampler2D cloud_shade[2];
static const uint WIDE_SHADE = 0;
static const uint FINE_SHADE = 1;

// The ground's height in metres under and beside the sea, patch by patch in
// one picture (gfx::SeaBed). Only the sea reads it (ground_under in
// sea.slang).
[[vk::binding(5, 0)]] Sampler2D ground_heights;

#ifdef TRACED_SHADOWS
// Everything in the scene that casts a shadow, sorted so that a line can be
// followed through it (gfx::SolidScene; docs/notes/vulkan.md, "Following
// rays"). Only in the shaders compiled for a GPU that follows rays
// (TRACED_SOURCES in shaders/CMakeLists.txt), whose set alone has this place.
[[vk::binding(6, 0)]] RaytracingAccelerationStructure solids;
#endif

// The lowest the sun is taken to stand for the clouds' shade, as the height
// of a line towards it one unit long: about six degrees. Nearer the horizon
// than that a line to the sun runs for tens of kilometres before it clears
// the clouds, and there is little sunlight left to shade.
static const float LOWEST_SUN = 0.1;

// How far east and south a line to the sun goes for each metre it climbs.
float2 sun_lean() {
    return frame.towards_sun.xz / max(frame.towards_sun.y, LOWEST_SUN);
}

// Where a place's line to the sun meets the ground, at a height of nothing:
// east and south, in metres. Every place on one line to the sun is shaded
// the same, so this is what the clouds' shade is read by.
float2 shade_ground(float3 world) {
    return world.xz - sun_lean() * world.y;
}

// Where across the clouds' shade a place on the ground is kept. The picture
// is laid over the ground like a tile, again and again in every direction
// (its sampler repeats), and the tiles go with the clouds as the wind
// carries them: a pixel is a fixed piece of the clouds' pattern, and is
// read by whatever ground lies below that piece now. Where the camera is
// makes no difference to which pixel a place is kept in. Only the stretch
// of ground around the camera is ever read, one picture's width of it, so
// no two places that are read share a pixel. That is what lets the picture
// be drawn afresh a part at a time (gfx::ShadeWatch): when the camera
// moves, nothing already drawn has to move with it, and when the clouds
// drift, what was drawn some frames ago has drifted with them. A cloud that
// does not drift (gfx::Cloud, beside a layer that does) is the one thing
// this is wrong for, by the few metres the layer moves before the pixel is
// next drawn.
//
// `per_metre` is one over how many metres the picture is across:
// frame.cloud_shade.z for the wide one, frame.cloud_drift.z for the fine
// one. The drift has whole widths of the wide picture taken off it, which
// are whole widths of the fine one too.
float2 shade_place(float2 on_ground, float per_metre) {
    return (on_ground - frame.cloud_drift.xy) * per_metre;
}

// How many slices deep the table is: gfx::AirInFront::slices.
static const float AIR_SLICES = 32.0;

// How much air a line of sight passes through has an exact answer, with no
// stepping along it, and the next four functions are that answer
// (gfx::air_lets_through is the same sum, and a test holds both to a sum of
// many steps).
//
// The air thins with height: so much of it at the ground, and 1/e of that
// for every `scale` km higher. The planet is round, so the height of a
// straight line above its ground is not a straight line itself: `km` along,
// it is
//
//     from + climb * km + bend * km * km
//
// where `climb` is how much the line rises for each km along it (1 straight
// up, 0 level, -1 straight down) and `bend` is how fast the ground curves
// away beneath it. A level line of sight climbs out of the air in the end,
// which is why the sky at the horizon is not the colour of endless haze, and
// why the far sea must not be either.
//
// With the height a square of the distance, the air along the line is a
// bell curve: thickest where the line is lowest, falling away on both sides.
// What is wanted is the area under a stretch of that curve, and the area of
// a bell curve's tail is a known function (the error function's complement,
// "erfc"). bell_tail is that function in the form that can be worked out
// for any x without running out of digits: the tail from x outwards, as a
// multiple of the curve's own height at x (erfc(x) * exp(x * x), "erfcx").
// It is 1 at x = 0 and falls towards 0.5642 / x. The numbers are a fit, good
// to 3 parts in 100,000 for every x from nothing up.
float bell_tail(float x) {
    const float t = 1.0 / (1.0 + 0.46 * x);
    return t * (0.259527208 + t * (0.259058854 + t * (0.240699236 + t * (0.124332278 + t * (0.243666734 - t * 0.127312877)))));
}

// How much air there is along a line of sight `km` long that starts `from`
// km up, as so many km of the air at the ground.
float thinning_along(float from, float climb, float km, float bend, float scale_given) {
    const float scale = max(scale_given, 1e-6);
    const float to = from + climb * km + bend * km * km;
    // A line that looks down is at its lowest where the ground's curve
    // catches up with its fall: on the way, or past its far end.
    const bool dips = climb < 0.0 && -climb / (2.0 * bend) < km;
    const float lowest = from - climb * climb / (4.0 * bend);
    // A line that hardly changes height is in much the same air all the way,
    // and the bell curve's answer would be one large number less another.
    // Three samples, the middle one counted four times (Simpson's rule), are
    // exact to a few parts in 100,000 there. "Hardly" is a tenth of the
    // air's scale, counting the climb and the ground's curve apart, since a
    // line that dips and comes back up ends where it started.
    if (abs(climb) * km + bend * km * km < 0.1 * scale) {
        const float middle = from + 0.5 * climb * km + 0.25 * bend * km * km;
        return km * (exp(-from / scale) + 4.0 * exp(-middle / scale) + exp(-to / scale)) / 6.0;
    }
    // Where the two ends are on the bell curve, measured from the lowest
    // point in the curve's own widths, and how much air there is at each.
    const float per_km = sqrt(bend / scale);
    const float start = climb / (2.0 * scale * per_km);
    const float end = start + per_km * km;
    const float here = exp(-from / scale);
    const float there = exp(-to / scale);
    // Half the square root of pi, over the curve's widths in a km: the area
    // of half a bell curve one unit high.
    const float half_bell = 0.8862269 / per_km;
    if (climb >= 0.0) {
        // Looking up or level: the tail from the camera outwards, less the
        // tail from the far end outwards.
        return half_bell * (here * bell_tail(start) - there * bell_tail(end));
    }
    if (!dips) {
        // Looking down at something nearer than the lowest point: the same,
        // seen from the far end.
        return half_bell * (there * bell_tail(max(-end, 0.0)) - here * bell_tail(-start));
    }
    // Down to the lowest point and up again: the whole bell, less the tail
    // beyond each end.
    return half_bell * (2.0 * exp(-lowest / scale) - here * bell_tail(-start) - there * bell_tail(max(end, 0.0)));
}

// Where along that line it is under a level: from .x to .y km along it,
// and never before the camera or past `km`. The line's height is a curve
// that opens upwards, so it is under a level between the two places where it
// crosses it, and those are the answers of a quadratic equation, found the
// way that keeps their digits (one by division, one by product). A line that
// never comes down to the level is under it for no distance, at its lowest
// point.
float2 under(float from, float climb, float km, float bend, float level) {
    const float start = from - level;
    const float inside = climb * climb - 4.0 * bend * start;
    if (inside <= 0.0) {
        return float2(clamp(-climb / (2.0 * bend), 0.0, km));
    }
    const float t = -0.5 * (climb + (climb >= 0.0 ? 1.0 : -1.0) * sqrt(inside));
    const float one = t / bend;
    const float other = t != 0.0 ? start / t : one;
    return float2(clamp(min(one, other), 0.0, km), clamp(max(one, other), 0.0, km));
}
// The line's height above a level, added up from `begin` to `end` km along
// it. Counted from `begin` and not from the camera: the stretches this is
// asked for are short and may be far off, and the difference of two long
// sums from the camera that nearly agree would have few digits left.
float above_between(float from, float climb, float bend, float level, float begin, float end) {
    const float length = max(end - begin, 0.0);
    const float at_begin = from - level + (climb + bend * begin) * begin;
    const float slope = climb + 2.0 * bend * begin;
    return ((bend * length / 3.0 + 0.5 * slope) * length + at_begin) * length;
}
// The ozone is a layer: most at its middle, none `half_width` above or below
// it, and a straight line between (a tent). How much of it there is along
// the line, as so many km of the layer's middle.
//
// Only the stretches of the line that are inside the layer are added up, so
// a line that never enters it gets exactly nothing. There are at most four:
// down through the upper half, down through the lower half, and up through
// each again. In the lower half the ozone is the height above the layer's
// foot, and in the upper half the depth below its top, each over the half
// width.
float layer_along(float from, float climb, float km, float bend, float centre, float half_width) {
    const float width = max(half_width, 1e-6);
    const float foot = centre - width;
    const float top = centre + width;
    const float2 under_top = under(from, climb, km, bend, top);
    const float2 under_middle = under(from, climb, km, bend, centre);
    const float2 under_foot = under(from, climb, km, bend, foot);
    return max(above_between(from, climb, bend, foot, under_middle.x, under_foot.x) +
                   above_between(from, climb, bend, foot, under_foot.y, under_middle.y) -
                   above_between(from, climb, bend, top, under_top.x, under_middle.x) -
                   above_between(from, climb, bend, top, under_middle.y, under_top.y),
               0.0) /
           width;
}

// A colour at a place in the world as it is seen from the camera through the
// air in between: dimmed by the air, with the air's own light added.
//
// The two come from different places. How much the air hides is worked out
// here, for this pixel's own line of sight (thinning_along and layer_along,
// above). How bright the air is comes from the table, which has a
// place for every square of the screen and not for every pixel.
//
// Both used to come from the table, as light and as what gets through, and
// the far sea showed it. Looking along the water, the distance to it doubles
// within a few rows of pixels, and what gets through falls from most to
// nothing between one of the table's places and the next. Blended in a
// straight line between two places, that came out as a stair for each of the
// table's 32 rows: level bands under the horizon that stayed where they were
// on the screen while the sea moved under them. How bright the air is for
// each part it hides is nearly the same in neighbouring places and at any
// distance, so blending that is safe.
float3 through_air(float3 colour, float3 world) {
    // Where on the screen the place is, from 0 to 1 across and down: the
    // table was filled for squares of the screen by this same matrix.
    const float4 on_screen = mul(frame.view_projection, float4(world, 1.0));
    const float2 across = on_screen.xy / on_screen.w * 0.5 + 0.5;
    // How far in, counted in slices. Each slice's far end is at the square
    // of its share of the way to the reach, so the count is a square root,
    // and a slice holds what is true at its far end, so that is read half a
    // slice nearer, at the slice's middle (gfx::AirInFront::depth_of).
    const float metres = max(distance(world, frame.eye.xyz), 1e-6);
    const float away = frame.air_in_front.y * metres;
    const float slices_in = AIR_SLICES * sqrt(saturate(away / frame.air_in_front.x));
    const float4 air = air_in_front.SampleLevel(
        float3(across, (max(slices_in, 1.0) - 0.5) / AIR_SLICES), 0.0);
    // What the air takes along the way, for each colour: what each of the
    // three things in the air takes in a km at its thickest, times how many
    // km of it at its thickest the line of sight passes through. Heights are
    // above the ground the air's numbers are for, y = 0 under the camera,
    // and nothing is taken to be below it. The world is flat and the air is
    // a round planet's: the sea far off is level with the camera's feet, and
    // the ground the air is measured from has curved away beneath it.
    //
    // The line is as long as the thing is taken to be far off
    // (SkyStyle::air_distance), and ends at the thing's own height whatever
    // that length is: its climb is taken over the same length. Taken over
    // the real distance, a thing looked down at and taken to be five times
    // as far off would be given a line that kept its real slope for five
    // times as long, and ended far under the ground in air that thickens
    // without end.
    const float km = away / 1000.0;
    const float from = max(frame.eye.y, 0.0) / 1000.0;
    const float climb = clamp((max(world.y, 0.0) / 1000.0 - from) / max(km, 1e-9), -1.0, 1.0);
    // How fast the ground curves away: one over twice the distance to the
    // planet's centre, for a level line, and nothing for one straight up or
    // down (never quite nothing, which the sums divide by).
    const float bend = max((1.0 - climb * climb) / (2.0 * max(frame.haze_takes.w + from, 1.0)), 1e-9);
    const float3 taken =
        max(frame.air_takes.rgb * thinning_along(from, climb, km, bend, frame.air_takes.w) +
                frame.haze_takes.x * thinning_along(from, climb, km, bend, frame.haze_takes.y) +
                frame.ozone_takes.rgb * layer_along(from, climb, km, bend, frame.ozone_takes.w, frame.haze_takes.z),
            0.0);
    const float3 gets_through = exp(-taken);
    // The surface is dimmed by one number, the three colours' average. The
    // air's own light is added colour by colour: as much of the table's
    // brightness as the air hides in that colour. Far along the sea the air
    // hides as much as the whole sky's worth of air does, and what is left
    // is the colour of the sky at the horizon.
    const float through = dot(gets_through, float3(1.0 / 3.0));
    return colour * through + air.rgb * (1.0 - gets_through);
}

// The light a white matt surface gathers from the surroundings when it faces
// along `n`, one unit long: nine colours worked out in advance (spherical
// harmonics, gfx::matt_light), each multiplied by a simple shape in x, y and z
// and added up. The numbers are those shapes' constants, the same as in
// src/gfx/environment.cpp.
float3 matt_light_on(float3 n) {
    const float3 light = frame.matt_light[0].rgb * 0.282095 +
                         frame.matt_light[1].rgb * (0.488603 * n.y) +
                         frame.matt_light[2].rgb * (0.488603 * n.z) +
                         frame.matt_light[3].rgb * (0.488603 * n.x) +
                         frame.matt_light[4].rgb * (1.092548 * n.x * n.y) +
                         frame.matt_light[5].rgb * (1.092548 * n.y * n.z) +
                         frame.matt_light[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0)) +
                         frame.matt_light[7].rgb * (1.092548 * n.x * n.z) +
                         frame.matt_light[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
    // Nine numbers are an approximation, which can dip below nothing where
    // the surroundings are very dark on one side.
    return max(light, float3(0.0));
}
