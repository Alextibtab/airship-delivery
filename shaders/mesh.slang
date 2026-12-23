// Draws a mesh whose corners each carry a position, a colour, a place on a
// texture and the direction the surface faces, lit by one sun.
//
// A shader is a small program that runs on the GPU. Two kinds are needed to draw
// anything. The vertex shader runs once per corner of a triangle and says where
// on screen that corner is. The fragment shader then runs once per pixel the
// triangle covers and says what colour that pixel is. Values the vertex shader
// returns, such as the colour here, are blended smoothly across the triangle
// before the fragment shader sees them.

// What both of this file's shaders are given: the corners, the values sent
// with each draw and the values for the whole frame.
#include "mesh-inputs.slang"

struct VertexOutput {
    // SV_Position marks the value the GPU uses as the corner's position, in
    // clip space (docs/notes/maths.md).
    float4 position : SV_Position;
    float4 colour;
    float2 uv;
    // The direction the surface faces, in the world.
    float3 normal;
    // Where on the surface this is, in the world. The fragment shader needs
    // it to know which way the camera is from here.
    float3 world;
    // The corner's tangent, turned to the world like the normal, with its
    // fourth number as it came.
    float4 tangent;
};

// The pictures of the material being drawn, each together with its sampler
// (the rules for reading it): bindings 0 to 2 of set 1, the material's set.
// These match gfx::create_material_layout and gfx::MaterialPictures.
//
// The surface's colour.
[[vk::binding(0, 1)]] Sampler2D base_colour;
// What the surface is made of at each place on it, packed as glTF packs it:
// green is how rough and blue is how metallic. Red and alpha are not read (a
// file is free to keep something else there). Unlike the colour, these
// numbers are used as stored: the GPU does not treat them as sRGB.
[[vk::binding(1, 1)]] Sampler2D metal_rough;
// Which way the surface faces at each place on it, relative to the mesh's own
// normal: a "normal map". Each colour from 0 to 1 stands for a number from -1
// to 1. Red is how far the surface leans along the tangent, green along the
// third direction, and blue is how much it still faces straight out.
[[vk::binding(2, 1)]] Sampler2D normal_map;

[shader("vertex")]
VertexOutput vertex_main(VertexInput input) {
    VertexOutput output;
    // mul(matrix, vector) is the shader's way of writing matrix * vector. The
    // 1.0 marks this as a position, which a matrix may move, as opposed to a
    // direction, which it may only turn.
    const float4 in_world = mul(draw.model, float4(input.position, 1.0));
    output.position = mul(frame.view_projection, in_world);
    output.world = in_world.xyz;
    // Done here, once a corner, and not once a pixel. Blending the product
    // across the triangle gives the same answer as multiplying the blend.
    output.colour = float4(input.colour, 1.0) * draw.colour;
    output.uv = input.uv;
    // A direction is turned by the matrix but not moved, so only its top left
    // three by three part applies. This is right as long as the matrix does
    // not stretch the mesh more one way than another; none of ours does.
    const float3x3 turn = float3x3(draw.model);
    // A matrix that mirrors the mesh (a negative scale, which a glTF node may
    // have) also reverses the order of each triangle's corners on screen, so
    // the GPU takes the outside of the mesh for the back, and the fragment
    // shader would turn the normal inwards. The determinant is negative for
    // exactly those matrices. Turning the normal round here, once, lets the
    // fragment shader's rule stand: seen from the "back", turn it round.
    const float side = determinant(turn) < 0.0 ? -1.0 : 1.0;
    output.normal = side * mul(turn, input.normal);
    // The tangent lies in the surface, and is turned with it. It is turned
    // round with the normal too, so that the fragment shader's rule for a
    // surface seen from the "back" (turn all three directions round) gives
    // back the right ones for a mirrored mesh.
    output.tangent = float4(side * mul(turn, input.tangent.xyz), input.tangent.w);
    return output;
}

// The lighting below is the "metallic-roughness" model that glTF files are
// written for, from appendix B of the glTF 2.0 specification, so that a
// material looks here much as it does in the program that made it.
// docs/notes/materials.md goes through it in words; the short version:
//
// Light leaves a surface in two ways. Some goes a little way in, is coloured
// by the stuff and comes back out in every direction ("diffuse"). The rest
// bounces off the top like a ball off a wall ("specular"), which is what a
// highlight is. Metals only do the second, and colour it; everything else
// does mostly the first, with a faint uncoloured second.

