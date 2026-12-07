"""Builds the three hand weapons of the game in Blender and exports them as GLB (offline tool, run with Blender in the background):

    "C:/Program Files/Blender Foundation/Blender 4.4/blender.exe" -b -P tools/blender/make_weapons.py

Writes assets/models/weapons/{stick,pistol,machine_gun}.glb and a side-view preview PNG of each next to them (previews are for looking at, not used by the game).
Real-world scale in metres. The BARREL / BLADE points along Blender +Y, which the glTF exporter turns into -Z, Godot's forward: no flip is needed in the game.
The origin of each model is the middle of the grip (where the hand holds it).
"""
import math
import os
import sys

import bpy
import bmesh
from mathutils import Matrix, Vector

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "assets", "models", "weapons")
os.makedirs(OUT, exist_ok=True)


def reset() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def material(name: str, color, metallic=0.0, roughness=0.6):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (color[0], color[1], color[2], 1.0)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    mat.diffuse_color = (color[0], color[1], color[2], 1.0) # (the viewport / Workbench preview colour)
    mat.metallic = metallic
    mat.roughness = roughness
    return mat


def _finish(obj, mat, bevel: float):
    obj.data.materials.append(mat)
    if bevel > 0.0:
        mod = obj.modifiers.new("Bevel", "BEVEL")
        mod.width = bevel
        mod.segments = 2
        mod.limit_method = "ANGLE"
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.modifier_apply(modifier="Bevel")
    for poly in obj.data.polygons:
        poly.use_smooth = True
    return obj


def box(name: str, size, location, mat, rotation=(0.0, 0.0, 0.0), bevel=0.0015):
    """A box of `size` (x = across, y = along the barrel, z = up) centred at `location`."""
    mesh = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bm.to_mesh(mesh)
    bm.free()
    obj.scale = size
    obj.location = location
    obj.rotation_euler = tuple(math.radians(a) for a in rotation)
    bpy.context.view_layer.update()
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.select_set(False)
    return _finish(obj, mat, bevel)


def cylinder(name: str, radius: float, length: float, location, mat, axis="Y", radius_end=None, verts=20, bevel=0.0):
    """A cylinder along `axis` ("Y" = along the barrel) of `length`, centred at `location`; `radius_end` makes it a cone / taper (at +axis)."""
    mesh = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=verts, radius1=radius, radius2=radius if radius_end is None else radius_end, depth=length)
    bm.to_mesh(mesh)
    bm.free()
    if axis == "Y":
        obj.rotation_euler = (math.radians(-90.0), 0.0, 0.0)
    elif axis == "X":
        obj.rotation_euler = (0.0, math.radians(90.0), 0.0)
    obj.location = location
    bpy.context.view_layer.update()
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    obj.select_set(False)
    return _finish(obj, mat, bevel)


def smooth_by_angle(angle_degrees: float = 35.0) -> None:
    """Smooth shading only across gentle edges: with every face smooth (the bevel's way), the faces a boolean cut leaves smear their normals (dark streaks on the handguard, the receiver, the magazine)."""
    bpy.ops.object.select_all(action="DESELECT")
    meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    for obj in meshes:
        obj.select_set(True)
    if meshes:
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.shade_smooth_by_angle(angle=math.radians(angle_degrees))
    bpy.ops.object.select_all(action="DESELECT")


def join_by_material() -> None:
    """One mesh object per material (a few draw calls, tidy nodes in Godot)."""
    smooth_by_angle()
    groups = {}
    for obj in list(bpy.context.scene.objects):
        if obj.type == "MESH" and obj.data.materials:
            groups.setdefault(obj.data.materials[0].name, []).append(obj)
    for mat_name, objects in groups.items():
        bpy.ops.object.select_all(action="DESELECT")
        for obj in objects:
            obj.select_set(True)
        bpy.context.view_layer.objects.active = objects[0]
        if len(objects) > 1:
            bpy.ops.object.join()
        bpy.context.view_layer.objects.active.name = mat_name


