"""Renders pictures of a model file, so that it can be looked at and improved.

A model made by a script is made blind unless something draws it. This loads
the finished .glb, the same file the game loads, and renders it from six
directions onto one sheet. Run it with Blender, which does not open a window:

    blender --background --factory-startup --python tools/blender/preview-model.py -- \
        assets/models/airship.glb build/model-preview/airship

That writes shaded.png into the folder, a sheet of six views, and prints what
the model is made of (parts, triangles, materials, size). The views, left to
right:

    top row:     front-left, side (from the left), rear-right
    bottom row:  front, top (nose up), below-front

Options, after the two paths:

    --style shaded   the model's own materials (the default)
    --style clay     everything one matt grey, to judge the shapes alone
    --style wire     the edges drawn over clay, to judge how the surface is built
    --views a,b,c    only these views, each written as its own larger picture
    --size N         width of a view in pixels (480, or 1280 with --views)
    --focus NAME     fill the pictures with this part and the parts hanging
                     from it; everything else is still drawn

The pictures are for judging a model, and say nothing about how the game will
draw it: Blender lights and shades them, with a sun over the viewer's shoulder
and an even sky.

Which way round. A .glb has Y up and -Z forward; Blender has Z up, and its
importer turns the one into the other, so the model's forward comes out as
Blender's +Y and its right as +X. The views are named from the model's side:
"front-left" looks at its nose and its left flank.
"""

import argparse
import math
import pathlib
import sys

import bpy
import numpy
from mathutils import Vector

# Where the camera stands for each view, as seen from the middle of the model:
# degrees round from the nose (positive towards the model's left), and degrees
# above the horizon.
VIEWS = {
    "front-left": (35.0, 18.0),
    "side": (90.0, 5.0),
    "rear-right": (215.0, 18.0),
    "front": (0.0, 5.0),
    "top": (180.0, 89.0),
    "below-front": (20.0, -35.0),
}
SHEET_COLUMNS = 3
BACKGROUND = (0.18, 0.20, 0.24)


def arguments():
    # Blender passes on whatever follows a "--" and reads the rest itself.
    own = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(prog="preview-model.py")
    parser.add_argument("model", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    parser.add_argument("--style", choices=["shaded", "clay", "wire"], default="shaded")
    parser.add_argument("--views", default="")
    parser.add_argument("--size", type=int, default=0)
    parser.add_argument("--focus", default="")
    return parser.parse_args(own)


def world_corners(meshes):
    """The eight corners of every mesh's box, where they are in the scene."""
    return [
        part.matrix_world @ Vector(corner) for part in meshes for corner in part.bound_box
    ]


def parents(part):
    while part.parent:
        part = part.parent
        yield part


def box_of(corners):
    low = Vector(tuple(min(corner[axis] for corner in corners) for axis in range(3)))
    high = Vector(tuple(max(corner[axis] for corner in corners) for axis in range(3)))
    return low, high


def describe(meshes, low, high):
    depsgraph = bpy.context.evaluated_depsgraph_get()
    total = 0
    print(f"{'part':<24}{'triangles':>10}  materials")
    for part in sorted(meshes, key=lambda p: p.name):
        mesh = part.evaluated_get(depsgraph).to_mesh()
        mesh.calc_loop_triangles()
        triangles = len(mesh.loop_triangles)
        total += triangles
        names = ", ".join(slot.material.name for slot in part.material_slots if slot.material)
        print(f"{part.name:<24}{triangles:>10}  {names}")
    size = high - low
    # Blender's x, y, z are the model's across, along and up.
    print(f"{'all':<24}{total:>10}")
    print(f"size: {size.x:.2f} m across, {size.y:.2f} m long, {size.z:.2f} m tall")


def clay_material():
    material = bpy.data.materials.new("PreviewClay")
    material.use_nodes = True
    shader = material.node_tree.nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (0.6, 0.6, 0.6, 1.0)
    shader.inputs["Roughness"].default_value = 0.9
    return material


def restyle(meshes, style):
    if style == "shaded":
        return
    clay = clay_material()
    for part in meshes:
        part.data.materials.clear()
        part.data.materials.append(clay)
    if style != "wire":
        return
    # Blender's "wireframe" modifier turns every edge into a thin bar. A copy
    # of each part gets one, in a dark colour, and sits over the clay.
    dark = bpy.data.materials.new("PreviewWire")
    dark.use_nodes = True
    dark.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0, 0, 0, 1)
    for part in meshes:
        lines = part.copy()
        lines.data = part.data.copy()
        bpy.context.scene.collection.objects.link(lines)
        lines.data.materials.clear()
        lines.data.materials.append(dark)
        modifier = lines.modifiers.new("PreviewWire", "WIREFRAME")
        modifier.thickness = 0.02
        modifier.use_relative_offset = False


