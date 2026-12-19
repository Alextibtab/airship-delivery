"""Writes assets/scenes/test-scene.glb, a test scene that is a file.

The game can show a .glb as a scene (the "Scene from a file" entry in
src/demo/demo.cpp), from the camera the file places and under the sun it
places. This is one such file: a patch of ground, three shapes made of
different stuff, a camera and a sun. Run it with Blender, which does not open
a window:

    blender --background --factory-startup --python tools/blender/make-test-scene.py

To write somewhere else, give the path after a `--`:

    blender --background --factory-startup --python tools/blender/make-test-scene.py -- /tmp/a.glb

Made with Blender 5.3. Running it again with the same Blender writes the same
bytes, so `git status` shows whether the file in the repository is up to date.
(Every shape is flat-shaded, and the ball is made of triangles: the exporter
splits four-sided faces into triangles in no fixed order.)

Which way round. Blender has Z up and the game has Y up; the exporter turns
one into the other, so that Blender's (x, y, z) becomes the game's (x, z, -y).
Everything below is in Blender's terms. Lengths are metres.

The sun's strength is written in lux, the unit the glTF extension for lights
uses: the exporter's "standard" units take Blender's watts per square metre to
lux by multiplying by 683. The game divides by the same 683, so a Blender sun
of strength 1 is the game's 1, a screen's white on a white surface facing it.
"""

import math
import pathlib
import sys

import bpy
from mathutils import Euler, Vector

REPOSITORY = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_OUTPUT = REPOSITORY / "assets" / "scenes" / "test-scene.glb"

# Each surface: its colour (linear), how metallic and how rough.
STUFF = {
    "Ground": ((0.18, 0.22, 0.12), 0.0, 0.9),
    "Paint": ((0.60, 0.06, 0.04), 0.0, 0.35),
    "Copper": ((0.955, 0.637, 0.538), 1.0, 0.3),
    "Chalk": ((0.80, 0.80, 0.78), 0.0, 1.0),
}

GROUND_SIZE = 80.0
SUN_STRENGTH = 2.5
SUN_COLOUR = (1.0, 0.95, 0.85)


def material(name):
    """A material of one colour, metal and roughness."""
    colour, metallic, roughness = STUFF[name]
    result = bpy.data.materials.new(name)
    result.use_nodes = True
    shader = next(n for n in result.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    shader.inputs["Base Color"].default_value = (*colour, 1.0)
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    result.use_backface_culling = True
    return result


def place(name, made_of, location, smooth=False):
    """Names the object just added, gives it a material and puts it down."""
    thing = bpy.context.active_object
    thing.name = name
    thing.location = location
    thing.data.materials.append(made_of)
    for face in thing.data.polygons:
        face.use_smooth = smooth
    return thing


def main():
    arguments = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    output = pathlib.Path(arguments[0]) if arguments else DEFAULT_OUTPUT

    # Start from nothing: no default cube, camera or light.
    bpy.ops.wm.read_factory_settings(use_empty=True)
    stuff = {name: material(name) for name in STUFF}

    bpy.ops.mesh.primitive_plane_add(size=GROUND_SIZE)
    place("Ground", stuff["Ground"], (0, 0, 0))
    # A box standing on the ground, turned a little.
    bpy.ops.mesh.primitive_cube_add(size=2.0)
    box = place("Box", stuff["Paint"], (-3.0, 1.0, 1.0))
    box.rotation_euler = Euler((0, 0, math.radians(25)))
    # A ball of copper. An icosphere, which is triangles already: the
    # exporter splits four-sided faces into triangles in no fixed order, and a
    # UV sphere would come out different every run. Flat-shaded for the same
    # reason, with enough faces to look round.
    bpy.ops.mesh.primitive_ico_sphere_add(radius=1.2, subdivisions=4)
    place("Ball", stuff["Copper"], (0.5, -1.5, 1.2))
    # A tall post, to cast a long shadow.
    bpy.ops.mesh.primitive_cylinder_add(radius=0.25, depth=5.0, vertices=24)
    place("Post", stuff["Chalk"], (3.5, 2.0, 2.5))

    # The camera: behind and above, looking down at the middle.
    camera_data = bpy.data.cameras.new("Eye")
    camera_data.lens_unit = "FOV"
    camera_data.sensor_fit = "VERTICAL"
    camera_data.angle_y = math.radians(45)
    camera_data.clip_start = 0.1
    camera_data.clip_end = 200.0
    camera = bpy.data.objects.new("Eye", camera_data)
    bpy.context.collection.objects.link(camera)
    camera.location = Vector((2.0, -13.0, 6.0))
    camera.rotation_euler = (Vector((0.0, 0.0, 1.0)) - camera.location).to_track_quat(
        "-Z", "Y"
    ).to_euler()

    # The sun: from the left, a little behind, not high, so the shadows fall
    # towards the camera's right in plain sight.
    sun_data = bpy.data.lights.new("Sun", type="SUN")
    sun_data.energy = SUN_STRENGTH
    sun_data.color = SUN_COLOUR
    sun = bpy.data.objects.new("Sun", sun_data)
    bpy.context.collection.objects.link(sun)
    # A sun shines along its own -Z: this points it down and away to the right.
    sun.rotation_euler = Euler((math.radians(55), 0, math.radians(-60)))

    output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(output),
        export_format="GLB",
        export_yup=True,
        export_normals=True,
        export_texcoords=False,
        export_materials="EXPORT",
        export_cameras=True,
        export_lights=True,
        export_import_convert_lighting_mode="SPEC",
        export_animations=False,
        export_extras=False,
    )
    print(f"Wrote {output}")


main()
