// How a surface is lit: by the sun, the second light and the point lights,
// with the sun's shadows, and by the sky and everything else round the scene.
// It is shared by the shaders that light surfaces (mesh.slang, and the sea's)
// so that they all answer to the light the same way. It reads the frame's
// values, so a file that reads it in reads frame-inputs.slang in first
// (mesh-inputs.slang does that).
//
// The lighting here is the "metallic-roughness" model that glTF files are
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

// How much of the light that meets it head-on a surface that is not metal
// bounces off its top: about 4% for nearly everything, whatever its colour
// (glTF's rule for every material). Water is the one thing drawn that the
// rule does not fit: it bounces 2%.
static const float ordinary_head_on = 0.04;
static const float water_head_on = 0.02;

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
//
// The angle, for a pixel of the screen. In a frame that is not mixed into
// the ones before it the frame's count is left at nothing, and the angle is
// the same in every frame.
float turn_at(float2 screen) {
    const float2 at = screen + 5.588238 * frame.time.y;
    return 6.2831853 * frac(52.9829189 * frac(dot(at, float2(0.06711056, 0.00583715))));
}

static const float disc_radius = 1.5;
static const uint disc_reads = 8;
float lit_share_turning(float2 on_map, float depth, float map, float2 screen) {
    const float pixels = frame.shadow.y;
    const float turn = turn_at(screen);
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

#ifdef TRACED_SHADOWS
// How far a ray towards the sun starts off the surface it leaves, along the
// way the surface faces: this far, and this much more for each metre the
// place is from the eye. A place worked out for a pixel is not exactly on its
// triangle, and a ray that began a hair behind the surface would meet that
// same surface at once and call the place shadowed. Far away a number has
// fewer digits left for the small part of a place, so the start is further
// off there, where it also covers less of a pixel. A thing standing on the
// ground loses this much of its shadow where the two touch.
static const float ray_lift = 0.002;
static const float ray_lift_per_metre = 0.0005;
// How far a ray is followed, in metres, before the way to the sun is called
// clear: further than anything is across.
static const float ray_reach = 1e6;

// Whether any triangle of the scene lies along a line from a place: the GPU
// is asked.
bool anything_along(float3 from, float3 towards) {
    RayDesc ray;
    ray.Origin = from;
    ray.Direction = towards;
    ray.TMin = 0.0;
    ray.TMax = ray_reach;
    // A ray query is a search that the shader steps itself. Told that
    // nothing is see-through and that the first thing found will do, it
    // needs one step: the search runs to its end, and what is asked after
    // is only whether it found a triangle.
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> search;
    search.TraceRayInline(solids, RAY_FLAG_NONE, 0xFF, ray);
    search.Proceed();
    return search.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// How many lines towards the sun's rim are tried before any more, evenly
// spaced round it. Every lit pixel follows these and one to the sun's
// middle, so each one more is paid for all over the picture. An edge that
// hides less of the sun than lies between two of them and the rim can pass
// between them: with three, a place that sees more than four fifths of the
// sun is sometimes taken to see all of it (and one that sees under a fifth,
// none). Which places changes with the angle the three are turned by, so
// once frames are mixed that comes to 2.5 parts in a hundred of the light at
// most. That is what these first rays get wrong, on top of what the count
// itself does: with few rays at an edge (frame.shadow_rays.z) the count is
// rougher than that, and with one it is no count at all.
static const uint rim_rays = 3;

// How much of the sun's light reaches a place, found by following lines
// from it towards the sun and asking the GPU whether any triangle of the
// scene is in the way.
//
// The sun is a disc and not a point, so at a shadow's edge a place sees part
// of it: the edge is a blur, wider the further the place is from what casts
// the shadow (a centimetre for each metre, for the real sun). One line to
// the sun's middle knows nothing of that and gives an edge as sharp as the
// thing's own, which is what a frame whose sun has no width asks for
// (frame.shadow_rays.y of nothing).
//
// Otherwise the share of the sun that is seen is counted: lines are followed
// to places spread over its disc (a Vogel disc, as lit_share_turning has
// it), and the answer is the share of them that got there. That many lines
// from every pixel would cost too much, and all but the pixels at an edge
// would have them all agree. So a few are tried first, to the sun's middle
// and round its rim: if none is stopped the place is in the sun, if all are
// it is in shadow, and only a place where they disagree follows the rest.
//
// The places on the disc are turned by a different angle at each pixel, or
// the shadow's edge would be as many sharp edges laid over each other as
// there are lines. In a frame that is mixed into the ones before it the
// angle changes every frame too, and the mixing is what makes the grain
// into a smooth edge (turn_at).
float sun_reaching_by_ray(float3 place, float3 faces, float2 screen) {
    const float3 towards_sun = frame.towards_sun.xyz;
    // A surface turned away from the sun is in its own shadow, with no
    // need to ask: a ray from it would only go through the thing itself.
    if (dot(faces, towards_sun) <= 0.0) {
        return 0.0;
    }
    const float3 from =
        place + faces * (ray_lift + ray_lift_per_metre * distance(place, frame.eye.xyz));
    // How far the sun's rim is from its middle, for each unit towards it.
    const float rim = frame.shadow_rays.y;
    if (rim <= 0.0) {
        return anything_along(from, towards_sun) ? 0.0 : 1.0;
    }
    // Two directions square to the sun's and to each other, to measure
    // across its disc by. Which two does not matter.
    const float3 upright = abs(towards_sun.y) < 0.99 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 aside = normalize(cross(towards_sun, upright));
    const float3 other = cross(towards_sun, aside);
    const float turn = turn_at(screen);
    uint stopped = anything_along(from, towards_sun) ? 1 : 0;
    for (uint each = 0; each < rim_rays; each++) {
        const float angle = turn + 6.2831853 * float(each) / float(rim_rays);
        const float3 towards = towards_sun + rim * (cos(angle) * aside + sin(angle) * other);
        stopped += anything_along(from, normalize(towards)) ? 1 : 0;
    }
    if (stopped == 0) {
        return 1.0;
    }
    if (stopped == rim_rays + 1) {
        return 0.0;
    }
    const uint rays = max(uint(frame.shadow_rays.z), 1);
    const float golden_angle = 2.3999632;
    float arrived = 0.0;
    for (uint each = 0; each < rays; each++) {
        const float out_by = rim * sqrt((float(each) + 0.5) / float(rays));
        const float angle = turn + golden_angle * float(each);
        const float3 towards = towards_sun + out_by * (cos(angle) * aside + sin(angle) * other);
        arrived += anything_along(from, normalize(towards)) ? 0.0 : 1.0;
    }
    return arrived / float(rays);
}
#endif

// How much of the sun's light reaches a place in the world: 1 in the open, 0
// in shadow, and between the two at a shadow's edge. `faces` is the way the
// surface there faces, one unit long, as the mesh has it and not as a
// picture of bumps tilts it. `stretch` is set to the colour of the map the
// place was read from (stretch_colours), mixed as the maps are where one
// hands over to the next, or white in a frame without shadows or one whose
// shadows are found by following rays.
float sun_reaching(float3 place, float3 faces, float2 screen, out float3 stretch) {
    stretch = float3(1.0, 1.0, 1.0);
#ifdef TRACED_SHADOWS
    // The same for every pixel of the frame, like the choice below.
    if (frame.shadow_rays.x > 0.5) {
        return sun_reaching_by_ray(place, faces, screen);
    }
#endif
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

// The clouds' shade at a place across its picture, blended smoothly between
// its pixels. The sampler's own blend (between the four nearest pixels, each
// by how near it is) is smooth along a row or a column and has a crease at
// every pixel's edge, so the slanting edge of a shadow came out as a row of
// stairs, one to a pixel, and a pixel of this picture is tens of metres of
// sea. This blends the sixteen nearest by a curve with no crease (a "cubic
// B-spline"), and does it with four reads: each read is put between two
// pixels at just the place where the sampler's own blend of the two gives
// them the weights the curve asks for.
float shade_at(Sampler2D shade, float2 across) {
    uint width;
    uint height;
    shade.GetDimensions(width, height);
    const float2 size = float2(float(width), float(height));
    // Counted in pixels from the middle of the first, and split into the
    // pixel it is in and how far through it.
    const float2 in_pixels = across * size - 0.5;
    const float2 whole = floor(in_pixels);
    const float2 part = in_pixels - whole;
    // The curve's weights for the four pixels along each way, the two nearer
    // ones and the two further ones each taken as a pair.
    const float2 before = (1.0 - part) * (1.0 - part) * (1.0 - part) / 6.0;
    const float2 nearer = (3.0 * part * part * part - 6.0 * part * part + 4.0) / 6.0;
    const float2 after = part * part * part / 6.0;
    const float2 first_pair = before + nearer;
    const float2 second_pair = 1.0 - first_pair;
    // Where between the two pixels of each pair to read.
    const float2 first = (whole - 0.5 + nearer / first_pair) / size;
    const float2 second = (whole + 1.5 + after / second_pair) / size;
    const float near_row = lerp(shade.SampleLevel(float2(second.x, first.y), 0.0).r,
                                shade.SampleLevel(float2(first.x, first.y), 0.0).r, first_pair.x);
    const float far_row = lerp(shade.SampleLevel(float2(second.x, second.y), 0.0).r,
                               shade.SampleLevel(float2(first.x, second.y), 0.0).r, first_pair.x);
    return lerp(far_row, near_row, first_pair.y);
}

// How much of the sun's light gets through the clouds to a place in the
// world: 1 under a clear sky, 0 under a thick cloud. Read from the picture
// of the clouds' shade (frame-inputs.slang).
float sun_through_clouds(float3 place) {
    const float2 on_ground = shade_ground(place);
    // Twice how far the place is from the middle of the pictures, which is
    // under the camera: times one over a picture's width, it is 1 at that
    // picture's edge.
    const float2 from_middle = abs(on_ground - frame.cloud_shade.xy) * 2.0;
    const float furthest = max(from_middle.x, from_middle.y);
    // The fine picture covers the ground nearest the camera. Over the outer
    // fifth of it what it holds gives way to the wide picture, so that there
    // is no line where the shadows turn soft. With no fine picture (0 for
    // its width) the wide one is read everywhere.
    const float past_fine =
        frame.cloud_drift.z > 0.0 ? smoothstep(0.8, 1.0, furthest * frame.cloud_drift.z) : 1.0;
    float through = 1.0;
    if (past_fine > 0.0) {
        // The wide picture covers so much ground and no more either. Over
        // its outer fifth it gives way to the share that gets through the
        // sky as a whole.
        const float beyond = smoothstep(0.8, 1.0, furthest * frame.cloud_shade.z);
        through = lerp(shade_at(cloud_shade[WIDE_SHADE], shade_place(on_ground, frame.cloud_shade.z)),
                       frame.cloud_shade.w, beyond);
    }
    if (past_fine < 1.0) {
        // Each picture is read only where it counts for something, so a
        // place costs four reads, and eight only in the band between them.
        through = lerp(shade_at(cloud_shade[FINE_SHADE], shade_place(on_ground, frame.cloud_drift.z)),
                       through, past_fine);
    }
    // The picture is right for whatever is below the clouds. Above them
    // nothing is in the way, and on the way up through them less and less
    // is, which is taken as a smooth change from their bases to their tops:
    // slow at each end and quickest half way, where half the shade is left.
    const float clear_of = smoothstep(frame.cloud_heights.x, frame.cloud_heights.y, place.y);
    return lerp(through, 1.0, clear_of);
}

// The light that one source, from one direction, sends off a surface towards
// the eye: `light` is the source's light on a white surface facing it
// squarely, and `towards_light` the way to it, one unit long. The sun and
// every point light are added up with this. The rest is as light_from,
// below, explains.
float3 lit_by(float3 base, float metallic, float head_on, float alpha, float3 normal, float3 shiny,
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
    // whatever colour they are (`head_on`); a metal reflects most of it, in
    // its own colour.
    const float plain_top = lerp(head_on, 1.0, glancing);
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
float3 point_lights_on(float3 world, float3 base, float metallic, float head_on, float alpha,
                       float3 normal, float3 shiny, float3 towards_eye, float facing_eye) {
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
        total += lit_by(base, metallic, head_on, alpha, normal, shiny, towards_eye, facing_eye,
                        towards_light, frame.light_colours[index].rgb * strength);
    }
    return total;
}

// The light that leaves a surface of colour `base` at `world` towards the
// eye. `normal` is the way the surface faces and `towards_eye` the way to the
// camera, both one unit long. `sunlit` is how much of the sun's light gets
// there (sun_reaching). `shiny` is the way it faces for what it mirrors
// (turned_back, above) and `kept` how much of the surroundings' reflection
// gets through (reflection_kept): `normal` itself and all of it, for a
// surface with no bumps. `head_on` is how much of the light that meets it
// head-on a surface that is not metal bounces off its top: ordinary_head_on,
// or water_head_on for the sea.
float3 light_from(float3 world, float3 base, float metallic, float roughness, float head_on,
                  float3 normal, float3 shiny, float3 towards_eye, float kept, float sunlit) {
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

    const float3 sun = lit_by(base, metallic, head_on, alpha, normal, shiny, towards_eye, facing_eye,
                              frame.towards_sun.xyz,
                              frame.sun_colour.rgb * sunlit * sun_through_clouds(world));
    const float3 lamps = point_lights_on(world, base, metallic, head_on, alpha, normal, shiny,
                                         towards_eye, facing_eye) +
                         lit_by(base, metallic, head_on, alpha, normal, shiny, towards_eye,
                                facing_eye, frame.towards_second.xyz, frame.second_colour.rgb);

    // The sky and everything else round the scene. The same split as for the
    // sun. The matt part is the light gathered from the whole half of the
    // world the surface faces. The shiny part is the surroundings as seen in
    // the surface: read along the direction a mirror would show, from the
    // copy blurred for this roughness, times how much of a glow bounces off
    // the top at this angle. (Adding up light times material over every
    // direction is too slow, so each is added up alone, ahead of time, and
    // the two answers multiplied: the "split sum".)
    const float3 matt = matt_light_on(normal);
    const float3 mirrored = reflect(-towards_eye, shiny);
    const float3 seen_in_it =
        surroundings.SampleLevel(mirrored, blurred_copy).rgb * kept;
    const float2 glow = glow_reflected(roughness, facing_eye);
    const float plain_glow = head_on * glow.x + glow.y;
    const float3 not_metal = base * (1.0 - plain_glow) * matt + plain_glow * seen_in_it;
    const float3 metal = (base * glow.x + glow.y) * seen_in_it;
    const float3 from_surroundings = lerp(not_metal, metal, metallic);

    return sun + lamps + from_surroundings;
}
