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
// And the history is of where things were. When the camera has moved, what
// is at this pixel now was at another a moment ago, and that is where its
// history has to be read from. The new frame's depths say where each pixel
// is in the world, and one matrix takes that to where the last frame drew
// it. That follows the camera. A thing that moved by itself went further,
// and a picture drawn after the scene says how much further (gfx::Movement,
// shaders/moved.slang).

// The frame just drawn, the mix so far, the frame's depths and how far each
// moving thing moved, each with a sampler: bindings 0 to 3 of set 0, as
// gfx::create_screen_source_layout makes them for four pictures
// (history_pictures in src/gfx/history.cppm). The sampler reads the one
// nearest pixel and repeats the edge (gfx::create_screen_sampler). Depth is
// in the red part: 1 at the camera and 0 infinitely far away. How far a
// thing moved is in red and green, across and down, in pictures: 1 is the
// whole width or height. Nothing there means it did not move by itself.
[[vk::binding(0, 0)]] Sampler2D fresh;
[[vk::binding(1, 0)]] Sampler2D history;
[[vk::binding(2, 0)]] Sampler2D depth;
[[vk::binding(3, 0)]] Sampler2D moved_by_itself;

// The settings, sent with the draw as push constants. They must match
// HistoryConstants in src/gfx/history.cppm.
struct HistoryConstants {
    // Takes a place in this frame, as the shader's -1 to 1 across and down
    // and its depth, to the same place in the last frame: the last frame's
    // view and projection times the inverse of this one's. With a still
    // camera it changes nothing.
    float4x4 back;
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

// The history at a place that is, as a rule, between its pixels.
//
// Taking the nearest pixel would make the picture jump a pixel at a time as
// the camera turns. Blending the four round the place evenly ("bilinear")
// blurs a little, and the blurred result is the next frame's history, to be
// blurred again: after a second of turning the picture is soft. So the
// sixteen round the place are used, weighted along each direction by a
// curve that goes through the pixels' own values and is a little negative
// one pixel out, which sharpens as much as the blending blurs. The curve is
// the Catmull-Rom spline. (Bevy, Godot and Filament all read the history
// this way, folding the sixteen into five or nine blended reads; here they
// are read one by one, which is plainer and slower.)
//
// `place` is in pixels, with the middle of the first pixel at 0. At a whole
// number the weights are exactly 0, 1, 0, 0 and the pixel is read as it is,
// with nothing of its neighbours, however bright they are.
float3 history_at(float2 place, float2 size) {
    const float2 whole = floor(place);
    const float2 part = place - whole;
    // The curve's four weights for a place `part` of the way from one pixel
    // to the next: for the pixel before, the two either side, and the one
    // after. They add up to 1. At part 0 they are 0, 1, 0, 0; half way,
    // -1/16, 9/16, 9/16, -1/16.
    const float2 weights[4] = {
        part * (-0.5 + part * (1.0 - 0.5 * part)),
        1.0 + part * part * (-2.5 + 1.5 * part),
        part * (0.5 + part * (2.0 - 1.5 * part)),
        part * part * (-0.5 + 0.5 * part),
    };
    float3 sum = float3(0.0);
    for (int down = 0; down < 4; down++) {
        for (int across = 0; across < 4; across++) {
            const float2 at = (whole + float2(float(across - 1), float(down - 1)) + 0.5) / size;
            sum += history.SampleLevel(at, 0.0).rgb * weights[across].x * weights[down].y;
        }
    }
    // The negative weights can leave less than no light beside a bright edge.
    return max(sum, 0.0);
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    uint width;
    uint height;
    fresh.GetDimensions(width, height);
    const float2 size = float2(float(width), float(height));
    const float2 pixel = 1.0 / size;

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

    // Where this place was in the last frame. The depth used is the nearest
    // of five: this pixel's and four two pixels off, at the corners. On the
    // edge of something near, a pixel may show the far thing behind it this
    // frame and the near thing the next; going by the nearest keeps the whole
    // edge with the near thing, whose edge it is. (Bevy's choice of pixels;
    // its shader gives the 2014 talk "High-Quality Temporal Supersampling",
    // slide 27, as the source.)
    static const float2 corners[5] = {
        float2(0.0, 0.0), float2(-2.0, -2.0), float2(2.0, -2.0), float2(-2.0, 2.0), float2(2.0, 2.0),
    };
    float2 nearest_at = input.uv;
    float nearest = -1.0;
    for (int corner = 0; corner < 5; corner++) {
        // Held inside the picture, as the sampler would hold it, so that the
        // place the depth is from is the place it is taken to be from.
        const float2 at = clamp(input.uv + corners[corner] * pixel, 0.5 * pixel, 1.0 - 0.5 * pixel);
        const float there = depth.SampleLevel(at, 0.0).r;
        if (there > nearest) {
            nearest = there;
            nearest_at = at;
        }
    }
    // The matrix works in the shader's -1 to 1, where the picture is 2 wide
    // and 2 high.
    const float2 now = nearest_at * 2.0 - 1.0;
    const float4 was = mul(settings.back, float4(now, nearest, 1.0));
    // How far that place has come since the last frame, in pixels, taken back
    // from this pixel. Both are worked out so that a still camera comes to
    // exactly nothing and exactly this pixel's middle (input.position, which
    // is the pixel's own count and a half): the difference is taken between
    // two numbers on the same footing, before anything is rounded by a
    // change of footing. Even a hundred-thousandth of a pixel off, the curve
    // would let in that much of the neighbours, and next to light a thousand
    // times brighter that shows.
    //
    // A thing that moved by itself went further than that, and the picture
    // drawn after the scene says how much, read where the depth was: the
    // nearest thing round here is the one whose edge this is. Where it says
    // the place was behind the camera a frame ago, it says so with a move
    // further than any picture is wide, and the test below finds that the
    // place was not in the last frame.
    const float2 own = moved_by_itself.SampleLevel(nearest_at, 0.0).rg;
    const float2 moved = (was.xy / was.w - now) * 0.5 * size + own * size;
    const float2 from = input.position.xy + moved;
    // The place may not have been in the last frame at all: off its edge, or
    // behind the camera. Then there is no history for it and the new frame
    // is shown alone. Written so that a number that is not a number, which
    // fails every comparison, counts as not there. A number
    // without end passes some of them (anything divided by it is nothing,
    // which is a place on the screen), so those are asked after by name.
    const bool was_there =
        all(isfinite(was)) && was.w > 0.0 && all(from >= 0.0) && all(from <= size);
    if (!was_there) {
        return float4(as_drawn, 1.0);
    }
    float3 before = as_brightness_and_colour(squeezed(history_at(from - 0.5, size)));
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
