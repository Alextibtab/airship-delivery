# Terrain notes

`airship.terrain` makes ground: heights worked out from noise. It draws nothing and imports no graphics, window or panel module, so it runs wherever the tests do. The `island` test scene shows what it makes.

## Noise

Noise here means a number for every place that changes gently from place to place and looks like nothing in particular: the raw stuff that coasts and hills are cut from. Three things make it (`src/terrain/noise.cppm`):

- **`scrambled`** turns two whole numbers and a seed into one number that looks random. It is the only source of randomness, and it is whole-number arithmetic, so it gives the same answer on every machine.
- **`noise_at`** is smooth noise, from -1 to 1, with one bump or hollow about every unit. It is gradient noise, Ken Perlin's: every whole-numbered corner is given a direction by `scrambled`, a place takes from each of the four corners round it how far along that corner's direction it lies, and the four are blended with a curve that starts and ends flat, which is what keeps creases out.
- **`layered_noise`** adds several of those up, each finer and weaker than the last, so that big shapes carry smaller ones as ground does. **`ridged_noise`** folds each layer at its middle first, which turns the places where the noise crosses nothing into sharp crests with smooth hollows between: lines of ridges.

A seed gives the same noise in every run. The whole numbers are exact, but the blending is floating-point arithmetic, which two compilers may round differently in the last digit, so nothing should rely on two machines agreeing to the last bit.

## An island

`make_island(settings)` gives a `HeightField`: a square grid of heights in metres, above the sea or below it, centred on the origin with north at its first row. Eight islands from the settings as they begin, seeds 1 to 8:

![Eight islands seen from above, each in a square of sea 2.4 km across](../images/islands-from-noise.png)

Each square is 2.4 km of sea seen from straight above, 513 points a side, shown here at about two thirds of a pixel a point. The picture was shaded by a throwaway script to show the shapes. "In a scene", below, has the game's own drawing of one.

An island is made in four steps (`src/terrain/island.cpp`).

