// Brings the finished picture of the scene to the window.
//
// The scene is not drawn straight to the window's image. It is drawn to an
// image the renderer owns, and this shader then copies that image to the
// window's, pixel for pixel. For now that is all it does. It is the place
// where the picture will later be prepared for a display: light brought into
// the range a screen can show, for one.
//
// A shader like this, which fills the whole image it draws to and reads
// another image to do it, is called a full-screen pass.

// The scene's picture, with a sampler: binding 0 of set 0. This matches
// gfx::create_screen_source_layout in src/gfx/screen.cpp.
[[vk::binding(0, 0)]] Sampler2D scene;

struct VertexOutput {
    float4 position : SV_Position;
    // Where on the scene's picture this corner is: (0, 0) is its top left and
    // (1, 1) its bottom right.
    float2 uv;
};

// There is no mesh and no vertex buffer. Three corners are drawn, and the
// only thing the shader is told about each is its number: 0, 1 or 2
// (SV_VertexID). From the number it works out a triangle large enough to
// cover the whole image:
//
//   corner 0: uv (0, 0), the top left
//   corner 1: uv (2, 0), as far again beyond the right edge
//   corner 2: uv (0, 2), as far again below the bottom edge
//
// The image is the square from (0, 0) to (1, 1), which that triangle
// contains. The GPU cuts off what falls outside. One large triangle is used
// and not two that make a rectangle, so that no pixel lies on a seam between
// triangles.
[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    // The two lowest bits of 0, 1, 2 give (0, 0), (1, 0), (0, 1); doubled,
    // the corners above.
    output.uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    // Clip space runs from -1 to 1 across the image, with y downwards as on
    // the texture (docs/notes/maths.md), so uv 0..1 becomes -1..1 directly.
    output.position = float4(output.uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    return scene.Sample(input.uv);
}
