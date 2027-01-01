# The sky

The sky is sunlight scattered by the air on its way to the eye. It is drawn as Sébastien Hillaire describes in "A Scalable and Production Ready Sky and Atmosphere Rendering Technique" (EGSR 2020), which is what Unreal Engine ships, with tables laid out as in Eric Bruneton's "Precomputed Atmospheric Scattering" (2008).

A scene has a sky when its sun has air (`Sun::air`).

## The air (`gfx::Atmosphere`)

Light going through air is **scattered** (sent another way) or **absorbed**. Over a ray what is left is `e^(-optical depth)`, the sum of extinction along it (Beer–Lambert). Lengths are kilometres, as the papers give them.

| Layer | What it does | Density at height `h` |
| --- | --- | --- |
| Rayleigh (molecules) | scatters blue about five times as much as red: the blue sky, the red sunset | `e^(-h / 8 km)` |
| Mie (haze) | scatters all colours alike, mostly forwards: the glow round the sun | `e^(-h / 1.2 km)` |
| Ozone | absorbs orange and red: keeps the sky overhead blue at sunset | a tent from 10 to 40 km |

The defaults are the Earth's as Hillaire gives them: a ground of 6360 km and air to 6460 km.

## Three tables (`gfx::SkyTables`)

| Table | Size | Holds | Remade |
| --- | --- | --- | --- |
| Transmittance (`shaders/transmittance.slang`) | 256 × 64 | How much light gets through from a height, in a direction, to the top of the air | When the air changes |
| Multiple scattering (`shaders/multiple-scattering.slang`) | 32 × 32 | Light scattered more than once | When the air changes |
| Sky view (`shaders/sky-view.slang`) | 192 × 108 | The light reaching the camera from every direction | Every frame |

- **Each GPU table is checked against the same sum on the CPU in doubles** (`transmittance_to_top` and others in `src/gfx/atmosphere.cpp`), which is itself checked against cases with exact answers.
- **The tables are for Earth-like air.** The GPU takes a fixed 40 steps along a ray, 2.5 km each over 100 km, and a layer much thinner than a kilometre falls between them.

### The transmittance table

It is not laid out evenly. Bruneton's layout gives more of it to the ground and the horizon, where things change most (`transmittance_table_spot`, `transmittance_table_place`).

### Light scattered more than once

Without it a sunset sky is far too dark, and following every bounce would need a ray a bounce. Hillaire's way round (section 5.5) rests on one observation: after the first bounce the light arrives from every direction about equally. So each further bounce passes on the same share `f`, and all of them add up as `second order / (1 − f)`.

### The sky from where the camera is

The sky view is squared both ways, which gives more of it to directions near the sun and the horizon. It is why the pass that draws the sky reads once a pixel and marches through nothing.

## Drawing the sky (`gfx::Sky`, `shaders/sky.slang`)

Each frame the sky is drawn over the whole picture and the scene over it. Each pixel is turned into a direction by the way back from the screen that leaves the camera's place out ([maths.md](maths.md), "Far from the middle of the world") and looked up in the sky view.

- **The table is multiplied by π times `Sun::colour`** (`sky_light_of`). The colour is what a white matt surface facing the sun looks like, which is one part in π of the light arriving. For a while it was multiplied by the colour alone, and the sky was π times too dim beside everything the sun lit.
- **The sun's disc** is its light spread over the patch of sky it covers, some 45,000 times a white surface in its light, so the tone curve always brings it to white.
- **`+y` is up**: a world this size does not show the ground's curve.

## Sunlight through the air

With air, `Sun::colour` is the sun's light above it, and what lights the scene is what gets through (`gfx::sun_on_scene`): 94% of red and 76% of blue from overhead, far redder at 5° up, none once the sun has set.

## The sky lights the scene

[materials.md](materials.md) says how a picture of the surroundings becomes light on a surface. Each frame, on the GPU:

1. `gfx::SkyPicture` draws the sky all round the camera as a cube, 128 pixels a side (`shaders/sky-cube.slang`).
2. `LightCube` blurs it by roughness, for what shiny surfaces reflect.
3. `GatheredLight` boils it down to nine numbers for matt ones, copied straight into the frame's values.

The picture is not the sky as drawn: **no discs** (the sun and moon already light the scene, and would light it twice), no stars, no style. The planet's ground is in it, so light comes up from below too.

What it does not do: nothing in the scene shades the sky's light (that wants ambient occlusion), and nothing in the scene is in the picture, so a polished ball reflects the sky and not the airship beside it.

## The air in front of the scene

A hill ten kilometres off is seen through ten kilometres of lit air: far things are paler and take on the sky's colour. Everything the scene's shaders draw ends with `through_air` (`shaders/frame-inputs.slang`): the surface's colour times what gets through the air in front of it, plus that air's light.

![The far sea under the horizon, before and after](../images/far-sea-air.png)

- **How much the air hides is worked out for each pixel**, with no table and no stepping (`gfx::air_lets_through`). The air's parts thin with height in simple ways, and the height of a straight line over a round planet is simple too, so the air along the line is a bell curve whose area is a known function.
- **A table says how bright the air is** (`gfx::AirInFront`, filled by a compute pass, `shaders/air-in-front.slang`): 32 squares across the screen, 32 down, 32 slices out, thin near and thick far. Brightness changes slowly across a view, which is what makes so small a table enough.
- **Why the table does not hold the light itself.** It did, and the far sea showed it: looking along the water from high up, the distance doubles within a few rows of pixels, and a table of 32 rows blended in straight lines cannot follow that. The sea's brightness went down in stairs that stayed put on the screen while the sea moved under them.
- **A flat world in a round planet's air.** The sea is level to the horizon, and over a flat planet a level line would stay in thick air for ever and leave the far sea the colour of endless haze. So the heights are the flat world's and the air is the round planet's, curving away beneath it, and the far sea is seen through as much air as the sky at the horizon.
- **The table reaches 1,000 km**, which is how far a level line takes to climb out of the air.
- **It knows the planet's ground and nothing else.** Air in the shadow of a mountain or under a cloud is lit as if they were not there.
- A scene with no air reads a table of no air (`gfx::PlainAir`), so the shaders have one way of working.

At sunset the last row of sea is still a little darker than the sky above it, which has not been tracked down.

## Dials

Two kinds, both on the panel's "Sky" page.

**The air's own numbers** (`gfx::Atmosphere`) change what the physics works with, and everything follows, the light on the scene included.

**The style** (`gfx::SkyStyle`, on `Sun::style`) leaves the physics alone and changes what is made of it. Each is neutral at its default:

| Dial | Default | What it does |
| --- | --- | --- |
| `air_on_sunlight` | 1 | How much the air colours and dims the sun's light on the scene |
| `lowest_light` | 0 | The lowest the sun's light and shadows come from. The sky still shows the sun where it is |
| `disc_size`, `disc_brightness` | 1 | The sun's disc. Bigger, it lights the scene no more |
| `sky_brightness`, `sky_tint` | 1, white | The sky's own look. Neither changes the light on the scene |
| `air_distance` | 1 | How many times further away each thing is taken to be, for the air in front of it. More gives a small world the haze of a large one |