def light(scene):
    world = bpy.data.worlds.new("PreviewWorld")
    world.use_nodes = True
    background = world.node_tree.nodes["Background"]
    background.inputs["Color"].default_value = (*BACKGROUND, 1.0)
    background.inputs["Strength"].default_value = 1.0
    scene.world = world
    # Blender's default "view transform" squeezes bright colours to look like
    # film. "Standard" shows a material's colour as it was given.
    scene.view_settings.view_transform = "Standard"


def aim(camera, sun, fill, corners, middle, view, tall_over_wide):
    around, above = (math.radians(angle) for angle in VIEWS[view])
    # Forward is +Y and left is -X, so "round towards the left" turns towards -X.
    direction = Vector(
        (-math.sin(around) * math.cos(above), math.cos(around) * math.cos(above), math.sin(above))
    )
    turn = (-direction).to_track_quat("-Z", "Y")
    camera.rotation_euler = turn.to_euler()
    # Stand just far enough back that every corner of the model's boxes is in
    # the picture. Seen from the camera, a corner that is `across` to the side
    # and `ahead` further away than the middle is inside the picture when
    # across / (distance + ahead) is no more than the tangent of half the
    # camera's angle of view. The same goes for up and down.
    right, up = turn @ Vector((1, 0, 0)), turn @ Vector((0, 1, 0))
    # The camera's angle of view is across the picture's width; up and down it
    # sees less, by the picture's shape. (The camera's own "angle_y" is not
    # that: it is worked out from the height of an imagined piece of film, and
    # is too large for a picture wider than the film is.)
    across_limit = math.tan(camera.data.angle_x / 2)
    up_limit = across_limit * tall_over_wide
    distance = 0.0
    for corner in corners:
        offset = corner - middle
        ahead = offset.dot(-direction)
        distance = max(
            distance,
            abs(offset.dot(right)) / across_limit - ahead,
            abs(offset.dot(up)) / up_limit - ahead,
        )
    camera.location = middle + direction * distance * 1.08
    # The sun shines from over the viewer's shoulder, up and to one side, so
    # that every view has a lit side and a shaded one. The fill light shines
    # straight from the camera, weakly, so the shaded side is not black.
    side = direction.cross(Vector((0, 0, 1)))
    if side.length < 1e-3:
        side = Vector((1, 0, 0))
    from_sun = (direction + side.normalized() * 0.7 + Vector((0, 0, 0.8))).normalized()
    sun.rotation_euler = from_sun.to_track_quat("Z", "Y").to_euler()
    fill.rotation_euler = direction.to_track_quat("Z", "Y").to_euler()


def pixels_of(path):
    image = bpy.data.images.load(str(path))
    width, height = image.size
    pixels = numpy.empty(width * height * 4, dtype=numpy.float32)
    image.pixels.foreach_get(pixels)
    bpy.data.images.remove(image)
    return pixels.reshape(height, width, 4)


