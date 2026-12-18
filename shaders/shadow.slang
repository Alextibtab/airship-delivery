// Draws a mesh into a shadow map: the scene as the sun sees it, keeping only
// how far away each thing is (docs/notes/shadows.md). There is a vertex
// shader and nothing else. No colour is wanted, and the depth of each pixel
// comes from where the triangle's corners are put, so there is no fragment
// shader to write: a pipeline may leave it out
// (gfx::PipelineOptions::depth_only).

#include "mesh-inputs.slang"

// All this shader reads of a corner: where it is. The mesh shaders' own
// input (VertexInput) has four fields more, and a pipeline must offer a
// shader exactly what it declares, so this one declares less.
struct Place {
    [[vk::location(0)]] float3 position;
};

// The frame's matrix takes a place in the world to the picture being drawn,
// whoever is looking. For this pass the sun is: the pass is given frame
// values of its own, in which `view_projection` is the sun's view
// (gfx::SunView::world_to_map), and the same one line serves.
[shader("vertex")]
float4 vertex_main(Place input) : SV_Position {
    return mul(frame.view_projection, mul(draw.model, float4(input.position, 1.0)));
}
