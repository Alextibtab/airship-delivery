// Draws a cloud over the scene's picture (docs/notes/clouds.md).
//
// A cloud is not a surface. For each pixel this walks along the line of sight
// through the box the cloud sits in, a step at a time ("ray marching"), and at
// each step asks two things: how thick is the cloud here, and how much light
// reaches this place? From those it adds up the light the cloud sends towards
// the eye and how much of what is behind still gets through.
//
// It is a full-screen pass (shaders/display.slang) that is laid over the
// picture like a veil (gfx::ScreenBlend::Veil): its colour is the cloud's
// light, and its alpha the share of the picture behind that gets through.

#include "cloud-shape.slang"
#include "cloud-depths.slang"

// How far away the scene's surfaces are, as the scene's pass left them: the
// walk stops at whatever was drawn in front.
[[vk::binding(2, 1)]] Sampler2D depths;

struct VertexOutput {
    float4 position : SV_Position;
    // Across and down the screen, each from -1 to 1.
    float2 screen;
};

[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    const float2 uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.screen = uv * 2.0 - 1.0;
    output.position = float4(output.screen, 0.0, 1.0);
    return output;
}

// How a cloud's droplets pass light on, by the angle it is turned through
// (the "Henyey-Greenstein phase function"): `forward` near 1 sends most of it
// nearly straight on, 0 sends it evenly every way. `turn` is the cosine of
// the angle. Over every direction it adds up to 1.
float passed_on(float turn, float forward) {
    const float g2 = forward * forward;
    return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * forward * turn, 1.5));
}

// The light from one lamp in the sky (the sun or the moon) that is sent
// towards the eye from a place in the cloud, for each unit of cloud there.
// `arriving` is the lamp's light where nothing is in the way.
float3 from_lamp(float3 place, float3 towards_lamp, float3 arriving, float3 towards_eye,
                 Blob blobs[BLOBS], float start) {
    // How much cloud lies between the place and the lamp: six steps towards
    // it, each longer than the last, 40 m to begin with and about a
    // kilometre in all. Each is looked at a different part of the way
    // along for each pixel (`start`, as the walk towards the eye), or the
    // few steps would show as ridges on the cloud.
    float cloud_between = 0.0;
    float step = 40.0;
    float gone = 0.0;
    for (int i = 0; i < 6; ++i) {
        const float3 there = place + towards_lamp * (gone + start * step);
        const float inside = inside_at(there, blobs);
        if (inside > -spare()) {
            cloud_between += thickness_at(there, inside, false) * step;
        }
        gone += step;
        step *= 1.6;
    }
    // "Beer's law": each metre of cloud takes the same share of what is
    // left, so what gets through falls away as e to the minus (share times
    // metres).
    const float depth = cloud_between * cloud.centre.w;
    // Light that came straight from the lamp and is turned once towards the
    // eye: mostly straight on, which is the bright rim of a cloud in front
    // of the sun, and a little straight back.
    const float turn = dot(towards_lamp, -towards_eye);
    const float once = exp(-depth) * lerp(passed_on(turn, -0.25), passed_on(turn, 0.8), 0.6);
    // Most of a cloud's brightness is light that has been turned many times
    // on its way through: a thick cloud swallows almost none, so nearly all
    // the light that falls on it comes out again somewhere. Following that
    // properly is far too slow. It is stood in for by light that fades far
    // more slowly with depth than the light turned once, and leaves evenly
    // every way: three fades, of which the slowest still reaches a
    // kilometre in (the softened terms of cloud-lab's `scatter`). Their
    // shares are set so that the sunlit face of a thick cloud is about as
    // bright as white paper in the same sun.
    const float many =
        cloud.shape.z * (1.6 * exp(-0.3 * depth) + 0.8 * exp(-0.09 * depth) + 0.3 * exp(-0.03 * depth)) /
        (4.0 * PI);
    return arriving * (once + many);
}

