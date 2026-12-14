"""Writes assets/models/airship-mk2.glb, a detailed airship.

The first airship (make-airship.py) is a greybox of boxes and cones. This one
is an attempt at a model worth looking at: a gas bag with stitched panels, a
boat-shaped gondola with a cabin and an open rear deck, engines on outriggers,
tail fins with separate control surfaces, and the rigging between them. Its
look is one proposal and not a decision about the game's art.

Run it with Blender, which does not open a window:

    blender --background --factory-startup --python tools/blender/make-airship-mk2.py

To write somewhere else, give the path after a `--`. To see the result, use
tools/blender/preview-model.py.

Made with Blender 5.3. Running it again with the same Blender writes the same
bytes, which is why nothing here uses random numbers.

Which way round, as in make-airship.py: Blender has Z up and the game has Y
up, and the exporter turns one into the other. Everything below is in
Blender's terms: the nose points along +Y, right is +X, up is +Z, lengths are
metres. The model's origin is on the ground straight below the middle of the
gas bag, and the lowest parts, the landing skids, rest on it.

Parts that will move are objects of their own, with their origin where they
turn: each propeller at its hub (it spins about Y), the rudder on its upright
hinge line (it swings about Z), the elevators on their level hinge line (they
swing about X).

How the shapes are made. Nearly everything is a "loft": a row of rings of
points, each ring joined to the next by a band of four-sided faces, as the
ribs of a boat are joined by planks. A gas bag is rings of circles of changing
size; a hull is rings shaped like a boat's cross-section; a fin is rings
shaped like a wing's.
"""

import math
import pathlib
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

REPOSITORY = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_OUTPUT = REPOSITORY / "assets" / "models" / "airship-mk2.glb"

# Each material: colour (red, green, blue as real brightness, which is what a
# glTF file means by base colour), how metallic (0 or 1), how rough (0 is a
# mirror, 1 is chalk), and how strongly it glows in its own colour.
MATERIALS = {
    "Canvas": ((0.72, 0.62, 0.42), 0.0, 0.85, 0.0),
    "CanvasRed": ((0.42, 0.06, 0.05), 0.0, 0.80, 0.0),
    "Hull": ((0.24, 0.12, 0.05), 0.0, 0.55, 0.0),
    "Trim": ((0.09, 0.05, 0.03), 0.0, 0.50, 0.0),
    "Deck": ((0.45, 0.32, 0.18), 0.0, 0.70, 0.0),
    "Cabin": ((0.05, 0.22, 0.24), 0.0, 0.45, 0.0),
    "Glass": ((0.02, 0.04, 0.06), 0.0, 0.08, 0.0),
    "Steel": ((0.20, 0.21, 0.23), 1.0, 0.45, 0.0),
    "Brass": ((0.78, 0.57, 0.20), 1.0, 0.30, 0.0),
    "Rope": ((0.38, 0.31, 0.19), 0.0, 0.95, 0.0),
    "Crate": ((0.55, 0.40, 0.22), 0.0, 0.80, 0.0),
    "Lamp": ((1.00, 0.62, 0.22), 0.0, 0.40, 1.0),
}
SLOT = {name: index for index, name in enumerate(MATERIALS)}

# The gas bag.
BAG_LENGTH = 30.0
BAG_RADIUS = 4.3
BAG_WIDEST = 0.36  # how far back from the nose it is widest, as a fraction
BAG_GORES = 16  # panels round it, each from nose to tail
BAG_GORE_STEPS = 4  # faces across one panel
BAG_RINGS = 44
BAG_PINCH = 0.028  # how much nearer the middle a seam is than a panel's crown
AXIS = 8.75  # height of the gas bag's centre line

# The gondola. Along the airship, positions are given as `v`: metres ahead of
# the gondola's own middle, which is GONDOLA_FORWARD ahead of the origin.
GONDOLA_FORWARD = 1.5
HULL_STERN, HULL_BOW = -6.0, 6.3
HULL_HALF_WIDTH = 1.6
KEEL = 0.38  # height of the lowest part of the hull; the skids are below it
CABIN_AFT, CABIN_FORE = -1.8, 4.0
CABIN_HEIGHT = 2.1

# The engines. A pod's outline is given from its nose to its tail, as (metres
# ahead of its middle, radius) pairs, with one material for each band between
# two of them.
ENGINE_AT = Vector((3.7, GONDOLA_FORWARD - 1.2, 2.6))  # the right-hand one
ENGINE_PROFILE = [(1.45, 0.0), (1.36, 0.2), (1.15, 0.36), (0.8, 0.47), (0.3, 0.54)]
ENGINE_PROFILE += [(-0.35, 0.54), (-0.85, 0.47), (-1.15, 0.35), (-1.25, 0.23)]
ENGINE_BANDS = ["Brass", "Brass", "Steel", "Steel", "Brass", "Steel", "Steel", "Steel"]
PROPELLER_BEHIND = 1.31  # the hub, metres behind the middle of its pod
PROPELLER_BLADES = 3
PROPELLER_HUB = 0.1  # where a blade starts, metres out from the hub's middle
PROPELLER_BLADE = 1.3  # a blade's length from there to its tip

