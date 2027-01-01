# Clouds

Clouds here are volumes: for each pixel the renderer walks through the cloud along the line of sight, asking at each step how thick the cloud is there and how much light reaches it. That is what lets a cloud be flown round and through, and be lit from behind at sunset. It comes in steps, each a picture that can be judged before the next (issue #323, and `docs/PLAN.md`, M3).

What it is built from:

- the density and lighting of `cloud-lab` (github.com/lovisdotio/cloud-lab, MIT), which the owner pointed to;
- where to put the steps, from Guerrilla's talks on Nubis, the clouds of Horizon (Schneider, SIGGRAPH 2015 to 2023);
- the sums for the light, from Hillaire's notes on Frostbite's clouds (SIGGRAPH 2016).

## The noise (`gfx::CloudNoise`)

A cloud's shape is a few soft blobs with their edges eaten away by noise: big lumps first, then smaller and smaller ones. The noise is worked out once, into a 3D picture 96 pixels each way (3.5 MB), and read from there at every step, which is far cheaper than working it out on the spot.

![The four numbers of the cloud noise](../images/cloud-noise.png)

*One slice of the block at its own size, 96 pixels a side, each of its four numbers as grey, and each laid out twice across and down to show that it repeats without a seam.*

- **Four kinds of lumpiness in one picture.** Red is *value noise*: a random number at each corner of a grid, smoothly blended between, four grids laid over each other. It is soft and shapeless, and bends the others. Green, blue and alpha are *Worley noise*: one random point in each cell of a grid, and each place given its closeness to the nearest point. That makes round billows, which is what the edge of a cumulus looks like, at three sizes. The layout is `cloud-lab`'s, and Schneider's before it.
- **It repeats.** Each grid's last cell blends into its first, so the block can be laid end to end through the whole sky without a seam. The sampler it is read with goes on from the other side past an edge.
- **A compute pass fills it** (`shaders/cloud-noise.slang`, [vulkan.md](vulkan.md), "Compute passes"), once, when the renderer starts. A pass that draws would have to fill the block a slice at a time.
- **The CPU can do the same sums** (`gfx::cloud_noise_at`), and a test holds the two together to within the rounding of a byte. That works because the random numbers come from whole numbers scrambled by multiplying and shifting, which come out the same on any machine. The tests of what the noise is like, that it repeats and that each number is finer than the last, are then run on the CPU's, with no GPU.
- **Nothing in it is random from run to run.** The same block every time, so pictures can be compared.

## One cloud (`gfx::Clouds`, `shaders/clouds.slang`)

The first cloud is a full-screen pass drawn over the scene's picture. For each pixel it finds the line of sight, walks along it through the box the cloud sits in, and at each step asks how thick the cloud is there and how much light reaches that place. What comes out is two things: the light the cloud sends towards the eye, and the share of the picture behind that still gets through. The pass is laid over the picture with exactly those two ([vulkan.md](vulkan.md), "Passes": a veil).

**Its shape** (`shaders/cloud-shape.slang`). A heap of eight soft blobs standing on a flat base, big ones in the middle and smaller ones round them, placed by the cloud's number (`Cloud::seed`). From each blob's surface inwards the noise eats the cloud away wherever its billows are low, which leaves the round bumps of a cumulus; the finer noise then frays the edge. The noise only ever takes cloud away. Outside the blobs there is none, whatever the noise says, and that is what lets the walk stride over the empty air round the heap instead of creeping through it.

**The walk.** Steps a fiftieth of the cloud's height, longer far away. Evenly spaced steps would show as bands, so each pixel starts a different part of a step in, and with smooth edges on a different part each frame, which the mixing of frames then averages away. A stride over empty air is a whole number of steps for the same reason: a stride of any length lands every pixel the same way short of the cloud, whatever its start was, and the steps then show on the cloud as evenly spaced ripples. The walk may take only so many steps (`Clouds::steps`), and in a wide, shallow box they could run out in clear air before it came to the cloud, so a step is never shorter than what is left of the way shared out among the steps left: the far part is then coarser, but never missing. The first step is worked out the same way, since it is what the start is moved by. The first and last stretches count only for the part of them inside the cloud, so a cloud meets a hillside cleanly. The sum over each step is the exact one (Hillaire's "energy-conserving integration"), which gives the same answer for long steps as for short.

