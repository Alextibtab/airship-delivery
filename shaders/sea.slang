// Draws the sea: one flat surface at one height that reaches the horizon
// whichever way the camera looks, lit like everything else
// (docs/notes/sea.md).
//
// It is drawn in the scene's pass, after the scene, with the same frame
// values, and tested against the scene's depths like any mesh: an island
// hides the sea behind it and the sea hides what is under it.

// The frame's values, and the values sent with a draw (DrawConstants), which
// the sea is sent as a mesh is: its colour, how rough it is, and in the
// matrix how high it lies. It has no mesh, so the corners that file
// describes are not read.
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
[shader("vertex")]
Corner vertex_main(uint corner : SV_VertexID) {
    static const float2 ways[4] = { float2(1.0, 0.0), float2(0.0, 1.0), float2(-1.0, 0.0),
                                    float2(0.0, -1.0) };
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

    // Flat, so it faces straight up; seen from underneath, straight down.
    const float3 normal = float3(0.0, towards_eye.y < 0.0 ? -1.0 : 1.0, 0.0);
    float3 stretch;
    const float sunlit = sun_reaching(place, normal, input.position.xy, stretch);
    // The colour is that of the water itself: what comes back out of it of
    // the light that goes in. The rest is what any surface that is not metal
    // does, with water's smaller share bounced off the top head-on: the sky
    // mirrored, more the flatter the sea is looked along, and the sun's
    // highlight, as broad as the roughness makes it.
    float3 lit = light_from(place, draw.colour.rgb, 0.0, draw.material.y, water_head_on, normal, normal,
                            towards_eye, 1.0, sunlit);
    // As mesh.slang, for the debug panel's colouring by the sun's maps.
    if (frame.time.w > 0.5) {
        lit *= stretch;
    }
    return float4(through_air(lit, place), 1.0);
}
