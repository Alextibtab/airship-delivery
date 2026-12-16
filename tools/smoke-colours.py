#!/usr/bin/env python3
"""Works out the colours tools/render-smoke.sh expects, apart from the renderer.

The smoke test compares points of the starting scene's picture with expected
colours. Those must not be copied from what the renderer drew, or the test
would only say that the renderer still draws what it drew. This script arrives
at them another way: from the scene as src/demo/demo.cpp describes it, the
camera, the airship's model file and the lighting formula of the glTF 2.0
specification (appendix B), written out here in Python.

    tools/smoke-colours.py assets/models/airship.glb

It prints a colour for each point the smoke test looks at. Run it when the
lighting or the scene changes, and put what it prints in render-smoke.sh. It
needs only Python's standard library.

The airship is read from its file. The rest of the scene is written out again
here and is not read from the C++: the camera, the sun, where the airship
stands, the squares' colours and the texture's, and the points looked at. So
before running it, bring those in line with what changed: the constants below,
`moved` and `turned` in airship_triangles, and the lists in main. It works for
materials that are a plain colour, and stops if the airship has one with a
picture.
"""

import json
import math
import struct
import sys

# The scene `sunlight`: its camera and a default gfx::Sun (src/gfx/frame.cppm).
EYE = [1.2, 0.9, 2.0]
LOOKS_AT = [0.0, 0.0, 0.0]
HALF_VIEW = math.radians(30.0)  # A 60 degree view from bottom to top.
WIDTH, HEIGHT = 1280, 720
SUN_COLOUR = [0.75, 0.72, 0.65]
SKY_LIGHT = [0.25, 0.28, 0.35]


def add(a, b):
    return [a[i] + b[i] for i in range(3)]


def sub(a, b):
    return [a[i] - b[i] for i in range(3)]


def scaled(a, s):
    return [a[i] * s for i in range(3)]


def dot(a, b):
    return sum(a[i] * b[i] for i in range(3))


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def unit(a):
    return scaled(a, 1.0 / math.sqrt(dot(a, a)))


def mix(a, b, t):
    return a + (b - a) * t


TOWARDS_SUN = unit([0.35, 0.80, 0.50])
FORWARD = unit(sub(LOOKS_AT, EYE))
RIGHT = unit(cross(FORWARD, [0.0, 1.0, 0.0]))
UP = cross(RIGHT, FORWARD)


def ray_through(pixel):
    """The direction from the eye through the middle of a pixel."""
    x = ((pixel[0] + 0.5) / WIDTH * 2 - 1) * math.tan(HALF_VIEW) * WIDTH / HEIGHT
    y = (1 - (pixel[1] + 0.5) / HEIGHT * 2) * math.tan(HALF_VIEW)
    return unit(add(FORWARD, add(scaled(RIGHT, x), scaled(UP, y))))


def on_plane(pixel, axis):
    """Where the ray through a pixel meets the plane on which `axis` is zero."""
    direction = ray_through(pixel)
    return add(EYE, scaled(direction, -EYE[axis] / direction[axis]))


def from_srgb(byte):
    c = byte / 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def to_srgb(light):
    c = min(max(light, 0.0), 1.0)
    c = c * 12.92 if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055
    return round(c * 255)


