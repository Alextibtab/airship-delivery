# Terrain

`airship.terrain` makes ground: heights worked out from noise. It imports no graphics, window or panel module. The `all-together` scene shows one island.

## Noise

`src/terrain/noise.cppm`:

- **`scrambled`** turns two whole numbers and a seed into one that looks random. It is the only source of randomness, and whole-number arithmetic, so it is the same on every machine.
- **`noise_at`** is smooth gradient noise (Ken Perlin's) from -1 to 1, with one bump or hollow about every unit.
- **`layered_noise`** adds several of those up, each finer and weaker. **`ridged_noise`** folds each layer at its middle first, which gives sharp crests with smooth hollows between.

A seed gives the same noise in every run. The blending is floating-point, which two compilers may round differently in the last digit, so two machines are not promised the same island to the last bit. An island is meant to be made once and kept as a file.

## An island

`make_island(settings)` gives a `HeightField`: a square grid of heights in metres above or below the sea, centred on the origin. Eight from the settings as they begin, seeds 1 to 8, each in 2.4 km of sea:

![Eight islands seen from above](../images/islands-from-noise.png)

It is made in four steps (`src/terrain/island.cpp`):

1. **The outline** (`island_outline`): a number for every point, more than nothing on land. Layered noise gives bays and headlands; a rounded square, `(1 - x²)(1 - y²)`, keeps the island clear of the edge (from Amit Patel's notes at Red Blob Games). Each place is first pushed sideways by a slower noise, which bends bays into hooks.
2. **How far each point is from the coast** (`coast_distances`): the coast is drawn through each square it crosses as one straight piece (marching squares), and every point learns its nearest piece from its neighbours in two sweeps (after Danielsson, 1980), which costs the same however large the island.
3. **The height from that distance** (`height_from_coast`): flat at the coast, then steeper, then levelling off towards the peak; out to sea the same curve upside down. A slow noise makes the distance count for more on some sides, so one coast is steep and another shallow. Inland the distance is blurred a little, because height that goes only by the nearest coast folds like paper along the middle of every headland.
4. **Ridges**: ridged noise adds or takes away a share of each land point's height. A share, so that it comes to nothing at the shore.

Every grid point is land or sea as the outline says. Between points the shore can be up to one grid square off the outline, because `HeightField::height_at` blends the four points round a place.

`IslandSettings` has a comment on each number. The ones that change an island most: `seed`; `size` and `side` (the square of sea in metres and the points along a side); `ragged` and `lump` (how much of the outline is noise, and how big its bays are); `land`; `peak`, `rise` and `beach`; `relief` and `ridge`. The defaults are for trying islands with, not a decided look.

## Several islands

`scatter_islands(settings)` (`src/terrain/archipelago.cppm`) gives islands and where each stands: its own seed and size, a place in a square of sea, and a turn about the vertical so that no two squares line up. The same settings give the same islands.

- Sizes are drawn with small ones the commoner, and the largest are placed first, each at the first clear place of 64 tried. A crowded sea gives back fewer islands than were asked for.
- Every island's points are as far apart as every other's, so a larger island has more points. Heights, slopes and ridges scale with the island's size: a small island is a low one.
- `height_at(placed, heights, place)` is the ground's height at a place in the world, for whatever needs to ask: the shore, and later the simulation.

`all-together` has the island it always had and seven scattered over 14 km of sea round it, each made on a thread of its own when the scene is first built.

![Eight islands from 11 km up, the clouds taken away](../images/islands-scattered.png)

## Drawing one

![An island in the sea: from the air, from the shore and from above](../images/island-in-the-sea.png)

`demo::ground_mesh` (`src/demo/ground.cppm`) turns the heights into a mesh. It lives with the test scenes because it is a way of looking at an island, not yet how the game will draw ground.

- Each square is two triangles, cut along whichever diagonal has its ends nearer in height. Cut the other way, a ridge running across the squares comes out as a row of teeth.
- Squares deeper than `deepest_kept` are left out, since nothing is seen through the sea. The scene keeps its ground to a metre below `gfx::Sea::lowest_level`, so lowering the water in the panel never uncovers the gap.

The mesh is drawn with `gfx::Look::Ground` (`shaders/ground.slang`). The grid's points are 4.7 m apart, so a colour or a facing kept at the points is a smear between them. The shader works both out at every pixel instead:

![The same view with the colour blended between the grid's points, above, and worked out at every pixel, below](../images/ground-per-pixel.png)

Both halves are cut from 1920 by 1080 frames at full size.

- What the ground is (sand, grass or rock) goes by the height and the slope at the pixel, pushed about by noise so that no line follows a level exactly. Sand is wet by the water.
- Eight sizes of noise bump, from 28 m down to under a quarter of a metre, tilt the facing: gently on sand, steeply on rock. A size is faded out before it is smaller than a pixel, as the sea's ripples are.
- The colours and numbers are constants at the top of the shader. They tell the parts apart and are not a look for the game.
- A vertex's colour and the mesh's picture multiply the result, and both are white: room for painting an island later.

## What is missing

- **The shape itself is still 4.7 m points.** The bumps are shading only: a ridge or a coast is no finer than the grid. A finer grid costs four times the triangles for twice the fineness, with every triangle drawn however far off, so it waits for ground cut into tiles that can be left out or drawn coarser (issue #349).
- **The sea meets the land in a hard line**: no shallows and no foam.
- **Every island is one mesh at one fineness**, drawn whole however far off it is. With eight islands that is the scene pass's cost: about 2 ms on the RTX 4090.
- **Nothing reads or writes an island file** (issue #325).
- **Water inside an island is the sea**: where the outline dips inland there is a pool at sea level.
- No rivers, no wearing away by water, no cliffs.