static const float pi = 3.14159265;
// The share of a tangent's squared length that must lie in the surface for
// it to say which way a picture runs: a thousandth of its length, which is
// an angle of about a twentieth of a degree from the normal.
static const float least_tangent_left = 1e-6;

// How far a place is moved off its surface, along the way the surface faces,
// before it is looked up on the sun's map (sun_reaching, below): this many
// widths of a map pixel for a surface edge-on to the sun, and less the more
// squarely it faces the sun.
static const float shadow_lift = 1.0;

// A surface that looks smooth is, close up, a landscape of tiny flat facets,
// each a perfect mirror. One of them sends the sun's light to the eye only if
// it faces exactly halfway between the two. This says how large a share of
// the facets do, given how far that halfway direction is from the direction
// the surface as a whole faces (`facing_halfway` is the cosine of the angle).
// A smooth surface has nearly all its facets facing one way, so the answer is
// huge for a small angle and next to nothing otherwise: a small, sharp
// highlight. A rough one spreads them out: a broad, dim one. The formula is
// known as GGX, or Trowbridge-Reitz.
float facets_facing(float facing_halfway, float alpha) {
    const float a2 = alpha * alpha;
    const float d = facing_halfway * facing_halfway * (a2 - 1.0) + 1.0;
    return a2 / (pi * d * d);
}

// On a rough surface some facets are hidden from the light, or from the eye,
// by their neighbours. This is the share that are not, already divided by the
// "4 (N.L) (N.V)" that the full formula ends with, which is how the
// specification writes it (the Smith "height-correlated" visibility).
float facets_visible(float facing_sun, float facing_eye, float alpha) {
    const float a2 = alpha * alpha;
    const float from_eye = facing_sun * sqrt(a2 + (1.0 - a2) * facing_eye * facing_eye);
    const float from_sun = facing_eye * sqrt(a2 + (1.0 - a2) * facing_sun * facing_sun);
    return 0.5 / (from_eye + from_sun);
}

// How much of a uniform glow from all around a surface bounces off its top:
// `x` is the share of its head-on reflection, `y` is added to it. The real
// answer has no formula and is usually looked up in a table worked out in
// advance; this is a curve fitted to that table, from "Physically Based
// Shading on Mobile" (Karis, Unreal Engine, 2014), as three.js r150 has it.
float2 glow_reflected(float roughness, float facing_eye) {
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    const float4 r = roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28 * facing_eye)) * r.x + r.y;
    return float2(-1.04, 1.04) * a004 + r.zw;
}

// The light a white matt surface gathers from the surroundings when it faces
// along `n`, one unit long: nine colours worked out in advance (spherical
// harmonics, gfx::matt_light), each multiplied by a simple shape in x, y and z
// and added up. The numbers are those shapes' constants, the same as in
// src/gfx/environment.cpp.
float3 matt_light_on(float3 n) {
    const float3 light = frame.matt_light[0].rgb * 0.282095 +
                         frame.matt_light[1].rgb * (0.488603 * n.y) +
                         frame.matt_light[2].rgb * (0.488603 * n.z) +
                         frame.matt_light[3].rgb * (0.488603 * n.x) +
                         frame.matt_light[4].rgb * (1.092548 * n.x * n.y) +
                         frame.matt_light[5].rgb * (1.092548 * n.y * n.z) +
                         frame.matt_light[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0)) +
                         frame.matt_light[7].rgb * (1.092548 * n.x * n.z) +
                         frame.matt_light[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
    // Nine numbers are an approximation, which can dip below nothing where
    // the surroundings are very dark on one side.
    return max(light, float3(0.0));
}

// The surface as it lay before its bumps, for the two rules below: the way
// it faced, `smooth`, unless the eye is behind that.
//
// The eye can be behind the smooth surface and still see it. Across a
// triangle of a curved mesh the normal is blended from the corners', and at
// the rim of a ball the blend leans past the camera while the triangle
// itself still faces it. Both rules below ask what is above the surface and
// what is below it as the eye sees it, and for an eye that is itself below
// there is no good answer: left alone, the first rule turned a reflection
// right round there, for a tilt of next to nothing. So the surface is
// tipped towards the eye until the eye is level with it, which takes the
// eye's own part out of `smooth`. A blended normal is an estimate in the
// first place, and one that has the surface facing away from a camera that
// can see it is out by at least that much.
float3 level_with(float3 smooth, float3 towards_eye) {
    const float behind = dot(smooth, towards_eye);
    if (behind >= 0.0) {
        return smooth;
    }
    const float3 tipped = smooth - behind * towards_eye;
    return tipped * rsqrt(max(dot(tipped, tipped), 1e-8));
}