# The tail. Distances out are from the gas bag's centre line; positions along
# the airship are metres ahead of the origin, so all of these are behind it.
FIN_ROOT, FIN_TIP = 1.0, 5.9
FIN_LEAD_ROOT = -3.6  # where the leading edge would meet the centre line
FIN_LEAD_TIP = -10.6
FIN_THICK = 0.42  # a fin's greatest thickness at its root
FIN_THINNING = 0.24  # how much of that is gone by the tip
HINGE = -13.0  # where the control surfaces hinge
CONTROL_INNER = 1.55  # the inner end of a control surface
CONTROL_CHORD = 2.1  # a control surface from front to back, at its inner end
CONTROL_NARROWING = 0.5  # how much of that is gone by the tip


def smoothstep(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3 - 2 * x)


def loft(mesh, rings, slot, closed=True, cap_first=False, cap_last=False):
    """Joins each ring of points to the next with a band of faces.

    Every ring has the same number of points. With `closed`, the last point of
    a ring is joined back to its first. The caps close the two ends with one
    flat face each. Returns the faces as a grid: [band][step round the ring].
    Seen from outside, the rings must run anticlockwise when looking from the
    last ring towards the first, or the faces come out inside out.
    """
    made = [[mesh.verts.new(point) for point in ring] for ring in rings]
    count = len(made[0])
    steps = count if closed else count - 1
    grid = []
    for near, far in zip(made, made[1:]):
        band = []
        for j in range(steps):
            k = (j + 1) % count
            face = mesh.faces.new((near[j], near[k], far[k], far[j]))
            face.material_index = slot
            band.append(face)
        grid.append(band)
    if cap_first:
        mesh.faces.new(reversed(made[0])).material_index = slot
    if cap_last:
        mesh.faces.new(made[-1]).material_index = slot
    return grid


def circle(centre, across, up, radius, count):
    """Points on a circle, anticlockwise seen from the side `across` x `up`
    points away from."""
    return [
        centre
        + across * (radius * math.cos(2 * math.pi * j / count))
        + up * (radius * math.sin(2 * math.pi * j / count))
        for j in range(count)
    ]


def tube(mesh, points, radius, slot, sides=6):
    """A round bar through the points, closed at both ends. If the last point
    is the first one again, the bar is a hoop: it is joined to itself and has
    no ends. A hoop's points must lie flat, as a circle's do."""
    points = [Vector(point) for point in points]
    hoop = (points[-1] - points[0]).length < 1e-6
    # Each cross-section is laid out from a direction to measure "up" from,
    # and the bar must never run along that direction: where it does, there
    # is no "up", and the cross-section shrinks to a point.
    if hoop:
        points.pop()
        # For a hoop, measure from the way the hoop faces, which is square to
        # every part of it. The cross product of two neighbouring points, seen
        # from the middle, points that way, and summing them all round evens
        # out any one pair's error.
        middle = sum(points, Vector()) / len(points)
        reference = Vector()
        for near, far in zip(points, points[1:] + points[:1]):
            reference += (near - middle).cross(far - middle)
        reference.normalize()
    else:
        along = (points[-1] - points[0]).normalized()
        reference = Vector((1, 0, 0)) if abs(along.x) < 0.9 else Vector((0, 0, 1))
    count = len(points)
    rings = []
    for i, point in enumerate(points):
        # A hoop's first point comes after its last one.
        before = points[i - 1] if hoop else points[max(i - 1, 0)]
        after = points[(i + 1) % count] if hoop else points[min(i + 1, count - 1)]
        heading = (after - before).normalized()
        across = heading.cross(reference)
        if across.length < 0.1:
            raise ValueError(f"at {point} a bar runs along the direction it is measured from")
        across.normalize()
        up = across.cross(heading).normalized()
        # Anticlockwise seen from ahead, so that the faces look outwards.
        rings.append(circle(point, up, across, radius, sides))
    if hoop:
        # The first cross-section again, to close the hoop. finish() joins the
        # doubled points.
        loft(mesh, rings + rings[:1], slot)
    else:
        loft(mesh, rings, slot, cap_first=True, cap_last=True)


def revolve(mesh, profile, slot, place=Matrix.Identity(4), sides=16):
    """Spins a profile round the Y axis: a list of (distance along Y, radius),
    from front to back. `slot` is one material or a list with one per band."""
    rings = []
    for along, radius in profile:
        centre = Vector((0, along, 0))
        ring = circle(centre, Vector((0, 0, 1)), Vector((1, 0, 0)), max(radius, 1e-4), sides)
        rings.append([place @ point for point in ring])
    grid = loft(mesh, rings, 0, cap_first=True, cap_last=True)
    slots = slot if isinstance(slot, list) else [slot] * len(grid)
    for band, band_slot in zip(grid, slots):
        for face in band:
            face.material_index = band_slot
    for face in mesh.faces:
        if len(face.verts) > 4:
            face.material_index = slots[0]