def write_sheet(pictures, path):
    """Puts the pictures side by side in rows. Blender keeps the bottom row of
    an image first, so the last row of pictures is laid down first."""
    rows = [pictures[i : i + SHEET_COLUMNS] for i in range(0, len(pictures), SHEET_COLUMNS)]
    sheet = numpy.concatenate([numpy.concatenate(row, axis=1) for row in reversed(rows)], axis=0)
    height, width, _ = sheet.shape
    image = bpy.data.images.new("PreviewSheet", width, height)
    image.pixels.foreach_set(sheet.ravel())
    image.filepath_raw = str(path)
    image.file_format = "PNG"
    image.save()


def main():
    options = arguments()
    views = [name for name in options.views.split(",") if name] or list(VIEWS)
    unknown = [name for name in views if name not in VIEWS]
    if unknown:
        sys.exit(f"error: no such view: {', '.join(unknown)}. There are: {', '.join(VIEWS)}")
    single = bool(options.views)
    width = options.size or (1280 if single else 480)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(options.model.resolve()))
    scene = bpy.context.scene
    meshes = [part for part in scene.objects if part.type == "MESH"]
    if not meshes:
        sys.exit(f"error: {options.model} has no meshes")
    bpy.context.view_layer.update()

    framed = meshes
    if options.focus:
        framed = [
            part
            for part in meshes
            if options.focus in [part.name, *(above.name for above in parents(part))]
        ]
        if not framed:
            sys.exit(f"error: no part is called {options.focus}")
    # The size printed is the whole model's, whatever the pictures are filled
    # with.
    low, high = box_of(world_corners(meshes))
    describe(meshes, low, high)
    whole = (high - low).length
    corners = world_corners(framed)
    low, high = box_of(corners)
    middle = (low + high) / 2
    restyle(meshes, options.style)
    light(scene)

    camera = bpy.data.objects.new("PreviewCamera", bpy.data.cameras.new("PreviewCamera"))
    camera.data.lens = 70  # a long lens: less perspective, truer proportions
    # A camera draws nothing nearer than its "clip start" or further than its
    # "clip end". The first is 10 cm unless told otherwise, which is further
    # than the camera stands from a model a few centimetres across; the second
    # has to reach the rest of the model when the pictures are filled with one
    # small part of it.
    framed_size = (high - low).length
    camera.data.clip_start = min(0.1, framed_size / 100)
    camera.data.clip_end = (whole + framed_size) * 40
    sun = bpy.data.objects.new("PreviewSun", bpy.data.lights.new("PreviewSun", "SUN"))
    sun.data.energy = 2.4
    sun.data.angle = math.radians(3)
    fill = bpy.data.objects.new("PreviewFill", bpy.data.lights.new("PreviewFill", "SUN"))
    fill.data.energy = 0.45
    fill.data.use_shadow = False
    for item in (camera, sun, fill):
        scene.collection.objects.link(item)
    scene.camera = camera

    # EEVEE is Blender's fast renderer. It draws with the graphics card, which
    # works without a window.
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = width
    scene.render.resolution_y = width * 5 // 8
    tall_over_wide = scene.render.resolution_y / scene.render.resolution_x
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.film_transparent = False

    options.output.mkdir(parents=True, exist_ok=True)
    pictures = []
    for view in views:
        aim(camera, sun, fill, corners, middle, view, tall_over_wide)
        # A sheet's tiles have names of their own: they are removed once the
        # sheet is made, and must not take a single view made earlier with them.
        name = f"{options.style}-{view}.png" if single else f"tile-{view}.png"
        path = options.output / name
        scene.render.filepath = str(path)
        bpy.ops.render.render(write_still=True)
        if single:
            print(f"wrote {path}")
        else:
            pictures.append(pixels_of(path))
            path.unlink()
    if not single:
        sheet = options.output / f"{options.style}.png"
        write_sheet(pictures, sheet)
        print(f"wrote {sheet}")


main()