// The way a bumped surface faces for what it mirrors. `normal` is the way it
// faces once a picture of bumps has tilted it, `smooth` the surface as it
// lay before (level_with, above), and `towards_eye` the way to the camera,
// all one unit long.
//
// A picture of bumps only changes which way a surface is taken to face. The
// surface itself stays where it was, so a dent has no wall. Tilt it far
// enough and the direction a mirror in it would show runs back through the
// object: a steep dent in a copper ball would show the ground under the
// ball, as though the ball were not in the way.
//
// What is done about it is what Blender's Cycles does when it is given such
// a picture, and Iray, and Blender's EEVEE until 3.6: turn the normal back
// towards the smooth surface, just far enough that the mirrored direction
// clears it. The other answer written about, fading such a reflection to
// black (Filament's notes, Godot), was tried here first and turns a dented
// metal into black pits, which no real one is.
//
// The sums are Cycles' rule (ensure_valid_specular_reflection), worked out
// again. Everything happens in the plane that holds `smooth` and `normal`;
// `sideways` is the direction in that plane along the surface. A normal
// tilted by an angle t from `smooth` mirrors the eye to a direction whose
// height above the surface is
//     eye_along * sin(2t) + eye_up * cos(2t),
// since mirroring turns a direction through twice the tilt. That is
// sqrt(a) * cos(2t - p), with `a` the squared length of the eye's part in
// the plane and p the eye's own angle from `smooth`. Setting it equal to
// the least height wanted and taking the largest tilt that gives it,
//     cos(2t) = (eye_up * clear - eye_along * sqrt(a - clear^2)) / a,
// and the cosine of the tilt itself follows from cos(2t) = 2 cos(t)^2 - 1.
// The three lengths are divided by sqrt(a) first, which leaves the answer
// as it was and `a` as 1: seen along the surface and across the tilt, the
// eye has next to no part in the plane, and the sum has to hold there too.
// With no part in the plane to speak of, every tilt mirrors the eye to a
// direction along the surface, and the normal is left alone.
//
// `clear` is a hundredth, so the mirrored direction just misses the surface.
// A camera that looks along the surface cannot ask for more than it gets
// itself: there the least height is nine tenths of the eye's own.
float3 turned_back(float3 normal, float3 smooth, float3 towards_eye) {
    const float3 mirrored = reflect(-towards_eye, normal);
    const float height = dot(mirrored, smooth);
    // Never less than nothing, but for rounding: level_with saw to that.
    const float eye_up = max(dot(towards_eye, smooth), 0.0);
    const float clear = min(0.9 * eye_up, 0.01);
    if (height >= clear) {
        return normal;
    }
    const float3 across = normal - dot(normal, smooth) * smooth;
    const float left = dot(across, across);
    if (left < 1e-12) {
        return normal;
    }
    const float3 sideways = across * rsqrt(left);
    const float eye_along = dot(towards_eye, sideways);
    const float a = eye_along * eye_along + eye_up * eye_up;
    if (a < 1e-12) {
        return normal;
    }
    const float in_plane = rsqrt(a);
    const float along = eye_along * in_plane;
    const float above = eye_up * in_plane;
    const float least = clear * in_plane;
    const float twice = above * least - along * sqrt(saturate(1.0 - least * least));
    const float up = sqrt(saturate(0.5 + 0.5 * twice));
    return sqrt(1.0 - up * up) * sideways + up * smooth;
}

// How much of a blurred reflection comes from above a plane, from 0 to 1.
// `height` is how far above the plane the mirrored direction points (1
// straight out of it, 0 along it) and `alpha` the roughness squared.
//
// A rough surface mirrors a spread of directions round the mirrored one,
// because its tiny facets lean every way. A facet that leans by an angle
// turns what it mirrors by twice that, so the facets that mirror something
// below the plane are those that lean towards it by more than half the
// mirrored direction's own angle above it. How the facets lean is the same
// spread the sun's highlight is drawn with (GGX), and the share of them that
// lean less than a slope x one way is
//     1/2 + 1/2 * x / sqrt(alpha^2 + x^2).
// With x the tangent of half the angle, which is height / (1 + cosine):
// everything, for a mirror or a direction well above the plane; a half, for
// a direction along it.
float share_above(float height, float alpha) {
    const float slope = height / (1.0 + sqrt(saturate(1.0 - height * height)));
    // The floor is only there for a mirror and a direction exactly along
    // the plane, which would divide nothing by nothing: a half.
    return 0.5 + 0.5 * slope / sqrt(max(alpha * alpha + slope * slope, 1e-30));
}

