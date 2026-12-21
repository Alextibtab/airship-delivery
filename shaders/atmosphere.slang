// The atmosphere, for the shaders that draw the sky's tables and the sky
// itself. Not a shader: read in with #include. The same working-out as
// src/gfx/atmosphere.cpp, which is the reference these are tested against;
// docs/notes/sky.md explains it. Lengths are in kilometres.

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
