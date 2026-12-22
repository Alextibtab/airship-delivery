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
    // move. In w, 1 if what is lit is to be coloured by which of the sun's
    // maps it was read from, for the debug panel
    // (gfx::View::colour_stretches). The two between are not used.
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
};
[[vk::binding(0, 0)]] ConstantBuffer<FrameConstants> frame;
// The picture of the surroundings, read by direction (a cube map). Its mip
// levels are copies blurred for rougher and rougher surfaces.
[[vk::binding(1, 0)]] SamplerCube surroundings;
// What the sun sees (docs/notes/shadows.md), as split maps: for each pixel,
// in red how far from the sun the nearer surface in it is and in green the
// further one, from 1 nearest the sun down to 0, and in blue the share of the
// pixel the nearer one covers (shaders/sun-split.slang). A pixel is read by
// its number, one at a time (`Load`); the sampler is not used. There may be
// several maps, each covering more ground than the last with the same
// pixels: they are one stack of pictures, read by a pixel and a number.
[[vk::binding(2, 0)]] Sampler2DArray sun_splits;
