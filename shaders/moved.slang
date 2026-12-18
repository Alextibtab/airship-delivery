// Draws how far each thing that moved by itself went across the screen since
// the last frame, for smooth edges (docs/notes/anti-aliasing.md, "Things that
// move by themselves"). Only the things that moved are drawn (Scene::draw_moved),
// over the scene's finished depths, so that what is hidden writes nothing.
//
// What is written is the thing's own moving and not the camera's. The camera's
// is already known for every pixel from its depth (history.slang); this is
// what has to be added to that for a thing that did not stay where it was.
// So nothing, which is what a pixel no moving thing covers holds, means
// "follow the camera", and no pixel needs marking as empty.

#include "frame-inputs.slang"

// What this shader is sent with each draw, where the other mesh shaders are
// sent DrawConstants. It must match gfx::MovedConstants in
// src/gfx/pipeline.cppm. The two matrices are all of the 128 bytes Vulkan
// promises there is room for, which is why this is a pass of its own and
// not one more output of the shaders that colour things in: they have filled
// 112 already.
struct MovedConstants {
    // Takes a position on the mesh to its place in the world,
    float4x4 model;
    // and to where that was in the last frame drawn.
    float4x4 model_before;
};
[[vk::push_constant]] MovedConstants draw;

// All this shader reads of a corner: where it is (see shadow.slang).
struct Place {
    [[vk::location(0)]] float3 position;
};

struct Corner {
    float4 position : SV_Position;
    // Where this place on the thing would have been on the last frame's
    // screen had the thing stayed where it is now, and where it really was.
    // Both are four numbers still to be divided by their last (clip space).
    // They are divided in the fragment shader, once a pixel: undivided, they
    // blend across a triangle exactly, and divided they would not.
    float4 stayed;
    float4 was;
};

[shader("vertex")]
Corner vertex_main(Place input) {
    Corner output;
    const float4 on_mesh = float4(input.position, 1.0);
    const float4 in_world = mul(draw.model, on_mesh);
    // The same sum as the shaders that drew the scene do (mesh.slang), from
    // the same numbers, so that this pass's depths come out as theirs did.
    output.position = mul(frame.view_projection, in_world);
    output.stayed = mul(frame.view_before, in_world);
    output.was = mul(frame.view_before, mul(draw.model_before, on_mesh));
    return output;
}

// Written where there is no saying how far: the place was behind the camera
// a frame ago, so it was nowhere on that frame's screen. It is further than
// any picture is wide, so whoever reads it finds the pixel came from outside
// the picture. It must match gfx::not_in_view in src/gfx/pipeline.cppm, and
// fits the picture's 16-bit numbers, which stop just above 65000.
static const float not_in_view = 60000.0;

// How far the thing moved by itself, in pictures: 1 across is the picture's
// whole width and 1 down its whole height, so the numbers mean the same at
// any size of picture. Added to a pixel's place, with the camera's share, it
// gives where the pixel was.
[shader("fragment")]
float2 fragment_main(Corner input) : SV_Target {
    if (input.stayed.w <= 0.0 || input.was.w <= 0.0) {
        return float2(not_in_view, not_in_view);
    }
    // Dividing gives places from -1 to 1 across the screen, which is two
    // units for the whole picture: hence the half.
    return (input.was.xy / input.was.w - input.stayed.xy / input.stayed.w) * 0.5;
}