**1. The outline.** A number for every point, more than nothing on land. It is a mix of two things: layered noise, which gives bays and headlands, and a shape that is high in the middle of the square and falls to nothing towards its edge, which keeps the island clear of the edge. The shape is `(1 - x²)(1 - y²)`, a rounded square, which fills a square better than a circle does (from Amit Patel's notes on island shapes at Red Blob Games). Before the noise is read, each place is pushed sideways by a second, slower noise, which bends bays into hooks. `island_outline` returns it.

**2. How far each point is from the coast.** The coast is where the outline crosses nothing, which is between points, not at them. In each square of four neighbouring points that the coast passes through it is drawn as one short straight piece, from where it crosses one side of the square to where it crosses another ("marching squares"). Every point then learns its nearest piece from its neighbours, in two sweeps across the grid and back (after Danielsson's distance mapping, 1980), which costs the same however large the island is. `coast_distances` returns the distances: beside the coast they are as good as exact, and far from it a few points are out by a part of a spacing in dozens.

**3. The height from that distance.** One curve, `height_from_coast`: nothing at the coast, flat at first (the beach), then steeper, then levelling off towards the peak; out to sea the same curve upside down, to the sea floor. Two things are done to the distance first. A slow noise makes it count for more on some sides of the island than on others, so that one coast climbs steeply and another slopes for a long way. And inland it is blurred a little, because height that goes only by the nearest coast folds like paper along the middle of every headland; close to the coast it is left alone, so every point of the grid stays land or sea as the outline says.

**4. Ridges.** Ridged noise adds or takes away a share of each land point's height. A share, and not so many metres, so that it comes to nothing at the shore and never puts a point of land under the sea.

**How closely the shore follows the outline.** Every point of the grid is land or sea as the outline says, and neither the softening nor the ridges change that. Between points it is not exact. `HeightField::height_at` blends the four points round a place, and the ground does not climb from the shore as it falls away under the sea, so the line where the blended height is nothing lies a little off the line where the outline is. It is always in the same square of four points, so it can be up to one grid square away. Finer ground (issue #349) makes the squares, and so the gap, smaller.

### What the settings do

`IslandSettings` holds every number, with a comment on each. The ones that change an island most:

| Setting | What it does |
|---|---|
| `seed` | Which island. Everything else the same, another seed is another island of the same kind. |
| `size`, `side` | The square of sea in metres, and how many points along each side. |
| `ragged` | How much of the outline is noise: 0 is the same rounded square for every seed, 1 is all noise. |
| `lump` | How big the bays and headlands are. |
| `land` | How much of the square is land. |
| `peak`, `rise` | How high the middle of a big island gets, and how far inland it is two thirds of the way there. |
| `beach` | How flat the shore is. |
| `relief`, `ridge` | How strong the ridges are, and how big the largest is. |

The numbers they begin with are for trying islands with. They are not a decided look.

## In a scene

The `island` scene ([scenes.md](scenes.md), "An island") stands one in the sea: seed 11 with the settings as they begin.

![An island in the sea: from the air, from the shore and from above](../images/island-in-the-sea.png)

Three views from the game at 2560 by 1440 on an RTX 4090, each cut out of the frame at full size, nothing enlarged or shrunk.

`demo::ground_mesh` (`src/demo/ground.cppm`) is what turns the heights into something to draw. It lives with the test scenes and not in the renderer, because it is a way of looking at an island and not yet how the game will draw ground.

- Each point of the grid is a vertex, a metre of ground to a metre of the scene, facing the way the ground slopes there.
- Each square of four points is two triangles, cut along whichever diagonal has its ends nearer in height. That is the diagonal lying along a ridge or a valley; cut the other way, a ridge running across the squares comes out as a row of teeth.
- Each vertex has a colour: sand up to a few metres above the sea, rock where the ground is steep, grass between (`GroundLook`). They are there to tell the parts of an island apart and are not a look for the game.
- Squares deeper under the sea than `GroundLook::deepest_kept` are left out, since the sea is drawn as a surface nothing is seen through. It is 8 m unless a scene says otherwise. The `island` scene says 47 m, because the Sea page of the debug panel can let the water down to -50 m, which is 47 m down this ground, and would uncover the gap. This island's floor is never deeper than 45 m, so all of its square is there: 263,169 vertices and 524,288 triangles, where a cut at 8 m would leave 112,210 and 221,886.

What the pictures show that is wrong or missing:

- **Close up there is nothing to see.** The points are 4.7 m apart and the colour is blended between them, so from the shore the ground is a smooth smear. Detail smaller than the grid needs pictures on the ground, which nothing here has.
- **The beach is a band of one width** all round, because sand is simply "below 2.5 m" and the shore climbs by the same curve everywhere.
- **The island throws no shadow on itself or the sea.** The sun's shadow maps reach 150 m from the camera and the island is two kilometres off; from close by, only the ground within that 150 m is shadowed. The dark slopes are only those facing away from the sun.
- **The sea meets the land in a hard line.** There are no shallows, no foam and no wet sand: those belong to the sea's later steps ([sea.md](sea.md), "What is missing").
- **One mesh at one fineness.** Every triangle is drawn however far off it is. The scene's pass took 0.14 ms from the air and 0.42 ms at the shore on the RTX 4090 at 1440p, and the shadows 0.27 ms, which is no guide to a weaker GPU. That was measured with the ground cut at 8 m, which is less than half the triangles there are now.
- The island is made when the scene is first shown, which takes about a second in a debug build, and is kept after that.

### What is missing

- **Nothing reads an island from a file or writes one yet.** That comes next (issue #325): a small file holding the settings and the heights, with what was generated kept apart from what is changed by hand later.
- **Water inside an island is the sea.** Where the outline dips below nothing inland there is a pool at sea level with a sea floor under it. Some read as lagoons; the small ones are just noise. Nothing fills them in or picks out the largest piece of land.
- **No rivers, no wearing away by water, no cliffs.** The slopes come from one curve and ridged noise, which is enough to tell an island from a cone and no more.
- **Two machines are not promised the same island to the last digit** (see "Noise"). An island is meant to be made once and kept as a file.
- A 513-point island takes about a second in a debug build. Nothing has been done to make that quicker.