// How much a bumped surface's reflection of the surroundings is dimmed, once
// its normal has been turned back (`shiny`): 1 for not at all.
//
// A rough surface mirrors a spread of directions, and the part of the
// spread below the surface as it lies (`smooth`) would have to come through
// the object. Cycles follows a ray for each direction and drops those.
// That cannot be done here. The reflection is one read of a copy of the
// surroundings that was blurred ahead of time round the mirrored direction,
// with whatever lies below the surface blurred into it, and a read cannot
// be taken apart again. So the whole read is dimmed by an estimate of how
// much of the spread is above the surface. Nothing is removed: where the
// surroundings below a surface are much brighter than those above it, some
// of that brightness still shows in a rough dent.
//
// The estimate is the share above the surface over the share above the
// normal's own plane. Dividing by the second is what makes a surface its
// bumps do not tilt keep everything, as one with no bumps does. A rough
// surface whose normal has been turned back as far as it goes mirrors a
// direction along the surface and keeps little more than half; a mirror
// has no spread and keeps all.
float reflection_kept(float3 shiny, float3 smooth, float3 towards_eye, float roughness) {
    const float alpha = saturate(roughness) * saturate(roughness);
    const float3 mirrored = reflect(-towards_eye, shiny);
    const float over_surface = share_above(dot(mirrored, smooth), alpha);
    const float over_its_own = share_above(dot(mirrored, shiny), alpha);
    return saturate(over_surface / max(over_its_own, 1e-4));
}

// How much of what the sun's map holds round a place on it is no nearer the
// sun than `depth`: 1 if all of it, 0 if none. `on_map` runs from 0 to 1
// across the map.
//
// One read of the map compares the four pixels round a place and blends the
// four answers (the map's sampler does that), which softens an edge over one
// pixel. This makes four such reads, placed and weighted so that together
// they are the sixteen pixels round the place, weighted to fall away from
// the middle like a small tent: an edge three pixels soft for the price of
// four reads. The placing is Ignacio Castano's ("Shadow Mapping Summary", 2013),
// which Filament ships as its default and Bevy in the next size up.
float lit_share_still(float2 on_map, float depth, float map) {
    const float pixels = frame.shadow.y;
    // The place in pixels, and the corner between four pixels nearest to it.
    const float2 place = on_map * pixels;
    const float2 corner = floor(place + 0.5);
    // How far past that corner the place is, from 0 to 1 each way.
    const float2 past = place + 0.5 - corner;
    // Two reads each way. Each covers two pixels, and where between the two
    // it is made sets how the sampler shares its weight between them.
    const float2 weight_low = 3.0 - 2.0 * past;
    const float2 weight_high = 1.0 + 2.0 * past;
    const float2 low = (2.0 - past) / weight_low - 1.0;
    const float2 high = past / weight_high + 1.0;
    const float2 from = (corner - 0.5) / pixels;
    float share = 0.0;
    share += weight_low.x * weight_low.y *
             sun_map.SampleCmpLevelZero(float3(from + float2(low.x, low.y) / pixels, map), depth);
    share += weight_high.x * weight_low.y *
             sun_map.SampleCmpLevelZero(float3(from + float2(high.x, low.y) / pixels, map), depth);
    share += weight_low.x * weight_high.y *
             sun_map.SampleCmpLevelZero(float3(from + float2(low.x, high.y) / pixels, map), depth);
    share += weight_high.x * weight_high.y *
             sun_map.SampleCmpLevelZero(float3(from + float2(high.x, high.y) / pixels, map), depth);
    return share / 16.0;
}

