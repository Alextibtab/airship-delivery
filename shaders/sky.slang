// Draws the sky behind the scene (docs/notes/sky.md, "Drawing the sky"):
// every pixel of the scene's picture, before the scene is drawn over it. Each
// pixel's direction is looked up in the sky-view table, and the sun's disc is
// added where the pixel looks at it. At night the moon's light in the air,
// its disc and the stars are added the same way (docs/notes/night.md).

#include "atmosphere.slang"

// The sky-view table, the transmittance table and the moon's sky-view table,
// read with blending, and the pass's values (gfx::Sky): bindings 0, 1, 3 and
// 2 of set 0.
[[vk::binding(0, 0)]] Sampler2D sky_view_table;
[[vk::binding(1, 0)]] Sampler2D transmittance_table;
[[vk::binding(3, 0)]] Sampler2D moon_view_table;

// As gfx::SkyValues.
struct SkyValues {
    // Takes a place on the screen, across and down from -1 to 1, and a depth,
    // back to the world: the inverse of the camera's view and projection.
    float4x4 from_screen;
    // The camera, in the world (metres), and in w its distance from the
    // planet's centre in km.
    float4 eye;
    // Towards the sun, a length of 1, and in w the cosine of its disc's
    // radius as drawn.
    float4 towards_sun;
    // What the sky-view table is multiplied by: the sun's light above the air
    // with the style's brightness and tint. In w the ground's radius.
    float4 sky_light;
    // How bright the sun's disc is above the air, per steradian. In w the top
    // of the air's radius.
    float4 disc_light;
    // The moon: towards it (w, the cosine of its disc's radius), what its
    // sky-view table is multiplied by (w, 1 if there is a moon), and how
    // bright its disc is (w, how much it shows its phase).
    float4 moon_towards;
    float4 moon_sky;
    float4 moon_disc;
    // In x, how much of the air's colouring shows in the moon's light in the
    // sky (gfx::Moon::air_colour).
    float4 moon_air;
    // The stars: brightness, cells to a side of each face, the chance a cell
    // has one, how much they twinkle; their tint and how fast they twinkle;
    // and the time in seconds in x.
    float4 stars;
    float4 star_tint;
    float4 time;
};
[[vk::binding(2, 0)]] ConstantBuffer<SkyValues> sky;

// How bright a colour looks: the share each of red, green and blue has in it
// (Rec. 709's).
static const float3 LUMA = float3(0.2126, 0.7152, 0.0722);

// The sky-view table's size: gfx::sky_view_table_extent.
static const float2 SKY_VIEW_SIZE = float2(192.0, 108.0);