// How long the step of the walk is that begins `gone` metres along the line
// of sight, when `left` steps are still allowed and the way ends at `leaves`.
// `plain` is the length a step has where nothing calls for a longer one.
//
// Only so many steps are allowed, and they could all be spent before the walk
// comes to the far clouds, which would then be missing from the picture. So a
// step is never shorter than it must be for the steps that are left to cover
// what is left of the way: the last one always arrives.
float step_at(float gone, float leaves, int left, float plain) {
    if (!layered()) {
        // One cloud is all about as far away, so its steps are all one
        // length, and what is left of the way is shared out evenly.
        return max(plain, (leaves - gone) / float(left));
    }
    // A layer runs from overhead to tens of kilometres off, and its steps
    // lengthen as they go: each is the same share of how far off it is, as a
    // pixel covers more of a cloud the further off the cloud is. Near the eye
    // that share would be nothing, so the steps there are as far off as
    // `begins`, where the share comes to a plain step.
    const float begins = plain / cloud.walk.x;
    const float at = max(gone, begins);
    // Steps that each go on by the same share multiply how far off the walk
    // is by the same number each time, so to be `leaves` off after `left` of
    // them that number is the `left`th root of how many times further that
    // is. Shared out evenly instead, sixty kilometres would make the steps
    // through the nearest clouds hundreds of metres long.
    const float needed = pow(max(leaves / at, 1.0), 1.0 / float(left)) - 1.0;
    return at * max(cloud.walk.x, needed);
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // Which way this pixel looks. The frame's way back from the screen gives
    // places measured from the camera, and a depth of 0 is infinitely far
    // off, so what it gives for one is the direction itself: its w is 0 and
    // is not divided by. The direction was once found by bringing back a
    // place 20 cm ahead in the world and taking the eye from it, and high up
    // those two numbers were too alike for 32 bits to tell apart: the clouds
    // shook (gfx::from_screen_about, issue #381).
    const float3 along = normalize(mul(frame.from_screen, float4(input.screen, 0.0, 1.0)).xyz);
    const float3 eye = frame.eye.xyz;

    // Where the line of sight enters and leaves the cloud's box (the "slab
    // method": for each of the three pairs of faces, where it crosses the
    // nearer and the further, and the box is the stretch inside all three).
    //
    // A layer's box is the layer's height and, across, as far as it is drawn
    // each way from the eye.
    float3 middle_of_box = cloud.centre.xyz;
    float3 half_box = cloud.half_size.xyz;
    if (layered()) {
        middle_of_box.xz = eye.xz;
        half_box.xz = float2(cloud.walk.y);
    }
    const float3 each = 1.0 / along;
    const float3 to_one = (middle_of_box - half_box - eye) * each;
    const float3 to_other = (middle_of_box + half_box - eye) * each;
    const float3 nearer = min(to_one, to_other);
    const float3 further = max(to_one, to_other);
    const float enters = max(max(nearer.x, nearer.y), max(nearer.z, 0.0));
    float leaves = min(min(further.x, further.y), further.z);
    if (layered()) {
        // No further than the layer is drawn, measured over the ground.
        leaves = min(leaves, cloud.walk.y / max(length(along.xz), 0.0001));
    }

    // The walk stops at what the scene drew. The depths count down from 1 at
    // the camera to 0 at the far distance (docs/notes/vulkan.md), so 0 is a
    // pixel where nothing was drawn.
    //
    // The pass may be drawing to a picture smaller than the scene's (drawn
    // apart at half size), so the depth is looked up by where the pixel is
    // across the picture and not by the pixel's own number.
    uint depths_wide, depths_high;
    depths.GetDimensions(depths_wide, depths_high);
    const int2 depths_size = int2(int(depths_wide), int(depths_high));
    const float depth = depths.Load(int3(depth_pixel(input.screen * 0.5 + 0.5, depths_size), 0)).r;
    if (depth > 0.0) {
        // Where the scene's surface is, from the camera: its length is how
        // far off it is.
        const float4 surface = mul(frame.from_screen, float4(input.screen, depth, 1.0));
        leaves = min(leaves, length(surface.xyz / surface.w));
    }
    // No cloud on this line of sight: a veil that adds nothing and lets
    // everything through leaves the pixel as it was. A layer asked for no
    // cover is a clear sky, and is not walked through at all: the noise that
    // roughens the clouds' outlines could otherwise lift a thin cloud out of
    // the one place in the sky most given to it.
    if (leaves <= enters || (layered() && cloud.layer.x <= 0.0)) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    Blob blobs[BLOBS];
    heap(blobs);

    // Evenly spaced steps would show as bands, so each pixel starts a
    // different part of a step in, by a pattern that looks random
    // ("interleaved gradient noise"), and a different part each frame when
    // frames are being mixed (frame.time.y counts them, and z says they
    // are), which then averages it away.
    const float2 pixel = input.position.xy + 5.588238 * frame.time.y * frame.time.z;
    const float start = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    // A step is a fiftieth of the cloud's height, and longer far away, where
    // a pixel covers more of the cloud than that (step_at).
    // The first step is the length the steps have where the walk begins:
    // it is what the walk's start is moved by from pixel to pixel, and a
    // start moved by less than a whole step leaves the steps showing as
    // ripples on the cloud.
    const int steps = int(cloud.shape.y);
    const float shortest = cloud.half_size.y / 25.0;
    const float plain = layered() ? shortest : max(shortest, 0.003 * enters);
    float step = step_at(enters, leaves, steps, plain);
    // How many metres of clear air one "how far inside" below nothing is
    // worth at least. Outside the heap, the smallest blob's radius. In a
    // layer, the map's ranks rise by at most 3.5 in the width of a small
    // cloud (measured), and the height's share by at most 2 in the height
    // of the layer.
    const float smallest = layered()
        ? min(layer_soft() * cloud.layer.y / 4.0, cloud.half_size.y)
        : 0.55 * cloud.half_size.y;
    // And how far below nothing the air is clear from.
    const float clear_below = layered() ? LAYER_SPARE : JOINED;

    // The light from above and from below, for the light of the sky: what a
    // white matt surface facing up, and one facing down, gathers.
    const float3 from_above = matt_light_on(float3(0.0, 1.0, 0.0)) * frame.surroundings_tint.rgb;
    const float3 from_below = matt_light_on(float3(0.0, -1.0, 0.0)) * frame.surroundings_tint.rgb;
    // The lamps' light where nothing is in the way. The frame's colours are
    // what a white surface facing the lamp sends back, which is the light
    // arriving divided by pi.
    const float3 sun = frame.sun_colour.rgb * PI;
    const float3 second = frame.second_colour.rgb * PI;

    float3 light = float3(0.0);
    // The share of what is behind that still gets through.
    float through = 1.0;
    // For where, on average, the cloud this pixel sees is.
    float distance_sum = 0.0;
    float weight_sum = 0.0;
    // The way through the box is cut into stretches a step long, the first
    // beginning up to a step before the box so that where they fall differs
    // from pixel to pixel. Each is looked at in its middle, and the first
    // and the last count only for the part of them that is inside: cut
    // short like that, a cloud meets a hillside without a ragged edge.
    float gone = enters - (1.0 - start) * step;
    for (int i = 0; i < steps && gone < leaves && through > 0.01; ++i) {
        // While plain steps would cover what is left of the way, this is a
        // plain step. When they would not, the walk is coarser, which is
        // better than a cloud that is missing.
        step = step_at(gone, leaves, steps - i, plain);
        const float from = max(gone, enters);
        // Not less than nothing: the first stretch begins up to a step before
        // the box, and a step worked out from there can be a little shorter
        // than the one the start was moved by, and end before the box does
        // begin. A length below nothing would add light where it should take
        // it away.
        const float length = max(min(gone + step, leaves) - from, 0.0);
        const float middle = from + 0.5 * length;
        const float3 place = eye + along * middle;
        const float inside = inside_at(place, blobs);
        if (inside <= -spare()) {
            // Outside every blob, where there is no cloud: stride as far
            // as the nearest blob's surface can be, and a step at least.
            // A stride is a whole number of steps, so that the steps stay
            // where the pixel's own start put them. A stride of any length
            // would land every pixel the same way short of the cloud, and
            // the steps would show on it as evenly spaced ripples.
            const float stride = (-inside - clear_below) * smallest - 0.5 * step;
            gone += step * max(1.0, floor(stride / step));
            continue;
        }
        const float thickness = thickness_at(place, inside, true);
        if (thickness <= 0.0) {
            gone += step;
            continue;
        }
        // The share of light lost in a metre here.
        const float lost = thickness * cloud.centre.w;
        float3 arriving = float3(0.0);
        if (any(sun > 0.0)) {
            arriving += from_lamp(place, frame.towards_sun.xyz, sun, -along, blobs, start);
        }
        if (any(second > 0.0)) {
            arriving += from_lamp(place, frame.towards_second.xyz, second, -along, blobs, start);
        }
        // The sky's light comes from every side, so it is passed on evenly:
        // mostly the sky above near the top, and less of it, with some of
        // what is below, near the base.
        const float height = saturate((place.y - (cloud.centre.y - cloud.half_size.y)) /
                                      (2.0 * cloud.half_size.y));
        arriving += from_above * lerp(0.35, 1.0, height) + from_below * 0.35 * (1.0 - height);

        // What this step adds, and what it takes away. Over a step the
        // cloud both sends light and dims what it sent a moment before, and
        // adding the two up exactly (Hillaire's "energy-conserving
        // integration") gives the same answer for long steps as for short
        // ones, which the plain sum does not.
        const float kept = exp(-lost * length);
        light += through * arriving * (1.0 - kept);
        distance_sum += through * (1.0 - kept) * middle;
        weight_sum += through * (1.0 - kept);
        through *= kept;
        gone += step;
    }
    if (weight_sum <= 0.0) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    // The walk stops when a hundredth gets through; counted as none, so a
    // thick cloud hides what is behind it completely.
    through = saturate((through - 0.01) / 0.99);

    // The cloud is itself seen through the air in front of it. The air is
    // looked up once, at the cloud's average distance: its light is dimmed
    // as a surface's there would be, and it hides as much of the air's own
    // light behind it as it hides of the picture.
    const float3 seen_at = eye + along * (distance_sum / weight_sum);
    const float3 air = through_air(float3(0.0), seen_at);
    return float4(through_air(light, seen_at) - air * through, through);
}
