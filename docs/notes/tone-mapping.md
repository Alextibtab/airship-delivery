# Light in its real range, and tone mapping

Two ideas that come as a pair. The scene is lit and drawn with light as bright as it really is, and only at the last step is the result squeezed into what a screen can show.

## Why keep light in its real range

A screen shows colours from 0 (black) to 1 (its brightest white). Light does not stop at 1. Outdoors, a white wall in the sun is many times brighter than the same wall in shade, and the sun's glint on metal or water is brighter again by orders of magnitude.

If the renderer's own image stopped at 1, everything brighter would be cut off the moment it was drawn. The wall in the sun and the glint would both be "1", the detail in bright areas would be gone, and nothing later could get it back. Dimming the picture afterwards would only make that flat white a flat grey.

So the scene is drawn to an image that can hold the real numbers: `scene_colour_format` in `src/gfx/device.cppm`, a 16-bit float each for red, green and blue. This is what **HDR** (high dynamic range) means in a renderer. It is about the working image, and has nothing to do with whether the monitor is an "HDR monitor".

## Exposure

A camera in a bright place lets in less light, and in a dark place more. **Exposure** is that choice: a number the scene's light is multiplied by before anything else.

It is given in **stops**, a photographer's unit. One stop up doubles the light, one stop down halves it, so three stops up is eight times. `Display::exposure_stops` is 0 by default, which changes nothing.

For now the exposure is set by hand. Choosing it automatically from how bright the picture is, as an eye or a phone camera does, is a later step.

## Tone mapping

After exposure, some of the picture is still brighter than 1, and the screen cannot show that. A **tone-mapping curve** takes light of any brightness and returns a colour from 0 to 1. Every curve is a compromise between three things: keeping contrast in the middle of the range, keeping detail in the bright parts, and keeping colours what they were.

`gfx::ToneMap` offers four, all in `shaders/display.slang`:

| Curve | What it does | What it costs |
| --- | --- | --- |
| `Clamp` | Nothing. Whatever is brighter than 1 is cut off at 1. | Bright areas burn out to flat white or to a flat, wrong colour: a bright orange becomes yellow, because its red is cut off before its green. |
| `Reinhard` | `x / (1 + x)` on each of red, green and blue. Never reaches 1, so nothing is ever cut off. | Light of 1 comes out at one half. The whole picture is dimmer and flatter, and colours wash out. |
| `Aces` | [Krzysztof Narkowicz's fit](https://knarkowicz.wordpress.com/2016/01/06/aces-filmic-tone-mapping-curve/) to the film industry's ACES curve. More contrast in the middle, a gentle roll-off at the top, and very bright colours drift towards white, as on film. | It has a look of its own. Dark tones come out darker and strong colours shift a little, so a colour chosen by an artist does not arrive exactly as chosen. |
| `Neutral` | The Khronos group's ["PBR Neutral"](https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral) curve. Anything dimmer than about 0.8 is left very nearly as it was; only what is brighter is compressed and faded towards white. | Less drama than a filmic curve, on purpose. It was made for showing products in their true colours. |

`Clamp` is the default, so until a scene asks for a curve the picture is exactly what it was before any of this existed.

The same scene, lit about eight times brighter than a screen's white, through each of them:

![The bright-light scene with each of the four curves](../images/tone-mapping-curves.png)

With no curve the airship's envelope is a flat white shape and the middle of the coloured square has burnt out. Reinhard keeps everything and dims it all. The filmic curve keeps the shading and pulls bright colours towards white. The neutral curve keeps the envelope's cream.

To try them, start the game in the `bright-light` scene (`--scene bright-light`) and use "Display" in the debug panel: a slider for the exposure and a list of the curves.

Which curve the game should use is a question of how the game should look, which has not been decided. A stylised game with hand-picked colours tends to want `Neutral` or something like it; one after a photographic look tends to want a filmic curve.

## Where it happens

In the second pass, the one that brings the scene's picture to the window (see "Passes" in `docs/notes/vulkan.md`). The scene's light is read, multiplied by the exposure, put through the curve, and written to the window's image. The GPU then encodes it as sRGB for the display, as it always has.

The background colour a frame is cleared to is part of the scene's picture, so it goes through the same steps as everything else.

## Rounding to the window's 8 bits

The window's image keeps each of red, green and blue as one of 256 steps, and the GPU rounds what the shader returns to the nearest. Across a slow change of colour, such as the sky towards the horizon or the sea into the distance, each step is then a band many pixels wide, and the edge between two bands is a line the eye finds: one step is small, but an edge that runs the width of the screen is easy to see, and easier when it moves.

The cure is old and every engine has it: add a little noise before the rounding. A colour that lies a quarter of the way from one step to the next then comes out mostly as the lower step, less often as the upper, and now and then as the step below the lower. The shares are such that they average to the colour it was, and from any distance that is what the mix reads as. The edge is spread into a grain one pixel fine and one step deep. This is called dithering.

Three things about the noise, each of which `shaders/display.slang` says more on:

- **Its shape.** Two random numbers added together, so that small nudges are likelier than large ones and none is more than one step either way. With a flat spread the grain would be stronger over some colours than others and would itself show the bands.
- **Where it is added.** To the number that gets rounded. The window's image is an sRGB one, so the GPU encodes the colour before rounding it, and the shader has to encode it, add the noise and decode it again for the GPU to encode once more. Added before the encoding, the noise would be far too strong in the dark and too weak in the light.
- **When it changes.** Every frame. A pattern that stood still would sit on the glass like dirt, most of all when the camera moves under it.

It is a setting of the display (`gfx::Display::rounding_noise`, "Rounding noise" on the debug panel's Display page, `display.rounding_noise` in a note), in steps of the 8 bits: 1 as it comes, 0 for none. A picture that is to be compared with another pixel for pixel wants it at 0.

## How it is tested

`tests/gfx/screen.test.cpp` draws a small picture through the real shader on the GPU, three stops up, with each curve in turn, reads the result back, and compares every pixel with the curve's formula worked out again on the CPU.

The noise has tests of its own there: a grey that falls a quarter of the way between two steps arrives as a mix of those two, with now and then the step below them, that averages what it was; another frame gives another pattern, black and white are left alone; the shader's sRGB encoding and its undoing cancel out for every grey a byte can hold; and a dark grey drawn into an sRGB image, as the window's is, moves by one encoded step at most.
