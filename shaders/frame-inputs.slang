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
    // What the light from the surroundings is multiplied by
    // (gfx::Sun::surroundings_tint).
    float4 surroundings_tint;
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
    // of the clouds' shade is across.
    float4 cloud_heights;
    // How the air dims what is seen through it (through_air, below;
    // gfx::air_lets_through). The air's molecules: in rgb, the share of red,
    // green and blue they take out of a ray in a kilometre at the ground; in
    // w, the height in km over which that falls to 1/e of itself.
    float4 air_takes;
    // The haze: in x what it takes in a kilometre at the ground, alike for
    // every colour, and in y its height, as the molecules'. In z, how many km
    // the ozone layer reaches above and below its middle.
    float4 haze_takes;
    // The ozone: in rgb what it takes in a kilometre at the middle of its
    // layer, and in w how high that middle is, km.
    float4 ozone_takes;
    // The sea's waves (gfx::View::sea_waves; docs/notes/waves.md). In x and
    // y, the place on the sea, east and south in metres, that the trains'
    // angles are worked out for; in z, how many trains there are.
    float4 sea_waves_around;
    // Two groups of four for each train, and as many places as
    // gfx::most_sea_waves. The first: the way it travels, one unit long,
    // east and south; how many radians of its cycle it goes through in a
    // metre; and how far its crests rise, in metres. The second: in x, where
    // in its cycle it is at that place now, in radians.
    float4 sea_waves[32];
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
[[vk::binding(4, 0)]] Sampler2D cloud_shade;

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
// (its sampler repeats), and a place is always kept in the same pixel
// wherever the camera is: a pixel is a fixed piece of ground. Only the
// stretch of ground around the camera is ever read, one picture's width of
// it, so no two places that are read share a pixel. That is what lets the
// picture be drawn afresh a part at a time (gfx::ShadeWatch): when the
// camera moves, nothing already drawn has to move with it.
float2 shade_place(float2 on_ground) {
    return on_ground * frame.cloud_shade.z;
}

// How many slices deep the table is: gfx::AirInFront::slices.
static const float AIR_SLICES = 32.0;

// The air thins with height: so much of it at the ground, and 1/e of that
// for every `scale` km higher. This is how much there is on average along a
// straight line from one height to another, as a share of what is at the
// ground. A sum of that kind has an exact answer that needs no steps: the
// amount at one end less the amount at the other, over how many scales the
// line climbs. A line that hardly climbs is all at one height, and is given
// that height's amount, since the exact answer would then be one tiny number
// over another.
float thinning_between(float from, float to, float scale) {
    const float a = from / max(scale, 1e-6);
    const float b = to / max(scale, 1e-6);
    return abs(b - a) < 1e-3 ? exp(-0.5 * (a + b)) : (exp(-a) - exp(-b)) / (b - a);
}

// The ozone is a layer: most at its middle, none `half_width` above or below
// it, and a straight line between (a tent). How much of the tent lies below
// `height`, in km of full strength.
float layer_below(float height, float centre, float half_width) {
    const float x = clamp((height - centre) / half_width, -1.0, 1.0);
    return half_width * (x < 0.0 ? 0.5 * (1.0 + x) * (1.0 + x) : 1.0 - 0.5 * (1.0 - x) * (1.0 - x));
}
// And how much of it there is on average along a line from one height to
// another, as thinning_between has it for the rest of the air.
float layer_between(float from, float to, float centre, float half_width) {
    const float width = max(half_width, 1e-6);
    if (abs(to - from) < 1e-2) {
        return max(0.0, 1.0 - abs(0.5 * (from + to) - centre) / width);
    }
    return (layer_below(to, centre, width) - layer_below(from, centre, width)) / (to - from);
}

// A colour at a place in the world as it is seen from the camera through the
// air in between: dimmed by the air, with the air's own light added.
//
// The two come from different places. How much gets through is worked out
// here, for this pixel's own line of sight, exactly (gfx::air_lets_through
// is the same sum). The air's light comes from the table, which has a place
// for every square of the screen and not for every pixel.
//
// Both used to come from the table, and the far sea showed it. Looking along
// the water, the distance to it doubles within a few rows of pixels, and
// what gets through falls from most to nothing between one of the table's
// places and the next. Blended in a straight line between two places, that
// came out as a stair for each of the table's 32 rows: level bands under the
// horizon that stayed where they were on the screen while the sea moved
// under them. What the table is still asked for changes slowly: not how much
// light the air adds, which follows what gets through, but how bright the
// air is for each part that it hides (its light over one less what it lets
// through). That is nearly the same for neighbouring places and at any
// distance, so blending it is safe.
float3 through_air(float3 colour, float3 world) {
    // Where on the screen the place is, from 0 to 1 across and down: the
    // table was filled for squares of the screen by this same matrix.
    const float4 on_screen = mul(frame.view_projection, float4(world, 1.0));
    const float2 across = on_screen.xy / on_screen.w * 0.5 + 0.5;
    // How far in, counted in slices. Each slice's far end is at the square
    // of its share of the way to the reach, so the count is a square root,
    // and a slice holds what is true at its far end, so that is read half a
    // slice nearer, at the slice's middle (gfx::AirInFront::depth_of).
    const float away = frame.air_in_front.y * distance(world, frame.eye.xyz);
    const float slices_in = AIR_SLICES * sqrt(saturate(away / frame.air_in_front.x));
    const float4 air = air_in_front.SampleLevel(
        float3(across, (max(slices_in, 1.0) - 0.5) / AIR_SLICES), 0.0);
    // What the air takes along the way, for each colour: the length of the
    // way in km, times what each of the three things in the air takes in a
    // km at its thickest, times how much of each there is on average between
    // the camera's height and the place's. Heights are above the ground the
    // air's numbers are for, y = 0, and nothing is taken to be below it.
    const float km = away / 1000.0;
    const float from = max(frame.eye.y, 0.0) / 1000.0;
    const float to = max(world.y, 0.0) / 1000.0;
    const float3 taken =
        km * (frame.air_takes.rgb * thinning_between(from, to, frame.air_takes.w) +
              frame.haze_takes.x * thinning_between(from, to, frame.haze_takes.y) +
              frame.ozone_takes.rgb * layer_between(from, to, frame.ozone_takes.w, frame.haze_takes.z));
    // One number for what gets through, the three colours' average, as the
    // table keeps one (shaders/air-in-front.slang).
    const float through = dot(exp(-taken), float3(1.0 / 3.0));
    // How bright the air is for each part it hides. Right in front of the
    // camera the table says the air hides nothing, and the floor keeps that
    // from dividing by nothing; the light is next to nothing there too.
    const float3 glow = air.rgb / max(1.0 - air.a, 1e-4);
    return colour * through + glow * (1.0 - through);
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
