# Performance notes

What the renderer leaves out to save time, and what is worth doing next. Times are the debug panel's, on an RTX 4090; nothing here has been measured on a weaker GPU.

## What is left out

`gfx::Scene::choose` decides two things for every item once a frame (`src/gfx/scene.cppm`):

- **Out of view, not drawn** ("frustum culling"). Each item has a ball round it, and an item whose ball lies wholly beyond one side of the picture is skipped in the scene pass and the movement pass. It stays in the shadow maps and in the structure rays are followed through, because its shadow can still fall into the picture.
- **Far off, drawn coarser** ("level of detail"). An item can carry coarser copies of its model (`SceneSource::Item::coarser`), each with its grain: the spacing of its points. The coarsest copy whose grain still covers no more than `coarse_grain_pixels` (5) at the item's nearest point is drawn. It goes by pixels, so a larger window keeps the finer copies for longer. Rays are followed through the copy that is drawn, or a surface would shadow itself.

Both go by whole items. An island is one item, so an island the camera is over is drawn whole and at full fineness.

Why the second was needed: a far island at full fineness is a hundred thousand triangles smaller than a pixel each, and every one of them is shaded. With eight islands in view at 1920 by 1080:

| | Scene pass |
|---|---|
| Every island at full fineness | 2.1 ms |
| Far islands from their coarser copies | 0.4 ms |

## Worth doing next

Ranked by what they buy for the work. None is started.

1. **A render scale**: draw the 3D picture smaller than the window and enlarge it. Most passes cost by the pixel and only the clouds are reduced today. The largest lever for a weak GPU. A few days.
2. **Meshes in the card's own memory**: they are in memory the CPU can write (`src/gfx/mesh.cpp`), which on older cards is 256 MB and otherwise system memory. Check where the driver really puts them first. An afternoon or two.
3. **Near things first**: sort the items by distance, so a pixel hidden by a nearer thing is not shaded, and no ray is followed for it. An afternoon.
4. **The sky's light over several frames**: about 0.09 ms a frame for a sky that changes slowly. A day or two.
5. **Shadow maps skip what they cannot see**: only for GPUs that follow no rays, where every mesh is drawn four more times. An afternoon.
6. **Only the part of the sea's fan in view**: small on this GPU. An afternoon.
7. **Compiled pipelines kept between runs**: start-up time only. An afternoon.
8. **An island cut into tiles**, each left out or drawn coarser by itself: only once islands have a finer grid (issue #349), when one island is too much to draw whole.

Not yet: skipping what is hidden behind other things (little hides anything over open sea), many copies in one draw (tens of draws, not thousands), recording on several threads, a depth pass before the colours, and clouds filled in from earlier frames.