def lit(base, metallic, roughness, normal, place, emissive=(0.0, 0.0, 0.0)):
    """The colour on screen of a surface at `place`, in the specification's names."""
    v = unit(sub(EYE, place))
    n = normal if dot(normal, v) >= 0 else scaled(normal, -1.0)  # Seen from behind.
    light = TOWARDS_SUN
    h = unit(add(light, v))
    roughness = max(roughness, 0.089)
    a2 = roughness**4
    n_l, n_v, n_h, v_h = dot(n, light), abs(dot(n, v)), dot(n, h), dot(v, h)

    result = [0.0, 0.0, 0.0]
    if n_l > 0:
        d = a2 / (math.pi * (n_h * n_h * (a2 - 1) + 1) ** 2)
        vis = 1 / (
            2
            * (
                n_v * math.sqrt(a2 + (1 - a2) * n_l * n_l)
                + n_l * math.sqrt(a2 + (1 - a2) * n_v * n_v)
            )
        )
        fresnel_w = (1 - abs(v_h)) ** 5
        specular_brdf = d * vis
        for i in range(3):
            diffuse_brdf = base[i] / math.pi
            dielectric_brdf = mix(diffuse_brdf, specular_brdf, 0.04 + 0.96 * fresnel_w)
            metal_brdf = (base[i] + (1 - base[i]) * fresnel_w) * specular_brdf
            material = mix(dielectric_brdf, metal_brdf, metallic)
            # Sun::colour is the light on a white surface facing the sun,
            # which is the light arriving divided by pi.
            result[i] = material * math.pi * SUN_COLOUR[i] * n_l

    # The sky's even light: the fitted curve from "Physically Based Shading on
    # Mobile", as three.js r150 writes it (DFGApprox).
    c0 = [-1.0, -0.0275, -0.572, 0.022]
    c1 = [1.0, 0.0425, 1.04, -0.04]
    r = [roughness * c0[i] + c1[i] for i in range(4)]
    a004 = min(r[0] * r[0], 2 ** (-9.28 * n_v)) * r[0] + r[1]
    fab = (-1.04 * a004 + r[2], 1.04 * a004 + r[3])
    for i in range(3):
        dielectric = mix(base[i], 1.0, 0.04 * fab[0] + fab[1])
        metal = base[i] * fab[0] + fab[1]
        result[i] += SKY_LIGHT[i] * mix(dielectric, metal, metallic)
        # What the surface gives off by itself is added to what it reflects.
        result[i] += emissive[i]
    return ",".join(str(to_srgb(c)) for c in result)


