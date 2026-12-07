"""Writes assets/models/airship.glb, the placeholder airship.

A greybox: plain shapes of about the right size, so that loading, drawing and
flying can be worked on before there is real art. Run it with Blender, which
does not open a window:

    blender --background --factory-startup --python tools/blender/make-airship.py

To write somewhere else, give the path after a `--`:

    blender --background --factory-startup --python tools/blender/make-airship.py -- /tmp/a.glb

Made with Blender 5.3. Running it again with the same Blender writes the same
bytes, so `git status` shows whether the file in the repository is up to date.

Which way round. Blender has Z up and the game has Y up; the exporter turns
one into the other, so that Blender's (x, y, z) becomes the game's (x, z, -y).
Everything below is in Blender's terms: the nose points along +Y, which comes
out as the game's forward, -Z. Right is +X in both. Lengths are metres.

The model's origin is the middle of its base (docs/PLAN.md, section 7:
"pivots at base centre"): straight below the middle of the envelope, at the
height of the gondola's underside, which is the lowest part. It is not the
middle of the gondola, which sits GONDOLA_FORWARD ahead of that point. Parts
that will move have their own origin where they turn: the propellers at their
hubs, the rudder on its hinge.
"""

import math
import pathlib
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

REPOSITORY = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_OUTPUT = REPOSITORY / "assets" / "models" / "airship.glb"

# Sizes, in metres.
ENVELOPE_LENGTH = 30.0
ENVELOPE_WIDTH = 8.0
ENVELOPE_AROUND = 16  # how many flat faces go round the envelope
ENVELOPE_ALONG = 10  # and how many from nose to tail
GONDOLA_SIZE = Vector((2.4, 8.0, 2.2))  # across, along, tall
GONDOLA_FORWARD = 1.0  # the gondola sits a little ahead of the middle
# The envelope's centre line. It dips 0.2 m into the gondola's roof so that the
# two do not merely touch.
AXIS_HEIGHT = GONDOLA_SIZE.z + ENVELOPE_WIDTH / 2 - 0.2

FIN_THICKNESS = 0.2
FIN_FRONT = -9.5
FIN_BACK = -14.5
FIN_INNER = 1.8  # distances from the envelope's centre line
FIN_OUTER = 5.0
RUDDER_LENGTH = 1.5
RUDDER_INNER = 1.2

ENGINE_SIDE = 2.6  # how far out from the middle each engine is
ENGINE_ALONG = -1.0
ENGINE_HEIGHT = 1.4
ENGINE_RADIUS = 0.45
ENGINE_LENGTH = 1.8
PROPELLER_SPAN = 2.4

# Colours are red, green and blue as real brightness (linear), which is what
# both Blender and a glTF file's base colour mean.
COLOURS = {
    "Canvas": (0.85, 0.78, 0.62),
    "Wood": (0.35, 0.20, 0.10),
    "Paint": (0.70, 0.12, 0.10),
    "Metal": (0.25, 0.27, 0.30),
    "Brass": (0.80, 0.60, 0.20),
}


