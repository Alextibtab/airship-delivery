# Materials

How the renderer decides what a surface looks like in light. The code is `shaders/lighting.slang`, which the fragment shader in `shaders/mesh.slang` reads in; the test that holds it to the formulas is `tests/gfx/shading.test.cpp`.

## The idea

Until now a surface had a colour and was simply brighter where it faced the sun ([vulkan.md](vulkan.md), "Sunlight"). That is fine for chalk and does nothing for brass. The model used now is the one nearly every modelling program and engine shares, called *physically based* (PBR) because its parts stand for things that really happen to light. The exact formulas are those of appendix B of the glTF 2.0 specification, so a material set up in Blender should look much the same here.

Light that reaches a surface leaves it in two ways:

- **Diffuse.** Some goes a little way into the stuff, is coloured by it, and comes back out in every direction. This is what the old shading did, and it looks the same from wherever it is seen.
- **Specular.** The rest bounces off the top like a ball off a wall. Seen from the right place this is a highlight: a picture of the light itself, sharp or blurred.

Three numbers for each material say how much of each there is.

| | What it is | What it does |
|---|---|---|
| **Base colour** | The colour of the stuff | For things that are not metal, the colour of the diffuse light. For a metal, the colour of its reflections |
| **Metallic** | 0 for anything that is not metal, 1 for bare metal | A metal has no diffuse light at all, and reflects most of what reaches it, in its own colour. Anything else reflects about 4% off its top, uncoloured, and the rest is diffuse |
| **Roughness** | 0 for a mirror, 1 for chalk | How blurred the reflection is. Smooth gives a small, very bright highlight; rough a broad, dim one. The same amount of light is spread wider |

A fourth, **emissive**, is light the surface gives off by itself, such as a lamp's glass. It is simply added.

The `materials` test scene (`--scene materials`) lays the numbers out: each row is one kind of stuff, and each ball is a tenth further along than the one to its left. The top five rows go from polished to chalky, two of them not metal and three metal; the last goes from not metal to metal. Its surroundings are three colours, blue overhead, pale at the horizon and earth below, so that there is something to see reflected.

![Six rows of eleven balls, each row one kind of stuff](../images/stage-10-materials.png)

## The parts of the formula

The specular part is a product of three things, and the shader has a function for each.

- **How many facets face the right way** (`facets_facing`, known as *GGX*). A surface is treated as a landscape of tiny mirrors. One of them sends the sun's light to the eye only if it faces exactly halfway between the two. Roughness says how scattered the mirrors' directions are, and so how many qualify.
- **How many of those are not hidden** (`facets_visible`, *Smith*). On a rough surface some are in the shadow of their neighbours, or out of the eye's sight behind them.
- **How much a mirror reflects at this angle** (*Fresnel*, in Schlick's approximation). Everything reflects more at a glancing angle, up to all of it edge-on. It is why a lake is a mirror in the distance and clear at your feet, and why the rims of rounded things look lighter.

## Things worth knowing

- **What the sun's colour means.** `gfx::Sun::colour` is the light seen on a white matt surface facing the sun, so 1 is still a screen's white. The textbook formulas are written in terms of the light arriving, which is π times that; the shader multiplies through, and nothing else in the game has to know.
- **A highlight is far brighter than white.** A smooth surface squeezes its 4% into a very small patch, where it can be hundreds of times the sun's colour. This is what the renderer's HDR image is for ([tone-mapping.md](tone-mapping.md)). With no curve chosen, a highlight is cut off at white, which is what it would be anyway.
- **Roughness never quite reaches zero.** The sun here is a single direction, and its reflection in a perfect mirror would be a point of no size and endless brightness. The shader stops at 0.089, the limit the Filament engine uses.
- **Without a sky, most scenes' surroundings are one colour.** Reflections need something to reflect. The shader lights with a picture of the surroundings ("Light from the surroundings" below). In a scene whose sun has air, that picture is the sky ([sky.md](sky.md), "The sky lights the scene"). Of the scenes without, `materials` has one with three colours in it. In the others it is one colour from every direction, so a metal there shows that flat colour tinted by its own.
- **Without a sky, what is reflected is not what is behind.** The window's background is then a flat colour that has nothing to do with the surroundings' picture, so a polished ball in the `materials` scene shows a horizon that is not there to be seen behind it. With a sky, the ball reflects the same air that is drawn behind it.
- **Old scenes look almost the same.** Something drawn with no word on what it is made of counts as not metal and fully rough. It gains only the faint 4%, which moves the smoke test's expected colours by a few 255ths.
- **No model of the game's has pictures yet.** A material's numbers can vary over a surface, and a picture can give it bumps ("Pictures of the numbers" and "Bumps" below), and a glTF file can supply both ([assets.md](assets.md)). Neither of the game's own models does. What shows them is stage 11, with pictures that are worked out and not drawn ("Made-up surfaces" below).

## Pictures of the numbers

One roughness for a whole surface makes everything look freshly made. A real brass fitting is polished where hands touch it and dull in the corners; a painted hull is paint in most places and bare metal where it has chipped. So a material can carry a second picture, laid over the mesh the same way as its colour, that gives the two numbers for each place on the surface.

- **How it is packed.** As glTF packs it (`metallicRoughnessTexture`), so that a file's picture is used as it is: green is how rough, blue is how metallic. Red and alpha are not read. (Red is left free because many files keep a third thing there, how much of the surroundings' light reaches a crevice, which is not read yet.)
- **The picture is multiplied with the material's two numbers** (`DrawConstants::material`), in the same way that the colour picture is multiplied with the colour. A material with a picture usually leaves the numbers at 1; one without is given a white pixel, which is 1 everywhere, so it keeps its numbers and nothing else has to know.
- **It is not a picture of colours.** A colour picture's bytes are sRGB, and the GPU turns them into real brightness as it reads them ([vulkan.md](vulkan.md), "sRGB"). Roughness is a plain number, and that conversion would turn a half into about a fifth. So the texture is made with `ColourSpace::Linear`, which leaves the bytes alone. Nothing would complain if it were not: it would only look too smooth. `gfx::Model` refuses a mesh that uses a texture of colours for numbers, or the other way round, for that reason.
- **The smaller copies are plain averages.** A distant surface reads a mip level, where each pixel is the average of four ([vulkan.md](vulkan.md), "Mipmaps"). For colour that is right. For roughness it is the usual shortcut and a little wrong: a patch that is half mirror and half chalk does not look like a surface of middling roughness from far away. Nothing here is fine-grained enough for that to show.