![Distant clouds with the walk's steps showing as ripples, and without](../images/cloud-ripples.png)

*Left, strides of any length and a start moved by less than a whole step: ripples. Right, as it is now. Cut at full size from pictures 2560 pixels wide.*

**Its light**, at each step:

- *From the sun (or the moon), turned once.* Six more steps towards the lamp add up the cloud in the way, and what gets through falls off by Beer's law. Droplets send most light nearly straight on, which is the bright rim of a cloud in front of the sun.
- *From the sun, turned many times.* Most of a cloud's brightness is this: a thick cloud swallows almost no light, so nearly all that falls on it comes out again somewhere. Following it properly is far too slow. It is stood in for by light that fades much more slowly with depth and leaves evenly every way, three fades of which the slowest still reaches a kilometre in (as `cloud-lab` does). Their shares are set so that the sunlit face of a thick cloud is about as bright as white paper in the same sun, which is what a real cloud is; `Cloud::glow` multiplies them.
- *From the sky.* The light a white surface facing up gathers, more of it near the top and less, with some of what comes from below, near the base.

**Where it meets the scene.** The pass reads the scene's depths, and the walk stops at whatever was drawn in front: a peak standing in a cloud hides the cloud behind it and is hidden by the cloud in front. The cloud is itself seen through the air in front of it ([sky.md](sky.md), "The air in front of the scene"), looked up once at the cloud's average distance.

![One cloud with the sun high, behind it and in front of it](../images/cloud.png)

*The `cloud` scene on a GeForce RTX 4090: strips cut at full size from pictures 2560 pixels wide, with the sun put in three places under Sun. The peak stands in the cloud.*

**In a frame.** A scene with a cloud (`Sun::cloud`) has it drawn straight after the scene and the things that moved, over the same picture and before frames are mixed for smooth edges, which is what cleans up the walk's uneven starts. "Clouds" is its row in the debug panel's times. The scene's depths are kept and put in the layout a shader reads them in for it.

### What it costs, and what is missing

This is the plain way of doing it, and it is not yet fast enough for a slow card. Every step works the shape out again from the blobs and the noise, and every step inside the cloud takes six more towards the sun. At 2560 by 1440 on an RTX 4090 the cloud in the `cloud` scene, about a fourteenth of the picture, takes 0.2 ms, and 1.3 to 1.9 ms when the camera is close enough for it to fill the picture. A card a tenth as fast would spend a whole frame on that. Drawing the pass at half size ("At half size", below) is the first of the steps that make clouds affordable (issue #323). Still to come are the shape and its light worked out once into 3D pictures, and filling in from the frame before.

Also still to come: fine detail close up, where a cloud is now soft and blank; and clouds lighting the scene, since the sky's light is gathered without them.

| `Cloud` | Default | What it does |
| --- | --- | --- |
| `centre`, `size` | 1700 m up; 3200 by 1200 by 3200 m | The box the cloud sits in. Its base is the box's bottom, and the heap fills about two thirds of the box. |
| `seed` | 1 | Which cloud: each whole number from 0 to 1000 is another heap. A fraction is dropped, and a number outside that is taken as the nearer end. |
| `thickness` | 0.03 | The share of light lost in each metre of the thickest cloud. Real clouds are about 0.03 to 0.1; much less makes a hazy one that shows what is behind it. |
| `wisps` | 0.6 | How much the edges are eaten away, from smooth blobs at 0 to ragged at 1. |
| `glow` | 1 | What the light turned many times is multiplied by. 0 leaves only the light turned once: a dark cloud with a bright rim. |

## A sky of clouds (`gfx::CloudLayer`)

One cloud in a box is for looking at a cloud. A sky has hundreds, out to the horizon, and nobody places them: a scene says how much of the sky is cloud (`Sun::clouds`) and the same pass draws them all, between a base height and a top.

![The sky of clouds in the all-together scene: early, at noon, at dusk, and from above](../images/cloud-layer.png)

*The `all-together` scene on a GeForce RTX 4090: pictures 2560 pixels wide, shown here at three eighths of that. Early morning, noon, dusk, and from 3600 m up looking down on the tops.*

**Where the clouds are** comes from a map (`gfx::CloudCover`), a picture 1024 pixels each way laid end to end over the whole sky, made once on the CPU when the pass is. Its pattern is round lumps: small ones clustered on large ones, and all of them gathered into patches with clear sky between by a soft noise, which is what a field of cumulus looks like from above. What the map holds is not the pattern but each place's *rank* in it, from 0 for the place least given to cloud to 1 for the most. A sky that is `cover` cloud has cloud wherever the rank is over 1 - `cover`. So `cover` is the share of the sky covered, whatever the pattern is like, and turning it up grows every cloud outwards from where it already was.

![The map of clouds at three covers](../images/cloud-cover.png)

*The map seen from above at a cover of 0.15, 0.4 and 0.75: a stretch 24 small clouds wide, about what is in sight at once. Whiter is taller.*

**How tall each is.** How far a place's rank is over the line is how strong the cloud is there, and a cloud is as tall as it is strong: its top is where the height, squared, has used the strength up. That rounds the tops, makes a large cloud a dome and a small one a low hump, and lets only the strongest reach the top of the layer. The bases are all at one height, as real ones are. From there on a layer's cloud is the single cloud's: the same noise eats its surface into billows and frays its edge, and it is lit the same way. One difference: on a layer the soft noise gives as much as it takes, so that the share of sky covered stays what was asked for.

**The walk** goes through the layer from where the line of sight enters it to where it leaves, out to 60 km over the ground, with the clouds shrinking away over the last quarter of that so that there is no edge to see. One cloud is all about as far away, so its steps are all one length; a layer runs from overhead to the horizon, so each step is a share of the distance come, and never under a fiftieth of the layer's height. The share is 1.2% divided by the layer's `step_rate`, and the walk may take 160 steps times it: as a layer comes, 0.3% and 640 steps. Seen from inside the layer and along it, that share would not bring the steps allowed to the far end, and the clouds beyond would be missing. So the share is raised to what the steps that are left need to reach the far end (at a `step_rate` of 1, 2 to 3% for the whole 60 km). A picture drawn that way matches one drawn with 6000 steps, and the nearest clouds keep their short steps, which sharing the way out evenly would not give them. Clear air is strode over by as much as the map allows: its ranks rise by at most 3.5 across the width of a small cloud (measured over the whole map), so a place that far below the line is at least that far from any cloud.

**The wind.** The clouds drift by reading the map, and the noise, from where the air over a place was when the scene began. They move as a whole and do not change shape.

**Its cost** at 2560 by 1440 on an RTX 4090, in the `all-together` scene: 0.5 ms at a cover of 0.15, 0.8 ms at the default 0.4, 1.3 ms at dusk when more steps reach the sun through cloud, and 1.5 ms at 0.8. Those are the figures at the picture's full size. A card a tenth as fast would spend most of a frame on that, so the clouds are ordinarily drawn at half size, which is the next section, and costs 0.3 ms where full size costs 0.8.

**Why four times the steps.** All of those figures are for a `step_rate` of 1, which is what the walk began with. At that rate a step at a cloud 24 km off is about 340 m long, and the first 150 m of a cloud is all of it that is seen, so one row of pixels lands a step in the cloud's face and the next row does not: far clouds were covered in level stripes, and from inside the layer a level line split each one ([the report](../reports/2026-12-24-cloud-stripes.pdf), issue #375). At 4 the step there is about 85 m, and over the recording the report measures, the stripes fall from 0.70% of full brightness to 0.06%. Eight buys almost nothing more there. From above the layer 4 is not a whole cure: with the camera standing still at 3,000 m it brings them from 1.27% to 0.60%, about half, and some can still be seen. It is not four times the cost, because the walk strides over clear air and stops when a pixel is full. On an RTX 4090 at 3840 by 2160, with the clouds at half size, the least of three readings each:

| Sky | `step_rate` 1 | `step_rate` 4 |
| --- | --- | --- |
| As it comes (cover 0.4) | 0.44 ms | 0.75 ms |
| Heavy (cover 0.8) | 0.84 ms | 1.38 ms |
| Thin and wispy (cover 0.6, thickness 0.004, wisps 1) | 1.22 ms | 2.39 ms |

That is about two thirds more for an ordinary sky and nearly twice for the thin one, which is the worst there is for this: no pixel fills, so every walk goes to its end.

## At half size (`gfx::CloudDetail`, `shaders/cloud-upsample.slang`)

Nearly all of the clouds' cost is the walk, and every pixel walks. A cloud is soft, so it does not need every pixel: drawn with half as many each way, a quarter of the walks, it looks nearly the same. That is how the clouds are drawn unless `Display::cloud_detail` says `Full` ("Drawn at" on the Clouds page of the debug panel; `display.cloud_detail = full` or `half` in a note).

![The airship against a heavy sky, with the clouds drawn at full size, at half size and laid over with care, and at half size simply stretched](../images/clouds-half-size.png)

*A piece of a 2560 by 1440 picture, shown at twice its size. Left: the clouds at full size. Middle: at half size, as the game draws them. Right: at half size and stretched with no regard for depth, which is what the care is for.*

**Drawn apart.** At half size the clouds cannot be drawn straight over the picture, which is full size. They go into a picture of their own, in the scene's format and half its size each way (rounded up), that starts each frame as "no cloud": no light, and an alpha of 1, meaning all of what is behind gets through. The layer and the single cloud are both laid onto it. Laying one veil onto another needs a different blend from laying a veil onto a picture (`ScreenBlend::VeilOnVeil`): the light adds up the same way, and the alpha there is multiplied by the new alpha too, so that what gets through both is the one share of the other.

**Which depth a small pixel is walked to.** A small pixel stands for four of the picture's, and its walk has to stop at one depth. Where the picture is an even number of pixels across, it takes the upper left of its four (`depth_pixel` in `shaders/cloud-depths.slang`): the pixel holding the place a quarter of a pixel up and left of the small pixel's middle. Where the picture is an odd number across, the small picture is rounded up, its pixels are a little less than two of the picture's wide, and the same rule gives the upper left one or the one before it: at 11 across and 6 small, the last small pixel takes pixel 9, not 10. Which one matters less than that the pass laying the clouds over knows which it was, so both passes use that one function.

**Laid over with care** (`Clouds::lay_over`). Simply stretching the small picture over the large one would be wrong wherever a cloud meets something solid. A small pixel whose depth was sky holds a whole sky's worth of cloud; stretched over a rope of the airship's rigging in front of that cloud, it would paint cloud over the rope, and every solid edge would wear a blocky fringe. So each of the picture's pixels looks at the four small pixels round it and weighs each twice: by how near it is, as stretching would, and by how close the depth it was walked to is to the pixel's own. A small pixel walked to somewhere quite different counts for next to nothing. This is called a depth-aware, or bilateral, upsample. Where none of the four matches (a rope thinner than a small pixel, with sky all round) the result falls back to their plain blend, which is the most that can be known.

**What it costs and saves**, at 2560 by 1440 on an RTX 4090 in the `all-together` scene:

| View | Full size | Half size |
| --- | --- | --- |
| The scene as it opens, cover 0.4 | 0.84 ms | 0.32 ms |
| The same at dusk | 1.26 ms | 0.47 ms |
| Looking up at the airship under a cover of 0.85 | 1.73 ms | 0.67 ms |

It is not a quarter because laying the clouds over is itself a pass over every pixel, about 0.1 ms. Those times, and the 0.3 ms above, were read at a `step_rate` of 1, before the walk took four times the steps; the table under "Why four times the steps" has the cloud pass's times as it now comes. The small picture takes 7 MB at that size. The two pictures differ by 0.4 of 255 on average, and by more than 16 in 0.03% of pixels, all of them on thin things in front of cloud.

**What it loses.** A cloud's edge against the sky is a little softer. Things thinner than two pixels in front of a cloud are where it can be wrong, as above. The speckle that hides the walk's steps is twice as coarse; it changes every frame while frames are being mixed (`Display::smoothing`), as before, and in the pictures taken that way none of it shows.

## Their shadows (`gfx::CloudShade`, `shaders/cloud-shade.slang`)

A cloud keeps the sun off what is below it. How much gets through could be asked for each pixel of the ground and the sea, by walking from there up through the clouds to the sun, but that is the dearest part of drawing a cloud, over again for the whole screen. So it is worked out once for each piece of ground, into a picture, and the shaders that light the scene read that: the **clouds' shade**.

![The sea and the island without the clouds' shadows and with them](../images/cloud-shadows.jpg)

*The `all-together` scene on a GeForce RTX 4090, without the shadows on the left and with them on the right. From the top: looking down at noon, the same early in the morning, and far across the sea towards the early sun. Cut from pictures 2560 pixels wide and shown at half their size.*

**What the picture is.** 512 pixels each way, seen from straight above, covering 40 km of ground round the camera, so a pixel is 78 m of ground. (There is a second, finer one for the ground near the camera, which comes further down; what is said here is so of both.) It holds one number from 0 to 1: the share of the sun's light that gets through the clouds along the line from that place on the ground, at a height of nothing, to the sun. Everything on one such line below the clouds has the same cloud between it and the sun. So a place that is not at height nothing, a hill or the airship, is followed back down its line to the ground, and reads the pixel there (`shade_ground` in `shaders/frame-inputs.slang`). One picture then does for the sea, the hills and whatever flies over them, and a shadow climbs a hillside as it should.

**What draws it** is a pass that follows each pixel's line up through the clouds and adds up the cloud on the way. What shape the clouds are is in a file that this pass and the one that draws the clouds both read (`shaders/cloud-shape.slang`), so a shadow is always the shadow of the cloud that is seen. The layer is drawn first and then the single cloud, if there is one, each multiplying what is there: what gets through both is the one share of the other.

**The lowest sun.** With the sun at the horizon a line to it never leaves the clouds. For the shade the sun is never taken to stand lower than a tenth of the way up a line one unit long, about six degrees (`LOWEST_SUN`). A shadow then lies at most ten times as far off as its cloud is high. Below that there is little sunlight left to shade.

**Many thin slices, and a ribbon.** Looking at the cloud in a few places along the line is looking at a few level slices of it, and each slice's shadow is its own outline, moved along the ground by how far the line leans in climbing to it. Under a high sun those lie on top of one another. Under a low sun each falls well to the side of the last, and the shadow's edge is a staircase, one stair to a slice, which the sun's glitter on the sea shows up. So there are as many slices as put each within three quarters of a pixel of the one before: 12 at the fewest, and at most 256, which a low sun asks for. A low sun has a second trouble. It draws a shadow out to many times its width, so two pixels side by side look along two quite different lines through the billows, and the edge comes out as the teeth of a comb. So the places looked at are spread to either side of the line, over a ribbon as wide as the pixel, or as wide as the sun's own width blurs a shadow from that height if that is more. The pixel then holds what reaches its whole piece of ground.

**Reading it smoothly.** A pixel is 78 m, which from low over the sea is a large part of the screen. The graphics card's own blend between a picture's pixels has a crease at each of them, and along a slanting edge the creases show as steps. `shade_at` in `shaders/lighting.slang` blends the sixteen nearest pixels by a curve that has none (a *cubic B-spline*), with four reads and not sixteen: a read put at the right place between two pixels gives both, each with the weight the curve asks for. It makes shadows' edges a little softer than the picture is.

**Fixed to the clouds.** The picture is round the camera but does not move with it. It is laid over the world like a tile, again and again, and the tiles go with the layer of clouds as the wind carries it: a pixel is always the same piece of the clouds' pattern, and is read by whatever ground is below that piece now (`shade_place`, with how far the wind has carried the clouds in `FrameConstants::cloud_drift`). Which of the tiles is meant is the one the camera is in the middle of. When the camera moves, nothing in the picture has to: the ground that comes into reach on one side takes over the pixels of the ground that went out of reach on the other. And when the clouds drift, nothing has to either, since the picture drifts with them. That does two things. A shadow's edge does not crawl as the camera flies or as the cloud moves, since the cloud stays on the same pixels. And a picture drawn some frames ago is still right.

The picture was fixed to the ground at first, and then each strip's shadows stood still for eight frames and moved all at once: on bright sand a shadow's edge went in steps of 8 to 15 parts in 255 on the frame a strip was drawn again. Now that frame changes by 1.6 to 2.4, and the place that stepped most by 0.3 to 1.3 on every frame (a recording on an RTX 4090 at 23 frames a second, a 16-pixel square of the screen, 8 m/s of wind). A beat of about 2 parts in 255 is still there and has not been traced. One thing is the worse for it. A single cloud (`Sun::cloud`) does not drift, so beside a layer that does, its shadow is carried along for up to eight frames and put back, by a metre or so.

**A strip a frame.** So it need not be drawn whole every frame. It is drawn in eight level strips, one a frame, and is all new every eight frames. `gfx::ShadeWatch` says which strip is next, and asks for the whole picture when the one there is no longer nearly right: the first time, when a layer or a cloud comes or goes or any of its numbers is changed, when the camera has gone more than a hundredth of the picture's width over the clouds since any strip still in it was drawn (by a jump, by flying very fast, or by the clock being put forward: the pixels at the picture's edges are kept for whatever ground is in reach, so a strip drawn for where the camera was holds the wrong ground's shade there), and for as long as the sun moves so fast that the strips' shadows would not meet (more than an eighth of a pixel a frame). "Clouds' shade" is its row in the debug panel's times. Measured on an RTX 4090 in the `all-together` scene with the sun about six degrees up, which is the worst there is for it:

| | Each frame |
| --- | --- |
| Drawn whole every frame | 1.05 ms |
| A strip a frame, as it is | 0.25 ms |

A strip is not an eighth of the whole's time, but near a quarter. A weaker card was not measured. The size of the window makes no difference to it, since the picture is the same whatever the window.

**A finer one near the camera.** At 78 m a pixel, a cloud's shadow is a rounded blob beside a cloud with far more shape to it, and from the air that shows. So there is a second picture, the same 512 pixels over 10 km round the camera, which makes a pixel 20 m (`cloud_shade_fine_across`). It is the same thing in every way but its size: drawn by the same shader, which is told in the draw's values how much ground the picture is across; laid over the world as a tile; and drifting by the same drift, since four of its widths are one of the wide picture's. It has a `ShadeWatch` of its own, because an eighth of its pixel and an eighth of its width are both less. `sun_through_clouds` reads the fine picture within 4 km of the camera, the wide one past 5 km and a blend of the two between: four reads for a place, and eight only in that band. To the shaders the two are one binding that holds a list of two pictures (`Sampler2D cloud_shade[2]`).

Finer than 20 m would buy nothing. The sun is half a degree wide, which blurs the shadow of a cloud 2.8 km up over 26 m, and the shade's shader already spreads each pixel's line to the sun over that much.

Measured on an RTX 4090 at 2560 by 1440 in the `all-together` scene, a strip of each picture a frame:

| The shade's pass | Wide picture alone | With the fine one |
| --- | --- | --- |
| Half past noon | 0.06 ms | 0.12 ms |
| 7 in the morning, the sun low | 0.12 ms | 0.28 ms |

Under a low sun it is more than twice, since a finer pixel asks for more slices through the clouds, up to the same most. The scene's and the sea's passes, which now read one picture or the other, changed by less than they change from one run to the next. The beat spoken of above, about 2 parts in 255 on the frame a strip is drawn again, is on the fine picture as it is on the wide one.

**What it shades** is the light that has shadows ([night.md](night.md), "On the scene"): the sun by day, and the moon once it is the brighter of the two. The other of them is not shaded.

What it does not do:

- **The sky's own light is not dimmed** by the clouds above a place, only the sun's or the moon's. Under a sky that is all cloud the ground is lit by a clear blue sky and no sun.
- **Past 20 km east, west, north or south there are no shadows**, only their average: the picture is a square, so along its diagonals they reach 28 km. Over the last fifth of the way to the picture's edge the shade gives way to the share of the sky that is not cloud (1 - `cover`), so there is no line where it stops, and beyond it the sunlight is evenly that much dimmer. What counts is where a place's line to the sun meets the ground, so a place high up under a low sun runs out of picture sooner.
- **Between the clouds' base and top it is not worked out.** Something flying there is taken out of the shade smoothly on the way up (slowly at first, quickest half way, slowly again), from all of it at the lowest base to none at the highest top, whichever clouds are really over it.
- **The air is not shaded**: there are no shafts of light between the clouds.

**Not yet.** The clouds do not dim the sky's light under them; the game cannot ask whether a place is in cloud, though the map is made on the CPU so that it will be able to (the pattern's code is in `airship.gfx`, which the simulation may not import, so it moves to a module that runs headless first); and close up a cloud is soft and blank.

| `CloudLayer` | Default | What it does |
| --- | --- | --- |
| `base`, `height` | 900 m; 1500 m | How high the flat bases are, and how tall the tallest cloud stands above them. |
| `cover` | 0.4 | The share of the sky that is cloud, 0 to 1. More of it also makes the clouds taller. |
| `size` | 2500 m | How far across a small cloud is. Large ones are two or three times that, and the pattern repeats after 64 of them (160 km). |
| `towards`, `speed` | 1.2 radians from north; 8 m/s | The way the clouds drift, as a bearing, and how fast. |
| `seed` | 1 | Which sky: each whole number from 0 to 1000 starts from another part of the map. A fraction is dropped, and a number outside that is taken as the nearer end. |
| `thickness`, `wisps`, `glow` | 0.03; 0.6; 1 | As a single cloud's. |
| `step_rate` | 4 | How finely the walk steps, 1 to 8: it may take that many times 160 steps, and far away each step is that many times shorter. At 1 far clouds are striped; at 4 they are not from below the layer or inside it, and from above the stripes are halved. It costs about two thirds more of the card's time, and nearly twice for a thin, wispy sky ("Why four times the steps", above). |
| `reach` | 60 km | How far from the camera the layer is drawn, 10 to 60 km. The clouds shrink away over the last quarter of it. Nearer means shorter steps for the same number of them, and a nearer edge to the sky's clouds. |

Both are on the debug panel's Clouds page under "The walk", for trying what a setting costs (the Frame page's Clouds row) against what it looks like.
