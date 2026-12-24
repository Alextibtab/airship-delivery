// The atmosphere, for the shaders that draw the sky's tables and the sky
// itself. Not a shader: read in with #include. The same working-out as
// src/gfx/atmosphere.cpp, which is the reference these are tested against;
// docs/notes/sky.md explains it. Lengths are in kilometres.

static const float PI = 3.14159265358979;

// The air, as gfx::AtmosphereConstants sends it (src/gfx/sky.cppm): sent as
// push constants with each table's draw.
struct AtmosphereConstants {
    float3 rayleigh_scattering;
    float rayleigh_height;
    float3 ozone_absorption;
    float mie_height;
    float ground_radius;
    float top_radius;
    // Mie's scattering and absorption, each the same for every colour.
    float mie_scattering;
    float mie_absorption;
    float ozone_centre;
    float ozone_half_width;
    // The share of light the ground sends back, alike for every colour.
    float ground_albedo;
    // How much the haze sends light onwards (Atmosphere::mie_asymmetry).
    float mie_asymmetry;
};

// How much light the air takes out of a ray per kilometre, `height` km above
// the ground.
float3 extinction(AtmosphereConstants air, float height) {
    const float rayleigh = exp(-height / air.rayleigh_height);
    const float mie = exp(-height / air.mie_height);
    const float ozone = max(0.0, 1.0 - abs(height - air.ozone_centre) / air.ozone_half_width);
    return air.rayleigh_scattering * rayleigh + (air.mie_scattering + air.mie_absorption) * mie +
           air.ozone_absorption * ozone;
}

// How far a ray from `radius` km from the planet's centre, pointing
// `cos_zenith` from straight up, goes before it leaves the air.
float distance_to_top(AtmosphereConstants air, float radius, float cos_zenith) {
    const float inside =
        radius * radius * (cos_zenith * cos_zenith - 1.0) + air.top_radius * air.top_radius;
    return -radius * cos_zenith + sqrt(max(inside, 0.0));
}

// A table's spots and its pixels. A spot runs from 0 to 1 each way, and the
// first and last pixels' middles are spots 0 and 1, so that the edges of the
// range are held exactly rather than half a pixel in. Bruneton's
// GetUnitRangeFromTextureCoord and its opposite.
float2 spot_from_pixel(float2 pixel_middle, float2 size) {
    return (pixel_middle - 0.5) / (size - 1.0);
}
float2 texture_from_spot(float2 spot, float2 size) {
    return (spot * (size - 1.0) + 0.5) / size;
}

// The place and direction a spot in the transmittance table stands for, as
// gfx::transmittance_table_place: x the radius from the planet's centre, y the
// cosine from straight up.
float2 transmittance_place(AtmosphereConstants air, float2 spot) {
    const float ground = air.ground_radius;
    const float top = air.top_radius;
    const float longest = sqrt(top * top - ground * ground);
    const float to_horizon = longest * spot.y;
    const float radius = sqrt(to_horizon * to_horizon + ground * ground);
    const float shortest_to_top = top - radius;
    const float distance = shortest_to_top + spot.x * (to_horizon + longest - shortest_to_top);
    const float cos_zenith =
        distance <= 0.0 ? 1.0
                        : (longest * longest - to_horizon * to_horizon - distance * distance) /
                              (2.0 * radius * distance);
    return float2(radius, clamp(cos_zenith, -1.0, 1.0));
}

// Where a place and direction is in the transmittance table, as
// gfx::transmittance_table_spot, for a radius inside the air and a direction
// that does not meet the ground.
float2 transmittance_spot(AtmosphereConstants air, float radius, float cos_zenith) {
    const float ground = air.ground_radius;
    const float top = air.top_radius;
    const float longest = sqrt(top * top - ground * ground);
    const float to_horizon = sqrt(max(radius * radius - ground * ground, 0.0));
    const float shortest_to_top = top - radius;
    const float longest_to_top = to_horizon + longest;
    const float across = (distance_to_top(air, radius, cos_zenith) - shortest_to_top) /
                         max(longest_to_top - shortest_to_top, 1e-6);
    return float2(saturate(across), to_horizon / longest);
}

// How much light the air's molecules and its haze scatter per kilometre,
// `height` km above the ground: their part of the extinction that is not
// absorbed.
float3 rayleigh_scattering(AtmosphereConstants air, float height) {
    return air.rayleigh_scattering * exp(-height / air.rayleigh_height);
}
float mie_scattering(AtmosphereConstants air, float height) {
    return air.mie_scattering * exp(-height / air.mie_height);
}

// Where scattered light goes: the share of it, per steradian, that leaves
// at an angle whose cosine from its old direction is `cos_angle` ("phase
// functions"). Each adds up to 1 over the whole sphere.
//
// The air's molecules send light forwards and backwards alike, and less to
// the sides: 3 / (16 pi) (1 + cos^2).
float rayleigh_phase(float cos_angle) {
    return 3.0 / (16.0 * PI) * (1.0 + cos_angle * cos_angle);
}
// The haze sends most of it onwards, by its asymmetry g. Cornette and
// Shanks' form of Henyey and Greenstein's, as Hillaire uses.
float mie_phase(float cos_angle, float g) {
    const float k = 3.0 / (8.0 * PI) * (1.0 - g * g) / (2.0 + g * g);
    // 1 + g^2 - 2 g cos, written as (1 - g)^2 + 2 g (1 - cos), which is the
    // same but cannot round to nothing: for g near 1 looking straight at
    // the sun, the first form takes away two numbers that are nearly equal.
    const float one_less = 1.0 - g;
    const float spread = one_less * one_less + 2.0 * g * (1.0 - cos_angle);
    return k * (1.0 + cos_angle * cos_angle) / pow(spread, 1.5);
}

