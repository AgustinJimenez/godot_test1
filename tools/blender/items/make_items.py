"""Builds the hand-held props (apple, medikit, stone, metal bar) as .glb files in assets/models/items/.

Run (offline only, the game never runs Blender):
  "C:/Program Files/Blender Foundation/Blender 4.4/blender.exe" -b -P tools/blender/items/make_items.py

Units are metres, +Y up in the exported files (Godot's), each prop's origin is the middle of the object so a hand can hold
it by the middle. Materials are plain PBR colours (no textures): the shapes carry the look.
"""
import math
import os
import random

import bmesh
import bpy
from mathutils import Matrix, Vector

OUT = os.path.join(os.path.dirname(__file__), "..", "..", "..", "assets", "models", "items")


def clean():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def material(name, color, roughness=0.5, metallic=0.0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    return mat


def make_object(name, bm, mat, smooth=True):
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    for poly in mesh.polygons:
        poly.use_smooth = smooth
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def join(objects, name):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.object.join()
    result = bpy.context.view_layer.objects.active
    result.name = name
    return result


def export(obj, filename):
    os.makedirs(OUT, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    path = os.path.abspath(os.path.join(OUT, filename))
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=True, export_yup=True)
    print("wrote", path)


def apple():
    # a squashed sphere, dimple at the top and the bottom, a stem and a leaf
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=40, v_segments=24, radius=0.042)
    for v in bm.verts:
        x, y, z = v.co
        r = math.hypot(x, y)
        shoulder = 1.0 + 0.06 * (z / 0.042)  # wider at the top than the bottom, like an apple
        v.co.x *= shoulder * 1.0
        v.co.y *= shoulder * 1.0
        v.co.z *= 0.92
        # dimple around the stem
        if z > 0.0:
            v.co.z -= 0.012 * math.exp(-(r / 0.012) ** 2)
        else:
            v.co.z += 0.006 * math.exp(-(r / 0.012) ** 2)
    body = make_object("apple_body", bm, material("apple_skin", (0.55, 0.04, 0.03), 0.28))
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=8, radius1=0.0028, radius2=0.002, depth=0.022)
    bmesh.ops.translate(bm, verts=bm.verts, vec=(0.0, 0.0, 0.040))
    for v in bm.verts:  # a little bend
        v.co.x += 0.004 * ((v.co.z - 0.03) / 0.02) ** 2
    stem = make_object("apple_stem", bm, material("apple_stem", (0.22, 0.14, 0.07), 0.8))
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=6, y_segments=3, size=0.5)
    for v in bm.verts:
        u = (v.co.x + 0.5)  # 0..1 along the leaf
        w = v.co.y
        v.co.x = 0.003 + u * 0.034
        v.co.y = w * 0.018 * math.sin(math.pi * min(max(u, 0.0), 1.0) ** 0.8)
        v.co.z = 0.044 + 0.01 * u + 0.004 * abs(w) * 4 - 0.006 * u * u * 4
    leaf = make_object("apple_leaf", bm, material("apple_leaf", (0.1, 0.32, 0.06), 0.55), smooth=True)
    leaf.modifiers.new("solid", "SOLIDIFY").thickness = 0.0008
    obj = join([body, stem, leaf], "apple")
    obj.rotation_euler = (0.0, 0.0, 0.0)
    return obj


def medikit():
    # a white plastic case 0.26 x 0.18 x 0.09 with a red cross, a black handle and two clasps
    size = Vector((0.26, 0.09, 0.18))  # x wide, y deep, z high (Blender Z up)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co = Vector((v.co.x * size.x, v.co.y * size.y, v.co.z * size.z))
    bmesh.ops.bevel(bm, geom=bm.edges[:], offset=0.008, segments=3, affect="EDGES")
    case = make_object("medikit_case", bm, material("medikit_plastic", (0.72, 0.72, 0.70), 0.45), smooth=True)
    pieces = [case]
    red = material("medikit_red", (0.75, 0.04, 0.04), 0.45)
    for face in (1.0, -1.0):  # the cross on both big faces
        for dims in ((0.09, 0.004, 0.026), (0.026, 0.004, 0.09)):
            bm = bmesh.new()
            bmesh.ops.create_cube(bm, size=1.0)
            for v in bm.verts:
                v.co = Vector((v.co.x * dims[0], v.co.y * dims[1] + face * (size.y * 0.5), v.co.z * dims[2]))
            pieces.append(make_object("medikit_cross", bm, red, smooth=False))
    black = material("medikit_black", (0.04, 0.04, 0.045), 0.6)
    # the handle on the top: two posts and a bar
    for dx in (-0.045, 0.045):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        for v in bm.verts:
            v.co = Vector((v.co.x * 0.012 + dx, v.co.y * 0.02, v.co.z * 0.03 + size.z * 0.5 + 0.012))
        pieces.append(make_object("medikit_post", bm, black, smooth=False))
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co = Vector((v.co.x * 0.11, v.co.y * 0.022, v.co.z * 0.012 + size.z * 0.5 + 0.03))
    pieces.append(make_object("medikit_bar", bm, black, smooth=False))
    # latches at the front
    grey = material("medikit_latch", (0.55, 0.56, 0.58), 0.35, 0.8)
    for dx in (-0.075, 0.075):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        for v in bm.verts:
            v.co = Vector((v.co.x * 0.02 + dx, v.co.y * 0.006 + size.y * 0.5 + 0.002, v.co.z * 0.03 + size.z * 0.05))
        pieces.append(make_object("medikit_latch", bm, grey, smooth=False))
    return join(pieces, "medikit")


def stone():
    # a rounded, irregular, slightly flattened rock about 9 cm across
    rng = random.Random(7)
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=4, radius=0.045)
    seeds = [(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(0.012, 0.03)) for _ in range(9)]
    for v in bm.verts:
        n = v.co.normalized()
        push = 0.0
        for sx, sy, sz, amp in seeds:
            d = (n - Vector((sx, sy, sz)).normalized()).length
            push += amp * math.exp(-(d / 0.9) ** 2) * (1 if (sx + sy) > 0 else -0.6)
        push += 0.0012 * math.sin(n.x * 40) * math.cos(n.y * 37 + n.z * 11)  # fine roughness
        v.co = n * (0.045 + push * 0.5)
        v.co.z *= 0.72
        v.co.x *= 1.12
    mat = material("stone_grey", (0.36, 0.35, 0.33), 0.92)
    return make_object("stone", bm, mat, smooth=True)


def metal_bar():
    # a 0.8 m steel bar, 2.4 cm across, flat-bevelled ends, along Blender's Y (= Godot's -Z): the model's long axis is Z in Godot after the export, as the staff fit expects
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=24, radius1=0.012, radius2=0.012, depth=0.8)
    bmesh.ops.bevel(bm, geom=[e for e in bm.edges if abs(abs(e.verts[0].co.z) - 0.4) < 1e-4 and abs(abs(e.verts[1].co.z) - 0.4) < 1e-4], offset=0.0025, segments=2, affect="EDGES")
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0.0, 0.0, 0.0), matrix=Matrix.Rotation(math.pi / 2.0, 3, "X"))  # along Blender Y = Godot Z, as the staff fit expects
    obj = make_object("metal_bar", bm, material("steel", (0.46, 0.47, 0.5), 0.42, 0.95), smooth=True)
    return obj


def main():
    for name, builder in (("apple", apple), ("medikit", medikit), ("stone", stone), ("metal_bar", metal_bar)):
        clean()
        obj = builder()
        export(obj, name + ".glb")


main()