## Bumps

Lighting depends on which way a surface faces, and a triangle faces one way. To show rivets, planking or hammered metal with triangles alone would take millions of them. A **normal map** is the usual way out: a picture that says, for each place on the surface, which way to pretend it faces. The triangle stays flat, and its edge still looks flat against the sky, but light falls across it as if the bumps were there.

- **What the picture holds.** A direction, as three numbers from −1 to 1 stored as red, green and blue from 0 to 1. Blue is how much the surface still faces straight out, so a flat place is the pale blue (0.5, 0.5, 1) that gives these pictures their look. Red and green are how far it leans to either side.
- **Lean which way?** "Sideways" has to mean something fixed to the surface, since the model turns. Each corner of the mesh therefore carries a **tangent** (`gfx::Vertex::tangent`): the direction on the surface in which the picture's left-to-right runs. Red leans the surface along the tangent. Green leans it along a third direction, at right angles to the tangent and the normal, which is `cross(normal, tangent)` times the tangent's fourth number. That number is 1 or −1, and is −1 where the picture is laid on mirrored, as it usually is on one half of a symmetrical model. These are glTF's rules, so a file's picture and tangents are used as they are.
- **How strongly** (`DrawConstants::material`, third number). The lean is multiplied by it before the direction is made one unit long again: 1 is as the picture says, 2 exaggerates. A material with no such picture sends 0, the shader skips the whole step, and its mesh needs no tangents. That is how every mesh made before this is still drawn exactly as it was.
- **A slider for all of them** (`gfx::View::bump_strength`; "Bumps" under "Surfaces" in the debug panel). The frame has a strength of its own that multiplies every material's: 1 leaves each as it was made, 0 draws every surface flat, and the slider goes to 4. It is there to see what a picture of bumps is doing, which is hard to judge from one setting: at 0 the picture is gone and only the colour and the numbers are left, and well above 1 a faint picture shows. It travels with the frame's values and not with each draw, since it is the same for all of them. A scene does not have one; it goes back to 1 when another scene is shown.

  ![The four made-up surfaces with their bumps at 0, at 1 and at 3 times](../images/bump-strengths.png)

  *Top to bottom: bumps at 0, at 1 and at 3 times. In the top row the rivets, the dents and the edge of the paint are gone, and what is left is the picture of colour and the picture of metal and roughness.*