def export(name: str) -> None:
    join_by_material()
    path = os.path.join(OUT, name + ".glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_apply=True, export_yup=True)
    print("WROTE", path, os.path.getsize(path), "bytes")
    preview(name)


def preview(name: str) -> None:
    """A side-view PNG next to the model (looking at it from the +X side, barrel to the right)."""
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "MATERIAL"
    scene.render.resolution_x = 1000
    scene.render.resolution_y = 500
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("w")
    world.color = (0.18, 0.2, 0.24)
    scene.world = world
    xs, ys, zs = [], [], []
    for obj in scene.objects:
        if obj.type == "MESH":
            for corner in obj.bound_box:
                world_corner = obj.matrix_world @ Vector(corner)
                xs.append(world_corner.x)
                ys.append(world_corner.y)
                zs.append(world_corner.z)
    center = Vector(((min(xs) + max(xs)) / 2.0, (min(ys) + max(ys)) / 2.0, (min(zs) + max(zs)) / 2.0))
    extent = max(max(ys) - min(ys), (max(zs) - min(zs)) * 2.0) * 1.2 # (the ortho scale is the image WIDTH: the picture is twice as wide as tall)
    cam_data = bpy.data.cameras.new("cam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = max(extent, 0.2)
    cam = bpy.data.objects.new("cam", cam_data)
    scene.collection.objects.link(cam)
    cam.location = center + Vector((2.0, 0.0, 0.0))
    cam.rotation_euler = (math.radians(90.0), 0.0, math.radians(90.0))
    scene.camera = cam
    scene.render.filepath = os.path.join(os.path.dirname(os.path.abspath(__file__)), "weapon_previews", name + "_preview.png")
    bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(cam)


# ---------------------------------------------------------------- profile helpers

def profile(name: str, points, width: float, mat, bevel=0.0015, x=0.0):
    """A side profile (list of (y, z) points, y along the barrel, z up) extruded `width` across (x), centred at `x`: the real silhouette of a frame, grip or magazine."""
    mesh = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bm = bmesh.new()
    verts = [bm.verts.new((-width / 2.0, y, z)) for y, z in points]
    face = bm.faces.new(verts)
    extruded = bmesh.ops.extrude_face_region(bm, geom=[face])
    moved = [v for v in extruded["geom"] if isinstance(v, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, vec=(width, 0.0, 0.0), verts=moved)
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    bm.to_mesh(mesh)
    bm.free()
    obj.location = (x, 0.0, 0.0)
    return _finish(obj, mat, bevel)


def cut(target, cutters) -> None:
    """Boolean-subtract the `cutters` (objects) from `target` (real grooves, not painted ones), then delete the cutters."""
    bpy.ops.object.select_all(action="DESELECT")
    for cutter in cutters:
        cutter.select_set(True)
    bpy.context.view_layer.objects.active = cutters[0]
    if len(cutters) > 1:
        bpy.ops.object.join()
    joined = bpy.context.view_layer.objects.active
    mod = target.modifiers.new("Cut", "BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.object = joined
    bpy.context.view_layer.objects.active = target
    bpy.ops.object.modifier_apply(modifier="Cut")
    bpy.data.objects.remove(joined)


def torus(name: str, major: float, minor: float, location, mat, axis="Y"):
    bpy.ops.mesh.primitive_torus_add(major_radius=major, minor_radius=minor, major_segments=24, minor_segments=8, location=location)
    obj = bpy.context.active_object
    obj.name = name
    if axis == "Y":
        obj.rotation_euler = (math.radians(90.0), 0.0, 0.0)
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=False)
    return _finish(obj, mat, 0.0)


# ---------------------------------------------------------------- the weapons

def make_stick():
    """A hardwood staff 0.95 m long like a short bo: golden hardwood, a slight taper, a leather-wrapped grip and iron-capped ends (the grain is the shader's)."""
    wood = material("Stick_Wood", (0.52, 0.34, 0.14), 0.0, 0.7)
    dark_wood = material("Stick_WoodDark", (0.25, 0.15, 0.08), 0.0, 0.8)
    leather = material("Stick_Leather", (0.09, 0.06, 0.045), 0.0, 0.85)
    iron = material("Stick_Iron", (0.16, 0.16, 0.17), 0.0 + 0.9, 0.45)
    length = 0.95
    cylinder("shaft", 0.0215, length, (0, 0.0, 0.0), wood, radius_end=0.0255, verts=32)
    cylinder("grip", 0.0232, 0.24, (0, -0.28, 0.0), leather, verts=32, bevel=0.001)
    for index in range(4): # the wraps: raised bands of the leather strip
        cylinder("wrap%d" % index, 0.0243, 0.008, (0, -0.37 + index * 0.06, 0.0), leather, verts=32)
    cylinder("cap_top", 0.0262, 0.035, (0, length * 0.5 - 0.0175, 0.0), iron, verts=32, bevel=0.002)
    cylinder("cap_bottom", 0.0228, 0.03, (0, -length * 0.5 + 0.015, 0.0), iron, verts=32, bevel=0.002)
    cylinder("cap_ring", 0.0268, 0.006, (0, length * 0.5 - 0.04, 0.0), dark_wood, verts=32)
    export("stick")


def make_staff():
    """A wayfarer's walking staff 1.75 m long: a gnarled dark hardwood shaft (a few slightly bent, uneven segments, burls and a bound grip) with a
    swollen knob at the top and an iron-shod foot."""
    wood = material("Staff_Wood", (0.2, 0.12, 0.06), 0.0, 0.8)
    knob = material("Staff_Knob", (0.26, 0.16, 0.08), 0.0, 0.75)
    leather = material("Staff_Binding", (0.08, 0.055, 0.04), 0.0, 0.85)
    iron = material("Staff_Iron", (0.16, 0.16, 0.17), 0.9, 0.45)
    length = 1.75
    segments = 7
    seg = length / segments
    for k in range(segments):
        y = -length * 0.5 + seg * (k + 0.5)
        wobble = ((k * 37) % 7 - 3) * 0.0016
        cylinder("shaft%d" % k, 0.0195 + 0.0012 * (k % 2), seg * 1.04, (wobble, y, -wobble * 0.7), wood, radius_end=0.0205 + 0.0012 * ((k + 1) % 2), verts=16)
    for k, y in enumerate((-0.55, -0.12, 0.38, 0.62)):   # burls where branches were trimmed
        cylinder("burl%d" % k, 0.027, 0.03, (0.002 * k, y, 0.0), wood, verts=14, bevel=0.004)
    for index in range(5):   # the bound grip
        cylinder("bind%d" % index, 0.0232, 0.009, (0, 0.05 + index * 0.012, 0.0), leather, verts=20)
    cylinder("knob", 0.043, 0.12, (0, length * 0.5 + 0.02, 0.0), knob, radius_end=0.052, verts=24, bevel=0.012)
    cylinder("knob_top", 0.03, 0.05, (0, length * 0.5 + 0.1, 0.0), knob, radius_end=0.012, verts=24, bevel=0.006)
    cylinder("foot", 0.0225, 0.05, (0, -length * 0.5 + 0.025, 0.0), iron, verts=20, bevel=0.002)
    export("wayfarer_staff")


def make_pistol():
    """A 9mm striker-fired service pistol (after a Glock 17, 0.19 m): a slide with cut rear serrations, sights and the bore, one polymer frame
    (dust cover, beavertail, sloped textured grip, squared trigger guard, wide magazine floorplate), slide stop, magazine catch and trigger."""
    steel = material("Pistol_Steel", (0.07, 0.075, 0.085), 0.9, 0.35)
    polymer = material("Pistol_Polymer", (0.025, 0.025, 0.028), 0.0, 0.55)
    brass = material("Pistol_Brass", (0.65, 0.5, 0.2), 0.9, 0.3)
    k = 0.00011 # metres per pixel of the reference photo (a Glock 17 in side view, muzzle to the left): the profile points below are read from it

    def gp(px, py):
        return ((932.0 - px) * k + 0.035, (280.0 - py) * k + 0.033)

    slide = profile("slide", [gp(85, 100), gp(130, 88), gp(1730, 88), gp(1785, 112), gp(1790, 240), gp(1780, 282), gp(85, 282)], 0.03, steel, bevel=0.0025)
    cutters = []
    for index in range(8): # the rear serrations: eight real grooves through both sides
        y, z = gp(1405 + index * 38, 185)
        for side in (-1.0, 1.0):
            cutters.append(box("cut", (0.0026, 0.0026, 0.026), (side * 0.0153, y, z), steel, bevel=0.0))
    for index in range(4): # the front serrations
        y, z = gp(330 + index * 38, 185)
        for side in (-1.0, 1.0):
            cutters.append(box("cut", (0.0026, 0.0026, 0.026), (side * 0.0153, y, z), steel, bevel=0.0))
    y_port, z_port = gp(1000, 170)
    cutters.append(box("cut", (0.004, 0.034, 0.012), (0.0145, y_port, z_port), steel, bevel=0.0)) # the ejection port, right side
    cut(slide, cutters)
    frame = profile("frame", [gp(95, 270), gp(1700, 275), gp(1790, 320), gp(1805, 365), gp(1835, 640), gp(1895, 960), gp(1930, 1160), gp(1936, 1215), gp(1810, 1252), gp(1405, 1252),
            gp(1440, 1140), gp(1215, 720), gp(1135, 640), gp(1105, 445), gp(545, 445), gp(95, 430)], 0.027, polymer, bevel=0.0028)
    details = []
    for index in range(2): # the accessory-rail slots on the dust cover
        y, z = gp(620 + index * 120, 380)
        for side in (-1.0, 1.0):
            details.append(box("c_rail", (0.004, 0.0045, 0.004), (side * 0.0125, y, z), polymer, bevel=0.0))
    for row in range(7): # the stippled grip: shallow dimples on both sides
        for col in range(4):
            y, z = gp(1530 + col * 90 + row * 22, 760 + row * 62)
            for side in (-1.0, 1.0):
                details.append(box("c_dimple", (0.0032, 0.0048, 0.0048), (side * 0.0135, y, z), polymer, bevel=0.0))
    for index in range(3): # the finger grooves of the front strap
        y, z = gp(1190 - index * 3, 780 + index * 110)
        details.append(box("c_finger", (0.01, 0.005, 0.009), (0.0, y + 0.0015, z), polymer, bevel=0.0))
    cut(frame, details)
    profile("trigger_guard", [gp(675, 430), gp(675, 735), gp(1210, 735), gp(1245, 705), gp(1225, 630), gp(1180, 660), gp(765, 655), gp(765, 430)], 0.014, polymer, bevel=0.0015)
    profile("floorplate", [gp(1400, 1205), gp(1930, 1180), gp(1942, 1262), gp(1815, 1288), gp(1390, 1288)], 0.034, polymer, bevel=0.002)
    profile("trigger", [gp(1068, 470), gp(1112, 460), gp(1140, 560), gp(1092, 670), gp(1050, 662), gp(1078, 560)], 0.007, steel, bevel=0.0007)
    profile("slide_stop", [gp(1230, 286), gp(1325, 286), gp(1330, 330), gp(1235, 334)], 0.035, steel, bevel=0.0008)
    profile("mag_catch", [gp(1205, 590), gp(1262, 598), gp(1268, 650), gp(1212, 646)], 0.031, steel, bevel=0.0008)
    rear = profile("rear_sight", [gp(1650, 55), gp(1715, 55), gp(1720, 92), gp(1648, 92)], 0.014, steel, bevel=0.0008)
    cut(rear, [box("c_notch", (0.004, 0.0035, 0.004), (0.0, gp(1683, 0)[0], gp(0, 58)[1]), steel, bevel=0.0)]) # the notch
    cylinder("lanyard_pin", 0.0018, 0.03, (0.0, gp(1860, 0)[0], gp(0, 1235)[1]), brass, axis="X", verts=10)
    profile("front_sight", [gp(140, 62), gp(185, 62), gp(190, 92), gp(135, 92)], 0.006, steel, bevel=0.0008)
    cylinder("bore", 0.0046, 0.006, (0.0, gp(70, 0)[0], gp(0, 180)[1]), steel, verts=16)
    cylinder("pin", 0.0022, 0.031, (0.0, gp(1000, 0)[0], gp(0, 395)[1]), brass, axis="X", verts=10)
    export("pistol")


def make_machine_gun():
    """A 9mm submachine gun (after an MP5, 0.69 m with the stock out): a stamped receiver, a long polymer handguard, a hooded front sight, a drum rear sight,
    a curved 30-round magazine, the sloped pistol grip with its guard and a collapsible stock."""
    steel = material("MG_Steel", (0.07, 0.075, 0.085), 0.85, 0.4)
    polymer = material("MG_Polymer", (0.03, 0.03, 0.032), 0.0, 0.55)
    receiver = box("receiver", (0.042, 0.26, 0.06), (0.0, 0.0, 0.0), steel, bevel=0.013)
    seams = [box("c_seam", (0.0036, 0.24, 0.0022), (side * 0.021, 0.0, -0.014), steel, bevel=0.0) for side in (-1.0, 1.0)] # the stamped seam between the upper and lower halves
    seams += [box("c_rib_v", (0.0036, 0.0022, 0.03), (side * 0.021, y, 0.004), steel, bevel=0.0) for side in (-1.0, 1.0) for y in (-0.105, -0.09, 0.115, 0.13)] # the stamped reinforcement ribs
    cut(receiver, seams)
    cut(receiver, [box("c_eject", (0.006, 0.08, 0.009), (0.021, 0.01, 0.006), steel, bevel=0.0)])
    box("eject_cover", (0.0034, 0.07, 0.003), (0.0212, 0.01, 0.0135), steel, bevel=0.0004) # the spring-loaded dust cover hinged above the port
    box("mag_catch_button", (0.007, 0.014, 0.014), (0.0188, 0.035, -0.0645), steel, bevel=0.0014) # the magazine release # (the ejection port: a real recess in the right side, not a plate stuck on it)
    handguard = profile("handguard", [(0.10, 0.032), (0.29, 0.023), (0.292, -0.034), (0.275, -0.043), (0.21, -0.0485), (0.15, -0.0495), (0.10, -0.046)], 0.047, polymer, bevel=0.007)
    slots = []
    for row, z in enumerate((0.006, -0.014)): # two rows of cooling slots in each side (4.5 mm deep)
        for index in range(5):
            y = 0.135 + index * 0.034 + row * 0.012
            for side in (-1.0, 1.0):
                slots.append(box("c_slot", (0.0045, 0.022, 0.0055), (side * 0.0235, y, z), steel, bevel=0.0))
    cut(handguard, slots)
    cut(handguard, [cylinder("c_groove", 0.0085, 0.06, (0.0, 0.14 + index * 0.05, -0.0545), steel, axis="X", verts=20) for index in range(3)]) # the finger grooves under the handguard
    box("handguard_cap", (0.05, 0.007, 0.076), (0.0, 0.2905, -0.004), steel, bevel=0.0018) # the steel plate in front of the handguard
    cylinder("barrel_nut", 0.0165, 0.052, (0.0, 0.3125, 0.0), steel, verts=24, bevel=0.0015) # (it starts inside the handguard: with 0.315 / 0.045 it stopped 1.2 mm short and the whole muzzle group floated)
    muzzle = cylinder("muzzle", 0.0105, 0.045, (0.0, 0.349, 0.0), steel, verts=20, bevel=0.001)
    cut(muzzle, [cylinder("c_bore", 0.0042, 0.07, (0.0, 0.356, 0.0), steel, verts=16)]) # the bore
    lugs = []
    for angle in (0.0, 120.0, 240.0): # the three slots of the flash hider
        lugs.append(box("c_lug", (0.0035, 0.017, 0.0125), (0.0092 * math.sin(math.radians(angle)), 0.363, 0.0092 * math.cos(math.radians(angle))), steel, rotation=(0.0, angle, 0.0), bevel=0.0))
    cut(muzzle, lugs)
    torus("muzzle_ring", 0.0105, 0.0011, (0.0, 0.334, 0.0), steel)
    box("front_sight_post", (0.0026, 0.0026, 0.016), (0.0, 0.318, 0.044), steel, bevel=0.0004)
    torus("sight_hood", 0.0125, 0.0016, (0.0, 0.318, 0.04), steel)
    box("front_sight_tower", (0.006, 0.014, 0.022), (0.0, 0.318, 0.026), steel, bevel=0.001)
    box("rear_sight_base", (0.024, 0.04, 0.016), (0.0, -0.1, 0.036), steel, bevel=0.0012)
    drum = cylinder("rear_drum", 0.0125, 0.022, (0.0, -0.1, 0.0535), steel, axis="X", verts=24, bevel=0.001)
    cut(drum, [box("c_notch", (0.007, 0.0045, 0.0075), (0.0, -0.1, 0.0655), steel, bevel=0.0)]) # the aperture notch
    cut(drum, [cylinder("c_dial", 0.0052, 0.007, (side * 0.0115, -0.1, 0.0535), steel, axis="X", verts=12) for side in (-1.0, 1.0)]) # the dial's recessed faces
    for side in (-1.0, 1.0): # the protective ears of the rear sight
        box("sight_ear", (0.0035, 0.034, 0.024), (side * 0.0145, -0.1, 0.0475), steel, bevel=0.0008)
    cylinder("rear_cap", 0.0165, 0.03, (0.0, -0.135, 0.012), steel, verts=24, bevel=0.002) # the round rear end of the receiver (the stock's trunnion)
    cylinder("cocking_knob", 0.0075, 0.014, (0.0, 0.075, 0.0), steel, axis="X", verts=16, bevel=0.001).location = (0.026, 0.075, 0.03)
    lower = profile("lower", [(0.075, -0.03), (-0.12, -0.03), (-0.126, -0.06), (-0.112, -0.075), (-0.1165, -0.105), (-0.1215, -0.135), (-0.122, -0.166), (-0.092, -0.177), (-0.0765, -0.14), (-0.066, -0.108), (-0.06, -0.092), (-0.052, -0.062), (0.075, -0.062)], 0.032, polymer, bevel=0.0035)
    stipple = []
    for row in range(5): # the stippled panels of the grip: shallow dimples on both sides
        for col in range(3):
            y = -0.1 - col * 0.0105 - row * 0.0022
            z = -0.1 - row * 0.0125
            for side in (-1.0, 1.0):
                stipple.append(box("c_stipple", (0.0032, 0.0055, 0.0055), (side * 0.0165, y, z), polymer, bevel=0.0))
    cut(lower, stipple)
    profile("trigger_guard", [(0.022, -0.056), (0.022, -0.093), (-0.062, -0.093), (-0.076, -0.077), (-0.058, -0.079), (0.008, -0.082), (0.008, -0.056)], 0.012, steel, bevel=0.0012)
    profile("trigger", [(-0.002, -0.058), (0.008, -0.058), (0.0, -0.088), (-0.012, -0.088)], 0.007, steel, bevel=0.0007)
    cylinder("selector", 0.0075, 0.012, (0.0, 0.0, 0.0), steel, axis="X", verts=16, bevel=0.0008).location = (0.02, -0.088, -0.05)
    box("selector_lever", (0.004, 0.024, 0.0065), (-0.0205, -0.088, -0.05), steel, rotation=(0.0, 0.0, 0.0), bevel=0.0008) # the selector's lever on the left side
    cylinder("charging_tube", 0.0055, 0.13, (-0.0265, 0.165, 0.018), steel, verts=14, bevel=0.0006) # the charging tube along the left of the handguard
    cylinder("charging_knob", 0.008, 0.012, (-0.0265, 0.23, 0.018), steel, verts=16, bevel=0.0008)
    front, back = [], []
    for step in range(9): # the magazine: a banana curve, forward a little as it goes down
        t = step / 8.0
        y = 0.056 + 0.034 * t * t
        z = -0.055 - 0.19 * t
        front.append((y + 0.0185, z))
        back.append((y - 0.0185, z - 0.002))
    magazine = profile("magazine", front + list(reversed(back)), 0.025, steel, bevel=0.0018)
    ribs = []
    for index in range(10): # the stamped ribs across the magazine's front
        t = 0.12 + index * 0.085
        ribs.append(box("c_rib", (0.03, 0.0035, 0.0026), (0.0, 0.056 + 0.034 * t * t + 0.0185, -0.055 - 0.19 * t), steel, bevel=0.0))
    cut(magazine, ribs)
    profile("mag_well", [(0.016, -0.056), (0.092, -0.056), (0.094, -0.073), (0.012, -0.073)], 0.033, polymer, bevel=0.003) # the flared magazine well under the receiver
    profile("mag_floor", [(0.056 + 0.034 + 0.021, -0.245), (0.056 + 0.034 - 0.021, -0.247), (0.056 + 0.034 - 0.021, -0.256), (0.056 + 0.034 + 0.021, -0.254)], 0.03, polymer, bevel=0.002)
    for side in (-1.0, 1.0): # the stock's two struts out of the receiver, and the buttplate
        box("strut", (0.008, 0.2, 0.01), (side * 0.016, -0.22, 0.022), steel, bevel=0.0008)
        box("strut_low", (0.008, 0.2, 0.01), (side * 0.016, -0.22, -0.03), steel, bevel=0.0008)
        box("strut_rear", (0.008, 0.01, 0.062), (side * 0.016, -0.295, -0.004), steel, bevel=0.0008) # the rear upright that closes each side's frame
        box("strut_front", (0.008, 0.01, 0.062), (side * 0.016, -0.148, -0.004), steel, bevel=0.0008) # and the front one, at the receiver
    box("stock_crossbar", (0.032, 0.009, 0.009), (0.0, -0.295, 0.022), steel, bevel=0.0008)
    profile("stock_plate", [(-0.262, 0.04), (-0.31, 0.043), (-0.331, 0.012), (-0.333, -0.035), (-0.324, -0.068), (-0.292, -0.072), (-0.268, -0.04)], 0.04, polymer, bevel=0.006)
    rubber = material("MG_Rubber", (0.012, 0.012, 0.013), 0.0, 0.92)
    profile("butt_pad", [(-0.3095, 0.0445), (-0.3305, 0.012), (-0.3325, -0.035), (-0.3235, -0.0675), (-0.3195, -0.0665), (-0.3285, -0.035), (-0.3265, 0.012), (-0.3055, 0.0445)], 0.043, rubber, bevel=0.0015)
    for pin_y, pin_z in ((-0.108, -0.046), (-0.015, -0.03)): # the takedown pins through the lower receiver (a little proud of each side)
        cylinder("pin", 0.0042, 0.0345, (0.0, pin_y, pin_z), steel, axis="X", verts=14, bevel=0.0005)
    for loop_y, loop_z, loop_x in ((0.272, -0.03, 0.0243), (-0.13, 0.02, 0.0205)): # the sling loops, front on the handguard, rear on the receiver
        ring = torus("sling_loop", 0.0085, 0.0017, (loop_x, loop_y, loop_z), steel, axis="none")
        ring.rotation_euler = (0.0, math.radians(90.0), 0.0)
        bpy.context.view_layer.objects.active = ring
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=False)
    export("machine_gun")


if __name__ == "__main__":
    only = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else ["stick", "pistol", "machine_gun"]
    builders = {"stick": make_stick, "wayfarer_staff": make_staff, "pistol": make_pistol, "machine_gun": make_machine_gun}
    for key in only:
        reset()
        builders[key]()
