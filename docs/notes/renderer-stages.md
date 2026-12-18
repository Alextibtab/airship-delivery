# The renderer, stage by stage

The first twelve test scenes are the stages the renderer went through, oldest first. Each has what the one before it had and one thing more, so going down the list in the debug panel replays how it was built:

```sh
./build/dev/app/airship-delivery --scene triangle
tools/screenshot.sh --scene triangle shot.png    # the same, out of sight
```

They are drawn by today's renderer, not by the code of the time. So each is a check as well as a record: if a later change breaks the plainest thing the renderer does, the plainest scene shows it. [scenes.md](scenes.md) says how scenes are made and how to add one.

Stages 1 to 7 have no shading, because there was none before stage 8. They get it by turning the sun off and the sky light up to white (`no_shading` in `src/demo/demo.cpp`), so every surface shows its own colour. The "Sun" controls in the panel still work there.

## 1. Clear colour

`clear-colour`, from pull request #19.

![The window filled with sky blue](../images/stage-1-clear-colour.png)

**What it shows.** The window is filled with one colour and nothing is drawn. That already needs most of Vulkan's machinery: a device, a surface for the window, and a swapchain of images to draw to and present.

**What to look for.** One even blue, `#6ca6d9`, behind the panel. Darker or paler means the colour is being converted between sRGB and linear once too often or not at all.

## 2. Triangle

`triangle`, from pull request #42.

![A triangle with bands of colour running in from its edges](../images/stage-2-triangle.png)

**What it shows.** The first graphics pipeline: a vertex shader that places three corners and a fragment shader that colours the pixels between them.

**What to look for.** The triangle's corners are red at the top, green at the bottom right and blue at the bottom left, blended smoothly between, and that is all the mesh says. What is seen is a shader at play with those three numbers (`rings_main` in `shaders/effects.slang`, added later for the fun of it): the colours go slowly round the corners, and bands run in from the edges to the middle. The blended colour tells the shader how near each corner a pixel is, which is enough to draw on a triangle without knowing its shape.

**What is different now.** The first triangle had no camera: its corners were given as places in the window, so it was stretched to the window's shape, and they were written in the shader itself. Here it is a metre wide and a metre tall, seen from straight in front, from the distance at which it fills half the window's height as it did then.

## 3. Indexed square

`square`, from pull requests #45 and #46.

![A square covered in swirling waves of colour](../images/stage-3-square.png)

**What it shows.** Shapes come from memory on the GPU. A vertex buffer holds four corners, and an index buffer holds six numbers that say which corners each of two triangles joins. The two corners on the diagonal are stored once and used twice.

**What to look for.** The corners are red, green, blue and yellow, clockwise from the top left, and show through faintly. Over them a shader draws moving waves of colour (`plasma_main` in `shaders/effects.slang`, also added later): a few waves that cross at different angles and speeds, added up, with the sum picking a colour from the rainbow. The diagonal from top left to bottom right is where the two triangles meet. There is no gap along it, and the waves cross it without a mark.

## 4. Camera

`camera`, from pull requests #48 and #49.

![The square seen from the right and above](../images/stage-4-camera.png)

**What it shows.** The square now stands in a world measured in metres and is seen from a point in it: a little to the right, above, two metres back. A view matrix moves the world in front of the camera and a projection matrix makes distant things small.

**What to look for.** The square's right edge is nearer and so taller than its left edge. In the real window, holding the right mouse button and using W, A, S and D moves round it.

## 5. Depth

`depth`, from pull request #50.

![A white square and a coloured square passing through each other, with cubes going round them](../images/stage-5-depth.png)

**What it shows.** A second, larger square stands across the first and passes through it. Half of each is in front of half of the other, so no order of drawing gets it right. A depth buffer does: it remembers how far away each pixel's surface is and keeps the nearest.

**What to look for.** The coloured square's left half is hidden behind the white one, and its right half is in front. The line where they cross is straight and upright. The white square is drawn second, so without the depth test it would cover the coloured one's near half as well.

Three small cubes go round the squares and through them, tumbling as they go. They were added later, when scenes learned to move ([scenes.md](scenes.md), "Scenes that move"), and belong to this stage alone: the next has the two squares again. The squares show the depth test getting one still picture right. The cubes show it getting right whatever happens to be in front at the moment: a cube's corner comes through a square as a small triangle that grows, and the edge between them is never jagged or late.

## 6. Texture

`texture`, from pull requests #55 to #60.

![The second square showing a chequered picture](../images/stage-6-texture.png)

**What it shows.** The second square shows a picture, `assets/textures/uv-checker.png`. The picture is loaded from a PNG file and copied to the GPU with smaller copies of itself (mip levels) for when it is seen from far away, and each corner of the square says which point of the picture belongs there.

**What to look for.** The picture is the right way up: its red corner is at the square's top left and its green corner at the top right. The chequers are sharp, with straight edges.

