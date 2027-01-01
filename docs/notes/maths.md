# Maths

Vectors, matrices and rotations come from [GLM](https://github.com/g-truc/glm), as a module: `import glm;` (`cmake/GlmModule.cmake` builds it).

## Conventions

Fixed for the whole game, and pinned by `tests/scene/camera.test.cpp`.

| | |
|---|---|
| Units | 1 unit is 1 metre. Angles are in radians. |
| Axes | +X is right, +Y is up, −Z is forward. Right-handed. |
| Rotations | Counter-clockwise when looking down the axis towards the origin. |
| Compass | North is −Z and east is +X. A bearing is measured from north, clockwise as seen from above. |

These are glTF's axes, so a model's positions need no conversion. `world_right`, `world_up` and `world_forward` in `airship.scene` name them.

- **Matrices** are read right to left: in `projection * view * model * point` the model matrix is applied first. GLM indexes `m[column][row]`, the opposite of how a matrix is written down.
- **Quaternions** (`glm::quat`) hold rotations. After many multiplications rounding drifts one from length 1, and `glm::normalize` pulls it back.

## From the world to the window

`Camera::view()` takes the world to the camera's own space; `Camera::projection()` takes that to clip space, which is what a vertex shader outputs. The GPU divides by `w`, the distance in front of the camera, which is what makes distant things small.

Two things are Vulkan's and differ from OpenGL tutorials: y points **down** in clip space, and depth runs over 0 to 1.

The app multiplies the two matrices and hands the renderer a `gfx::View`. `airship.gfx` knows nothing about cameras, only that it is given a matrix and a place. GLM and the compiled shader both store a matrix a column at a time, so the bytes are copied across unchanged.

## Depth is reversed, and there is no far plane

Depth is **1 at the near plane and falls towards 0** with distance, and nothing is too far to draw.

Depth is `near / distance`, so everything far away is squeezed into a sliver of the range. Stored the usual way round, that sliver sits next to 1, where a 32-bit float tells only about 16 million values apart, and distant surfaces flicker through one another. Floats are far denser near 0, which is where reversed depth puts the distant values. For a game with the horizon in view that matters.

So the depth image is cleared to 0, the depth test keeps the **greater** value, and the depth format is a 32-bit float. `perspective_projection` in `src/scene/camera.cpp` is the matrix, written out by hand because GLM has none for this combination.

## Far from the middle of the world

A 32-bit float holds about seven digits. A place 5 km from the world's middle comes in steps of half a millimetre; at 100 km, 8 mm. That is fine for where a thing is, and not for the difference between two things close together, which is made only of the digits past the ones they share.

The passes that fill the screen need the way each pixel looks. They once found it by subtracting the camera's place from a place 20 cm in front of it, and from a camera 5 km up whole runs of pixels looked the same way: far clouds in slabs, a square sun, and clouds that shook ([the report](../reports/2026-12-24-cloud-shake.pdf)).

**Never subtract the camera's place from a place beside it.** `gfx::from_screen_about` (`src/gfx/frame.cpp`) makes the way back from the screen for places measured from the camera: it takes the camera's place out of the matrix, in 64-bit floats, before going back to 32. A shader asks it about depth 0 for the way a pixel looks, or about the stored depth for where the surface is from the camera.

Meshes, the sea and the shadows are still drawn from places in the world in 32-bit floats. Tens of kilometres out that will make a model's corners tremble, and the cure is the same thought applied to everything (camera-relative rendering). It is not needed until the world is that large.

## The fly camera keeps two angles

`scene::FlyCamera` does not turn its quaternion a little each frame. It keeps a yaw and a pitch (stopped at 89°) and rebuilds the quaternion from them:

```cpp
camera.orientation = glm::angleAxis(yaw, world_up) * glm::angleAxis(pitch, world_right);
```

Many small turns applied to a quaternion slowly leave the horizon tilted, with nothing to pull it back. With two angles there is no roll to drift.
