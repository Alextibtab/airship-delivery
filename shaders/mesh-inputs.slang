// What every shader that draws meshes is given, in one place so that the
// files that hold such shaders cannot disagree: mesh.slang, which lights
// surfaces, effects.slang, which does not, and shadow.slang, which draws
// only how far things are from the sun. Each of them reads this file in with
// #include, which is the same as having its text written there.

// One corner as it arrives from the vertex buffer. The numbered locations are
// how the pipeline matches these to the fields of gfx::Vertex (see
// vertex_attributes in src/gfx/mesh.cpp); the two must be changed together.
struct VertexInput {
    [[vk::location(0)]] float3 position;
    [[vk::location(1)]] float3 colour;
    // Where on the texture this corner is: (0, 0) is the picture's top left
    // and (1, 1) its bottom right.
    [[vk::location(2)]] float2 uv;
    // The direction the surface faces at this corner, one unit long.
    [[vk::location(3)]] float3 normal;
    // Which way "to the right across the texture" is on the surface, one
    // unit long, and in w, 1 or -1: whether the third direction of the three
    // is cross(normal, tangent) or its opposite. For a picture of bumps.
    [[vk::location(4)]] float4 tangent;
};

// Values that can change with every draw. They are sent along with the draw
// command ("push constants") and must match gfx::DrawConstants in
// src/gfx/pipeline.cppm.
struct DrawConstants {
    // Takes a position on the mesh to its place in the world.
    float4x4 model;
    // Multiplied with every corner's own colour: the colour of the whole
    // thing being drawn.
    float4 colour;
    // What the surface is made of: how metallic (x) and how rough (y), each
    // from 0 to 1. Multiplied with the material's picture of the same two,
    // where it has one. In z, how strongly the material's picture of bumps
    // tilts the surface, which is 0 for a material without one.
    float4 material;
    // Light the surface gives off by itself.
    float4 emissive;
};
[[vk::push_constant]] DrawConstants draw;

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
    // move. The rest is padding.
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
    // For each map in turn: how many of its pixels wide the soft edge of its
    // shadows is: 3, 5 or 7.
    float4 map_edge;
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
