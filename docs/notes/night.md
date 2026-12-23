# Night: the moon and the stars

A sun with air can have a moon (`gfx::Moon`) and stars (`gfx::Stars`), both on `gfx::Sun`. They are drawn by the sky's pass (`shaders/sky.slang`), and the moon lights the scene. Every number of both is a dial, on the debug panel's "Moon" and "Stars" pages, and the `night` demo scene shows them.

## The moon

**In the sky.** The moon lights the air as the sun does, only far more dimly, and that is what makes a moonlit sky a faint blue rather than black. So it gets a sky-view table of its own (`SkyTables::moon_view`), made each frame like the sun's from the same transmittance and multiple-scattering tables, and the sky pass adds it, times the moon's light. Its disc is drawn as the sun's is: its light over the patch of sky the real moon covers, after the air between it and the camera, so that a bigger moon (`disc_size`) is as bright, only bigger.

**Its phase.** The disc is shaded as a ball facing the camera and lit by the sun: for each point on the disc, the way the ball's surface faces there, and whether that faces the sun. With the sun behind the camera it is full; beside it, half; behind the moon, new. The sun's real direction is used, so the phase follows wherever the scene puts the two. A hundredth of the light is left on the dark side, as the Earth's own light gives it. `phase` from 1 down to 0 turns the phase away, to a disc always full.

**On the scene.** The moon is a second light: its light through the air, as the sun's is (`moon_on_scene`, by `air_on_moonlight`). Only one light has shadows, and the renderer gives them to whichever of the sun and the moon is the brighter on the scene: the sun by day, the moon once the sun has set. The other is added without shadows. At the moment they change over both are faint, and the shadows' direction jumps; a scene that minds can fade one out.

**How bright.** The real full moon gives about a 400 000th of the sun's light. A night that can be seen by in a game is far brighter, as films' nights are; the default moon gives about a sixtieth of the default sun's, a little blue.

**A camera's night and the eye's.** The moon lights the air exactly as the sun does, so worked out as it stands a setting moon has a sunset of its own, orange along the horizon, and a moonlit sky is blue. A long exposure photograph shows just that. The eye does not: by moonlight it sees next to no colour, and the moon's glow is far too faint to notice. `Moon::air_colour` says how much of the air's colouring shows in the moon's light, in the sky and on the scene: 1 is the camera's night, 0 the eye's, where the air only brightens and dims the moon's own colour. The default is 0.15. `Moon::sky_glow` scales the moon's light in the air on its own, and is a third to begin with: this moon is thousands of times as bright as the real one, so that the night can be seen by, and the whole of its glow would wash the stars out. The moon's disc keeps its colour either way and reddens as it sets, as the real one does, being bright enough to be seen in colour. At the moon's real brightness beside the night sky, its disc is so much brighter than anything else that the tone curve takes all of it to white, the dark side included, and its phase cannot be seen. The `night` scene's moon is styled to be seen: five times the size, and its disc a three-thousandth as bright (`disc_brightness`).

## Stars

The stars are worked out in the sky pass for each pixel, with nothing stored. Round the camera is a cube, and each of its six faces a grid of 64 by 64 cells. Each cell has a star by chance (`density`: about two thousand over the sky at 1), somewhere inside it, with a brightness, a colour from orange to bluish white, and a moment to twinkle from, all taken from a hash of the cell, so that each star is the same every frame. A pixel looks at its own cell and the eight round it.

Each star is a small round spot about a pixel across, its light spread over the spot. The pixel's size comes from how the direction changes from one pixel to the next (`fwidth`), so a star looks the same at any ordinary size of picture: on a bigger screen it covers fewer of the screen's width and more pixels' worth of light each. That stops holding in very small pictures: a pixel looks at its own cell and the eight round it, and once a pixel is more than about a third of a cell across (a picture under about 100 pixels high, for a 60° view) a star's spot reaches past them and loses some of its light. Looking further would cost every pixel of every picture, for pictures nobody plays at. Most are faint and a few bright, `e^(−6r)` for a random `r`.

They **twinkle** (`twinkle`, `twinkle_speed`): each fades and comes back at its own pace. They are dimmed by the air in front of them, as the sun is near the horizon, and hidden by the ground and by the moon's disc.

**When they show.** Real stars are always there, and only the sky's light hides them. They would show through a bright sky only if their brightness were wrong for one or the other, so they fade in instead as the sun goes down: none while it is higher than `gone_above` (2° below the horizon), all once it is lower than `full_below` (11° below), smoothly between.

The stars at a cube's edge are missed by the pixels just across it, which look only at their own face's cells: a few stars on six lines across the sky are cut, and none is drawn twice.

## Day and night

`gfx::DayCycle` runs a day: the time of day moves on with the frame's time, at `hours_per_second` (a day every two minutes at the default 0.2), and each frame places the sun and the moon and sets the look. The `day-and-night` demo scene has one, and the debug panel's "Time of day" page all its dials; while a scene has a cycle, the sun's and the moon's own bearing and height sliders are overruled by it.

**Where the sun is** follows the real sky's sums for a place on the planet: its `latitude`, and the `season`, given as the sun's height above the equator's plane (23° at midsummer, 0 at the equinoxes, −23° at midwinter). At an equinox it rises due east at six, is due south at noon at 90° less the latitude, and sets due west at six in the evening; in summer it rises earlier and climbs higher. The tests check those against the sums.

**Where the moon is** follows from its age (`moon_age`, in days since it was new): it keeps behind the sun by its age's share of a day, so a new moon goes with the sun, a full moon rises as the sun sets and is south at midnight, and its phase on the disc follows of itself, since the disc is lit from the sun's real direction.

**The look by time of day** is a style, with keys at night (12° and more below the horizon), at twilight (4° below) and by day (10° and more above), and smooth steps between: the light from the surroundings, and the exposure, as a camera's would follow the light. Both are dials. The surroundings' light is changed through `Sun::surroundings_tint`, a colour sent with each frame that multiplies it, since working the surroundings out again would wait for the GPU every frame. That was for before the sky lit the scene. It does now, every scene with a time of day has a sky, and a sun with a sky does not use the tint: the surroundings' dials do nothing, and are to be removed (#315). The exposure's still work.

The scene also keeps the light from sinking below 6° (`SkyStyle::lowest_light`), so that shadows at dawn and dusk stay a sensible length.

**Shadows that move.** With smooth edges on, a shadow that moves has a soft, fuzzy outline that follows it: under the turning sun here, and under anything that moves by itself. The shadows' soft edges are finished by averaging the last ten frames or so (shadows.md), and that average is of where the shadow was. It is not a matter of the day's speed: it shows on a slow day too. The cure is in how shadows are filtered, and is its own piece of work.

