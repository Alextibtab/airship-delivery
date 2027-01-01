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

## Drawing one

![An island in the sea: from the air, from the shore and from above](../images/island-in-the-sea.png)

`demo::ground_mesh` (`src/demo/ground.cppm`) turns the heights into a mesh. It lives with the test scenes because it is a way of looking at an island, not yet how the game will draw ground.

- Each square is two triangles, cut along whichever diagonal has its ends nearer in height. Cut the other way, a ridge running across the squares comes out as a row of teeth.
- Each vertex has a colour: sand up to 2.5 m, rock where it is steep, grass between (`GroundLook`). They tell the parts apart and are not a look for the game.
- Squares deeper than `GroundLook::deepest_kept` are left out, since nothing is seen through the sea. The scene keeps its ground to a metre below `gfx::Sea::lowest_level`, so lowering the water in the panel never uncovers the gap.

## What is missing

- **Close up there is nothing to see.** The points are 4.7 m apart with the colour blended between them. Finer ground and pictures on it are issue #349.
- **The sea meets the land in a hard line**: no shallows, no foam, no wet sand.
- **One mesh at one fineness**, drawn whole however far off it is.
- **Nothing reads or writes an island file** (issue #325).
- **Water inside an island is the sea**: where the outline dips inland there is a pool at sea level.
- No rivers, no wearing away by water, no cliffs.
