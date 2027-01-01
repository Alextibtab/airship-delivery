# Night: the moon, the stars, and the time of day

A sun with air can have a moon (`gfx::Moon`) and stars (`gfx::Stars`), both on `gfx::Sun`. The sky's pass draws them (`shaders/sky.slang`), and the moon lights the scene.

## The moon

- **In the sky.** The moon lights the air as the sun does, far more dimly, so it has a sky-view table of its own (`SkyTables::moon_view`), made each frame like the sun's.
- **Its phase** is not a setting. The disc is shaded as a ball lit from the sun's real direction, so the phase follows wherever the two are. `phase` towards 0 turns that off, to a disc always full.
- **On the scene** the moon is a second light. Only one light has shadows: whichever of the sun and the moon is the brighter on the scene. When they change over both are faint, and the shadows' direction jumps.
- **How bright.** The real full moon gives about a 400,000th of the sun's light. The default moon gives about a sixtieth of the default sun's, as a film's night does, so that the night can be seen by.
- **A camera's night and the eye's.** Worked out as it stands, a setting moon has an orange sunset of its own and a moonlit sky is blue, as a long exposure shows. The eye sees next to no colour by moonlight. `Moon::air_colour` (0.15) says how much of the air's colouring shows, and `Moon::sky_glow` (0.32) scales the moon's light in the air, which at this moon's brightness would otherwise wash the stars out.
- **The disc is styled in the scenes**: five times the real size and far dimmer than its light would make it (`disc_size`, `disc_brightness`). At its real brightness the tone curve takes the whole disc to white and the phase cannot be seen.

## Stars

Worked out in the sky pass for each pixel, with nothing stored. Round the camera is a cube, each face a grid of 64 by 64 cells, and each cell has a star by chance (`density`: about two thousand over the sky at 1), its place, brightness, colour and twinkle taken from a hash of the cell. A pixel looks at its own cell and the eight round it.

- A star is a spot about a pixel across, sized from how the direction changes between pixels (`fwidth`), so it looks the same at any ordinary picture size. Under about 100 pixels high a spot reaches past the nine cells and loses light.
- They fade in as the sun goes down (`gone_above`, `full_below`), since nothing else hides them by day.
- Stars at a cube's edge are missed by the pixels just across it: a few on six lines across the sky are cut.

## Day and night

`gfx::DayCycle` moves the time of day on with the frame's time (`hours_per_second`, a day every two minutes at the default 0.2), and each frame places the sun and the moon and sets the exposure. While a scene has a cycle, the sun's and the moon's own bearing and height sliders are overruled by it.

- **The sun** follows the real sky's sums for a `latitude` and a `season` (the sun's height above the equator's plane: 23° at midsummer, 0 at the equinoxes).
- **The moon** keeps behind the sun by its age's share of a day (`moon_age`), so a full moon rises as the sun sets.
- **The exposure** has three keys, at night, at twilight and by day, with smooth steps between.
- `SkyStyle::lowest_light` keeps the light from sinking below an angle the scene gives, so that shadows at dawn and dusk stay a sensible length. `day-and-night` sets 6°; `all-together` leaves it at 0, so that the glitter on the sea lines up with the sun's disc.