struct VertexOutput {
    float4 position : SV_Position;
    // Where on the screen this is, across and down, each from -1 to 1.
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


// Where the sky-view table is read for a direction and a light (the sun or
// the moon): the table is laid out round from its light, so the view and the
// light are both laid flat.
float2 seen_from(AtmosphereConstants air, float radius, float3 direction, float3 light) {
    const float2 flat_view = direction.xz;
    const float2 flat_light = light.xz;
    const float cos_round = dot(flat_view, flat_view) > 1e-10 && dot(flat_light, flat_light) > 1e-10
                                ? dot(normalize(flat_view), normalize(flat_light))
                                : 1.0;
    return texture_from_spot(sky_view_spot(air, radius, direction.y, cos_round), SKY_VIEW_SIZE);
}

// How much of a disc (the sun's or the moon's) a direction falls in, with its
// edge blurred over a fifth of its radius, so that it is not a ragged ring of
// pixels: 1 inside, 0 outside.
float in_disc(float3 direction, float3 towards, float cos_radius) {
    const float edge = (1.0 - cos_radius) * 0.2;
    // A disc of no size covers nothing; smoothstep with both ends the same is
    // not defined.
    if (edge <= 0.0) {
        return 0.0;
    }
    return smoothstep(cos_radius - edge, cos_radius + edge, dot(direction, towards));
}

// A number from 0 to 1 for each of four, the same every time for the same
// key and unlike for any other: a hash, for laying the stars out.
uint mixed(uint x) {
    x ^= x >> 16u;
    x *= 0x7feb352du;
    x ^= x >> 15u;
    x *= 0x846ca68bu;
    x ^= x >> 16u;
    return x;
}
float4 random4(uint3 key) {
    const uint h = mixed(key.x ^ mixed(key.y ^ mixed(key.z + 0x9e3779b9u)));
    return float4(float(h), float(mixed(h + 1u)), float(mixed(h + 2u)), float(mixed(h + 3u))) /
           4294967296.0;
}

// Which face of a cube round the camera a direction goes through, and where
// on it, each way from -1 to 1; and back again.
uint face_of(float3 d, out float2 across) {
    const float3 a = abs(d);
    if (a.x >= a.y && a.x >= a.z) {
        across = d.yz / a.x;
        return d.x > 0.0 ? 0u : 1u;
    }
    if (a.y >= a.z) {
        across = d.xz / a.y;
        return d.y > 0.0 ? 2u : 3u;
    }
    across = d.xy / a.z;
    return d.z > 0.0 ? 4u : 5u;
}
float3 on_face(uint face, float2 across) {
    const float side = (face & 1u) == 0u ? 1.0 : -1.0;
    if (face < 2u) {
        return normalize(float3(side, across.x, across.y));
    }
    if (face < 4u) {
        return normalize(float3(across.x, side, across.y));
    }
    return normalize(float3(across.x, across.y, side));
}

// The stars' light in a direction (docs/notes/night.md, "Stars"). They are
// laid out on a grid on each face of a cube round the camera: each cell has a
// star by chance, somewhere inside it, with a brightness and a colour of its
// own, all from a hash of the cell. Each star is drawn as a small round spot
// about a pixel across, `pixel` being the angle a pixel covers, so that it
// looks the same at any size of picture: its light is spread over the spot,
// which gets smaller as the pixels do.
float3 star_light(float3 direction, float pixel) {
    const float cells = sky.stars.y;
    float2 across;
    const uint face = face_of(direction, across);
    const int2 cell = int2(floor((across * 0.5 + 0.5) * cells));
    const float spot = max(pixel * 0.7, 1e-6);
    float3 total = float3(0.0);
    for (int down = -1; down <= 1; ++down) {
        for (int side = -1; side <= 1; ++side) {
            const int2 here = cell + int2(side, down);
            if (any(here < int2(0)) || any(here >= int2(int(cells)))) {
                continue;
            }
            const float4 chance = random4(uint3(face, uint(here.x), uint(here.y)));
            if (chance.x >= sky.stars.z) {
                continue;
            }
            // Where in its cell, kept off the edges.
            const float2 place = (float2(here) + 0.2 + 0.6 * chance.yz) / cells * 2.0 - 1.0;
            const float3 star = on_face(face, place);
            const float3 off = direction - star;
            const float spread = exp(-dot(off, off) / (spot * spot)) / (PI * spot * spot);
            // Most stars are faint and a few bright: e^(-6 r) for a random r.
            const float4 own = random4(uint3(face + 8u, uint(here.x), uint(here.y)));
            const float bright = 2e-7 * exp(-6.0 * own.x);
            // From orange to bluish white, as stars' colours go.
            const float3 colour = lerp(float3(1.0, 0.72, 0.45), float3(0.75, 0.85, 1.0), own.y);
            // Twinkling: each at its own pace and moment.
            const float flicker = 0.5 + 0.5 * sin(sky.time.x * sky.star_tint.w * (0.6 + 0.8 * own.z) * 2.0 * PI +
                                                  own.w * 2.0 * PI);
            total += colour * bright * spread * (1.0 - sky.stars.w * flicker);
        }
    }
    return total * sky.stars.x * sky.star_tint.rgb;
}

// How a point on the moon's disc is lit by the sun: the disc is a ball facing
// the camera, and the sun lights the half of it turned towards the sun. 1 for
// a lit point, nothing for a dark one; `phase` from 0 to 1 says how much
// this is shown, 0 being always full.
float moon_lit(float3 direction, float3 moon, float cos_radius, float3 sun, float phase) {
    // How far off the moon's middle the direction is, as a share of its
    // radius, in the plane facing the camera.
    const float radius = sqrt(max(1.0 - cos_radius * cos_radius, 1e-12));
    const float3 off = (direction - moon * dot(direction, moon)) / radius;
    const float out = sqrt(saturate(1.0 - dot(off, off)));
    // The ball's surface there faces out towards the camera and to the side.
    const float3 faces = off - moon * out;
    const float lit = smoothstep(-0.08, 0.08, dot(faces, sun));
    // A little light all over, from the Earth's light on its dark side.
    return lerp(1.0, max(lit, 0.01), phase);
}

[shader("fragment")]
float4 fragment_main(VertexOutput input) : SV_Target {
    // The functions shared with the tables want the air; the sky needs only
    // its two radii.
    AtmosphereConstants air = {};
    air.ground_radius = sky.sky_light.w;
    air.top_radius = sky.disc_light.w;

    // Which way this pixel looks: from the camera to the place on the near
    // plane (depth 1, as the renderer keeps depths) that the pixel shows.
    const float4 near = mul(sky.from_screen, float4(input.screen, 1.0, 1.0));
    const float3 direction = normalize(near.xyz / near.w - sky.eye.xyz);
    const float3 sun = sky.towards_sun.xyz;
    const float radius = clamp(sky.eye.w, air.ground_radius + 0.001, air.top_radius - 0.001);

    // The angle one pixel covers, from how the direction changes from one
    // pixel to the next. Asked for here, where every pixel asks, as a
    // derivative must be.
    const float pixel = length(fwidth(direction));

    // Up is the world's +y: the world is small beside the planet, so the
    // ground's curve under it does not show.
    float3 light =
        sky_view_table.SampleLevel(seen_from(air, radius, direction, sun), 0.0).rgb * sky.sky_light.rgb;
    const float3 place = float3(0.0, radius, 0.0);
    // How much of a light from a direction gets through the air to the
    // camera, and none from below the ground.
    const bool looks_at_ground = to_sphere(place, direction, air.ground_radius) >= 0.0;
    const float3 through_view =
        transmittance_table
            .SampleLevel(texture_from_spot(transmittance_spot(air, radius, direction.y), TRANSMITTANCE_SIZE),
                         0.0)
            .rgb *
        (looks_at_ground ? 0.0 : 1.0);

    // The sun's disc: its light spread over the small patch of sky the real
    // sun covers (worked out on the CPU, gfx::Sky::draw), after the air
    // between it and the camera.
    light += in_disc(direction, sun, sky.towards_sun.w) * sky.disc_light.rgb * through_view;

    // The moon, if there is one: its light in the air, from a table of its
    // own, and its disc, lit by the sun.
    float moon_covers = 0.0;
    if (sky.moon_sky.w > 0.5) {
        const float3 moon = sky.moon_towards.xyz;
        // By moonlight the eye sees next to no colour, so the air's colours
        // (blue overhead, orange round a setting moon) are shown only as
        // much as asked; the rest is how bright the air is, in the moon's own
        // colour. All of them is what a camera's long exposure shows.
        const float3 from_moon = moon_view_table.SampleLevel(seen_from(air, radius, direction, moon), 0.0).rgb;
        light += lerp(float3(dot(from_moon, LUMA)), from_moon, sky.moon_air.x) * sky.moon_sky.rgb;
        moon_covers = in_disc(direction, moon, sky.moon_towards.w);
        if (moon_covers > 0.0) {
            light += moon_covers * sky.moon_disc.rgb * through_view *
                     moon_lit(direction, moon, sky.moon_towards.w, sun, sky.moon_disc.w);
        }
    }

    // The stars, behind the moon and dimmed by the air in front of them.
    if (sky.stars.x > 0.0) {
        light += star_light(direction, pixel) * through_view * (1.0 - moon_covers);
    }
    return float4(light, 1.0);
}