// The same, read a different way at every pixel and in every frame, for when
// frames are mixed into the ones before them (smooth edges). A map's pixels
// are squares, and a shadow's edge read from them steps from one to the next.
// The filter above blurs the steps but always in the same places, so they
// survive any number of frames averaged. This reads eight places on a disc
// round the place instead, and turns the disc by a different angle at each
// pixel and in each frame: what one frame gets wrong the next gets wrong
// somewhere else, and the average of the frames is the edge without its
// steps. On one frame alone it is grainy, which is why it is only used when
// frames are mixed.
//
// The places are a "Vogel disc": each a golden angle round from the last and
// further out by the root of its number, which spreads any count of them
// evenly over a disc. The angle comes from "interleaved gradient noise"
// (Jorge Jimenez, "Next Generation Post Processing in Call of Duty: Advanced
// Warfare", 2014): a number from 0 to 1 that changes from pixel to pixel in
// a pattern with no clumps, moved along by a fixed step each frame. Bevy's
// "temporal" shadow filter is these two together.
static const float disc_radius = 1.5;
static const uint disc_reads = 8;
float lit_share_turning(float2 on_map, float depth, float map, float2 screen) {
    const float pixels = frame.shadow.y;
    const float2 at = screen + 5.588238 * frame.time.y;
    const float noise = frac(52.9829189 * frac(dot(at, float2(0.06711056, 0.00583715))));
    const float turn = noise * 6.2831853;
    const float golden_angle = 2.3999632;
    float share = 0.0;
    for (uint each = 0; each < disc_reads; each++) {
        const float out_by = disc_radius * sqrt((float(each) + 0.5) / float(disc_reads));
        const float angle = turn + golden_angle * float(each);
        const float2 off = out_by * float2(cos(angle), sin(angle)) / pixels;
        share += sun_map.SampleCmpLevelZero(float3(on_map + off, map), depth);
    }
    return share / float(disc_reads);
}

// Which of the two. The choice is the same for every pixel of a frame.
float lit_share(float2 on_map, float depth, float map, float2 screen) {
    if (frame.time.z > 0.5) {
        return lit_share_turning(on_map, depth, map, screen);
    }
    return lit_share_still(on_map, depth, map);
}

// How much of the sun's light one of the frame's maps says reaches a place in
// the world: 1 in the open, 0 in shadow, and between the two at a shadow's
// edge. `faces` is the way the surface there faces, one unit long. `screen`
// is the pixel being drawn, for the filter that changes from pixel to pixel.
float sun_reaching_by(uint map, float3 place, float3 faces, float2 screen) {
    const float pixel = frame.map_pixel[map];
    const float3 towards_sun = frame.towards_sun.xyz;
    // The map holds one depth for each of its pixels, and a pixel covers a
    // patch of the surface, most of which is nearer the sun or further than
    // the one depth kept. Compared exactly, half of every lit surface would
    // find itself behind its own entry in the map and be drawn in stripes of
    // its own shadow ("shadow acne"). So the place is moved off the surface
    // before it is looked up: along the way the surface faces, by more the
    // nearer the surface is to edge-on to the sun, where a pixel of the map
    // covers the most depth. The distance is in map pixels, because the
    // error is: a map that covers more ground moves the place further. That
    // is half of the cure. The other half is in how the map is drawn: every
    // depth in it is pushed away from the sun, also by more the more the
    // surface is tilted (PipelineOptions::slope_bias). The two together are
    // what Filament does, and the sizes are its sizes.
    const float facing_sun = saturate(dot(faces, towards_sun));
    const float edge_on = sqrt(1.0 - facing_sun * facing_sun);
    const float3 lifted = place + faces * (shadow_lift * edge_on * pixel);
    const float4 on_map = mul(frame.world_to_map[map], float4(lifted, 1.0));
    // Across the map x and y run from -1 to 1; a picture is read from 0 to 1.
    // Depth beyond either end of the map's reach is held to the end: beyond
    // the far end nothing is in shadow, and beyond the near end only what
    // the map has anything nearer than.
    return lit_share(on_map.xy * 0.5 + 0.5, saturate(on_map.z), float(map), screen);
}

// A colour for each of the sun's maps, for seeing which stretch of the view
// each covers (gfx::View::colour_stretches): red, green, blue and yellow,
// pale enough that what is lit and what is in shadow still shows.
static const float3 stretch_colours[4] = {
    float3(1.0, 0.45, 0.45), float3(0.45, 1.0, 0.45), float3(0.45, 0.55, 1.0), float3(1.0, 0.95, 0.35),
};