def box(mesh, low, high, slot, bevel=0.0):
    """A box with opposite corners at `low` and `high`, its edges cut off by
    `bevel` metres so that they catch the light."""
    low, high = Vector(low), Vector(high)
    # Built as a loft of two squares. Blender has a ready-made cube, but it
    # lists its faces in a different order on each run, and then the file
    # written is not the same twice.
    square = ((low.x, low.y), (high.x, low.y), (high.x, high.y), (low.x, high.y))
    rings = [[Vector((x, y, z)) for x, y in square] for z in (low.z, high.z)]
    before = len(mesh.faces)
    loft(mesh, rings, slot, cap_first=True, cap_last=True)
    mesh.faces.ensure_lookup_table()
    faces = [mesh.faces[i] for i in range(before, len(mesh.faces))]
    if bevel > 0:
        edges = list(dict.fromkeys(edge for face in faces for edge in face.edges))
        result = bmesh.ops.bevel(
            mesh, geom=edges, offset=bevel, segments=1, affect="EDGES", clamp_overlap=True
        )
        faces = list(dict.fromkeys(face for vert in result["verts"] for face in vert.link_faces))
    for face in faces:
        face.material_index = slot


def finish(name, mesh, materials, location=(0, 0, 0), parent=None, crease=35.0):
    """Turns a bmesh into an object in the scene.

    Faces are shaded smoothly into their neighbours, except across an edge
    where they meet at more than `crease` degrees, which stays a visible edge.
    Edges already marked as sharp stay sharp.
    """
    bmesh.ops.remove_doubles(mesh, verts=mesh.verts, dist=1e-5)
    bmesh.ops.recalc_face_normals(mesh, faces=mesh.faces)
    limit = math.radians(crease)
    for face in mesh.faces:
        face.smooth = True
    for edge in mesh.edges:
        if len(edge.link_faces) == 2 and edge.calc_face_angle() > limit:
            edge.smooth = False
    # Put the points and faces in an order that depends only on where they
    # are. Blender's bevel and inset leave them in an order that changes from
    # run to run, and the file written would then not be the same twice.
    # sort() orders by each element's index, so the indices are set first.
    for index, vert in enumerate(sorted(mesh.verts, key=lambda vert: tuple(vert.co))):
        vert.index = index
    mesh.verts.sort()
    corners = lambda face: (face.material_index, sorted(vert.index for vert in face.verts))
    for index, face in enumerate(sorted(mesh.faces, key=corners)):
        face.index = index
    mesh.faces.sort()
    data = bpy.data.meshes.new(name)
    mesh.to_mesh(data)
    mesh.free()
    for material in materials.values():
        data.materials.append(material)
    result = bpy.data.objects.new(name, data)
    result.location = location
    result.parent = parent
    bpy.context.scene.collection.objects.link(result)
    return result


# --- The gas bag -----------------------------------------------------------


def bag_radius(t):
    """The gas bag's radius at `t`, from 0 at the nose to 1 at the tail: a
    blunt nose, widest a third of the way back, then a long taper."""
    if t < BAG_WIDEST:
        return BAG_RADIUS * math.sqrt(max(1 - ((BAG_WIDEST - t) / BAG_WIDEST) ** 2, 0.0))
    s = (t - BAG_WIDEST) / (1 - BAG_WIDEST)
    return BAG_RADIUS * max(1 - s**2.2, 0.0) ** 0.9


def bag_t(y):
    return (BAG_LENGTH / 2 - y) / BAG_LENGTH


def bag_point(y, angle, lift=0.0):
    """A point on a seam of the gas bag, `y` ahead of the origin, at `angle`
    radians round from straight down towards the right side. `lift` moves it
    out from the surface."""
    radius = bag_radius(bag_t(y)) * (1 - BAG_PINCH) + lift
    return Vector((radius * math.sin(angle), y, AXIS - radius * math.cos(angle)))


