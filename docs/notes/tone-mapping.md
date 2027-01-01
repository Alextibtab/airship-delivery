# Light in its real range, and tone mapping

The scene is lit and drawn with light as bright as it really is, and only at the last step is the result squeezed into what a screen can show.

## Why

A screen shows colours from 0 to 1, and light does not stop at 1. If the renderer's own image stopped there, a white wall in the sun and the sun's glint on water would both be "1", and nothing later could tell them apart. So the scene is drawn to an image that holds the real numbers: `scene_colour_format` in `src/gfx/device.cppm`, a 16-bit float each for red, green and blue. That is what **HDR** means in a renderer. It has nothing to do with whether the monitor is an "HDR monitor".

## Exposure

A number the scene's light is multiplied by first, in **stops**: one stop up doubles the light (`Display::exposure_stops`, 0 by default). A scene sets it, or the day's cycle does ([night.md](night.md)). Nothing measures the picture to choose it.

## Tone mapping

A **tone-mapping curve** takes light of any brightness and returns a colour from 0 to 1. `gfx::ToneMap` offers four, all in `shaders/display.slang`:

| Curve | What it does | What it costs |
| --- | --- | --- |
| `Clamp` | Cuts off at 1. The default. | Bright areas burn out to flat white or to a wrong colour: a bright orange becomes yellow, because its red is cut off before its green. |
| `Reinhard` | `x / (1 + x)` on each of red, green and blue. | Light of 1 comes out at one half. The picture is dimmer and flatter. |
| `Aces` | [Krzysztof Narkowicz's fit](https://knarkowicz.wordpress.com/2016/01/06/aces-filmic-tone-mapping-curve/) to the film industry's curve: more contrast, and very bright colours drift towards white. | A look of its own. A colour does not arrive exactly as chosen. |
| `Neutral` | Khronos' ["PBR Neutral"](https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral). Anything dimmer than about 0.8 is left very nearly as it was. | Less drama, on purpose. |

![One bright scene through each of the four curves](../images/tone-mapping-curves.png)

`day-and-night` and `all-together` use `Neutral`. Which curve the game should use is a question of its look, which is not decided.

It happens in the second pass, the one that brings the scene's picture to the window ([vulkan.md](vulkan.md), "Passes"): read, multiply by the exposure, apply the curve, write. The GPU then encodes the result as sRGB.
