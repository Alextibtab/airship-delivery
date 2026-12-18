// Mixes each new frame into the frames before it.
//
// This is the heart of temporal anti-aliasing (docs/notes/anti-aliasing.md).
// Every frame is drawn from a different spot inside the pixel, and what goes
// to the screen is not that frame but a running mix: mostly the mix so far,
// called the history, with a little of the new frame added. After a dozen
// frames a pixel on an edge holds the share of itself that the edge covers.
//
// The danger is that the history is of a moment ago. Where the picture has
// changed since, mixing it in leaves a ghost of what was there. So before it
// is used, the history is checked against the new frame: it is pulled in to
// the range of colours the new frame has around that pixel, and a history
// that looks nothing like its surroundings is pulled all the way.
//
// This pass reads both from the same pixel, which is right only while
// nothing moves. Following what moves is a later piece.

// The frame just drawn and the mix so far, each with a sampler: bindings 0
// and 1 of set 0, as gfx::create_screen_source_layout makes them for two
// pictures (history_pictures in src/gfx/history.cppm).
[[vk::binding(0, 0)]] Sampler2D fresh;
[[vk::binding(1, 0)]] Sampler2D history;

// The settings, sent with the draw as push constants. They must match
// HistoryConstants in src/gfx/history.cppm.
struct HistoryConstants {
    // How much of the result is the new frame, from 0 to 1. At 1 the history
    // is not read at all, which is how the first frame is drawn.
    float fresh_share;
    // How far from its surroundings the history may be: this many standard
    // deviations either side of the mean of the new frame's nine pixels
    // there.
    float spread;
};
[[vk::push_constant]] HistoryConstants settings;

struct VertexOutput {
    float4 position : SV_Position;
    float2 uv;
};

// One triangle that covers the whole image, worked out from each corner's
// number alone. shaders/display.slang explains it.
[shader("vertex")]
VertexOutput vertex_main(uint corner : SV_VertexID) {
    VertexOutput output;
    output.uv = float2(float(corner & 1u), float((corner >> 1u) & 1u)) * 2.0;
    output.position = float4(output.uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

float largest(float3 colour) {
    return max(colour.r, max(colour.g, colour.b));
}

// The scene's light has no upper limit: a glint may be a thousand times a
// wall. Averaged as it is, one frame's glint would outweigh every other frame
// and the pixel would flicker. So the mixing is done on light squeezed into
// 0 to 1, by dividing by one more than its largest part, and the result is
// let out again. Squeezing by the largest part, and not each part by itself,
// keeps the colour's hue. (AMD's "reversible tone mapper", which Bevy's
// shader names as its source; Filament does the same.)
float3 squeezed(float3 light) {
    return light / (1.0 + largest(light));
}

// The most that squeezed light is allowed to be. Squeezed light never quite
// reaches 1, but a float can round it there, and a mix of colours can pass
// it; let out, either would be infinite or turned over, for good: the result
// is the next frame's history. Held to this it lets out to 32767 at most,
// which a 16-bit float, as the renderer's pictures are made of, can hold.
static const float most_squeezed = 1.0 - 1.0 / 32768.0;

// The other way, for a colour whose parts are from nothing to most_squeezed.
float3 let_out(float3 colour) {
    return colour / (1.0 - largest(colour));
}

// Colours are compared as brightness and two differences of colour, not as
// red, green and blue. The range of a neighbourhood is then long in
// brightness, where edges differ, and narrow in colour, and a history of the
// wrong colour is caught even when its red, green and blue are each in
// range. This way of splitting a colour is called YCoCg.
float3 as_brightness_and_colour(float3 colour) {
    return float3(0.25 * colour.r + 0.5 * colour.g + 0.25 * colour.b,
                  0.5 * colour.r - 0.5 * colour.b,
                  -0.25 * colour.r + 0.5 * colour.g - 0.25 * colour.b);
}

float3 as_red_green_blue(float3 split) {
    return float3(split.x + split.y - split.z, split.x + split.z, split.x - split.y - split.z);
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    uint width;
    uint height;
    fresh.GetDimensions(width, height);
    const float2 pixel = 1.0 / float2(float(width), float(height));

    // The new frame at this pixel and the eight round it: their mean, and how
    // far they spread from it. At the picture's edge the sampler repeats the
    // edge pixel. (SampleLevel names the level of detail itself, so it may be
    // called in a loop; plain Sample may not.)
    float3 round[9];
    float3 sum = float3(0.0);
    float3 here = float3(0.0);
    float3 as_drawn = float3(0.0);
    for (int down = -1; down <= 1; down++) {
        for (int across = -1; across <= 1; across++) {
            const float2 at = input.uv + float2(float(across), float(down)) * pixel;
            const float3 light = fresh.SampleLevel(at, 0.0).rgb;
            const float3 one = as_brightness_and_colour(squeezed(light));
            round[(down + 1) * 3 + across + 1] = one;
            sum += one;
            if (across == 0 && down == 0) {
                here = one;
                as_drawn = light;
            }
        }
    }
    // The same for every pixel of the draw, so the GPU's working out of
    // levels of detail is not upset by leaving early.
    // The new frame goes out exactly as it was drawn, not squeezed and let
    // out again, which would cost the brightest light its last digits.
    if (settings.fresh_share >= 1.0) {
        return float4(as_drawn, 1.0);
    }
    const float3 mean = sum / 9.0;
    // The standard deviation: the root of the mean of the squares of how far
    // each is from the mean. (The shorter sum, the mean of the squares less
    // the square of the mean, takes one large number from another nearly the
    // same, and for very bright flat light what is left is all rounding: a
    // range where there should be none.)
    float3 squares = float3(0.0);
    for (int each = 0; each < 9; each++) {
        const float3 off = round[each] - mean;
        squares += off * off;
    }
    const float3 deviation = sqrt(squares / 9.0);

    float3 before = as_brightness_and_colour(squeezed(history.SampleLevel(input.uv, 0.0).rgb));
    // A number that is not a number, once in the history, would be mixed into
    // every frame after it and never leave.
    if (any(isnan(before)) || any(isinf(before))) {
        before = here;
    }
    before = clamp(before, mean - settings.spread * deviation, mean + settings.spread * deviation);
    const float3 mixed = as_red_green_blue(lerp(before, here, settings.fresh_share));
    // Brightness and the two differences were each held to their own range,
    // and three numbers each in range can still put together into a colour
    // with less than no blue, say, or with more red than squeezed light can
    // have, which is short of 1. There is no such light, it would be the
    // next frame's history, and past 1 letting it out would turn it over.
    return float4(let_out(clamp(mixed, 0.0, most_squeezed)), 1.0);
}