def matrix_product(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def node_matrix(node):
    """A glTF node's own matrix, from its matrix or its move, turn and scale."""
    if "matrix" in node:
        m = node["matrix"]
        return [[m[column * 4 + row] for column in range(4)] for row in range(4)]
    move = node.get("translation", [0, 0, 0])
    x, y, z, w = node.get("rotation", [0, 0, 0, 1])
    scale = node.get("scale", [1, 1, 1])
    turn = [
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ]
    rows = [[turn[r][c] * scale[c] for c in range(3)] + [move[r]] for r in range(3)]
    return rows + [[0, 0, 0, 1]]


def airship_triangles(path):
    """Every triangle of the model, placed as add_distant_airship places it."""
    data = open(path, "rb").read()
    (json_length,) = struct.unpack_from("<I", data, 12)
    gltf = json.loads(data[20 : 20 + json_length])
    numbers = data[20 + json_length + 8 :]

    def accessor(index):
        described = gltf["accessors"][index]
        view = gltf["bufferViews"][described["bufferView"]]
        start = view.get("byteOffset", 0) + described.get("byteOffset", 0)
        count = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[described["type"]]
        kind = {5126: "f", 5123: "H", 5125: "I"}[described["componentType"]]
        stride = view.get("byteStride", struct.calcsize(kind) * count)
        return [
            struct.unpack_from("<" + kind * count, numbers, start + k * stride)
            for k in range(described["count"])
        ]

    # Moved to (1, -20, -44) and turned 140 degrees about the vertical axis.
    angle = math.radians(140.0)
    moved = [[1, 0, 0, 1], [0, 1, 0, -20], [0, 0, 1, -44], [0, 0, 0, 1]]
    turned = [
        [math.cos(angle), 0, math.sin(angle), 0],
        [0, 1, 0, 0],
        [-math.sin(angle), 0, math.cos(angle), 0],
        [0, 0, 0, 1],
    ]
    triangles = []

    def walk(index, parent):
        node = gltf["nodes"][index]
        m = matrix_product(parent, node_matrix(node))
        if "mesh" in node:
            for primitive in gltf["meshes"][node["mesh"]]["primitives"]:
                positions = accessor(primitive["attributes"]["POSITION"])
                normals = accessor(primitive["attributes"]["NORMAL"])
                indices = [i[0] for i in accessor(primitive["indices"])]
                material = gltf["materials"][primitive["material"]]
                pbr = material.get("pbrMetallicRoughness", {})
                if "baseColorTexture" in pbr:
                    sys.exit(f"{material['name']} has a picture, which this cannot work out.")
                for k in range(0, len(indices), 3):
                    corners = [positions[i] for i in indices[k : k + 3]]
                    faces = [normals[i] for i in indices[k : k + 3]]
                    triangles.append(
                        {
                            "corners": [
                                [sum(m[r][c] * p[c] for c in range(3)) + m[r][3] for r in range(3)]
                                for p in corners
                            ],
                            "normals": [
                                unit([sum(m[r][c] * n[c] for c in range(3)) for r in range(3)])
                                for n in faces
                            ],
                            "name": material["name"],
                            "base": pbr.get("baseColorFactor", [1, 1, 1, 1])[:3],
                            "metallic": pbr.get("metallicFactor", 1.0),
                            "roughness": pbr.get("roughnessFactor", 1.0),
                            "emissive": material.get("emissiveFactor", [0.0, 0.0, 0.0]),
                        }
                    )
        for child in node.get("children", []):
            walk(child, m)

    for root in gltf["scenes"][gltf.get("scene", 0)]["nodes"]:
        walk(root, matrix_product(moved, turned))
    return triangles


def nearest_hit(pixel, triangles):
    """The nearest triangle the ray through a pixel meets, and where."""
    direction = ray_through(pixel)
    best = None
    for triangle in triangles:
        a, b, c = triangle["corners"]
        edge1, edge2 = sub(b, a), sub(c, a)
        p = cross(direction, edge2)
        det = dot(edge1, p)
        if abs(det) < 1e-12:
            continue
        s = sub(EYE, a)
        u = dot(s, p) / det
        q = cross(s, edge1)
        v = dot(direction, q) / det
        distance = dot(edge2, q) / det
        if u < 0 or v < 0 or u + v > 1 or distance <= 0:
            continue
        if best is None or distance < best[0]:
            n0, n1, n2 = triangle["normals"]
            normal = unit(add(scaled(n0, 1 - u - v), add(scaled(n1, u), scaled(n2, v))))
            best = (distance, add(EYE, scaled(direction, distance)), normal, triangle)
    return best


def main():
    if len(sys.argv) != 2:
        sys.exit(f"usage: {sys.argv[0]} <path to airship.glb>")

    # Nothing in the squares has a material: not metal, and fully rough.
    grey = [from_srgb(200)] * 3
    dark = [from_srgb(90)] * 3
    red = [from_srgb(c) for c in (230, 60, 60)]
    blue = [from_srgb(c) for c in (60, 90, 230)]
    faces_z, faces_x = [0.0, 0.0, 1.0], [1.0, 0.0, 0.0]
    square = [
        # The coloured square, at points given in the world.
        lit([0.25, 0.5, 0.25], 0.0, 1.0, faces_z, [0.25, 0.25, 0.0]),
        # The textured square, which stands where x is zero.
        lit(grey, 0.0, 1.0, faces_x, on_plane((591, 403), 0)),
        lit([0.25, 0.125, 0.75], 0.0, 1.0, faces_z, [0.25, -0.375, 0.0]),
        lit(red, 0.0, 1.0, faces_x, on_plane((519, 213), 0)),
        lit(dark, 0.0, 1.0, faces_x, on_plane((523, 279), 0)),
        lit(grey, 0.0, 1.0, faces_x, on_plane((563, 267), 0)),
        lit(blue, 0.0, 1.0, faces_x, on_plane((545, 590), 0)),
    ]
    print("expected_square=(" + " ".join(f'"{colour}"' for colour in square) + ")")

    triangles = airship_triangles(sys.argv[1])
    airship = []
    for pixel in [(987, 355), (1000, 395), (950, 438), (1126, 290)]:
        _, place, normal, triangle = nearest_hit(pixel, triangles)
        airship.append(
            lit(
                triangle["base"],
                triangle["metallic"],
                triangle["roughness"],
                normal,
                place,
                triangle["emissive"],
            )
        )
        print(f"# {pixel[0]},{pixel[1]} is on {triangle['name']}", file=sys.stderr)
    print("expected_airship=(" + " ".join(f'"{colour}"' for colour in airship) + ")")


if __name__ == "__main__":
    main()
