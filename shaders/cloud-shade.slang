// Draws the clouds' shade (docs/notes/clouds.md, "Their shadows"): how much
// of the sun's light gets through the clouds to what is below them, as a
// picture seen from straight above that the shaders lighting the scene read
// (`cloud_shade` in shaders/frame-inputs.slang).
//
// Each pixel is a place on the ground. From it a line is followed towards
// the sun, up through the clouds, and the cloud met on the way is added up
// exactly as the clouds' own pass adds up the cloud between a place inside
// a cloud and the sun. It is drawn once for a layer and once for a single
// cloud, each multiplying what the picture holds (gfx::ScreenBlend::Veil
// with no light of its own), which is set to 1 before it is drawn.

#include "cloud-shape.slang"

// The cloud along the line is looked at in no fewer and no more places than
// these. Each place looked at is a level slice of the clouds, and what a
// slice adds to the shadow is its own outline, moved along the ground by how
// far the line leans in climbing to it. Under a high sun the slices' outlines
// fall on top of one another and a few are plenty. Under a low one each lands
// well to the side of the last, and if that is by more than a pixel of this
// picture the shadow's edge comes out as a staircase, one stair a slice,
// which shows in the sun's glitter on the sea. So the slices are taken close
// enough that each lands within this share of a pixel of the one before,
// for as long as that takes no more than MOST_STEPS of them: a tall layer
// under the lowest sun asks for more, and its slices are then further apart
// than this, though still nearer than the ribbon below is wide.
static const float SLICE_APART = 0.75;
static const int FEWEST_STEPS = 12;
static const int MOST_STEPS = 256;

struct VertexOutput {
    float4 position : SV_Position;
    // Across and down the picture, each from 0 to 1.
    float2 across;
};

[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.across = uv;
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// How wide the sun looks from the ground, as a share of how far off a thing
// is: its shadow's edge is blurred over that much (about half a degree).
static const float SUN_WIDTH = 0.0093;

// "No cloud on this line": the picture is left as it was.
static const float4 CLEAR = float4(0.0, 0.0, 0.0, 1.0);

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // The place on the ground this pixel is for now: shade_place the other
    // way round. A pixel is kept for the same piece of the clouds' pattern
    // whatever the camera does, and also for every piece a whole picture's
    // width from it; the one meant is the one over the ground nearest the
    // camera, within half a picture's width of it.
    //
    // Which of the two pictures is being drawn, the wide one or the fine
    // one, is in the draw's own values: how many metres of ground it is
    // across, and how many a pixel of it is.
    const float picture_across = cloud.walk.z;
    const float2 camera_kept = shade_place(frame.cloud_shade.xy, 1.0 / picture_across);
    const float2 from_camera = frac(input.across - camera_kept + 0.5) - 0.5;
    const float2 on_ground = frame.cloud_shade.xy + from_camera * picture_across;
    const float2 lean = sun_lean();

    // The line is followed by height: from the bottom of the clouds' box to
    // its top. One cloud's box has sides as well, and the line may enter or
    // leave by one of those.
    float low = cloud.centre.y - cloud.half_size.y;
    float high = cloud.centre.y + cloud.half_size.y;
    Blob blobs[BLOBS];
    heap(blobs);
    if (layered()) {
        // A layer asked for no cover is a clear sky (as in clouds.slang).
        if (cloud.layer.x <= 0.0) {
            return CLEAR;
        }
    } else {
        const float2 middle = cloud.centre.xz - on_ground;
        for (int side = 0; side < 2; ++side) {
            if (abs(lean[side]) < 1e-5) {
                // Straight up: inside the box's sides all the way, or never.
                if (abs(middle[side]) > cloud.half_size.xz[side]) {
                    return CLEAR;
                }
                continue;
            }
            const float one = (middle[side] - cloud.half_size.xz[side]) / lean[side];
            const float other = (middle[side] + cloud.half_size.xz[side]) / lean[side];
            low = max(low, min(one, other));
            high = min(high, max(one, other));
        }
    }
    // The line begins on the ground. A cloud that has been put partly under
    // it (by a note, or the debug panel) shades nothing with that part.
    low = max(low, 0.0);
    if (high <= low) {
        return CLEAR;
    }

    // How many metres along the line each metre of height is.
    const float slant = sqrt(1.0 + dot(lean, lean));
    // How wide a pixel of this picture is on the ground, and how far along
    // the ground the line goes in climbing through the clouds.
    const float pixel = cloud.walk.w;
    const float lean_length = length(lean);
    const int steps = clamp(int(ceil((high - low) * lean_length / (SLICE_APART * pixel))),
                            FEWEST_STEPS, MOST_STEPS);
    const float rise = (high - low) / float(steps);
    // The places looked at are not all on the one line but spread to either
    // side of it, over a ribbon as wide as the pixel is on the ground, or as
    // wide as the sun's own width blurs a shadow from that far up if that is
    // more. A pixel then holds what gets through to all of its piece of
    // ground and not to the one line through its middle. Without this a low
    // sun, whose shadows are drawn out many times longer than they are wide,
    // gives neighbouring rows of pixels quite different lines through the
    // billows, and the shadow's edge comes out as the teeth of a comb.
    const float ribbon = max(pixel, 0.5 * (low + high) * slant * SUN_WIDTH);
    const float2 sideways =
        lean_length > 1e-4 ? float2(-lean.y, lean.x) / lean_length : float2(1.0, 0.0);
    float cloud_between = 0.0;
    for (int i = 0; i < steps; ++i) {
        const float height = low + (float(i) + 0.5) * rise;
        // Each step a different share of the way across the ribbon: the
        // golden ratio's multiples never bunch up, however many there are.
        const float2 aside = sideways * ((frac(float(i) * 0.618034) - 0.5) * ribbon);
        const float3 place = float3(on_ground.x + lean.x * height + aside.x, height,
                                    on_ground.y + lean.y * height + aside.y);
        const float inside = inside_at(place, blobs);
        if (inside > -spare()) {
            cloud_between += thickness_at(place, inside, false);
        }
    }
    // Each step is `rise` metres up and so much longer along the leaning
    // line. Then Beer's law, as for the light inside a cloud.
    return float4(0.0, 0.0, 0.0, exp(-cloud_between * rise * slant * cloud.centre.w));
}
