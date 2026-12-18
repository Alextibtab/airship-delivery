// What every shader that draws meshes is given, in one place so that the
// files that hold such shaders cannot disagree: mesh.slang, which lights
// surfaces, effects.slang, which does not, and shadow.slang, which draws
// only how far things are from the sun. Each of them reads this file in with
// #include, which is the same as having its text written there.

// What a whole frame shares is in a file of its own. One shader that draws
// meshes is sent other values with each draw than DrawConstants, so it
// cannot read this file, and it needs the frame's all the same: moved.slang.
#include "frame-inputs.slang"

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
