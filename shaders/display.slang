// Brings the finished picture of the scene to the window.
//
// The scene is not drawn straight to the window's image. It is drawn to an
// image the renderer owns, which holds light in its real range: a sunlit
// white wall may be 5, and the sun's glint on metal 50, where a screen's
// brightest white is 1. This shader copies that picture to the window's
// image, pixel for pixel, and on the way brings the light into the range a
// screen can show. That is called tone mapping.
//
// A shader like this, which fills the whole image it draws to and reads
// another image to do it, is called a full-screen pass.

// The scene's picture, with a sampler: binding 0 of set 0. This matches
// gfx::create_screen_source_layout in src/gfx/screen.cpp.
[[vk::binding(0, 0)]] Sampler2D scene;

// The settings, sent with the draw as push constants. They must match
// DisplayConstants in src/gfx/renderer.cpp.
struct DisplayConstants {
    // What the scene's light is multiplied by before anything else: a
    // camera's exposure. 1 leaves it as it is.
    float exposure;
    // Which curve brings the light into range: one of the TONE_MAP numbers
    // below, which are gfx::ToneMap's.
    uint tone_map;
    // How much noise is added just before the colour is rounded to the
    // window's 8 bits, in steps of those 8 bits either way. 0 adds none.
    float rounding_noise;
    // The frame's number, so that the noise is another pattern in every
    // frame.
    uint frame;
    // 1 if the image drawn to keeps its colours in the sRGB encoding, which
    // the GPU then applies to what this shader returns; 0 if it keeps the
    // numbers as they are.
    uint encoded;
};
[[vk::push_constant]] DisplayConstants display;

static const uint TONE_MAP_CLAMP = 0;
static const uint TONE_MAP_REINHARD = 1;
static const uint TONE_MAP_ACES = 2;
static const uint TONE_MAP_NEUTRAL = 3;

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

// The curves. Each takes light of any brightness and returns a colour from 0
// to 1. docs/notes/tone-mapping.md compares them.

// Reinhard's: x / (1 + x), on each of red, green and blue. The simplest curve
// that never reaches 1. Light of 1 comes out at a half, so the whole picture
// is dimmer and flatter than the others make it.
float3 reinhard(float3 light) {
    return light / (1.0 + light);
}

// Krzysztof Narkowicz's fit to the film industry's ACES curve, on each of
// red, green and blue: more contrast in the middle, a gentle roll-off at the
// top, and bright colours drift towards white as film does. Dark colours come
// out a little darker and strong colours a little shifted.
// https://knarkowicz.wordpress.com/2016/01/06/aces-filmic-tone-mapping-curve/
float3 aces(float3 light) {
    const float3 curve = (light * (2.51 * light + 0.03)) / (light * (2.43 * light + 0.59) + 0.14);
    return saturate(curve);
}

// The Khronos group's "PBR Neutral" curve. It leaves anything dimmer than
// about 0.8 very nearly as it was, so a material's own colour arrives on
// screen as its maker chose it, and only compresses what is brighter,
// fading it towards white.
// https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral
float3 neutral(float3 light) {
    const float start_compression = 0.8 - 0.04;
    const float desaturation = 0.15;

    // A small correction near black, which stands for the light a surface
    // reflects whatever its colour.
    const float darkest = min(light.r, min(light.g, light.b));
    const float offset = darkest < 0.08 ? darkest - 6.25 * darkest * darkest : 0.04;
    light -= offset;

    const float peak = max(light.r, max(light.g, light.b));
    if (peak < start_compression) {
        return light;
    }
    // The brightest of the three is squeezed into what room is left below 1,
    // and the other two are scaled with it, which keeps the colour's hue.
    const float room = 1.0 - start_compression;
    const float new_peak = 1.0 - room * room / (peak + room - start_compression);
    light *= new_peak / peak;
    // The brighter it was, the more it fades towards white.
    const float fade = 1.0 - 1.0 / (desaturation * (peak - new_peak) + 1.0);
    return lerp(light, float3(new_peak), fade);
}