// How much of the sun's light reaches a place in the world: 1 in the open, 0
// in shadow, and between the two at a shadow's edge. `faces` is the way the
// surface there faces, one unit long, as the mesh has it and not as a
// picture of bumps tilts it. `stretch` is set to the colour of the map the
// place was read from (stretch_colours), mixed as the maps are where one
// hands over to the next, or white in a frame without shadows.
float sun_reaching(float3 place, float3 faces, float2 screen, out float3 stretch) {
    stretch = float3(1.0, 1.0, 1.0);
    // A frame without shadows. The same for every pixel of the frame, so no
    // pixel's neighbours disagree about whether the maps are read.
    if (frame.shadow.x <= 0.0) {
        return 1.0;
    }
    // Every distance here is how far ahead of the eye the place is, not how
    // far from it: that is how the maps' stretches and the shadows' reach
    // are given, and what each map was fitted to. A place off to one side is
    // further from the eye than it is ahead of it, and its map covers it.
    const float away = dot(frame.ahead, float4(place, 1.0));
    // The frame's shadows are divided among several maps, each covering a
    // stretch of the view: the first a short one by the eye, in fine detail,
    // and each after it more ground with the same pixels. The place is read
    // from the first whose stretch has not ended before it, which is the
    // sharpest that covers it.
    const uint count = uint(frame.shadow.x);
    uint map = count - 1;
    for (uint each = 0; each + 1 < count; each++) {
        if (away < frame.map_to[each]) {
            map = each;
            break;
        }
    }
    float share = sun_reaching_by(map, place, faces, screen);
    stretch = stretch_colours[map];
    // Each map but the first starts a little before the one before it ends.
    // (map_from is that start, or where this map took over if that is later,
    // so that the mix always begins at none of the further.) Over that overlap the place is read from both and the two are mixed,
    // going from all of the nearer at the overlap's start to all of the
    // further at its end. A shadow's edge is softer in the further map, and
    // without this a line would show across the ground where one map hands
    // over to the next. These reads are compared ones with no level of
    // detail to work out, so they may be made by some pixels and not others.
    if (map + 1 < count) {
        const float overlap_from = frame.map_from[map + 1];
        const float overlap_to = frame.map_to[map];
        if (away > overlap_from && overlap_to > overlap_from) {
            const float along = saturate((away - overlap_from) / (overlap_to - overlap_from));
            share = lerp(share, sun_reaching_by(map + 1, place, faces, screen), along);
            stretch = lerp(stretch, stretch_colours[map + 1], along);
        }
    }
    // Shadows fade away towards the distance they reach, so that where they
    // stop is not a line across the ground.
    return lerp(share, 1.0, smoothstep(frame.shadow.z, frame.shadow.w, away));
}

// The light that one source, from one direction, sends off a surface towards
// the eye: `light` is the source's light on a white surface facing it
// squarely, and `towards_light` the way to it, one unit long. The sun and
// every point light are added up with this. The rest is as light_from,
// below, explains.
float3 lit_by(float3 base, float metallic, float alpha, float3 normal, float3 shiny,
              float3 towards_eye, float facing_eye, float3 towards_light, float3 light) {
    // The cosine of the angle between two unit vectors is their dot product:
    // 1 when they agree, 0 at a right angle, negative when opposed. A surface
    // turned away from the light gets none of it. The matt light goes by the
    // way the bumped surface faces, and what is mirrored by `shiny`.
    const float matt_facing = saturate(dot(normal, towards_light));
    const float facing = saturate(dot(shiny, towards_light));
    // Halfway between the light and the eye: the way a facet has to face to
    // bounce the one to the other. If the two are exactly opposite there is
    // no halfway, and no light arrives from in front anyway.
    const float3 between = towards_light + towards_eye;
    const float3 halfway = dot(between, between) > 1e-8 ? normalize(between) : shiny;

    // Every surface reflects more at a glancing angle, up to everything when
    // seen edge-on, which is why a lake is a mirror far away and clear at
    // your feet. `glancing` is how far along that this is: 0 head-on, 1
    // edge-on (Schlick's approximation of Fresnel's equations).
    const float glancing = pow(1.0 - saturate(dot(towards_eye, halfway)), 5.0);
    // Head-on, things that are not metal reflect about 4% of the light
    // whatever colour they are; a metal reflects most of it, in its own
    // colour.
    const float plain_top = lerp(0.04, 1.0, glancing);
    const float3 metal_top = lerp(base, float3(1.0), glancing);

    // `light` is the light on a white surface facing the source, so the light
    // arriving is pi times that, and the diffuse part's division by pi has
    // already been done: both sides here are multiplied through by pi.
    float highlight = 0.0;
    if (facing > 0.0) {
        highlight = pi * facets_facing(saturate(dot(shiny, halfway)), alpha) *
                    facets_visible(facing, facing_eye, alpha) * facing;
    }
    return light *
           lerp(lerp(base * matt_facing, float3(highlight), plain_top), metal_top * highlight, metallic);
}