// How far along a ray from `start` in `direction` it meets a sphere round the
// planet's centre, or -1 if it does not ahead of it.
float to_sphere(float3 start, float3 direction, float radius) {
    const float b = dot(start, direction);
    const float c = dot(start, start) - radius * radius;
    const float inside = b * b - c;
    if (inside < 0.0) {
        return -1.0;
    }
    const float root = sqrt(inside);
    const float near = -b - root;
    const float far = -b + root;
    return near >= 0.0 ? near : (far >= 0.0 ? far : -1.0);
}

// How far a ray from a place inside the air, or on its top, goes before it
// leaves it: the far one of the two places it meets the top's sphere. The
// near one is behind the place, or the place itself when it is on the top,
// which is not where the ray leaves.
float to_top(float3 start, float3 direction, float top) {
    const float b = dot(start, direction);
    const float c = dot(start, start) - top * top;
    return -b + sqrt(max(b * b - c, 0.0));
}

// The transmittance table's size: gfx::transmittance_table_extent.
static const float2 TRANSMITTANCE_SIZE = float2(256.0, 64.0);

// How much of the sun's light reaches a place, from the transmittance table.
// None where the ground is between them. The ground is taken as a metre
// lower for that test, as Hillaire's code does, or a place on the ground
// would be in its own shadow. The planet's centre is the origin.
float3 sunlight_at(AtmosphereConstants air, Sampler2D transmittance, float3 place, float3 sun) {
    const float radius = length(place);
    const float cos_zenith = dot(place / radius, sun);
    const float3 through =
        transmittance
            .SampleLevel(texture_from_spot(transmittance_spot(air, radius, cos_zenith), TRANSMITTANCE_SIZE), 0.0)
            .rgb;
    const float shadow = to_sphere(place, sun, air.ground_radius - 0.001) >= 0.0 ? 0.0 : 1.0;
    return through * shadow;
}

// The multiple-scattering table's size: gfx::multiple_scattering_table_extent.
static const float2 MULTIPLE_SIZE = float2(32.0, 32.0);

// The light scattered more than once that reaches a place, per unit of
// scattering there, from the multiple-scattering table: by the place's
// height and the cosine of the light's angle from straight up there.
float3 scattered_again(AtmosphereConstants air, Sampler2D multiple, float height, float cos_light) {
    const float2 spot = float2(cos_light * 0.5 + 0.5, height / (air.top_radius - air.ground_radius));
    return multiple.SampleLevel(texture_from_spot(saturate(spot), MULTIPLE_SIZE), 0.0).rgb;
}

// The sky-view table's layout, Hillaire's (2020, section 5.3). Across is the
// direction round from the sun: the cosine of the angle between the view's
// direction and the sun's, both laid flat, from 1 (towards the sun) to -1
// (away), squared so that more of the table is near the sun. Down is the
// angle from straight up, from 0 at the top to the horizon at the middle and
// straight down at the bottom, squared towards the horizon either side,
// where the sky changes fastest. The horizon is where a ray just grazes the
// ground, which is below level for a camera above it.
//
// `radius` is the camera's, from the planet's centre. Returns the cosine of
// the angle from straight up, and the cosine round from the sun.
float2 sky_view_direction(AtmosphereConstants air, float radius, float2 spot) {
    const float to_horizon = sqrt(max(radius * radius - air.ground_radius * air.ground_radius, 0.0));
    // How far below level the horizon is, and its angle from straight up.
    const float below = acos(clamp(to_horizon / radius, -1.0, 1.0));
    const float horizon = PI - below;
    float zenith;
    if (spot.y < 0.5) {
        const float c = 1.0 - 2.0 * spot.y;
        zenith = horizon * (1.0 - c * c);
    } else {
        const float c = spot.y * 2.0 - 1.0;
        zenith = horizon + below * c * c;
    }
    const float c = spot.x * spot.x;
    return float2(cos(zenith), -(c * 2.0 - 1.0));
}

// The other way: where in the sky-view table a direction is, given its
// cosine from straight up and its cosine round from the sun.
float2 sky_view_spot(AtmosphereConstants air, float radius, float cos_zenith, float cos_round) {
    const float to_horizon = sqrt(max(radius * radius - air.ground_radius * air.ground_radius, 0.0));
    const float below = acos(clamp(to_horizon / radius, -1.0, 1.0));
    const float horizon = PI - below;
    const float zenith = acos(clamp(cos_zenith, -1.0, 1.0));
    float down;
    if (zenith <= horizon) {
        down = (1.0 - sqrt(max(1.0 - zenith / horizon, 0.0))) * 0.5;
    } else {
        down = sqrt(saturate((zenith - horizon) / max(below, 1e-6))) * 0.5 + 0.5;
    }
    return float2(sqrt(saturate(-cos_round * 0.5 + 0.5)), down);
}

// How bright a colour looks: the share each of red, green and blue has in it
// (Rec. 709's).
static const float3 LUMA = float3(0.2126, 0.7152, 0.0722);

// The sky-view table's size: gfx::sky_view_table_extent.
static const float2 SKY_VIEW_SIZE = float2(192.0, 108.0);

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