// Three numbers from 0 to 1 that look random, from three whole numbers: Mark
// Jarzynski and Marc Olano's "pcg3d" ("Hash Functions for GPU Rendering",
// Journal of Computer Graphics Techniques, 2020). Each whole number is
// multiplied and added to until its bits are thoroughly mixed with the other
// two's, so that neighbouring pixels and neighbouring frames get numbers
// that have nothing to do with each other.
float3 scattered(uint3 from) {
    uint3 mixed = from * 1664525u + 1013904223u;
    mixed.x += mixed.y * mixed.z;
    mixed.y += mixed.z * mixed.x;
    mixed.z += mixed.x * mixed.y;
    mixed ^= mixed >> 16u;
    mixed.x += mixed.y * mixed.z;
    mixed.y += mixed.z * mixed.x;
    mixed.z += mixed.x * mixed.y;
    return float3(mixed) * (1.0 / 4294967296.0);
}

// The sRGB encoding and its undoing, as the standard gives them: a straight
// line near black and a power curve above it. The GPU does the first by
// itself when it writes to an sRGB image; they are here because the noise
// below has to be added to the encoded number, the one that gets rounded.
float3 to_srgb(float3 colour) {
    return lerp(colour * 12.92, 1.055 * pow(max(colour, 1e-6), 1.0 / 2.4) - 0.055,
                step(0.0031308, colour));
}

float3 from_srgb(float3 encoded) {
    return lerp(encoded / 12.92, pow((encoded + 0.055) / 1.055, 2.4), step(0.04045, encoded));
}

// The window's image keeps each of red, green and blue as one of 256 steps,
// and the GPU rounds to the nearest. Across a slow change of colour (the sky,
// the far sea) each step is then a band many pixels wide with a visible edge.
// Adding a little noise first makes a colour that lies between two steps come
// out as a mix of both, more of the nearer one, and the edge becomes a grain
// too fine to see. This is called dithering (docs/notes/tone-mapping.md,
// "Rounding to the window's 8 bits").
//
// The noise is two random numbers added together, which makes small nudges
// likelier than large ones (a triangle, not a flat spread): with that shape
// the grain is equally strong whatever the colour beneath it, so it does
// not come and go across the picture. It is a different pattern in every
// frame, or it would sit on the glass like dirt.
float3 before_rounding(float3 colour, float2 pixel) {
    const uint3 here = uint3(uint2(pixel), 2u * display.frame);
    const float3 either_way = scattered(here) + scattered(here + uint3(0u, 0u, 1u)) - 1.0;
    const bool encoded = display.encoded != 0u;
    const float3 kept = encoded ? to_srgb(colour) : colour;
    // No noise at black and at white, and less within half a step of them:
    // there is nothing beyond either to mix with, and black should stay black.
    const float3 room = saturate(2.0 * 255.0 * min(kept, 1.0 - kept));
    const float3 nudged = saturate(kept + display.rounding_noise * room * either_way / 255.0);
    return encoded ? from_srgb(nudged) : nudged;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    const float3 light = scene.Sample(input.uv).rgb * display.exposure;
    float3 colour;
    switch (display.tone_map) {
    case TONE_MAP_REINHARD:
        colour = reinhard(light);
        break;
    case TONE_MAP_ACES:
        colour = aces(light);
        break;
    case TONE_MAP_NEUTRAL:
        colour = neutral(light);
        break;
    default:
        // No curve: everything brighter than 1 is cut off at 1, which is what
        // the window's image would do to it anyway.
        colour = saturate(light);
        break;
    }
    if (display.rounding_noise > 0.0) {
        // SV_Position in a fragment shader is the pixel's own place on the
        // image, counted in pixels from the top left.
        colour = before_rounding(saturate(colour), input.position.xy);
    }
    return float4(colour, 1.0);
}