def gas_bag(materials):
    mesh = bmesh.new()
    around = BAG_GORES * BAG_GORE_STEPS
    rings = []
    stations = []
    for i in range(BAG_RINGS + 1):
        # Rings closer together at the two ends, where the shape turns fastest.
        t = 0.5 - 0.5 * math.cos(math.pi * (0.03 + 0.94 * i / BAG_RINGS))
        stations.append(t)
        y = BAG_LENGTH / 2 - t * BAG_LENGTH
        ring = []
        for j in range(around):
            # 0 at a seam, 1 at the crown of the panel between two seams.
            crown = math.sin(math.pi * (j % BAG_GORE_STEPS) / BAG_GORE_STEPS)
            radius = bag_radius(t) * (1 - BAG_PINCH * (1 - crown))
            # Round from straight down, clockwise seen from the nose, which is
            # anticlockwise seen from the tail: the way loft() wants it.
            angle = 2 * math.pi * j / around
            ring.append(Vector((radius * math.sin(angle), y, AXIS - radius * math.cos(angle))))
        rings.append(ring)
    grid = loft(mesh, rings, SLOT["Canvas"], cap_first=True, cap_last=True)
    for i, band in enumerate(grid):
        t = (stations[i] + stations[i + 1]) / 2
        for j, face in enumerate(band):
            gore = j // BAG_GORE_STEPS
            # The belly is red: two panels either side of the bottom seam.
            belly = gore in (0, 1, BAG_GORES - 2, BAG_GORES - 1)
            hoop = 0.075 < t < 0.105 or 0.80 < t < 0.83
            if belly or hoop:
                face.material_index = SLOT["CanvasRed"]
            # The seams stay visible however shallow the angle across them.
            if j % BAG_GORE_STEPS == 0:
                face.edges[3].smooth = False
    # A metal cap on the nose with a mooring ring, and a small one on the tail.
    nose = BAG_LENGTH / 2 - stations[0] * BAG_LENGTH
    radius = bag_radius(stations[0])
    place = Matrix.Translation((0, nose, AXIS))
    revolve(
        mesh,
        [
            (-0.25, radius + 0.06),
            (0.0, radius + 0.03),
            (0.22, radius * 0.72),
            (0.42, radius * 0.3),
            (0.5, 0.0),
        ],
        SLOT["Steel"],
        place,
        sides=24,
    )
    ring = circle(Vector((0, nose + 0.62, AXIS)), Vector((1, 0, 0)), Vector((0, 1, 0)), 0.16, 12)
    tube(mesh, ring + ring[:1], 0.035, SLOT["Brass"])
    tail = BAG_LENGTH / 2 - stations[-1] * BAG_LENGTH
    radius = bag_radius(stations[-1])
    place = Matrix.Translation((0, tail, AXIS))
    revolve(
        mesh,
        [(0.2, radius + 0.05), (0.0, radius + 0.03), (-0.25, radius * 0.6), (-0.45, 0.0)],
        SLOT["Steel"],
        place,
        sides=24,
    )
    # Battens: steel ribs fanning back from the nose cap along every seam,
    # which on a real airship stop the wind pushing the nose in.
    for gore in range(BAG_GORES):
        angle = 2 * math.pi * gore / BAG_GORES
        tube(
            mesh,
            [bag_point(nose - 2.3 * i / 6, angle, 0.035) for i in range(7)],
            0.035,
            SLOT["Steel"],
            sides=5,
        )
    # A keel: a beam along the belly that the gondola hangs from.
    rings = []
    for i in range(25):
        y = -6.5 + 17.0 * i / 24
        top = AXIS - bag_radius(bag_t(y)) * (1 - BAG_PINCH) + 0.08
        # Shallow at its ends, so that it fades into the bag.
        deep = 0.42 * math.sin(math.pi * i / 24) ** 0.5 + 0.02
        rings.append(
            [
                Vector((-0.55, y, top)),
                Vector((-0.32, y, top - deep)),
                Vector((0.32, y, top - deep)),
                Vector((0.55, y, top)),
            ]
        )
    loft(mesh, list(reversed(rings)), SLOT["Trim"], cap_first=True, cap_last=True)
    return finish("Envelope", mesh, materials, crease=50.0)


# --- The tail --------------------------------------------------------------


def wing_ring(lead, trail, out, thick, sharp_tail=True):
    """One cross-section of a fin, as a ring: `lead` and `trail` are the front
    and back edges along Y, `out` the distance from the centre line (along Z),
    `thick` the greatest thickness."""
    chord = trail - lead
    fractions = [0.0, 0.04, 0.15, 0.32, 0.55, 0.8, 1.0]
    side = []
    for c in fractions:
        # Rounded at the front, thickest a third of the way back.
        half = thick / 2 * (2.6 * math.sqrt(c) * (1 - c) + (0.0 if sharp_tail else 0.5 * c))
        side.append((lead + chord * c, max(half, 0.012)))
    ring = [Vector((half, y, out)) for y, half in side]
    ring += [Vector((-half, y, out)) for y, half in reversed(side)]
    return ring


def fin_blade(mesh, quarter_turns):
    """One fixed fin, made pointing up and then swung round the centre line."""
    rings = []
    slots = []
    steps = 10
    for i in range(steps + 1):
        s = i / steps
        out = FIN_ROOT + (FIN_TIP - FIN_ROOT) * (1 - (1 - s) ** 1.6)
        s = (out - FIN_ROOT) / (FIN_TIP - FIN_ROOT)
        lead = FIN_LEAD_ROOT + (FIN_LEAD_TIP - FIN_LEAD_ROOT) * s
        # The tip is rounded: near it the leading edge runs back to the hinge.
        lead += (HINGE - 0.6 - lead) * (1 - math.sqrt(max(1 - smoothstep((s - 0.8) / 0.2) ** 2, 0)))
        rings.append(wing_ring(lead, HINGE + 0.04, out, FIN_THICK - FIN_THINNING * s))
        slots.append(SLOT["CanvasRed"])
    turn = Matrix.Rotation(math.radians(90 * quarter_turns), 4, "Y")
    rings = [[turn @ point for point in ring] for ring in rings]
    grid = loft(mesh, rings, 0, cap_first=True, cap_last=True)
    for band, slot in zip(grid, slots[1:]):
        for face in band:
            face.material_index = slot
    return turn


