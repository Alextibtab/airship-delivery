# Maths notes

## The library

Vectors, matrices and rotations come from [GLM](https://github.com/g-truc/glm) (MIT licence), used as a C++ module: `import glm;`. The names follow shading languages: `glm::vec3` is three floats, `glm::mat4` a 4 by 4 matrix, `glm::quat` a rotation. `cmake/GlmModule.cmake` builds the module.

## Conventions

These are fixed for the whole game. Models, physics and the camera all have to agree, and the tests in `tests/scene/camera.test.cpp` pin them down.

| | |
|---|---|
| Units | 1 unit is 1 metre. Angles are in radians. |
| Axes | +X is right, +Y is up, −Z is forward. |
| Handedness | Right-handed: with X to the right and Y up, Z points towards you. |
| Rotations | Counter-clockwise when looking down the axis towards the origin. |
| Compass | North is −Z and east is +X. A bearing is measured from north, clockwise as seen from above. |

These are also the axes of glTF, the model format we load, so a model's positions need no conversion. One thing does differ: glTF says the front of a model faces +Z, which is the opposite of our forward. A model that should face the way it is travelling is therefore turned half a turn about the up axis when it is placed. The constants `world_right`, `world_up` and `world_forward` in `airship.scene` name the axes.

**Matrices.** A matrix moves, turns or projects a point: `moved = matrix * point`. To apply several, multiply them, and read the product right to left: in `projection * view * model * point` the model matrix is applied first. GLM indexes a matrix as `m[column][row]`, which is the opposite of how a matrix is usually written down.

**Quaternions.** A `glm::quat` holds a rotation in four numbers. It avoids the problems of storing three angles (the order they are applied in matters, and some combinations lock up), and two of them combine with `*`. `rotation * vector` turns a vector. A rotation quaternion has length 1; after many multiplications rounding can drift it, and `glm::normalize` pulls it back.

## From the world to the window

A position goes through these steps on its way to a pixel:

1. **World space.** Where things are in the game world.
2. **View space.** The same positions relative to the camera, which sits at the origin looking along −Z. `Camera::view()` is the matrix that takes world to view.
3. **Clip space.** `Camera::projection()` takes view to clip. This is what a vertex shader outputs. It has four components, and the fourth, `w`, is the distance in front of the camera.
4. **The window.** The GPU divides x, y and z by `w`, which is what makes distant things small. x then runs from −1 at the left edge to 1 at the right, and y from −1 at the top to 1 at the bottom. z becomes the *depth*, which is used to decide what is in front.

Two things here are specific to Vulkan and differ from older tutorials written for OpenGL: y points **down** in clip space, so the projection flips it, and depth runs over 0 to 1, not −1 to 1.

**Where C++ meets the shader.** The app multiplies the camera's two matrices together (`projection * view`) and passes the result to the renderer as a `gfx::View`, together with where the camera is. The renderer hands both to the shaders with the frame's other values (vulkan.md, "Values for the whole frame"). The vertex shader then does the last multiplications, by where the thing drawn is and by each vertex's position, with `mul(matrix, vector)`, which is the shading language's spelling of `matrix * vector`. GLM and the compiled shader both store a matrix one column after another, so the bytes are copied across unchanged. `airship.gfx` knows nothing about cameras, only that it is given a matrix and a place.

## Depth is reversed, and there is no far plane

The usual set-up gives depth 0 to the nearest visible point and 1 to the farthest, and needs a "far plane" beyond which nothing is drawn. We do the opposite: depth is **1 at the near plane and falls towards 0** with distance, and there is no far plane at all.

The reason is precision. Depth is `near / distance`, so half of the range is used up between the near plane and twice that distance, and everything far away is squeezed into a sliver. Stored the usual way round, that sliver sits next to 1, where a 32-bit float can tell only about 16 million values apart, and distant surfaces flicker through one another ("z-fighting"). Floats are far denser near 0, which is exactly where reversed depth puts the distant values. The two effects cancel, and precision is good at every distance. For a game about flying between islands with the horizon in view, that matters.

Three things in the renderer follow from this (`docs/notes/vulkan.md`, "Depth"):

- the depth image is cleared to 0, not 1;
- the depth test keeps a pixel if its depth is **greater** than what is there;
- the depth image uses a 32-bit float format.

`perspective_projection` in `src/scene/camera.cpp` is the matrix. It is four numbers and is written out by hand, with a comment for each, because GLM has no ready-made function for this combination.

## Far from the middle of the world

A 32-bit float holds about seven digits, wherever the point goes. A place 5 km from the world's middle spends four of them on the kilometres and has three left for what comes after the metre: such numbers come in steps of half a millimetre. At 100 km the steps are 8 mm.

That is fine for where a thing is. It is not fine for the difference between two things close together, because the difference is made only of the digits past the ones they share. The passes that draw the whole screen (the sky, the clouds, the air in front of the scene) need, for every pixel, the way it looks. They used to find it by taking a place 10 or 20 cm in front of the camera, brought back from the screen with the inverse of the camera's matrix, and subtracting the camera's place. From a camera 5,378 m up, half a millimetre of doubt in a place 20 cm away is four or five rows of a picture 2160 high, so whole runs of pixels looked the same way, far clouds were drawn in slabs, and the sun came out square. With smooth edges on, the matrix is moved a little each frame and the rounding fell differently each time, which made the clouds shake up and down by ten pixels. The measurements are in [the report](../reports/2026-12-24-cloud-shake.pdf) and issue #381.

The cure is never to subtract the camera's place from a place beside it. `gfx::from_screen_about` (`src/gfx/frame.cpp`) makes the way back from the screen for places **measured from the camera**:

- The camera's matrix takes a place in the world to the screen. Its last column is where the world's middle lands, and that is where the camera's place sits in it. The function replaces that column with where the camera itself lands, which for a camera is nothing but the near plane's distance. What is left is the camera's heading and its lens.
- It does this, and the turning round that follows, in 64-bit floats (`glm::dmat4`, sixteen digits), and only then goes back to 32 bits. The matrix the shaders get has no large number in it.

A shader then asks it one of two things. For **which way a pixel looks**, it asks about a depth of 0, which is infinitely far off ("Depth is reversed", above): the answer's `w` is 0, and its `x`, `y`, `z` are the direction, to be made one long. For **where the scene's surface is** at a pixel, it asks about the depth stored there and gets the place as it is from the camera; the length of that is how far off it is, and the camera's place is added only if the place in the world is wanted.

Everything else is still drawn from places in the world, in 32-bit floats: meshes, the sea, the shadows. That holds up near the middle. Tens of kilometres out it will not, because 8 mm steps make a model's own corners tremble, and the cure for that is the same thought applied to everything: keep places in 64 bits on the processor, subtract the camera's place there, and hand the card what is left. Unity's high-definition pipeline draws that way and calls it camera-relative rendering. It is not done here yet, and is not needed until the world is that large.

## The fly camera keeps two angles

`scene::FlyCamera` (`src/scene/fly_camera.cpp`) is the free-flying camera used while developing. A `Camera` stores its direction as a quaternion, but the fly camera does not turn that quaternion a little each frame. It keeps two angles and rebuilds the quaternion from them every time:

- **yaw**, the heading: a turn about the world's up axis. 0 faces −Z and it grows as the camera turns to its left.
- **pitch**: looking up (positive) or down, stopped at 89° so the camera can never tip over backwards.

```cpp
camera.orientation = glm::angleAxis(yaw, world_up) * glm::angleAxis(pitch, world_right);
```

Read right to left, as with matrices: tilt up or down first, then turn to the heading.

The reason is that the camera must stay level. Applying many small turns to a quaternion, some about the world's up and some about the camera's own right, slowly leaves the horizon tilted, and there is nothing to pull it back. With two angles there is no third, "roll", number to drift.

An airship that banks and pitches freely will need the full quaternion. That is the game's own camera, and comes later.