def material(name):
    """A material that is one flat colour."""
    result = bpy.data.materials.new(name)
    result.use_nodes = True
    shader = next(n for n in result.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    shader.inputs["Base Color"].default_value = (*COLOURS[name], 1.0)
    # Every shape here is closed, so the backs of its faces are never seen.
    # Without this the file marks the material as two-sided.
    result.use_backface_culling = True
    return result


def box(mesh, low, high):
    """Adds a box to `mesh` with opposite corners at `low` and `high`."""
    low, high = Vector(low), Vector(high)
    size = high - low
    place = Matrix.Translation((low + high) / 2) @ Matrix.Diagonal((*size, 1.0))
    bmesh.ops.create_cube(mesh, size=1.0, matrix=place)


def add_object(name, mesh, colour, location=(0, 0, 0), parent=None):
    """Turns a bmesh into an object in the scene, flat shaded."""
    data = bpy.data.meshes.new(name)
    mesh.to_mesh(data)
    mesh.free()
    data.materials.append(colour)
    result = bpy.data.objects.new(name, data)
    result.location = location
    result.parent = parent
    bpy.context.scene.collection.objects.link(result)
    return result


def envelope(colour):
    """The gas bag: a ball stretched along the airship."""
    # Built by hand, a ring of points at a time from nose to tail. Blender has
    # a ready-made ball, but it lists its faces in a different order on each
    # run, and then the file written is not the same twice.
    mesh = bmesh.new()
    around, along = ENVELOPE_AROUND, ENVELOPE_ALONG
    nose = mesh.verts.new((0, ENVELOPE_LENGTH / 2, AXIS_HEIGHT))
    rings = []
    for i in range(1, along):
        down = math.pi * i / along  # the angle from the nose, seen from the middle
        radius = ENVELOPE_WIDTH / 2 * math.sin(down)
        y = ENVELOPE_LENGTH / 2 * math.cos(down)
        rings.append(
            [
                mesh.verts.new(
                    (
                        radius * math.cos(2 * math.pi * j / around),
                        y,
                        AXIS_HEIGHT + radius * math.sin(2 * math.pi * j / around),
                    )
                )
                for j in range(around)
            ]
        )
    tail = mesh.verts.new((0, -ENVELOPE_LENGTH / 2, AXIS_HEIGHT))
    # A face's corners are listed anticlockwise as seen from outside, which is
    # how Blender and the game both tell the front of a face from its back.
    for j in range(around):
        k = (j + 1) % around
        mesh.faces.new((nose, rings[0][k], rings[0][j]))
        for near, far in zip(rings, rings[1:]):
            mesh.faces.new((near[j], near[k], far[k], far[j]))
        mesh.faces.new((rings[-1][j], rings[-1][k], tail))
    return add_object("Envelope", mesh, colour)


def gondola(colour):
    """The cabin underneath. Its underside is at the height of the model's
    origin, and its middle is GONDOLA_FORWARD ahead of it."""
    mesh = bmesh.new()
    half = GONDOLA_SIZE / 2
    box(
        mesh,
        (-half.x, GONDOLA_FORWARD - half.y, 0),
        (half.x, GONDOLA_FORWARD + half.y, GONDOLA_SIZE.z),
    )
    return add_object("Gondola", mesh, colour)


def fins(colour):
    """Four fixed fins at the tail: up, down and to each side."""
    mesh = bmesh.new()
    half = FIN_THICKNESS / 2
    for quarter_turns in range(4):
        before = len(mesh.verts)
        box(mesh, (-half, FIN_BACK, FIN_INNER), (half, FIN_FRONT, FIN_OUTER))
        mesh.verts.ensure_lookup_table()
        # The fin is made pointing up, then swung round the centre line.
        bmesh.ops.rotate(
            mesh,
            verts=mesh.verts[before:],
            cent=(0, 0, 0),
            matrix=Matrix.Rotation(math.radians(90 * quarter_turns), 3, "Y"),
        )
    bmesh.ops.translate(mesh, verts=mesh.verts, vec=(0, 0, AXIS_HEIGHT))
    return add_object("Fins", mesh, colour)


def rudder(colour):
    """The part behind the top fin that will swing to steer.

    Its origin is the bottom of its hinge, so that turning it about its own
    upright axis swings it like a door.
    """
    mesh = bmesh.new()
    half = FIN_THICKNESS / 2
    box(mesh, (-half, -RUDDER_LENGTH, 0), (half, 0, FIN_OUTER - RUDDER_INNER))
    return add_object(
        "Rudder", mesh, colour, location=(0, FIN_BACK, AXIS_HEIGHT + RUDDER_INNER)
    )


def engine(name, side, colour, parent):
    """An engine pod beside the gondola, and the strut that holds it.

    `side` is -1 for the left and +1 for the right. The pod's origin is its own
    middle, and the propeller hangs from it.
    """
    mesh = bmesh.new()
    lengthwise = Matrix.Rotation(math.radians(90), 4, "X")
    bmesh.ops.create_cone(
        mesh,
        cap_ends=True,
        segments=10,
        radius1=ENGINE_RADIUS,
        radius2=ENGINE_RADIUS,
        depth=ENGINE_LENGTH,
        matrix=lengthwise,
    )
    # From the pod inwards to the gondola's wall.
    reach = ENGINE_SIDE - GONDOLA_SIZE.x / 2
    strut = sorted((-side * reach, -side * ENGINE_RADIUS * 0.5))
    box(mesh, (strut[0], -0.3, -0.1), (strut[1], 0.3, 0.1))
    return add_object(
        name,
        mesh,
        colour,
        location=(side * ENGINE_SIDE, ENGINE_ALONG, ENGINE_HEIGHT),
        parent=parent,
    )


def propeller(name, colour, parent):
    """Four blades behind an engine. It will spin about the airship's length,
    and its origin is the hub."""
    mesh = bmesh.new()
    half = PROPELLER_SPAN / 2
    box(mesh, (-half, -0.06, -0.12), (half, 0.06, 0.12))
    box(mesh, (-0.12, -0.06, -half), (0.12, 0.06, half))
    return add_object(
        name, mesh, colour, location=(0, -ENGINE_LENGTH / 2 - 0.1, 0), parent=parent
    )


def main():
    arguments = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    output = pathlib.Path(arguments[0]) if arguments else DEFAULT_OUTPUT

    # Start from nothing: no default cube, camera or light.
    bpy.ops.wm.read_factory_settings(use_empty=True)
    colours = {name: material(name) for name in COLOURS}

    envelope(colours["Canvas"])
    cabin = gondola(colours["Wood"])
    fins(colours["Paint"])
    rudder(colours["Paint"])
    for name, side in (("Left", -1), ("Right", 1)):
        pod = engine(f"Engine{name}", side, colours["Metal"], cabin)
        propeller(f"Propeller{name}", colours["Brass"], pod)

    output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(output),
        export_format="GLB",
        export_yup=True,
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
