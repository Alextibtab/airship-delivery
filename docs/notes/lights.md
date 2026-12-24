# Lights at places in the scene

Beside the sun, a scene can have **point lights** (`gfx::PointLight`): lights at a place, shining alike in every direction, like a lamp or a glowing orb. A frame takes up to 16 (`gfx::most_point_lights`), handed to the renderer in its `View`, and the mesh shader adds each one's light to every surface it reaches.

## What a light is

| Field | What it is |
| --- | --- |
| `place` | Where it is, in metres. |
| `colour` | Its light on a white surface facing it squarely from a metre away. The same units as `Sun::colour`, so a light of colour 1 at a metre lights a surface as the sun of colour 1 does, when its reach is far beyond the metre (so that its window is all but 1) and its size is at most a metre. |
| `reach` | How far it shines, in metres: it has faded to nothing there, and beyond it its light is not worked out, which keeps a distant light down to the cost of measuring how far away it is. |
| `size` | How big the light is, in metres. Nearer than this its light is as at this distance. |

## How its light falls off

Real light falls off with the square of the distance: twice as far, a quarter of the light. That never quite reaches nothing, so on its own every light would light every surface in the world, and it grows without end close to the light. Two changes deal with both, as Frostbite and Unreal do it:

```text
strength = window / max(distance², size²)
window   = (1 − (distance / reach)⁴)²
```

The window is all but 1 near the light and comes smoothly to 0 at its reach, with no edge where it stops. Halfway to its reach a light has 0.88 of the square law's light; at nine tenths, 0.12. The size holds the light near it to what it is at that distance: a small size gives a hard, bright point, a larger one a softer lamp.

Each light is then added as the sun is, by the same working-out of how a surface sends light on (`lit_by` in `shaders/lighting.slang`): matt light from its colour, a highlight that is tight on a smooth surface and spread on a rough one, and more reflection at glancing angles. The tests check that a light a metre in front of a surface lights it exactly as the sun from that direction with the same colour does, and the falloff by ratios: a quarter at twice the distance, 0.8789 at half the reach, nothing past it, and as at its size when nearer.

Point lights cast no shadows: light from one goes through things to whatever is behind them. Shadows from a few chosen lights would be a piece of work of its own.

## Orbs

The `lights` demo scene puts five coloured orbs among the things on the ground at dusk. An orb (`add_orb` in `src/demo/demo.cpp`) is a black ball that gives off light of its own (`ModelSource::Mesh::emissive`), with a point light at its middle.

How bright its surface should be follows from its light. Seen from afar, a ball of radius `r` is a disc of that radius; a surface a metre away facing it is lit by its brightness times the disc's size in its sky, which works out to `brightness × r²`. So a ball whose light is `colour` glows with `colour / r²`. That is the physical brightness, and it is far brighter than anything it lights: for an orb 30 cm across, about 44 times its colour. On screen the tone curve takes that to white, whatever the colour. The scene's orbs glow at about a hundredth of it (`glow`), which shows their colour: a style, and a dial.

## Dials

On the debug panel's "Lights" page: each light's colour, reach and size, and beside "All of them" the buttons "Brighter" and "Dimmer", which make every light a quarter brighter or dimmer with each click.