## 7. Model

`model`, from pull requests #76 and #77.

![The placeholder airship behind the two squares](../images/stage-7-model.png)

**What it shows.** An airship read from a glTF file, 44 metres behind the squares. A model is many meshes, each with a material and a place within the model, and the renderer draws them part by part.

**What to look for.** Every part is where it belongs: envelope, gondola, fins, propellers. Each is one flat colour, its material's, so the airship looks like a paper cut-out. That is the missing shading, which the next stage adds.

## 8. Sunlight

`sunlight`, from pull requests #81 and #82. The scene the game starts in, though it is no longer the latest stage.

![The same scene lit by the sun](../images/stage-8-sunlight.png)

**What it shows.** One sun and the light of the sky. A surface is brightest where it faces the sun and is never darker than the sky's light leaves it.

**What to look for.** The envelope is round now: bright on top, darker underneath. The squares are dimmer than in stage 7, because they do not face the sun squarely. The "Sun" controls move the light while the game runs.

`tools/render-smoke.sh` checks this picture point by point in CI. The other scenes are checked for running cleanly, not for what they show.

## 9. Bright light

`bright-light`, from pull requests #129, #130 and #132, which added the two passes and the curves, and the one that added this scene.

![The same scene in much brighter light](../images/stage-9-bright-light.png)

**What it shows.** The same scene with the sun eight times as bright and the sky three times. Most of what is lit is now brighter than a screen's white. The scene is drawn to an image that can hold such light, and a second pass brings it into range on its way to the window: an exposure, one stop down here, and a tone-mapping curve. [tone-mapping.md](tone-mapping.md) explains both.

**What to look for.** The envelope still has its cream colour and is still round, where light this bright would otherwise leave a flat white shape. Under "Display" in the panel, set the curve to "None" to see that, and try the others:

![The scene with each of the four curves](../images/tone-mapping-curves.png)

Stages 1 to 8 are drawn through the same two passes with no curve and no exposure, which changes nothing in them.

## 10. Materials

`materials`, from pull requests #136, #138 and #140, which taught the shader what a surface is made of ([materials.md](materials.md)), the one that added this scene, and those that lit it from its surroundings.

![Six rows of eleven balls, each row one kind of stuff](../images/stage-10-materials.png)

**What it shows.** Sixty-six balls that differ only in the numbers of their materials, each a tenth further along its row than the one to its left:

| Row | Stuff | Left to right |
| --- | --- | --- |
| 1, 2 | Red paint, white plastic: not metal | Roughness from 0 to 1 |
| 3, 4, 5 | Gold, copper, iron: metal | Roughness from 0 to 1 |
| 6 | Blue, roughness 0.35 | Metallic from 0 to 1 |

**What to look for.** Along the first five rows the sun's highlight starts as a point and spreads until it is gone. In the top two it is the sun's own colour laid over the paint; in the metals it is the metal's colour, and there is nothing under it but the reflection of the surroundings: blue above, a pale horizon, earth below. A polished ball shows the three as bands, and along the row they run together until the roughest shows only a wash of each. The painted balls show the same reflection faintly, laid over their own colour, strongest at their rims. Along the last row the blue under the highlight drains away as the ball turns to metal. The scene uses a tone-mapping curve, since a highlight is far brighter than white, and a long lens, so that the balls at the edges are not drawn as eggs. A long lens flattens depth, which is tiresome from close to: widen "Field of view", under "Camera" in the panel, before flying in ([ui.md](ui.md), "Field of view"). Fly round them: a highlight moves with the eye, which the matt shading of stage 8 never did, and so does the reflection. The panel's three sky colours change what is reflected as they are dragged.

## 11. Surface pictures

`surface-pictures`, from the pull requests that let a material's numbers and the way it faces come from pictures ([materials.md](materials.md), "Pictures of the numbers" and "Bumps"), and the one that added this scene.

![Four balls each of one plain material, and below each the same material with its pictures](../images/stage-11-surface-pictures.png)

**What it shows.** Four made-up materials, left to right: riveted iron plates, hammered copper, steel under chipped blue paint, and planks. Each is on two balls. The upper one is drawn as every ball of stage 10 is, with one colour, one metallic and one roughness all over: the averages of the material's pictures. The lower one is drawn with the pictures: one of its colour, one of how metallic and how rough it is at each place, and one of its bumps. The balls are lit and seen exactly as in stage 10.

The pictures are not files. They are worked out when the scene is first built (`src/demo/surfaces.cpp`), since the game has no model with pictures like these yet; [materials.md](materials.md), "Made-up surfaces", says how. They are stand-ins to test the renderer with, not a look for the game.

**What to look for.**