// The light of the point lights (gfx::PointLight) on a surface at `world`.
// Each falls off with the square of the distance, held at its size so that
// it does not grow without end close to it, and is brought smoothly to
// nothing at its reach by the window (1 - (d / reach)^4)^2, the one Frostbite
// and Unreal use, so that it ends without an edge.
float3 point_lights_on(float3 world, float3 base, float metallic, float alpha, float3 normal,
                       float3 shiny, float3 towards_eye, float facing_eye) {
    float3 total = float3(0.0);
    const uint count = uint(frame.light_count.x);
    for (uint index = 0; index < count; ++index) {
        const float3 to_light = frame.light_places[index].xyz - world;
        const float distance_squared = dot(to_light, to_light);
        const float reach = frame.light_places[index].w;
        const float ratio = distance_squared / (reach * reach);
        if (ratio >= 1.0) {
            continue;
        }
        const float size = frame.light_colours[index].w;
        const float window = saturate(1.0 - ratio * ratio);
        const float strength = window * window / max(distance_squared, size * size);
        // The way to the light, one unit long, whatever the strength's
        // floor; a surface right at the light's middle takes it as straight
        // in front.
        const float3 towards_light =
            distance_squared > 1e-12 ? to_light * rsqrt(distance_squared) : normal;
        total += lit_by(base, metallic, alpha, normal, shiny, towards_eye, facing_eye, towards_light,
                        frame.light_colours[index].rgb * strength);
    }
    return total;
}

