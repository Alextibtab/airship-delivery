# Terrain notes

`airship.terrain` makes ground: heights worked out from noise. It draws nothing and imports no graphics, window or panel module, so it runs wherever the tests do. Nothing in the game uses it yet.

## Noise

Noise here means a number for every place that changes gently from place to place and looks like nothing in particular: the raw stuff that coasts and hills are cut from. Three things make it (`src/terrain/noise.cppm`):

- **`scrambled`** turns two whole numbers and a seed into one number that looks random. It is the only source of randomness, and it is whole-number arithmetic, so it gives the same answer on every machine.
- **`noise_at`** is smooth noise, from -1 to 1, with one bump or hollow about every unit. It is gradient noise, Ken Perlin's: every whole-numbered corner is given a direction by `scrambled`, a place takes from each of the four corners round it how far along that corner's direction it lies, and the four are blended with a curve that starts and ends flat, which is what keeps creases out.
- **`layered_noise`** adds several of those up, each finer and weaker than the last, so that big shapes carry smaller ones as ground does. **`ridged_noise`** folds each layer at its middle first, which turns the places where the noise crosses nothing into sharp crests with smooth hollows between: lines of ridges.

A seed gives the same noise in every run. The whole numbers are exact, but the blending is floating-point arithmetic, which two compilers may round differently in the last digit, so nothing should rely on two machines agreeing to the last bit.
