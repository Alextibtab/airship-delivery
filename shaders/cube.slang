// What the passes that fill or read a cube map by hand share
// (shaders/blur-cube.slang, shaders/gather-light.slang). Included, not
// compiled on its own.

// The direction from the middle of the cube through a point of one face,
// across and down it from 0 to 1: gfx::cube_direction, which is the rule a
// GPU reads a cube map by, backwards. The faces are numbered as Vulkan numbers
// them: +x, -x, +y, -y, +z, -z.
float3 cube_direction(uint face, float2 place) {
    const float a = 2.0 * place.x - 1.0;
    const float b = 2.0 * place.y - 1.0;
    switch (face) {
    case 0:
        return normalize(float3(1.0, -b, -a));
    case 1:
        return normalize(float3(-1.0, -b, a));
    case 2:
        return normalize(float3(a, 1.0, b));
    case 3:
        return normalize(float3(a, -1.0, -b));
    case 4:
        return normalize(float3(a, -b, 1.0));
    default:
        return normalize(float3(-a, -b, -1.0));
    }
}