// The light that leaves a surface of colour `base` at `world` towards the
// eye. `normal` is the way the surface faces and `towards_eye` the way to the
// camera, both one unit long. `sunlit` is how much of the sun's light gets
// there (sun_reaching). `shiny` is the way it faces for what it mirrors
// (turned_back, above) and `kept` how much of the surroundings' reflection
// gets through (reflection_kept): `normal` itself and all of it, for a
// surface with no bumps.
float3 light_from(float3 world, float3 base, float metallic, float roughness, float3 normal, float3 shiny,
                  float3 towards_eye, float kept, float sunlit) {
    // Which of the surroundings' blurred copies a surface this rough
    // reflects: the first for a mirror, the last for the roughest.
    const float blurred_copy = saturate(roughness) * frame.roughest_level.x;
    // A roughness of zero is a perfect mirror, in which the sun, a single
    // direction here, would be a highlight of no size and endless brightness.
    // 0.089 is the lower limit Filament uses, small enough to look polished.
    // The surroundings have no such trouble, and are read above as asked.
    roughness = clamp(roughness, 0.089, 1.0);
    // Squared, because that makes equal steps of roughness look like equal
    // steps (the specification's rule).
    const float alpha = roughness * roughness;
    // The eye can end up just behind a surface where normals are blended
    // across a curved mesh; the small lower limit keeps the sums away from
    // zero there.
    const float facing_eye = max(abs(dot(shiny, towards_eye)), 1e-4);

    const float3 sun = lit_by(base, metallic, alpha, normal, shiny, towards_eye, facing_eye,
                              frame.towards_sun.xyz, frame.sun_colour.rgb * sunlit);
    const float3 lamps =
        point_lights_on(world, base, metallic, alpha, normal, shiny, towards_eye, facing_eye) +
        lit_by(base, metallic, alpha, normal, shiny, towards_eye, facing_eye,
               frame.towards_second.xyz, frame.second_colour.rgb);

    // The sky and everything else round the scene. The same split as for the
    // sun. The matt part is the light gathered from the whole half of the
    // world the surface faces. The shiny part is the surroundings as seen in
    // the surface: read along the direction a mirror would show, from the
    // copy blurred for this roughness, times how much of a glow bounces off
    // the top at this angle. (Adding up light times material over every
    // direction is too slow, so each is added up alone, ahead of time, and
    // the two answers multiplied: the "split sum".)
    const float3 matt = matt_light_on(normal) * frame.surroundings_tint.rgb;
    const float3 mirrored = reflect(-towards_eye, shiny);
    const float3 seen_in_it =
        surroundings.SampleLevel(mirrored, blurred_copy).rgb * kept * frame.surroundings_tint.rgb;
    const float2 glow = glow_reflected(roughness, facing_eye);
    const float plain_glow = 0.04 * glow.x + glow.y;
    const float3 not_metal = base * (1.0 - plain_glow) * matt + plain_glow * seen_in_it;
    const float3 metal = (base * glow.x + glow.y) * seen_in_it;
    const float3 from_surroundings = lerp(not_metal, metal, metallic);

    return sun + lamps + from_surroundings;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input, bool is_front : SV_IsFrontFace) : SV_Target {
    // Blending across the triangle leaves the normal slightly short, so it is
    // made one unit long again. Triangles are drawn from both sides; seen
    // from behind, the surface faces the other way.
    const float3 flat_normal = normalize(input.normal);
    const float facing = is_front ? 1.0 : -1.0;
    float3 normal = facing * flat_normal;
    const float3 towards_eye = normalize(frame.eye.xyz - input.world);
    // The way the surface faces for what it mirrors: as it faces, unless a
    // picture of bumps tilts the surface below (turned_back, above). `lies`
    // is the surface as it lay before that, to tell above it from below.
    float3 shiny = normal;
    float3 lies = normal;
    bool tilted = false;
    // A picture of bumps tilts the normal. Its three numbers are measured
    // along three directions fixed to the surface: the tangent, a third at
    // right angles to it in the surface, and the normal itself. Blending
    // across the triangle leaves the tangent not quite at right angles to the
    // normal, so the part of it along the normal is taken off first. A
    // material with no such picture sends 0 for the strength, and its mesh
    // need not have tangents at all, so none of this is done for it.
    //
    // What is left of the tangent may be nothing: a corner with no tangent,
    // one whose tangent runs along the normal, or two good ones that cancel
    // when blended across a triangle. Nothing has no direction, and making
    // it one unit long would divide by zero and light the pixel with numbers
    // that are not numbers, which later passes would spread. Such a place is
    // left flat. The test is against the tangent's own length, since a
    // tangent may be of any length, and is written so that a tangent that is
    // not a number fails it too.
    //
    // The frame's own strength multiplies every material's: the debug
    // panel's slider, which at 0 draws everything flat.
    const float strength = draw.material.z * frame.bump_strength.x;
    if (strength != 0.0) {
        // The picture is read here, before the tangent is tested, and not
        // inside that test. To choose which of a picture's smaller copies to
        // read, the GPU compares this pixel's place on the picture with its
        // neighbours': pixels are shaded four at a time, two by two, for that
        // purpose. The comparison means nothing unless all four make the
        // read. They all agree about the strength, which is one number for
        // the whole draw; they need not agree about the tangent, which
        // differs from pixel to pixel.
        const float3 read = normal_map.Sample(input.uv).xyz;
        const float3 in_surface =
            input.tangent.xyz - flat_normal * dot(flat_normal, input.tangent.xyz);
        const float left = dot(in_surface, in_surface);
        if (left > least_tangent_left * dot(input.tangent.xyz, input.tangent.xyz)) {
            const float3 along = in_surface * rsqrt(left);
            const float3 across = cross(flat_normal, along) * input.tangent.w;
            // The strength exaggerates or softens the lean, not the part
            // that faces straight out (glTF's rule).
            const float3 lean = (read * 2.0 - 1.0) * float3(strength, strength, 1.0);
            // Seen from behind, a bump is a dent: the whole answer turns
            // round, as the plain normal does. Then it is made one unit long
            // again.
            normal =
                facing * normalize(lean.x * along + lean.y * across + lean.z * flat_normal);
            lies = level_with(facing * flat_normal, towards_eye);
            shiny = turned_back(normal, lies, towards_eye);
            tilted = true;
        }
    }
    // Sample reads the texture at this pixel's place on it. The GPU has
    // already turned the stored sRGB numbers into real brightness, so this
    // multiplication is of light by light.
    const float4 surface = input.colour * base_colour.Sample(input.uv);
    // The draw's two numbers times the picture's, as the colour is the
    // draw's colour times its picture's. A material with no such picture has
    // a white pixel there, and keeps its numbers.
    const float4 made_of = metal_rough.Sample(input.uv);
    const float metallic = draw.material.x * made_of.b;
    const float roughness = draw.material.y * made_of.g;
    // Only a tilted surface is asked how much of its reflection it keeps:
    // one that is not keeps all of it, to the last bit.
    float kept = 1.0;
    if (tilted) {
        kept = reflection_kept(shiny, lies, towards_eye, roughness);
    }
    float3 stretch;
    const float sunlit = sun_reaching(input.world, facing * flat_normal, input.position.xy, stretch);
    float3 lit =
        light_from(input.world, surface.rgb, metallic, roughness, normal, shiny, towards_eye, kept, sunlit);
    // Coloured by which of the sun's maps the place was read from, when the
    // debug panel asks (frame.time.w).
    if (frame.time.w > 0.5) {
        lit *= stretch;
    }
    // What the surface gives off by itself is added on top, whatever the
    // light.
    return float4(through_air(lit + draw.emissive.rgb, input.world), surface.a);
}
