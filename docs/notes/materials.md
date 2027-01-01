# Materials

How a surface looks in light. The code is `shaders/lighting.slang`, and `tests/gfx/shading.test.cpp` holds it to the formulas.

## The model

*Physically based* shading, by the formulas of appendix B of the glTF 2.0 specification, so a material set up in Blender looks much the same here. Light leaves a surface two ways: **diffuse** (into the stuff, coloured by it, out in every direction) and **specular** (bounced off the top: a highlight).

| | What it is | What it does |
|---|---|---|
| **Base colour** | The colour of the stuff | The diffuse light's colour, or for a metal the colour of its reflections |
| **Metallic** | 0 or 1, mostly | A metal has no diffuse light. Anything else reflects about 4% off its top, uncoloured |
| **Roughness** | 0 a mirror, 1 chalk | How blurred the reflection is |
| **Emissive** | Light the surface gives off | Added |

The specular part is three things multiplied: how many tiny facets face the right way (`facets_facing`, GGX), how many of those are not hidden (`facets_visible`, Smith), and how much a mirror reflects at this angle (Fresnel, by Schlick).

- **`gfx::Sun::colour` is the light seen on a white matt surface facing the sun**, so 1 is a screen's white. The textbook formulas use the light arriving, which is π times that; the shader multiplies through.
- **A highlight is far brighter than white**, which is what the HDR image is for ([tone-mapping.md](tone-mapping.md)).
- **Roughness stops at 0.089 for the sun** (Filament's limit). The sun is a single direction, and its reflection in a perfect mirror would be a point of endless brightness.
- **No model of the game's has pictures yet**, so no scene shows the two sections below; the tests under `tests/gfx` do.

## Pictures of the numbers

A material can carry a picture that gives roughness and metallic for each place, packed as glTF packs it: green is how rough, blue is how metallic. It is multiplied with the material's two numbers.

- **It is not a picture of colours.** The GPU turns a colour picture's sRGB bytes into real brightness as it reads them, which would turn a roughness of a half into a fifth. So the texture is made with `ColourSpace::Linear`. Nothing would complain if it were not; it would only look too smooth. `gfx::Model` refuses a mesh that uses a texture of colours for numbers, or the other way round.

## Bumps

A **normal map** says, for each place on a surface, which way to pretend it faces. The triangle stays flat, but light falls across it as if the bumps were there. It follows glTF's rules: each corner carries a **tangent** (`gfx::Vertex::tangent`), the direction in which the picture's left-to-right runs, whose fourth number is −1 where the picture is laid on mirrored.

- A material with no such picture sends a strength of 0, the shader skips the step, and its mesh needs no tangents.
- `gfx::View::bump_strength` ("Bumps" under "Surfaces" in the panel) multiplies every material's, to see what a picture of bumps is doing.
- **Where the tangent gives no direction, the place is left flat.** The part of the tangent that lies in the surface can be nothing, and making nothing one unit long divides by zero; the numbers that are not numbers then spread through any later blur. Only the shader can check, because only it sees the tangent as blended at each pixel.
- **A mirrored mesh** (a negative scale) has its normal turned round by the vertex shader, and its tangent with it.

### What a bumped surface mirrors is kept above the surface

The picture changes only which way a place is taken to face; the surface stays where it was. Tilt a polished place far enough and the direction a mirror in it would show runs back through the object, so a dent in a ball shows the ground under the ball through the ball.

The aim is what a path tracer draws from the same picture of bumps (Blender's Cycles):

- **The normal is turned back** just far enough that the mirrored direction clears the surface (`turned_back`). This is Cycles' rule, `ensure_valid_specular_reflection`.
- **A blurred reflection is dimmed by the part of it that would come through the surface** (`reflection_kept`). Cycles drops those rays. The shader reads one copy of the surroundings blurred ahead of time, which cannot be taken apart, so it works out how much of the spread is above the surface and dims the whole read to that share. It is an estimate.

![A copper ball with deep dents: before, now, and path-traced](../images/bumps-past-the-surface.png)

**Tried first, and why not.** The usual advice (Filament's notes, after Jeff Russell) is to fade such a reflection to black. Built here, it turned hammered copper into a ball of black pits. Unity's HDRP took that fade out in 2017, Filament describes it and does not use it, and Unreal 4 has none. A second attempt tinted the turned-back reflection with the metal's colour, and turned the dents orange where Cycles leaves them blue.

## Light from the surroundings

Everything that lights a surface other than the sun comes from all round at once. The surroundings are a picture, and the picture is the light (*image-based lighting*). Adding a whole picture up for every pixel is too slow, so it is done ahead of time, and there are two answers:

- **The matt part is nine numbers a colour** (`matt_light`): spherical harmonics, which Ramamoorthi and Hanrahan showed in 2001 are enough for light gathered from half the world.
- **The shiny part is the picture blurred by roughness** (`blurred_by_roughness`), each blurred copy a mip level of one cube map, gathered by the same GGX rule. This is the first half of Karis's *split sum*; the second is `glow_reflected`.

The picture is a cube map (`CubeImage`). Where a scene's sun has air, the picture is the sky ([sky.md](sky.md), "The sky lights the scene"). Where it has none, `gfx::Sun::surroundings` stands in: a colour overhead, one at the horizon and one below.

### On the GPU, every frame

A sky changes with the sun, so both answers are worked out on the GPU each frame. Tests hold each to the CPU's version (`airship.gfx:environment`).

- **The blur** (`gfx::LightCube`, `shaders/blur-cube.slang`) takes 64 samples a pixel, enough for a sky, which has no hard edge. It draws to one face of one copy at a time, through a view of each.
- **The nine numbers** (`gfx::GatheredLight`) are drawn to a picture nine pixels wide.
- **Every pixel of the cube is counted.** Reading only here and there would miss something small and bright, such as a cloud's edge, or find it by turns as it moved, and the light on the whole scene would flicker.
- **Many small sums, not one long one.** The first version had each of the nine pixels add up the whole picture itself: 41 ms a frame on an RTX 4090. A GPU is quick only because it runs many pixels at once. So the sum is cut into 384 parts drawn by one pass (`shaders/gather-light.slang`) and added by a second (`shaders/sum-light.slang`): under a tenth of a millisecond.
- **The numbers never come back to the CPU.** Nine pixels of four floats are, byte for byte, the nine `vec4`s in the block the shaders read (`FrameConstants`), so the GPU copies them straight into that buffer (`copy_into`), with a barrier after so the draws wait for the copy.

### In the shader

`light_from` splits the surroundings' light as the sun's is split:

```
matt part   = surface colour × (1 − glow) × light gathered from the half of the world the surface faces
shiny part  = glow × the surroundings seen in the surface
```

Multiplying two things that were each added up alone is not the same as adding up their product. It is close, it is what makes this affordable, and it is exact when the surroundings are one colour, which a test holds the shader to.

The blur takes a fixed number of samples from the full-size picture, and the sky's picture leaves the sun's disc out. A picture with a small, very bright thing in it would come out speckled.