def control_surface(mesh, quarter_turns):
    """The hinged part behind one fin, made about its own hinge line: the hinge
    is the plane y = 0 here."""
    rings = []
    steps = 8
    inner, outer = CONTROL_INNER, FIN_TIP
    for i in range(steps + 1):
        s = i / steps
        out = inner + (outer - inner) * (1 - (1 - s) ** 1.5)
        s = (out - inner) / (outer - inner)
        chord = CONTROL_CHORD - CONTROL_NARROWING * s
        chord *= math.sqrt(max(1 - smoothstep((s - 0.75) / 0.25) ** 2 * 0.85, 0.0))
        thick = (FIN_THICK - FIN_THINNING * (out - FIN_ROOT) / (FIN_TIP - FIN_ROOT)) * 0.8
        half = thick / 2
        ring = [
            Vector((half, -0.04, out)),
            Vector((half * 0.85, -chord * 0.3, out)),
            Vector((half * 0.4, -chord * 0.75, out)),
            Vector((0.012, -chord, out)),
            Vector((-0.012, -chord, out)),
            Vector((-half * 0.4, -chord * 0.75, out)),
            Vector((-half * 0.85, -chord * 0.3, out)),
            Vector((-half, -0.04, out)),
        ]
        rings.append(ring)
    turn = Matrix.Rotation(math.radians(90 * quarter_turns), 4, "Y")
    rings = [[turn @ point for point in ring] for ring in rings]
    grid = loft(mesh, rings, SLOT["Canvas"], cap_first=True, cap_last=True)
    for i, band in enumerate(grid):
        if i >= steps - 3:
            for face in band:
                face.material_index = SLOT["CanvasRed"]


def tail(materials):
    mesh = bmesh.new()
    for quarter_turns in range(4):
        turn = fin_blade(mesh, quarter_turns)
        # Two bracing wires from each fin, out near its tip, down to the bag.
        for side in (-1, 1):
            top = turn @ Vector((side * 0.06, -11.6, FIN_TIP - 1.1))
            foot = turn @ Vector((side * 2.3, -9.4, 0.0))
            foot = foot.normalized() * (bag_radius(bag_t(-9.4)) * 0.97)
            foot.y = -9.4
            tube(mesh, [top, foot], 0.018, SLOT["Steel"], sides=5)
    bmesh.ops.translate(mesh, verts=mesh.verts, vec=(0, 0, AXIS))
    fins = finish("Fins", mesh, materials)

    mesh = bmesh.new()
    control_surface(mesh, 0)
    control_surface(mesh, 2)
    rudder = finish("Rudder", mesh, materials, location=(0, HINGE, AXIS))
    mesh = bmesh.new()
    control_surface(mesh, 1)
    control_surface(mesh, 3)
    elevators = finish("Elevators", mesh, materials, location=(0, HINGE, AXIS))
    return fins, rudder, elevators


# --- The gondola -----------------------------------------------------------


def hull_half_width(v):
    if v < -0.5:
        return HULL_HALF_WIDTH * (1 - 0.3 * ((-0.5 - v) / (-0.5 - HULL_STERN)) ** 2)
    s = (v + 0.5) / (HULL_BOW + 0.5)
    return HULL_HALF_WIDTH * max(1 - s**2.0, 0.0) ** 0.9 + 0.03


def hull_keel(v):
    """Height of the bottom of the hull: it sweeps up to the bow and, less,
    to the stern."""
    if v > 0.5:
        return KEEL + 1.05 * ((v - 0.5) / (HULL_BOW - 0.5)) ** 2.6
    if v < -1.5:
        return KEEL + 0.45 * ((-1.5 - v) / (-1.5 - HULL_STERN)) ** 2
    return KEEL


def hull_rim(v):
    """Height of the top edge of the hull, the gunwale: higher at both ends."""
    return KEEL + 1.35 + 0.35 * (v / HULL_BOW) ** 2


def hull_ring(v):
    """The hull's cross-section at `v`: up one side, across the deck and down
    the other, as (x, z) pairs turned into points."""
    half, keel, rim = hull_half_width(v), hull_keel(v), hull_rim(v)
    tall = rim - keel
    side = [(0.0, 0.0), (0.3, 0.02), (0.62, 0.14), (0.86, 0.4), (0.97, 0.72), (1.0, 1.0)]
    y = GONDOLA_FORWARD + v
    ring = [Vector((-half * x, y, keel + tall * z)) for x, z in reversed(side)]
    ring += [Vector((half * x, y, keel + tall * z)) for x, z in side[1:]]
    return ring


def hull_side_point(v, side, across, up):
    """A point on the hull's skin at `v`: `across` and `up` are fractions of
    its half width and of its height there."""
    keel, rim = hull_keel(v), hull_rim(v)
    x = side * hull_half_width(v) * across
    return Vector((x, GONDOLA_FORWARD + v, keel + (rim - keel) * up))


def rail_points(v_from, v_to, side, lift, steps=14):
    return [
        Vector(
            (
                side * hull_half_width(v),
                GONDOLA_FORWARD + v,
                hull_rim(v) + lift,
            )
        )
        for v in (v_from + (v_to - v_from) * i / steps for i in range(steps + 1))
    ]


