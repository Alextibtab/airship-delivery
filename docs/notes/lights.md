# Lights at places in the scene

Beside the sun, a scene can have **point lights** (`gfx::PointLight`): lights at a place, shining alike in every direction. A frame takes up to 16 (`gfx::most_point_lights`) in its `View`.

| Field | What it is |
| --- | --- |
| `place` | Where it is, in metres. |
| `colour` | Its light on a white surface facing it squarely from a metre away, in the units of `Sun::colour`. |
| `reach` | How far it shines, in metres. Beyond it the light is not worked out. |
| `size` | How big the light is, in metres. Nearer than this its light is as at this distance. |

## How its light falls off

Real light falls off with the square of the distance, which never reaches nothing and grows without end close to the light. Two changes deal with both, as Frostbite and Unreal do it:

```text
strength = window / max(distance², size²)
window   = (1 − (distance / reach)⁴)²
```

The window is all but 1 near the light and comes smoothly to 0 at its reach. Each light is then added as the sun is (`lit_by` in `shaders/lighting.slang`).

Point lights cast no shadows.

## Orbs

An orb (`add_orb` in `src/demo/demo.cpp`) is a black ball that glows (`ModelSource::Mesh::emissive`) with a point light at its middle. A ball of radius `r` whose light is `colour` would glow with `colour / r²`, which the tone curve takes to white whatever the colour. The scenes' orbs glow at about a hundredth of that (`glow`) so that their colour shows: a style, not physics.