- **Drag "Bumps", under "Surfaces" in the panel.** At 0 the lower balls lose their rivets, dents and edges and keep their colours and their patches of metal: that is the picture of bumps taken away and the other two left. Past 1 the bumps deepen, to four times at the end of the slider, which is further than the pictures were made for: at 4 the copper's dents would be as deep as they are wide. Their steep sides darken: the direction a dent's side mirrors is kept from running through the ball, and its blurred reflection is dimmed by an estimate of the part that would have. ([materials.md](materials.md), "Bumps", has a picture of three settings, and one beside the same ball path-traced.)
- **Widen "Field of view" before flying close.** The scene opens through the long lens of the stage before, which makes a ball seen from near look flat. At 60 degrees or so the curve of a ball and the distance between two of them are easier to judge.
- **The two rows are the same balls.** Every bump is drawn on a smooth ball: the outline of a lower ball against the sky is as round as the one above it. Only the light across it differs.
- **Rivets and grooves.** Each rivet is a small polished dome, so it shows what a ball in stage 10 does: sky on its upper side, earth on its lower, and a glint on the side towards the sun. If the earth were on top, or the glint on the far side, one of the picture's two directions would be the wrong way round, and the rivets would be dents.
- **Chipped paint.** The sun's highlight is the pale colour of the sun on the paint and takes the steel's own colour where the paint has gone, and the bare steel mirrors the sky where the paint only has a sheen: one ball, two kinds of stuff, which is what the picture of metal and roughness is for.
- **Hammered copper.** The upper ball has one highlight. The lower has one in every dent that faces the right way, because each dent is a small bowl with a spot of its own that faces half way between the sun and the eye.
- **Planks.** Not metal anywhere and rough everywhere, so the pictures change little but the colour and the shading at the gaps. Bumps on a matt surface are a quieter thing than on a polished one.

## 12. Shadows

`shadows`, from the pull request that first drew them ([shadows.md](shadows.md)). The scene itself came a few changes earlier, so that there was a picture without shadows to set this one against.

![Level green ground with a crate, a ball, a pole, a table, a wall with a doorway and a line of posts on it, and a ball and an airship over it, each with its shadow on the ground](../images/stage-12-shadows.png)

**What it shows.** Level ground, and on it a set of cases, each a way a shadow can go wrong:

| Thing | What its shadow tests |
| --- | --- |
| A crate, turned 30 degrees | An edge that runs along neither side of the shadow map. Its shadow should start at its foot. |
| A ball resting on the ground | It touches at one point, and its shadow should come to meet it there. |
| A pole 8 cm thick and 3 m tall | A shadow thinner than a map pixel is wide, once the map covers enough ground. It runs over the ground and up on to the table, so it also falls across a step: the shadow of the pole's top lies on the tabletop. |
| A table | Light all round a thing and shade under it; thin legs. |
| A wall with a doorway, seen from its shaded side | Light through a gap, lying in the wall's shadow, and a long straight edge. |
| Nine posts, 6 m apart, going north | The same shadow further and further off, to where the map stops. |
| A ball going round, 2 m up | A shadow nowhere near what casts it, and one that moves. |
| An airship a ninth of its size, overhead | A shape with fins, a gondola, and gaps between them and the hull. |

The sun is to the camera's left, a little behind it, and 38 degrees up, so shadows are a little longer than the things are tall and fall to the right. A shadow lies on the far side of a thing from the sun: with the sun behind the camera, most of them would be hidden by what casts them. The sun's bearing and height are in the debug panel.

**What to look for.**

- Every shadow starts where its thing meets the ground, with no gap of light at the foot and none of the thing's own lit sides gone dark or speckled.
- Edges are soft over about three pixels of the map, a hand's width here, and the same softness everywhere: nothing yet makes a shadow sharper near what casts it.
- The pole's shadow and the table's legs' are thinner than that softness, so they are fainter than the rest. They should still be there.
- The pole's shadow runs over the ground, under the table's edge, and its last half metre lies on the tabletop: a shadow falls on whatever is in its way, not only on the ground.
- Light comes through the doorway and lies on the ground inside the wall's shadow.
- The line of posts: every post has its shadow, the far ones softer than the near. Shadows are in four maps ("cascades"), a sharp one for the first 4 m ahead of the camera and three more out to 150 m, each covering more ground with the same pixels ([shadows.md](shadows.md), "Several maps at once"). Fly along the line and no line should show on the ground where one map gives way to the next.
- **Open "Shadows" in the panel.** Set "Maps" to 1 and "Reach" to 30 m for what one map does alone, then put the maps back to 4: the edges by the camera sharpen. Drag "Reach" out to a kilometre or two and the near shadows stay as they were while the far ones soften; drag "First map ends" down and the near ones sharpen while less ground is covered by that sharpest map. Go close to the end of the crate's shadow and drag "Soft edges" to nothing: the edge sharpens and its steps, which are the map's own pixels, stand out more; back at 0.10 m they are within the softness.
- Turn the sun with the panel. Shadows should swing round smoothly. Move the camera: their edges should not crawl.
