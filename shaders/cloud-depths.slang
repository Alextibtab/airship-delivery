// Which of the scene's depths a pixel of the clouds stands for. Shared by
// the clouds' pass (shaders/clouds.slang) and the pass that lays clouds
// drawn at half size over the picture (shaders/cloud-upsample.slang), which
// has to know how far each of the smaller picture's pixels was walked.

// The pixel of the depths, `size` of them each way, that holds the place
// `across` the picture (each number from 0 at the left or top edge to 1 at
// the other).
//
// For clouds drawn at the picture's own size this is the pixel itself. For
// clouds drawn smaller, a pixel's middle falls where four of the depths'
// pixels meet, and which of them a plain rounding picked would hang on the
// last digit of the sum. The quarter of a pixel taken off settles it on the
// upper left one, and changes nothing at full size.
int2 depth_pixel(float2 across, int2 size) {
    return clamp(int2(floor(across * float2(size) - 0.25)), int2(0, 0), size - int2(1, 1));
}
