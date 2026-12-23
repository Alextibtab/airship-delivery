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

Nothing reads it yet. The first cloud is the next step.