def cabin_outline(height):
    """The cabin's plan at `height` above its floor, as (x, v) pairs going
    round anticlockwise seen from above. The front leans back as it rises and
    the walls lean in a little."""
    lean = height / CABIN_HEIGHT
    fore = CABIN_FORE - 0.75 * lean
    stations = [CABIN_AFT + (fore - CABIN_AFT) * i / 9 for i in range(10)]
    inset = 0.16 + 0.1 * lean
    right = [(max(hull_half_width(v) - inset, 0.25), v) for v in stations]
    # A blunt front: the two sides are joined by a short straight piece.
    left = [(-x, v) for x, v in reversed(right)]
    return right + left


def gondola(materials):
    mesh = bmesh.new()
    # The hull, stern to bow.
    # The stations crowd together towards the bow, where the hull narrows
    # fastest; evenly spaced, the last one would cut the point off square.
    count = 30
    stations = [
        HULL_STERN + (HULL_BOW - HULL_STERN) * (1 - (1 - i / count) ** 1.8)
        for i in range(count + 1)
    ]
    rings = [hull_ring(v) for v in reversed(stations)]
    grid = loft(mesh, rings, SLOT["Hull"], cap_first=True, cap_last=True)
    deck = len(rings[0]) - 1  # the last step round each ring is the deck
    for band in grid:
        band[deck].material_index = SLOT["Deck"]
        # The plank next to the gunwale is painted, as a stripe along the hull.
        band[0].material_index = SLOT["CanvasRed"]
        band[deck - 1].material_index = SLOT["CanvasRed"]
    # A rubbing strake along each gunwale and a keel strip underneath.
    for side in (-1, 1):
        tube(mesh, rail_points(HULL_STERN, HULL_BOW - 0.05, side, 0.0, 30), 0.055, SLOT["Trim"])
        tube(
            mesh,
            [
                hull_side_point(v, side, 0.86, 0.4)
                for v in (HULL_STERN + (HULL_BOW - HULL_STERN - 0.4) * i / 30 for i in range(31))
            ],
            0.04,
            SLOT["Trim"],
            sides=5,
        )
        for v in (-0.9, 0.5, 1.9, 3.3):
            centre = hull_side_point(v, side, 0.97, 0.72)
            # Straight out from the planking: square to the hull's slope there.
            slope = hull_side_point(v, side, 1.0, 1.0) - hull_side_point(v, side, 0.86, 0.4)
            out = Vector((side * slope.z, 0, -side * slope.x)).normalized()
            up = out.cross(Vector((0, 1, 0))).normalized()
            ring = circle(centre + out * 0.05, Vector((0, 1, 0)), up, 0.19, 12)
            tube(mesh, ring + ring[:1], 0.035, SLOT["Brass"], sides=6)
            # The glass is a thin closed disc, not a single face: finish() works
            # out which way a closed shape's faces point, and cannot for a
            # lone face.
            loft(
                mesh,
                [
                    circle(centre + out * depth, Vector((0, 1, 0)), up, 0.17, 12)
                    for depth in (-0.05, 0.045)
                ],
                SLOT["Glass"],
                cap_first=True,
                cap_last=True,
            )
    keel_line = [
        Vector((0, GONDOLA_FORWARD + v, hull_keel(v) - 0.03))
        for v in (HULL_STERN + (HULL_BOW - HULL_STERN) * i / 30 for i in range(31))
    ]
    tube(mesh, keel_line, 0.06, SLOT["Trim"])

    # The cabin: rings going up, each the plan at that height.
    floor = hull_rim(1.0) - 0.06
    levels = [0.0, 0.78, 1.5, CABIN_HEIGHT]
    rings = []
    for height in levels:
        rings.append(
            [Vector((x, GONDOLA_FORWARD + v, floor + height)) for x, v in cabin_outline(height)]
        )
    grid = loft(mesh, rings, SLOT["Cabin"], cap_last=True)
    glass = []
    steps = len(grid[1])
    for j, face in enumerate(grid[1]):
        # Every third panel along the side is left as wall, between windows;
        # the panel across the front is the windscreen.
        along_side = j % (steps // 2)
        if j == steps - 1:
            face.material_index = SLOT["Hull"]  # the door, in the back wall
        elif along_side == 9 or along_side % 3 != 0:
            glass.append(face)
    rims = bmesh.ops.inset_individual(mesh, faces=glass, thickness=0.07, depth=-0.035)["faces"]
    for face in glass:
        face.material_index = SLOT["Glass"]
    for face in rims:
        face.material_index = SLOT["Trim"]
    # The roof: a slab that overhangs the walls, a little higher in the middle.
    top = floor + CABIN_HEIGHT
    outline = cabin_outline(CABIN_HEIGHT)
    roof = []
    for grow, rise in ((0.22, 0.0), (0.22, 0.09), (-0.25, 0.2)):
        ring = []
        for x, v in outline:
            v_out = v + (grow if v > 1.0 else -grow if v < CABIN_AFT + 0.1 else 0.0)
            x_out = x + math.copysign(grow, x)
            ring.append(Vector((x_out, GONDOLA_FORWARD + v_out, top + rise)))
        roof.append(ring)
    loft(mesh, roof, SLOT["CanvasRed"], cap_first=True, cap_last=True)

    # The open rear deck: a rail on posts, and some cargo lashed down.
    for side in (-1, 1):
        tube(mesh, rail_points(HULL_STERN + 0.1, CABIN_AFT, side, 0.85), 0.04, SLOT["Brass"])
        tube(mesh, rail_points(HULL_STERN + 0.1, CABIN_AFT, side, 0.45), 0.022, SLOT["Brass"])
        for i in range(6):
            v = HULL_STERN + 0.1 + (CABIN_AFT - HULL_STERN - 0.1) * i / 5
            foot = Vector((side * hull_half_width(v), GONDOLA_FORWARD + v, hull_rim(v)))
            tube(mesh, [foot, foot + Vector((0, 0, 0.85))], 0.03, SLOT["Brass"])
    stern = [
        Vector((x, GONDOLA_FORWARD + HULL_STERN + 0.1, hull_rim(HULL_STERN) + 0.85))
        for x in (-hull_half_width(HULL_STERN + 0.1), hull_half_width(HULL_STERN + 0.1))
    ]
    tube(mesh, stern, 0.04, SLOT["Brass"])
    deck_height = hull_rim(-3.8) - 0.02
    # Each crate: how far to the right, how far along, and how big.
    crates = ((-0.55, -4.8, 0.9), (0.5, -4.5, 0.75), (-0.45, -3.6, 0.7))
    crates += ((0.55, -3.3, 0.6), (0.5, -2.5, 0.5))
    for x, v, size in crates:
        low = Vector((x - size / 2, GONDOLA_FORWARD + v - size / 2, deck_height))
        box(mesh, low, low + Vector((size, size, size * 0.85)), SLOT["Crate"], bevel=0.035)
        for strap in (-0.2, 0.2):
            y = GONDOLA_FORWARD + v + strap * size
            box(
                mesh,
                (low.x - 0.012, y - 0.035, deck_height),
                (low.x + size + 0.012, y + 0.035, deck_height + size * 0.85 + 0.012),
                SLOT["Trim"],
            )

    # Landing skids: a runner each side on three legs, turned up at the front.
    for side in (-1, 1):
        runner = []
        for i in range(13):
            v = -4.0 + 8.0 * i / 12
            rise = 0.55 * max((v - 3.0) / 1.0, 0.0) ** 2
            runner.append(Vector((side * 1.0, GONDOLA_FORWARD + v, 0.06 + rise)))
        tube(mesh, runner, 0.06, SLOT["Steel"], sides=8)
        for v in (-3.4, -0.4, 2.6):
            foot = Vector((side * 1.0, GONDOLA_FORWARD + v, 0.08))
            head = hull_side_point(v, side, 0.62, 0.0) + Vector((0, 0, 0.2))
            tube(mesh, [foot, head], 0.04, SLOT["Steel"])

    # A lamp on a post at the bow.
    bow = Vector((0, GONDOLA_FORWARD + HULL_BOW - 0.45, hull_rim(HULL_BOW - 0.45)))
    tube(mesh, [bow, bow + Vector((0, 0.12, 0.55))], 0.03, SLOT["Brass"])
    lamp = bow + Vector((0, 0.12, 0.7))
    glass = Vector((0.075, 0.075, 0.1))
    box(mesh, lamp - glass, lamp + glass, SLOT["Lamp"], bevel=0.015)
    box(mesh, lamp + Vector((-0.1, -0.1, 0.1)), lamp + Vector((0.1, 0.1, 0.14)), SLOT["Brass"])
    box(mesh, lamp + Vector((-0.1, -0.1, -0.14)), lamp + Vector((0.1, 0.1, -0.1)), SLOT["Brass"])
    return finish("Gondola", mesh, materials), floor + CABIN_HEIGHT


def rigging(materials, roof):
    """What holds the gondola up: steel struts from the cabin roof and the
    rear deck, and ropes fanning out to the seams of the gas bag."""
    mesh = bmesh.new()
    seam = 2 * math.pi / BAG_GORES
    for side in (-1, 1):
        for v, x in ((2.6, 0.85), (0.6, 1.1), (-1.4, 1.1)):
            foot = Vector((side * x, GONDOLA_FORWARD + v, roof + 0.1))
            for lean in (-0.9, 0.9):
                head = bag_point(foot.y + lean, side * seam, -0.1)
                tube(mesh, [foot, head], 0.045, SLOT["Steel"])
        for v in (-5.5, -3.6):
            foot = Vector((side * hull_half_width(v), GONDOLA_FORWARD + v, hull_rim(v) + 0.85))
            tube(mesh, [foot, bag_point(foot.y - 0.4, side * seam, -0.1)], 0.04, SLOT["Steel"])
        # Ropes from the gunwale to the second seam up, spread fore and aft.
        for i in range(7):
            v = HULL_STERN + 0.6 + (HULL_BOW - HULL_STERN - 1.6) * i / 6
            foot = Vector((side * hull_half_width(v), GONDOLA_FORWARD + v, hull_rim(v)))
            spread = GONDOLA_FORWARD + v * 1.7
            head = bag_point(spread, side * 2 * seam, -0.05)
            tube(mesh, [foot, head], 0.02, SLOT["Rope"], sides=5)
    return finish("Rigging", mesh, materials)


# --- Engines ---------------------------------------------------------------


def engine(name, side, materials, parent):
    """An engine pod out on struts beside the gondola. `side` is -1 for the
    left and +1 for the right. Its origin is the middle of the pod."""
    mesh = bmesh.new()
    revolve(mesh, ENGINE_PROFILE, [SLOT[band] for band in ENGINE_BANDS], sides=18)
    # Struts back to the gondola: two to the gunwale, one up to the cabin wall.
    place = Vector((side * ENGINE_AT.x, ENGINE_AT.y, ENGINE_AT.z))
    for along, v, height in ((0.5, -0.2, 0.0), (-0.5, -2.2, 0.0), (0.0, -1.2, 1.5)):
        end = hull_side_point(v, side, 0.92 if height else 1.0, 1.0) + Vector((0, 0, height))
        tube(mesh, [Vector((-side * 0.35, along, 0.05)), end - place], 0.055, SLOT["Steel"])
    # An exhaust pipe out of the top, swept back.
    pipe = [(side * 0.2, -0.2, 0.42), (side * 0.3, -0.55, 0.72), (side * 0.32, -1.15, 0.8)]
    tube(mesh, pipe, 0.06, SLOT["Trim"], sides=8)
    return finish(name, mesh, materials, location=place, parent=parent)


def propeller(name, materials, parent):
    """The blades behind an engine, pushing. Its origin is the hub and it
    spins about Y."""
    mesh = bmesh.new()
    spinner = [(0.06, 0.23), (-0.05, 0.23), (-0.28, 0.16), (-0.48, 0.0)]
    revolve(mesh, spinner, SLOT["Brass"], sides=14)
    for blade in range(PROPELLER_BLADES):
        rings = []
        for i in range(9):
            s = i / 8
            out = PROPELLER_HUB + PROPELLER_BLADE * s
            # Widest a little out from the hub, rounded off at the tip.
            chord = 0.2 + 0.22 * math.sin(math.pi * min(s * 1.25, 1.0) ** 0.8)
            chord *= math.sqrt(max(1 - s**6, 0.02))
            twist = math.radians(62 - 44 * s)
            thick = 0.06 - 0.045 * s
            ring = []
            lens = ((-0.5, 0.0), (-0.3, 0.5), (0.05, 0.5), (0.5, 0.0), (0.05, -0.5), (-0.3, -0.5))
            for c, half in lens:
                # A flat lens, turned by the twist: steep near the hub, flat
                # near the tip, as a real blade is.
                along_chord, through = c * chord, half * thick
                ring.append(
                    Vector(
                        (
                            along_chord * math.cos(twist) - through * math.sin(twist),
                            -0.02 + along_chord * math.sin(twist) + through * math.cos(twist),
                            out,
                        )
                    )
                )
            rings.append(ring)
        turn = Matrix.Rotation(math.radians(360 / PROPELLER_BLADES * blade), 4, "Y")
        rings = [[turn @ point for point in ring] for ring in rings]
        loft(mesh, rings, SLOT["Hull"], cap_first=True, cap_last=True)
    place = (0, -PROPELLER_BEHIND, 0)
    return finish(name, mesh, materials, location=place, parent=parent, crease=40.0)


def material(name):
    colour, metallic, roughness, glow = MATERIALS[name]
    result = bpy.data.materials.new(name)
    result.use_nodes = True
    shader = next(n for n in result.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    shader.inputs["Base Color"].default_value = (*colour, 1.0)
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    if glow > 0:
        shader.inputs["Emission Color"].default_value = (*colour, 1.0)
        shader.inputs["Emission Strength"].default_value = glow
    # Every shape here is closed, so the backs of its faces are never seen.
    # Without this the file marks the material as two-sided.
    result.use_backface_culling = True
    return result


def main():
    arguments = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    output = pathlib.Path(arguments[0]) if arguments else DEFAULT_OUTPUT

    # Start from nothing: no default cube, camera or light.
    bpy.ops.wm.read_factory_settings(use_empty=True)
    materials = {name: material(name) for name in MATERIALS}

    gas_bag(materials)
    tail(materials)
    cabin, roof = gondola(materials)
    rigging(materials, roof)
    for name, side in (("Left", -1), ("Right", 1)):
        pod = engine(f"Engine{name}", side, materials, cabin)
        propeller(f"Propeller{name}", materials, pod)

    output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(output),
        export_format="GLB",
        export_yup=True,
        export_apply=True,
        export_normals=True,
        # Nothing here has a picture on it, so texture coordinates would only
        # be padding.
        export_texcoords=False,
        export_materials="EXPORT",
        export_cameras=False,
        export_lights=False,
        export_animations=False,
        export_extras=False,
    )
    print(f"Wrote {output}")


main()
