# Clouds

Clouds are volumes: for each pixel the renderer walks through the cloud along the line of sight, asking at each step how thick the cloud is there and how much light reaches it. That is what lets a cloud be flown through and lit from behind.

Built from: the density and lighting of `cloud-lab` (github.com/lovisdotio/cloud-lab, MIT); where to put the steps, from Guerrilla's talks on Nubis (Schneider, SIGGRAPH 2015 to 2023); the sums for the light, from Hillaire's notes on Frostbite's clouds (SIGGRAPH 2016).

## The noise (`gfx::CloudNoise`)

A 3D picture 96 pixels each way, filled once by a compute pass (`shaders/cloud-noise.slang`): value noise in red, and Worley noise (round billows) at three sizes in the other three. It repeats without a seam, and is the same block every run. `gfx::cloud_noise_at` does the same sums on the CPU, and a test holds the two together.

## The shape and the walk (`gfx::Clouds`, `shaders/clouds.slang`, `shaders/cloud-shape.slang`)

A full-screen pass that gives two things for each pixel: the light the cloud sends towards the eye, and the share of the picture behind that still gets through.

- **The noise only ever takes cloud away** from a soft shape. Outside the shape there is none whatever the noise says, which is what lets the walk stride over empty air.
- **Each pixel starts a different part of a step in**, and a different part each frame, which the mixing of frames averages away. Evenly spaced steps show as bands.
- **A stride over empty air is a whole number of steps.** A stride of any length lands every pixel the same way short of the cloud, and the steps show as ripples.
- **A step is never shorter than what is left of the way shared among the steps left**, so the far part is coarser but never missing.
- **The sum over each step is the exact one** (Hillaire's energy-conserving integration), which gives the same answer for long steps as for short.
- **The walk stops at the scene's depths**, so a peak in a cloud hides the cloud behind it.

The light at each step: from the sun or moon turned once (six more steps towards it, Beer's law, and droplets sending most light nearly straight on, which is the bright rim); from the sun turned many times, stood in for by light that fades much more slowly with depth (as `cloud-lab` does), which is most of a cloud's brightness; and from the sky.

## A sky of clouds (`gfx::CloudLayer`)

![The sky of clouds: early, at noon, at dusk, and from above](../images/cloud-layer.png)

A scene says how much of the sky is cloud (`Sun::clouds`) and the pass draws them all, between a base height and a top. `gfx::Cloud` (`Sun::cloud`) is one cloud in a box, drawn by the same pass; no scene has one now.

- **Where the clouds are** comes from a map (`gfx::CloudCover`), 1024 pixels each way, laid end to end over the sky and made once on the CPU. It holds each place's *rank* in a pattern of round lumps, 0 to 1, and there is cloud wherever the rank is over 1 − `cover`. So `cover` is the share of sky covered whatever the pattern, and turning it up grows every cloud outwards from where it was.

  ![The map of clouds at a cover of 0.15, 0.4 and 0.75](../images/cloud-cover.png)

- **A cloud is as tall as its rank is over the line**, which rounds the tops. The bases are all at one height, as real ones are.
- **The wind** moves the clouds as a whole. They do not change shape.

| `CloudLayer` | Default | |
| --- | --- | --- |
| `base`, `height` | 900 m; 1500 m | The flat bases, and how tall the tallest stands above them |
| `cover` | 0.4 | The share of sky that is cloud |
| `size` | 2500 m | How far across a small cloud is. The pattern repeats after 64 of them |
| `towards`, `speed` | 1.2 rad from north; 8 m/s | The drift |
| `thickness`, `wisps`, `glow` | 0.03; 0.6; 1 | Light lost a metre; how ragged the edges; the light turned many times |
| `step_rate` | 4 | How finely the walk steps, 1 to 8 |
| `reach` | 60 km | How far the layer is drawn |

### The walk

It goes out to `reach` (60 km), each step a share of the distance come. Clear air is strode over by as much as the map allows.

**Why `step_rate` is 4.** At 1, a step at a cloud 24 km off is about 340 m long and only the first 150 m of a cloud is seen, so one row of pixels lands a step in the cloud's face and the next does not: far clouds were covered in level stripes ([the report](../reports/2026-12-24-cloud-stripes.pdf)). At 4 the stripes go from below and inside the layer, and are halved from above. Eight buys almost nothing more. It costs about two thirds more for an ordinary sky and nearly twice for a thin, wispy one, where no pixel fills and every walk goes to its end.

## At half size (`gfx::CloudDetail`, `shaders/cloud-upsample.slang`)

Nearly all the cost is the walk, and a cloud is soft, so the clouds are drawn with half as many pixels each way unless `Display::cloud_detail` says `Full`.

![The airship against a heavy sky: clouds at full size, at half size laid over with care, and at half size simply stretched](../images/clouds-half-size.png)

- **Into a picture of their own**, since the scene's is full size. Laying one veil onto another needs its own blend (`ScreenBlend::VeilOnVeil`).
- **Laid over with care** (`Clouds::lay_over`). A small pixel whose depth was sky holds a whole sky's worth of cloud; stretched over a rope of the rigging in front, it paints cloud over the rope. So each full-size pixel weighs the four small ones round it by nearness and by how close the depth they were walked to is to its own (a bilateral upsample).
- **Both passes must agree which of its four pixels a small pixel was walked to**, so both use `depth_pixel` in `shaders/cloud-depths.slang`.

Half size costs about 0.3 ms where full size costs 0.8 (2560 by 1440, RTX 4090, `step_rate` 1). It loses a little softness at cloud edges, and can be wrong on things thinner than two pixels in front of a cloud.

## Their shadows (`gfx::CloudShade`, `shaders/cloud-shade.slang`)

![The sea and the island without the clouds' shadows and with them](../images/cloud-shadows.jpg)

Walking from every pixel of the ground up through the clouds to the sun would be the dearest part of a cloud over again. So it is worked out once for each piece of ground into a picture, the **clouds' shade**, which the shaders that light the scene read.

- **What it holds**: 512 pixels each way, seen from above, 40 km of ground round the camera. Each is the share of sunlight that gets through along the line from that place at height nothing to the sun. A hill or the airship is followed back down its line to the ground and reads the pixel there (`shade_ground`), so one picture does for everything below the clouds.
- **The same shape file as the clouds' own pass**, so a shadow is always the shadow of the cloud that is seen.
- **The lowest sun** is taken as about six degrees (`LOWEST_SUN`), or a line to it never leaves the clouds.
- **Many thin slices, spread over a ribbon.** Each slice of cloud casts its own outline, and under a low sun each falls well to the side of the last: a staircase. So there are 12 to 256 slices, enough to put each within three quarters of a pixel of the one before, and the places looked at are spread as wide as the pixel, or the comb's teeth show.
- **Read through a cubic B-spline** (`shade_at`). The GPU's own blend between pixels has a crease at each, which shows as steps along a slanting edge.
- **Fixed to the clouds, not the ground.** The picture is laid over the world like a tile and goes with the wind, so a pixel is always the same piece of the clouds' pattern. Then nothing has to be redrawn when the camera or the clouds move, a shadow's edge does not crawl, and a picture drawn some frames ago is still right. Fixed to the ground, each strip's shadows stood still for eight frames and moved at once.
- **A strip a frame**: eight strips, all new every eight frames (0.25 ms against 1.05 drawn whole). `gfx::ShadeWatch` asks for the whole picture when the one there is no longer nearly right.
- **A finer one near the camera**: the same 512 pixels over 10 km (`cloud_shade_fine_across`), read within 4 km, blended out to 5. At 78 m a pixel a shadow is a blob beside a cloud with far more shape. Finer than 20 m buys nothing, since the sun's width blurs a cloud's shadow over about 26 m.

What it does not do:

- The sky's own light is not dimmed. Under a sky that is all cloud the ground is lit by a clear blue sky and no sun.
- Past the picture's edge there are no shadows, only their average (1 − `cover`).
- Between the clouds' base and top it is not worked out; a thing flying there is taken out of the shade smoothly.
- No shafts of light between the clouds.
- A beat of about 2 parts in 255 on the frame a strip is redrawn has not been traced.

## What is missing

- Fine detail close up, where a cloud is soft and blank.
- The shape and its light worked out once into 3D pictures, and filling in from the frame before: the next steps to make clouds affordable on a slow card (issue #323).
- The game cannot ask whether a place is in cloud. The map is made on the CPU so that it will be able to, once the pattern's code moves out of `airship.gfx`.