- **A dent has no wall, so what a bumped surface mirrors is kept above the surface** (`turned_back` and `reflection_kept` in `shaders/lighting.slang`). The picture changes only which way a place is taken to face; the surface stays where it was. Tilt a polished place far enough and the direction a mirror in it would show runs back through the object. Seen face on, that happens past 45 degrees of tilt. The surroundings are a picture round the whole scene with nothing in the way, so the place would show the ground under a ball through the ball.

  The aim is to draw what a path tracer draws when it is given the same picture of bumps: Blender's Cycles, in the right-hand column below. It does two things, and the shader does one of them and estimates the other. The first is done to everything the surface mirrors, which is the sun's highlight and the reflection of the surroundings; the second to the reflection of the surroundings only, so the highlight is turned back but not dimmed. The matt light goes by the tilted direction as it is.

  - **The normal is turned back** towards the surface as it lay before the bumps, just far enough that the mirrored direction clears it. This is Cycles' rule (`ensure_valid_specular_reflection`), which Blender's real-time renderer also used from 2.93 to 3.6, and NVIDIA's Iray does the same by another route. The sums are worked out again in the shader's comment.
  - **A blurred reflection is dimmed by the part of it that would come through the surface.** A rough surface mirrors a spread of directions round the mirrored one. Cycles follows a ray for each and drops those that leave below the surface. The shader cannot: it reads one copy of the surroundings that was blurred ahead of time round the mirrored direction, with whatever is below the surface blurred into it, and a read cannot be taken apart. So it works out how much of the spread is above the surface, from how the surface's tiny facets lean, and dims the whole read to that share: not at all for a mirror, and to little more than half for a rough place whose normal has been turned back as far as it goes. This is what darkens the sides of the dents. It is an estimate of how much light is lost and it removes nothing: where the surroundings below a surface are much brighter than those above it, some of that brightness still shows in a rough dent.

  At the rim of a curved mesh the blended normal can lean past the camera while the triangle still faces it, so that the eye is behind the surface it is looking at. Both rules need to tell above the surface from below it, so there the surface is taken to be tipped towards the eye until the eye is level with it (`level_with`).

  **What was tried first, and why not.** The usual advice (Filament's notes, after Jeff Russell, 2015) is to fade such a reflection to black. It was built here and it turned the copper into a ball of black pits. Reading what engines ship, and not what is written about them: Unity's HDRP had that fade and took it out in 2017 as "useless and produce artifact"; Filament describes it and does not use it; Unreal 4 has none; Babylon.js has it on, and its forum has the same complaint. A second attempt tinted the turned-back reflection with the metal's colour, for light that bounces off a dent's far wall. That is what real dents do, but it is not what this picture of them can show, and it turned the dents orange where Cycles leaves them blue.

  ![A copper ball with its dents at two and four times their depth: before, now, and path-traced from the same picture of bumps](../images/bumps-past-the-surface.png)

  *The hammered copper with "Bumps" at 2 (above) and 4 (below). Left, before: each dent shows the blue overhead and the brown from below, through the ball. Middle, now. Right, the target: the same ball with the same picture of bumps, path-traced in Blender's Cycles, lit and seen the same way. At 1, as the copper was made, all three are alike. None of them is what a ball with real dents that deep looks like: those have walls that light bounces between and an outline that is not round, and need the dents to be real shapes.*
- **Where the tangent gives no direction, the place is left flat.** The shader keeps only the part of the tangent that lies in the surface. That can be nothing: a corner with no tangent, a tangent that runs along the normal, or two good tangents that cancel half way across a triangle. Making nothing one unit long divides by zero, and the pixel would be lit with numbers that are not numbers, which a later pass such as a blur spreads over the picture. So the shader checks first, and where less than a thousandth of the tangent is left it lights the place as if there were no picture. Only the shader can check this, because only it sees the tangent as blended at each pixel.
- **Seen from behind, a bump is a dent.** Triangles are drawn from both sides, and from the back the plain normal is turned round. The tilted one is turned round whole in the same way.
- **A mirrored mesh.** A matrix that mirrors a mesh (a negative scale) makes the GPU take its outside for its back. The vertex shader already turns the normal round for such a matrix so that the rule above puts it right; the tangent is turned round with it for the same reason.
- **Plain numbers again.** Like the picture of metal and roughness, this one is `ColourSpace::Linear`, and `gfx::Model` refuses one stored as colours.

## Made-up surfaces

![Four balls each of one plain material, and below each the same material with its pictures](../images/stage-11-surface-pictures.png)

Stage 11 ([renderer-stages.md](renderer-stages.md)) needs materials with pictures, and the game has none, so `demo::make_surfaces` (`src/demo/surfaces.cpp`) works four out: riveted plates, hammered copper, chipped paint and planks. Each is a small function that says what the surface is at one place on its picture: how far it stands out there, its colour, how metallic and how rough. The three pictures are made from that, one pixel at a time.

- **Bumps from heights.** A picture of bumps holds directions, and a direction is hard to think up. A height is easy: a rivet is a dome, a groove is a drop. So each surface gives heights, and the direction at a pixel comes from the heights either side of it: a surface that climbs to the right faces a little to the left. Tools for painting materials offer the same sum, for the same reason.
- **Joining up.** The pictures are repeated round each ball, so each must meet itself at its edges without a seam. Every surface is built from things that repeat (a grid of plates, of dents, of noise), and the slopes at the edge are taken from the heights on the far side.
- **Noise without dice.** Wear, grain and the edge of the paint need something irregular. `scattered` turns three whole numbers into a number from 0 to 1 that looks random and is the same every time; `noise` blends those between the crossings of a grid, and `ragged` lays finer noise over coarser. Nothing is random, so the scene is the same on every run and its tests can look at single pixels.
- **The plain ball's numbers** are each picture's average, which is what the surface would have to be drawn as if one number had to do for all of it. For the chipped paint that average is a half-metal of a muddy blue: a material nothing is made of, and the plainest case for a picture.
- **Round a ball.** The pictures are wrapped like a map round a globe (`ball` in `src/demo/demo.cpp`), four times round and twice from top to bottom, which keeps them square at the ball's middle and squeezes them at its top and bottom, as a map's top edge is squeezed at the pole. Each corner's tangent points along the picture's left-to-right there.

They are stand-ins for testing the renderer. None of them is a decision about how the game looks.

## Light from the surroundings

The sun is one direction. Everything else that lights a surface, the sky, the ground, a hillside, comes from all round it at once, and lighting with it is called *image-based lighting*: the surroundings are a picture, and the picture is the light.

Adding up a whole picture for every pixel on screen is far too slow, so the adding up is done once, ahead of time, and the shader looks the answers up. `airship.gfx:environment` does that part, on the CPU. There are two answers, because the two parts of a material want different things from the picture.

- **The picture is a cube** (`CubeImage`). Six square pictures on the inside of a box, looked at from its middle: a *cube map*. A direction picks a point on it, and GPUs can read one directly, which is why it is the usual shape. `cube_direction` and `CubeImage::towards` are the GPU's own rule for which face a direction lands on, forwards and backwards.
- **The matt part needs nine numbers a colour** (`matt_light`). A matt surface gathers light from the whole half of the world it faces, so it cannot tell fine detail in it: turn the surface a little and what it gathers hardly changes. Light that smooth can be described by a handful of numbers, one for "how bright all round", three for "brighter this way than that", five for the next finer kind of variation. These are *spherical harmonics*, and Ramamoorthi and Hanrahan showed in 2001 that nine are enough. The test here finds them within two hundredths of the full sum for the stand-in sky below. The shader gets the nine and one short sum per pixel.
- **The shiny part needs the picture, blurred by roughness** (`blurred_by_roughness`). A mirror shows the surroundings sharp. A rougher surface shows them blurred, because its facets point every way and each pixel gathers from a wider patch. So the picture is blurred ahead of time, once for each of several roughnesses, each copy half the size of the last since a blurred picture needs fewer pixels. On the GPU those copies are the mip levels of one cube map (see "Mipmaps" in [vulkan.md](vulkan.md)), and the roughness picks the level. The blur is not any blur: each copy gathers from the directions a surface of that roughness would, by the same GGX rule as above. This is the first half of what Karis called the *split sum*; the second half is `glow_reflected`, which the shader already has.

Where a scene has no sky to take a picture of, `Surroundings` stands in for one: a colour overhead, one at the horizon and one below, blended by height. A scene's are in `gfx::Sun::surroundings`. The renderer works the two answers out again whenever they change (`gfx::SkyLight`), which costs nothing to speak of while the three colours are the same and under a tenth of a second in a debug build when they are not: plain surroundings are the same all the way round, so the blurring is done once for each height and not for each pixel. The debug panel's three sky colours can be dragged for that reason.

### Blurring on the GPU

Blurring on the CPU is right for surroundings that keep still. A sky changes with the sun, and a tenth of a second each time is a stall. So `gfx::LightCube` does the same blurring on the GPU (`shaders/blur-cube.slang`), where it is quick enough to do again every frame. The renderer does it every frame for a sun with air, whose sky lights the scene ([sky.md](sky.md), "The sky lights the scene").

- **It is the same sum.** For each pixel of each blurred copy, the shader gathers light from the directions a rough surface's facets would reflect it from, as `blurred_by_roughness` does. A test blurs the same picture both ways with the same number of samples and holds the two within a few thousandths of each other.
- **Fewer samples are enough for a sky.** The CPU takes 256 for each pixel, which a hard edge between light and dark needs. A sky has no hard edge, and a `LightCube` takes 64 unless told otherwise, which a test finds about 0.05 from the 256 at worst, in light that runs up to 2.
- **Drawing to one face of one copy.** A shader reads a cube map through a single *view* that shows all six faces and every copy. Drawing is always to one flat picture. So `LightCube` also makes a view of each face of each copy on its own, 30 for five copies, each of which shows that one square as an ordinary picture, and draws to them one after another.
- **Reading and drawing the same image.** An image has a *layout* that says what it is being used for, and Vulkan keeps one for each face of each copy, not one for the whole image. That is what lets one copy be drawn to while the rest stay readable. Here the picture being blurred is a different image from the one drawn to, which keeps it simple: nothing is ever read and drawn at once.

### The matt light on the GPU

The nine numbers are worked out on the GPU too, for the same reason (`gfx::GatheredLight`).

- **A picture nine pixels wide.** The answer is drawn to a picture nine pixels wide and one high, and each pixel is one of the nine numbers. A test holds it within a thousandth of the CPU's.
- **Every pixel, four at a time.** The picture is read where four of its pixels meet, and a read is blended from those four, so a cube up to 128 pixels a side has every pixel counted once from a quarter as many reads. (That holds where the side is a multiple of 16, as the renderer's is. For a side between, the reads fall a little closer together and no longer where four pixels meet: no pixel is left out, but one midway between two reads counts for little.) Reading only here and there would do for a smooth sky, but something small and bright, such as the edge of a cloud, would be missed or found by turns as it moved, and the light on the whole scene would flicker. A test draws stripes that reading one place in sixteen pixels would miss altogether, and finds the CPU's answer. A bigger cube is read at 64 by 64 places a face.
- **Many small sums, not one long one.** The first version had each of the nine pixels add up the whole picture itself, and took 41 ms a frame on an RTX 4090. A pixel's shader runs its steps one after another; a GPU is quick only because it runs a great many pixels at once. So the sum is cut into 384 parts of at most 64 reads each, and a first pass draws the parts, 3,456 pixels working at once (`shaders/gather-light.slang`). A second adds each number's 384 parts up (`shaders/sum-light.slang`). Together with the blurring and the sky's picture that is under a tenth of a millisecond.
- **The numbers never come back to the CPU.** The obvious way to use them would be to copy them back and put them in the block of numbers the shader reads each frame (`FrameConstants`). Copying back means waiting for the GPU to finish, or using numbers a frame or two old. But nine pixels of four floats each are, byte for byte, the nine `vec4`s the shader's block holds. So the GPU copies its nine pixels straight into that buffer, at the place the nine numbers go (`copy_into`), and the draws that follow in the same frame read them. The CPU never sees them.
- **A buffer the GPU writes needs handing on.** After the copy comes a *barrier* that says the buffer was written by a copy and will be read by shaders. Without it the GPU would be free to run the draws before the copy had landed.

### In the shader

`light_from` in `shaders/lighting.slang` splits the light from the surroundings as it splits the sun's:

```
matt part   = surface colour × (1 − glow) × light gathered from the half of the world the surface faces
shiny part  = glow × the surroundings seen in the surface
```

- **The light gathered** is the nine numbers, added up for the way the surface faces (`matt_light_on`).
- **The surroundings seen in the surface** are read from the cube map along the direction a mirror would show: the direction to the eye, bounced off the surface (`reflect`). Which blurred copy is read depends on the roughness, and between two copies the GPU blends.
- **The glow** is how much of an even light from all round a surface of this roughness sends on to the eye at this angle (`glow_reflected`, a curve fitted by Karis in "Physically Based Shading on Mobile").

For a metal there is no matt part, and the glow is tinted by the metal's colour.

Multiplying two things that were each added up alone is not the same as adding up their product, which is what the light really does. It is close, it is what makes this affordable, and it is exact when the surroundings are one colour: then both parts come out as they did when the sky was a single colour, which a test holds the shader to.

A mirror's roughness is not held above 0.089 here as it is for the sun. The surroundings are a picture, not a point, and a perfect mirror simply shows them sharp.

One thing is simpler here than it could be, on the CPU and on the GPU alike:

- **The blur takes a fixed number of samples from the full-size picture.** That is exact enough for a smooth sky, and the picture of the sky that lights a scene leaves the sun's disc out. A picture with a small, very bright thing in it, the sun's own disc, would come out speckled, and the usual cure is to read from a smaller copy of the picture where samples are far apart.
